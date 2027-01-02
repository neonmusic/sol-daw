#include "ControllerPages.h"

namespace ControllerPages
{
    namespace
    {
        // La pagina che si vuole sotto le mani per prima: il filtro e gli inviluppi, come sui controller veri
        struct Chosen
        {
            const char* prefix;
            const char* page;
            const char* ids[knobsPerPage];
        };

        const Chosen chosen[] = {
            { "synth", "Filter + Envelope", { "cutoff", "resonance", "filterEnv", "drive", "filterAttack", "filterDecay", "filterSustain", "filterRelease",
                                              "attack", "decay", "sustain", "release", "volume", "glide", "detune", "width" } },
            { "pad", "Filter + Envelope", { "cutoff", "resonance", "filterEnv", "keyTrack", "blendX", "blendY", "orbitSize", "orbitRate",
                                            "attack", "decay", "sustain", "release", "glide", "detune", "spread", "chorusMix" } },
            { "sampler", "Main", { "cutoff", "resonance", "attack", "decay", "sustain", "release", "volume", "semitones" } },
        };

        // Un gruppo lungo diventa più pagine: "Sol Synth 1/5", "Sol Synth 2/5"...
        void addInPages (std::vector<Page>& pages, const juce::String& name, const std::vector<Automation::Parameter>& knobs)
        {
            const auto count = ((int) knobs.size() + knobsPerPage - 1) / knobsPerPage;

            for (int p = 0; p < count; ++p)
            {
                Page page { count > 1 ? name + " " + juce::String (p + 1) + "/" + juce::String (count) : name, {} };

                for (auto i = (size_t) (p * knobsPerPage); i < std::min (knobs.size(), (size_t) ((p + 1) * knobsPerPage)); ++i)
                    page.knobs.push_back (knobs[i]);

                pages.push_back (std::move (page));
            }
        }
    }

    std::vector<Page> pagesOf (AudioEngine& engine, AudioEngine::Track& track)
    {
        auto parameters = Automation::parametersOf (Automation::of (engine, track));

        // Una traccia senza strumento scelto non mostra le manopole di Sol Synth (c'è dentro, ma non suona)
        if (! track.isAudio && ! track.hasInstrument())
            parameters.erase (std::remove_if (parameters.begin(), parameters.end(), [] (const Automation::Parameter& p)
                                              { return p.section != "Mixer" && ! p.id.startsWith ("fx") && ! p.id.startsWith ("pl"); }),
                              parameters.end());

        std::vector<Page> pages;
        juce::StringArray shown;

        // Quelle scelte esistono solo se la traccia suona proprio quello strumento (gli altri non sono nell'elenco)
        for (const auto& c : chosen)
        {
            Page page { c.page, {} };

            for (const auto* id : c.ids)
            {
                if (id == nullptr) // una pagina più corta (il campionatore ne ha 8)
                    break;

                const auto full = juce::String (c.prefix) + ":" + id;
                const auto found = std::find_if (parameters.begin(), parameters.end(), [&full] (const Automation::Parameter& p) { return p.id == full; });

                if (found != parameters.end())
                {
                    page.knobs.push_back (*found);
                    shown.add (full);
                }
            }

            if (! page.knobs.empty())
                pages.push_back (std::move (page));
        }

        // Tutto il resto, nell'ordine dell'automazione e gruppo per gruppo; il mixer in fondo
        juce::StringArray sections;

        for (const auto& p : parameters)
            if (p.section != "Mixer")
                sections.addIfNotAlreadyThere (p.section);

        sections.add ("Mixer");

        for (const auto& section : sections)
        {
            std::vector<Automation::Parameter> knobs;

            for (const auto& p : parameters)
                if (p.section == section && ! shown.contains (p.id))
                    knobs.push_back (p);

            addInPages (pages, section.upToLastOccurrenceOf (" (effect)", false, false), knobs);
        }

        return pages;
    }
}
