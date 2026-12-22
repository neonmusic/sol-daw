#include "SolClient.h"

SolClient::Transport SolClient::internet()
{
    return [] (const juce::String& url, const juce::String& body, const juce::StringPairArray& headers,
               const std::function<void (const juce::String&)>& onLine, const std::function<bool()>& shouldStop,
               juce::String& errorBody) -> int
    {
        juce::String headerText;

        for (const auto& name : headers.getAllKeys())
            headerText << name << ": " << headers[name] << "\r\n";

        // Un'AI sul computer (Ollama) prima di rispondere legge tutta la domanda col processore: anche minuti
        const auto local = url.contains ("://localhost") || url.contains ("://127.0.0.1");
        auto status = 0;
        auto stream = juce::URL (url).withPOSTData (body)
                          .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                                  .withExtraHeaders (headerText)
                                                  .withConnectionTimeoutMs (local ? 600000 : 30000)
                                                  .withStatusCode (&status));

        if (stream == nullptr)
            return 0;

        if (status != 200)
        {
            errorBody = stream->readEntireStreamAsString();
            return status;
        }

        while (! stream->isExhausted() && ! shouldStop())
            onLine (stream->readNextLine());

        return status;
    };
}

SolClient::SolClient (Transport transportToUse) : transport (std::move (transportToUse)) {}

SolClient::~SolClient()
{
    alive->store (false);
    stop();
}

SolClient::Result SolClient::run (const Transport& transport, const SolChat::Service& service, const juce::var& body,
                                  const std::function<void (const juce::String&)>& onText, const std::function<bool()>& shouldStop)
{
    Result result;
    SolChat::StreamParser parser (service.format == SolChat::Format::openai ? SolChat::Format::openai : SolChat::Format::anthropic);
    parser.onText = onText;

    juce::String errorBody;
    const auto status = transport (service.chatUrl(), juce::JSON::toString (body, true), service.headers(),
                                   [&parser] (const juce::String& line) { parser.feedLine (line); }, shouldStop, errorBody);

    result.text = parser.getText();
    result.usage = parser.getUsage();
    result.stopReason = parser.getStopReason();

    if (shouldStop())
    {
        result.stopped = true;
        return result;
    }

    if (status != 200)
    {
        result.error = SolChat::explainError (status, errorBody, service.providerName());
        return result;
    }

    if (parser.getError().isNotEmpty())
    {
        result.error = parser.getError();
        return result;
    }

    if (! parser.isFinished())
    {
        result.error = "The answer stopped halfway: try again.";
        return result;
    }

    result.ok = true;
    result.message = parser.getMessage();
    return result;
}

void SolClient::ask (const SolChat::Service& service, const juce::var& body,
                     std::function<void (const juce::String&)> onText, std::function<void (const Result&)> onDone)
{
    stop();
    busy = true;
    stopRequest = std::make_shared<std::atomic<bool>> (false);

    juce::Thread::launch ([transportCopy = transport, service, body, onText, onDone, stopFlag = stopRequest, isAlive = alive, this]
    {
        const auto shouldStop = [stopFlag] { return stopFlag->load(); };

        // Il testo man mano: al massimo una consegna in attesa alla finestra, così non si accumulano
        auto pending = std::make_shared<std::atomic<bool>> (false);
        const auto showText = [onText, isAlive, pending] (const juce::String& text)
        {
            if (pending->exchange (true))
                return;

            juce::MessageManager::callAsync ([onText, isAlive, pending, text]
            {
                pending->store (false);

                if (isAlive->load() && onText != nullptr)
                    onText (text);
            });
        };

        const auto result = run (transportCopy, service, body, showText, shouldStop);

        juce::MessageManager::callAsync ([onDone, isAlive, stopFlag, result, this]
        {
            if (! isAlive->load())
                return;

            if (stopFlag == stopRequest)
                busy = false;

            if (onDone != nullptr)
                onDone (result);
        });
    });
}

void SolClient::stop()
{
    if (stopRequest != nullptr)
        stopRequest->store (true);
}
