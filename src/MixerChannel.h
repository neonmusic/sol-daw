#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// Un canale del mixer: volume, pan, muto, solo, mandate ai ritorni e livello per il meter.
// La finestra cambia i valori, il thread audio li applica al suono (stereo), senza scatti.
// Volume a 0 dB e pan al centro lasciano il suono com'è; il pan abbassa solo il lato opposto.
// Una mandata prende il suono prima del fader (pre) o dopo volume e pan (post, come all'inizio).
class MixerChannel
{
public:
    static constexpr float minimumDb = -60.0f; // qui e sotto: silenzio (-inf)
    static constexpr float maximumDb = 6.0f;
    static constexpr int maxSends = 4;         // ritorni A, B, C, D

    MixerChannel();

    // --- Thread della finestra ---
    void setVolumeDb (float db)        { volumeDb.store (juce::jlimit (minimumDb, maximumDb, db)); }
    float getVolumeDb() const          { return volumeDb.load(); }
    void setPan (float newPan)         { pan.store (juce::jlimit (-1.0f, 1.0f, newPan)); }
    float getPan() const               { return pan.load(); }
    void setMuted (bool shouldMute)    { muted.store (shouldMute); }
    bool isMuted() const               { return muted.load(); }
    void setSoloed (bool shouldSolo)   { soloed.store (shouldSolo); }
    bool isSoloed() const              { return soloed.load(); }

    void setSendDb (int index, float db);       // minimumDb = mandata chiusa (all'inizio)
    float getSendDb (int index) const;
    void setSendPreFader (int index, bool pre);
    bool isSendPreFader (int index) const;

    // Livello del suono in uscita (0 = silenzio, 1 = 0 dB), per i meter: sale subito e scende piano
    float getLevel (int channel) const { return levels[(size_t) juce::jlimit (0, 1, channel)].load(); }

    // Il picco più alto in uscita (1 = 0 dB) da quando l'hai azzerato: il numero sotto il meter nel Mixer
    float getPeak() const { return heldPeak.load(); }
    void resetPeak()      { heldPeak.store (0.0f); }

    // Da dB a guadagno: minimumDb e sotto = 0
    static float gainForDb (float db);

    // --- Thread audio ---
    void prepare (double sampleRate);

    // Applica volume e pan ai primi numSamples di un buffer stereo e aggiorna il meter.
    // silenced: il canale deve tacere (muto, oppure un altro canale è in solo).
    void process (juce::AudioBuffer<float>& buffer, int numSamples, bool silenced);

    // Volume, pan e mandate subito al loro valore, senza scorrere (all'inizio di un'esportazione: una traccia
    // muta o bassa non deve partire per un attimo a pieno volume)
    void jumpToTargets (bool silenced);

    // Aggiunge ai buffer dei ritorni le mandate prese in questo punto: quelle "prima del fader"
    // (preFaderPass, da chiamare prima di process) oppure quelle "dopo" (da chiamare dopo process).
    void addSends (const juce::AudioBuffer<float>& source, int numSamples, bool silenced, bool preFaderPass,
                   juce::AudioBuffer<float>* const* returnBuffers, int numReturns);

private:
    std::atomic<float> volumeDb { 0.0f }, pan { 0.0f };
    std::atomic<bool> muted { false }, soloed { false };
    std::array<std::atomic<float>, 2> levels {};
    std::atomic<float> heldPeak { 0.0f };
    std::array<std::atomic<float>, maxSends> sendDb;
    std::array<std::atomic<bool>, maxSends> sendPre {};

    // Solo thread audio
    std::array<juce::SmoothedValue<float>, 2> gains;
    std::array<juce::SmoothedValue<float>, maxSends> sendGains;
    double currentSampleRate = 44100.0;
};
