#include "DrumSounds.h"
#include "../ProjectFile.h"

namespace DrumSounds
{
    namespace
    {
        using Knob = Recipe::Knob;
        using Classic = DrumKit::Sound;

        // Un suono della 808 di sempre (lo fa DrumVoice come prima)
        Sound classic (const char* id, const char* name, const char* shortName, const char* character, float decay, int choke, Classic sound)
        {
            return { id, "808", name, shortName, character, decay, choke, sound, {} };
        }

        // Un suono con la sua ricetta
        template <typename Setup>
        Sound made (const char* id, const char* machine, const char* name, const char* shortName, const char* character,
                    float decay, int choke, Setup&& setup)
        {
            Recipe recipe;
            setup (recipe);
            recipe.decay = decay;
            return { id, machine, name, shortName, character, decay, choke, Classic::synth, recipe };
        }

        // --- Gli ingredienti più usati ---

        void kick (Recipe& r, float hz, float drop, float dropSeconds, float click, float drive)
        {
            r.body = hz;
            r.drop = drop;
            r.dropSeconds = dropSeconds;
            r.click = click;
            r.drive = drive;
            r.knob = Knob::drop;
            r.balance = 0.8f;
        }

        void snare (Recipe& r, float hz, float secondHz, float bodySeconds, float noise, char filter, float noiseHz)
        {
            r.body = hz;
            r.second = secondHz;
            r.secondLevel = secondHz > 0.0f ? 0.6f : 0.0f;
            r.bodySeconds = bodySeconds;
            r.bodyLevel = 0.7f;
            r.noise = noise;
            r.filter = filter;
            r.noiseHz = noiseHz;
            r.knob = Knob::noise;
            r.balance = 0.55f;
        }

        void tom (Recipe& r, float hz, float drop, float dropSeconds)
        {
            r.body = hz;
            r.drop = drop;
            r.dropSeconds = dropSeconds;
            r.noise = 0.05f;
            r.filter = 'l';
            r.noiseHz = 2000.0f;
            r.knob = Knob::drop;
            r.balance = 0.72f;
        }

        void hat (Recipe& r, float metal, float scale, float metalHz, float noise, float noiseHz)
        {
            r.metal = metal;
            r.metalScale = scale;
            r.metalHz = metalHz;
            r.noise = noise;
            r.filter = 'h';
            r.noiseHz = noiseHz;
            r.knob = Knob::bright;
            r.balance = 0.5f;
        }

        void clap (Recipe& r, int hands, float spacing, float hz, float q)
        {
            r.hands = hands;
            r.handSpacing = spacing;
            r.noise = 1.0f;
            r.filter = 'b';
            r.noiseHz = hz;
            r.noiseQ = q;
            r.knob = Knob::hands;
            r.balance = 0.62f;
        }

        // Due toni saturati che fanno l'onda quasi quadra del campanaccio
        void bell (Recipe& r, float hz, float secondHz)
        {
            r.body = hz;
            r.second = secondHz;
            r.secondLevel = 1.0f;
            r.drive = 2.5f;
            r.knob = Knob::tone;
            r.balance = 0.22f;
        }

        void conga (Recipe& r, float hz)
        {
            r.body = hz;
            r.drop = 0.12f;
            r.dropSeconds = 0.02f;
            r.click = 0.15f;
            r.knob = Knob::tone;
            r.balance = 0.6f;
        }

        void shaker (Recipe& r, char filter, float hz, float q)
        {
            r.noise = 1.0f;
            r.filter = filter;
            r.noiseHz = hz;
            r.noiseQ = q;
            r.knob = Knob::bright;
            r.balance = 0.4f;
        }

        std::vector<Sound> makeAll()
        {
            std::vector<Sound> list;

            // --- 808: i dodici di sempre, più le conga e le maracas che le mancavano ---
            list.push_back (classic ("808 Kick",      "Kick",      "KCK", "Punch",      0.6f,  0, Classic::kick));
            list.push_back (classic ("808 Rimshot",   "Rimshot",   "RIM", "Tone",       0.05f, 0, Classic::rimshot));
            list.push_back (classic ("808 Snare",     "Snare",     "SNR", "Snappy",     0.25f, 0, Classic::snare));
            list.push_back (classic ("808 Clap",      "Clap",      "CLP", "Hands",      0.3f,  0, Classic::clap));
            list.push_back (classic ("808 Low tom",   "Low tom",   "LT ", "Pitch drop", 0.45f, 0, Classic::lowTom));
            list.push_back (classic ("808 Mid tom",   "Mid tom",   "MT ", "Pitch drop", 0.4f,  0, Classic::midTom));
            list.push_back (classic ("808 High tom",  "High tom",  "HT ", "Pitch drop", 0.35f, 0, Classic::highTom));
            list.push_back (classic ("808 Closed HH", "Closed HH", "CHH", "Brightness", 0.06f, 1, Classic::closedHat));
            list.push_back (classic ("808 Open HH",   "Open HH",   "OHH", "Brightness", 0.45f, 1, Classic::openHat));
            list.push_back (classic ("808 Cymbal",    "Cymbal",    "CYM", "Brightness", 1.6f,  0, Classic::cymbal));
            list.push_back (classic ("808 Cowbell",   "Cowbell",   "COW", "Tone",       0.3f,  0, Classic::cowbell));
            list.push_back (classic ("808 Claves",    "Claves",    "CLV", "Tone",       0.05f, 0, Classic::claves));
            list.push_back (made ("808 Low conga",  "808", "Low conga",  "LCG", "Tone", 0.22f, 0, [] (Recipe& r) { conga (r, 165.0f); }));
            list.push_back (made ("808 Mid conga",  "808", "Mid conga",  "MCG", "Tone", 0.2f,  0, [] (Recipe& r) { conga (r, 250.0f); }));
            list.push_back (made ("808 High conga", "808", "High conga", "HCG", "Tone", 0.18f, 0, [] (Recipe& r) { conga (r, 370.0f); }));
            list.push_back (made ("808 Maracas",    "808", "Maracas",    "MRC", "Brightness", 0.05f, 0, [] (Recipe& r) { shaker (r, 'h', 9000.0f, 0.7f); }));

            // --- 606: piccola, secca e brillante ---
            list.push_back (made ("606 Kick", "606", "Kick", "KCK", "Punch", 0.25f, 0, [] (Recipe& r) { kick (r, 62.0f, 1.5f, 0.015f, 0.3f, 0.0f); }));
            list.push_back (made ("606 Snare", "606", "Snare", "SNR", "Snappy", 0.15f, 0,
                                  [] (Recipe& r) { snare (r, 240.0f, 420.0f, 0.04f, 1.0f, 'h', 4500.0f); }));
            list.push_back (made ("606 Low tom",  "606", "Low tom",  "LT ", "Pitch drop", 0.25f, 0, [] (Recipe& r) { tom (r, 120.0f, 0.2f, 0.05f); }));
            list.push_back (made ("606 Mid tom",  "606", "Mid tom",  "MT ", "Pitch drop", 0.22f, 0, [] (Recipe& r) { tom (r, 160.0f, 0.2f, 0.05f); }));
            list.push_back (made ("606 High tom", "606", "High tom", "HT ", "Pitch drop", 0.2f,  0, [] (Recipe& r) { tom (r, 210.0f, 0.2f, 0.05f); }));
            list.push_back (made ("606 Closed HH", "606", "Closed HH", "CHH", "Brightness", 0.04f, 1, [] (Recipe& r) { hat (r, 1.0f, 1.7f, 9000.0f, 0.2f, 10000.0f); }));
            list.push_back (made ("606 Open HH",   "606", "Open HH",   "OHH", "Brightness", 0.3f,  1, [] (Recipe& r) { hat (r, 1.0f, 1.7f, 9000.0f, 0.2f, 10000.0f); }));
            list.push_back (made ("606 Cymbal",    "606", "Cymbal",    "CYM", "Brightness", 1.0f,  0,
                                  [] (Recipe& r) { hat (r, 1.0f, 1.9f, 7000.0f, 0.3f, 8000.0f); r.balance = 0.42f; }));

            // --- 707: più dura, da house ---
            list.push_back (made ("707 Kick", "707", "Kick", "KCK", "Punch", 0.35f, 0, [] (Recipe& r) { kick (r, 55.0f, 2.5f, 0.02f, 0.4f, 0.6f); }));
            list.push_back (made ("707 Snare", "707", "Snare", "SNR", "Snappy", 0.22f, 0,
                                  [] (Recipe& r) { snare (r, 200.0f, 350.0f, 0.07f, 0.8f, 'b', 3500.0f); r.noiseQ = 0.6f; }));
            list.push_back (made ("707 Rimshot", "707", "Rimshot", "RIM", "Tone", 0.05f, 0, [] (Recipe& r)
            {
                r.body = 1400.0f; r.second = 420.0f; r.secondLevel = 0.5f; r.noise = 0.3f; r.filter = 'b'; r.noiseHz = 2000.0f;
                r.noiseSeconds = 0.008f; r.knob = Knob::tone; r.balance = 0.55f;
            }));
            list.push_back (made ("707 Clap", "707", "Clap", "CLP", "Hands", 0.3f, 0, [] (Recipe& r) { clap (r, 3, 0.009f, 1400.0f, 1.0f); }));
            list.push_back (made ("707 Low tom",  "707", "Low tom",  "LT ", "Pitch drop", 0.35f, 0, [] (Recipe& r) { tom (r, 100.0f, 0.4f, 0.1f); }));
            list.push_back (made ("707 Mid tom",  "707", "Mid tom",  "MT ", "Pitch drop", 0.32f, 0, [] (Recipe& r) { tom (r, 145.0f, 0.4f, 0.1f); }));
            list.push_back (made ("707 High tom", "707", "High tom", "HT ", "Pitch drop", 0.3f,  0, [] (Recipe& r) { tom (r, 200.0f, 0.4f, 0.1f); }));
            list.push_back (made ("707 Closed HH", "707", "Closed HH", "CHH", "Brightness", 0.05f, 1, [] (Recipe& r) { hat (r, 0.8f, 1.3f, 8000.0f, 0.6f, 8000.0f); }));
            list.push_back (made ("707 Open HH",   "707", "Open HH",   "OHH", "Brightness", 0.4f,  1, [] (Recipe& r) { hat (r, 0.8f, 1.3f, 8000.0f, 0.6f, 8000.0f); }));
            list.push_back (made ("707 Crash", "707", "Crash", "CRS", "Brightness", 1.4f, 0,
                                  [] (Recipe& r) { hat (r, 0.8f, 1.5f, 5500.0f, 0.7f, 6000.0f); r.balance = 0.42f; }));
            list.push_back (made ("707 Ride", "707", "Ride", "RID", "Brightness", 1.1f, 0,
                                  [] (Recipe& r) { hat (r, 1.0f, 2.2f, 5000.0f, 0.15f, 8000.0f); r.balance = 0.38f; }));
            list.push_back (made ("707 Cowbell", "707", "Cowbell", "COW", "Tone", 0.2f, 0, [] (Recipe& r) { bell (r, 560.0f, 835.0f); }));
            list.push_back (made ("707 Tambourine", "707", "Tambourine", "TMB", "Brightness", 0.25f, 0, [] (Recipe& r)
            {
                hat (r, 0.6f, 2.3f, 7000.0f, 0.6f, 8000.0f); r.hands = 3; r.handSpacing = 0.012f; r.balance = 0.4f;
            }));

            // --- 909: la techno ---
            list.push_back (made ("909 Kick", "909", "Kick", "KCK", "Punch", 0.5f, 0, [] (Recipe& r) { kick (r, 52.0f, 3.0f, 0.025f, 0.6f, 1.2f); r.clickSeconds = 0.004f; r.balance = 0.68f; }));
            list.push_back (made ("909 Hard kick", "909", "Hard kick", "HKK", "Drive", 0.45f, 0,
                                  [] (Recipe& r) { kick (r, 50.0f, 3.5f, 0.02f, 0.8f, 3.0f); r.knob = Knob::drive; r.balance = 0.6f; }));
            list.push_back (made ("909 Snare", "909", "Snare", "SNR", "Snappy", 0.25f, 0,
                                  [] (Recipe& r) { snare (r, 180.0f, 330.0f, 0.06f, 0.9f, 'h', 3000.0f); r.drop = 0.3f; r.dropSeconds = 0.01f; }));
            list.push_back (made ("909 Rimshot", "909", "Rimshot", "RIM", "Tone", 0.04f, 0, [] (Recipe& r)
            {
                r.body = 1650.0f; r.second = 480.0f; r.secondLevel = 0.5f; r.noise = 0.3f; r.filter = 'b'; r.noiseHz = 2000.0f;
                r.noiseSeconds = 0.008f; r.knob = Knob::tone; r.balance = 0.55f;
            }));
            list.push_back (made ("909 Clap", "909", "Clap", "CLP", "Hands", 0.35f, 0, [] (Recipe& r) { clap (r, 4, 0.0075f, 1200.0f, 1.2f); }));
            list.push_back (made ("909 Low tom",  "909", "Low tom",  "LT ", "Pitch drop", 0.4f,  0, [] (Recipe& r) { tom (r, 90.0f, 0.6f, 0.08f); }));
            list.push_back (made ("909 Mid tom",  "909", "Mid tom",  "MT ", "Pitch drop", 0.35f, 0, [] (Recipe& r) { tom (r, 130.0f, 0.6f, 0.08f); }));
            list.push_back (made ("909 High tom", "909", "High tom", "HT ", "Pitch drop", 0.3f,  0, [] (Recipe& r) { tom (r, 180.0f, 0.6f, 0.08f); }));
            list.push_back (made ("909 Closed HH", "909", "Closed HH", "CHH", "Brightness", 0.05f, 1, [] (Recipe& r) { hat (r, 1.0f, 1.45f, 8000.0f, 0.5f, 9000.0f); }));
            list.push_back (made ("909 Open HH",   "909", "Open HH",   "OHH", "Brightness", 0.35f, 1, [] (Recipe& r) { hat (r, 1.0f, 1.45f, 8000.0f, 0.5f, 9000.0f); }));
            list.push_back (made ("909 Crash", "909", "Crash", "CRS", "Brightness", 1.5f, 0,
                                  [] (Recipe& r) { hat (r, 1.0f, 1.6f, 6000.0f, 0.6f, 7000.0f); r.balance = 0.42f; }));
            list.push_back (made ("909 Ride", "909", "Ride", "RID", "Brightness", 1.2f, 0,
                                  [] (Recipe& r) { hat (r, 1.0f, 2.1f, 5000.0f, 0.2f, 8000.0f); r.balance = 0.38f; }));

            // --- Electro: boom lungo, zap e laser ---
            list.push_back (made ("Electro Boom", "Electro", "Boom", "BOM", "Drive", 1.8f, 0,
                                  [] (Recipe& r) { kick (r, 45.0f, 2.0f, 0.05f, 0.2f, 2.0f); r.knob = Knob::drive; }));
            list.push_back (made ("Electro Snare", "Electro", "Snare", "SNR", "Snappy", 0.2f, 0,
                                  [] (Recipe& r) { snare (r, 220.0f, 0.0f, 0.1f, 0.6f, 'h', 3000.0f); r.drop = 0.6f; r.dropSeconds = 0.02f; }));
            list.push_back (made ("Electro Zap", "Electro", "Zap", "ZAP", "Zap", 0.25f, 0, [] (Recipe& r)
            {
                r.body = 300.0f; r.drop = 6.0f; r.dropSeconds = 0.06f; r.drive = 0.5f; r.knob = Knob::drop; r.balance = 0.5f;
            }));
            list.push_back (made ("Electro High zap", "Electro", "High zap", "ZP2", "Zap", 0.15f, 0, [] (Recipe& r)
            {
                r.body = 900.0f; r.drop = 4.0f; r.dropSeconds = 0.04f; r.drive = 0.3f; r.knob = Knob::drop; r.balance = 0.4f;
            }));
            list.push_back (made ("Electro Blip", "Electro", "Blip", "BLP", "Tone", 0.03f, 0, [] (Recipe& r)
            {
                r.body = 1200.0f; r.knob = Knob::tone; r.balance = 0.45f;
            }));
            list.push_back (made ("Electro Low laser",  "Electro", "Low laser",  "LL ", "Zap", 0.3f,  0, [] (Recipe& r) { tom (r, 150.0f, 3.0f, 0.12f); }));
            list.push_back (made ("Electro Mid laser",  "Electro", "Mid laser",  "ML ", "Zap", 0.28f, 0, [] (Recipe& r) { tom (r, 220.0f, 3.0f, 0.12f); }));
            list.push_back (made ("Electro High laser", "Electro", "High laser", "HL ", "Zap", 0.25f, 0, [] (Recipe& r) { tom (r, 320.0f, 3.0f, 0.12f); }));

            // --- Synthwave: lo stile della Linn, rullante grosso col gate, tom che scendono ---
            list.push_back (made ("Synthwave Kick", "Synthwave", "Kick", "KCK", "Punch", 0.3f, 0, [] (Recipe& r)
            {
                kick (r, 58.0f, 2.0f, 0.018f, 0.5f, 0.0f); r.noise = 0.1f; r.filter = 'l'; r.noiseHz = 3000.0f; r.noiseSeconds = 0.01f;
            }));
            list.push_back (made ("Synthwave Big snare", "Synthwave", "Big snare", "BSN", "Snappy", 0.6f, 0, [] (Recipe& r)
            {
                snare (r, 190.0f, 310.0f, 0.08f, 1.0f, 'b', 2500.0f); r.noiseQ = 0.5f; r.gate = 0.28f; r.drive = 0.3f;
            }));
            list.push_back (made ("Synthwave Tight snare", "Synthwave", "Tight snare", "TSN", "Snappy", 0.18f, 0,
                                  [] (Recipe& r) { snare (r, 230.0f, 0.0f, 0.05f, 0.8f, 'h', 3500.0f); }));
            list.push_back (made ("Synthwave Sidestick", "Synthwave", "Sidestick", "STK", "Tone", 0.06f, 0, [] (Recipe& r)
            {
                r.body = 900.0f; r.second = 2000.0f; r.secondLevel = 0.4f; r.noise = 0.4f; r.filter = 'b'; r.noiseHz = 3000.0f;
                r.noiseSeconds = 0.01f; r.knob = Knob::tone; r.balance = 0.5f;
            }));
            list.push_back (made ("Synthwave Clap", "Synthwave", "Clap", "CLP", "Hands", 0.5f, 0,
                                  [] (Recipe& r) { clap (r, 5, 0.01f, 1000.0f, 0.9f); r.gate = 0.35f; }));
            list.push_back (made ("Synthwave Low tom",  "Synthwave", "Low tom",  "LT ", "Pitch drop", 0.6f,  0, [] (Recipe& r)
            {
                tom (r, 80.0f, 1.2f, 0.15f); r.noise = 0.15f; r.noiseHz = 1500.0f; r.noiseSeconds = 0.05f; r.drive = 0.3f;
            }));
            list.push_back (made ("Synthwave Mid tom",  "Synthwave", "Mid tom",  "MT ", "Pitch drop", 0.55f, 0, [] (Recipe& r)
            {
                tom (r, 115.0f, 1.2f, 0.15f); r.noise = 0.15f; r.noiseHz = 1500.0f; r.noiseSeconds = 0.05f; r.drive = 0.3f;
            }));
            list.push_back (made ("Synthwave High tom", "Synthwave", "High tom", "HT ", "Pitch drop", 0.5f,  0, [] (Recipe& r)
            {
                tom (r, 160.0f, 1.2f, 0.15f); r.noise = 0.15f; r.noiseHz = 1500.0f; r.noiseSeconds = 0.05f; r.drive = 0.3f;
            }));
            list.push_back (made ("Synthwave Closed HH", "Synthwave", "Closed HH", "CHH", "Brightness", 0.05f, 1,
                                  [] (Recipe& r) { hat (r, 0.3f, 1.2f, 8000.0f, 1.0f, 8000.0f); }));
            list.push_back (made ("Synthwave Open HH", "Synthwave", "Open HH", "OHH", "Brightness", 0.4f, 1,
                                  [] (Recipe& r) { hat (r, 0.3f, 1.2f, 8000.0f, 1.0f, 8000.0f); }));
            list.push_back (made ("Synthwave Crash", "Synthwave", "Crash", "CRS", "Brightness", 1.8f, 0,
                                  [] (Recipe& r) { hat (r, 0.5f, 1.4f, 5000.0f, 0.9f, 5000.0f); r.balance = 0.42f; }));
            list.push_back (made ("Synthwave Tambourine", "Synthwave", "Tambourine", "TMB", "Brightness", 0.22f, 0, [] (Recipe& r)
            {
                hat (r, 0.6f, 2.3f, 7000.0f, 0.6f, 8000.0f); r.hands = 3; r.handSpacing = 0.012f; r.balance = 0.4f;
            }));
            list.push_back (made ("Synthwave Cabasa", "Synthwave", "Cabasa", "CBS", "Brightness", 0.1f, 0, [] (Recipe& r) { shaker (r, 'h', 6000.0f, 0.7f); }));
            list.push_back (made ("Synthwave Shaker", "Synthwave", "Shaker", "SHK", "Brightness", 0.08f, 0, [] (Recipe& r) { shaker (r, 'b', 7000.0f, 1.2f); }));
            list.push_back (made ("Synthwave Cowbell", "Synthwave", "Cowbell", "COW", "Tone", 0.3f, 0, [] (Recipe& r) { bell (r, 520.0f, 780.0f); }));

            // --- Drum and bass: cassa corta e dura, rullante alto e secco, charleston strettissimi ---
            list.push_back (made ("DnB Kick", "Drum and bass", "Kick", "KCK", "Punch", 0.32f, 0, [] (Recipe& r) { kick (r, 55.0f, 3.5f, 0.02f, 0.7f, 0.8f); r.balance = 0.66f; }));
            list.push_back (made ("DnB Sub kick", "Drum and bass", "Sub kick", "SUB", "Punch", 0.9f, 0, [] (Recipe& r) { kick (r, 42.0f, 1.5f, 0.03f, 0.3f, 0.4f); }));
            list.push_back (made ("DnB Snare", "Drum and bass", "Snare", "SNR", "Snappy", 0.2f, 0, [] (Recipe& r)
            {
                snare (r, 260.0f, 480.0f, 0.07f, 0.9f, 'h', 3500.0f); r.secondLevel = 0.5f; r.balance = 0.5f; r.drop = 0.4f; r.dropSeconds = 0.008f; r.click = 0.3f;
            }));
            list.push_back (made ("DnB Ghost snare", "Drum and bass", "Ghost snare", "GHS", "Snappy", 0.1f, 0,
                                  [] (Recipe& r) { snare (r, 330.0f, 0.0f, 0.03f, 0.6f, 'b', 5000.0f); r.balance = 0.4f; }));
            list.push_back (made ("DnB Closed HH", "Drum and bass", "Closed HH", "CHH", "Brightness", 0.03f, 1,
                                  [] (Recipe& r) { hat (r, 0.4f, 1.6f, 9000.0f, 1.0f, 10000.0f); }));
            list.push_back (made ("DnB Open HH", "Drum and bass", "Open HH", "OHH", "Brightness", 0.25f, 1,
                                  [] (Recipe& r) { hat (r, 0.4f, 1.6f, 9000.0f, 1.0f, 10000.0f); }));
            list.push_back (made ("DnB Ride", "Drum and bass", "Ride", "RID", "Brightness", 1.0f, 0,
                                  [] (Recipe& r) { hat (r, 1.0f, 2.4f, 6500.0f, 0.2f, 8000.0f); r.balance = 0.38f; }));

            return list;
        }

        std::vector<Kit> makeKits()
        {
            // L'ordine dei pad: 36 cassa, 37 rim, 38 rullante, 39 clap, 40, 41 tom basso, 42 charleston chiuso, 43, 44,
            // 45 tom medio, 46 charleston aperto, 47, 48 tom alto, 49 piatto, 50, 51 (come il General MIDI, così i
            // pattern del Sol Sequencer e i file MIDI suonano giusti con tutti i kit)
            return {
                { "808 Classic", "The 808: deep kick, snappy snare, the hats of hip-hop and trap",
                  { "808 Kick", "808 Rimshot", "808 Snare", "808 Clap", "808 Low conga", "808 Low tom", "808 Closed HH", "808 Maracas",
                    "808 Mid conga", "808 Mid tom", "808 Open HH", "808 High conga", "808 High tom", "808 Cymbal", "808 Cowbell", "808 Claves" } },
                { "606 Thin", "The little sister of the 808: short kick, dry snare, thin bright hats",
                  { "606 Kick", "808 Rimshot", "606 Snare", "808 Clap", "808 Low conga", "606 Low tom", "606 Closed HH", "808 Maracas",
                    "808 Mid conga", "606 Mid tom", "606 Open HH", "808 High conga", "606 High tom", "606 Cymbal", "808 Cowbell", "808 Claves" } },
                { "707 Punch", "Harder kick and snare, tambourine and ride: house",
                  { "707 Kick", "707 Rimshot", "707 Snare", "707 Clap", "707 Tambourine", "707 Low tom", "707 Closed HH", "808 Maracas",
                    "808 Low conga", "707 Mid tom", "707 Open HH", "707 Ride", "707 High tom", "707 Crash", "707 Cowbell", "808 Claves" } },
                { "909 Techno", "The kick with the click in front, the techno clap, metallic cymbals",
                  { "909 Kick", "909 Rimshot", "909 Snare", "909 Clap", "909 Hard kick", "909 Low tom", "909 Closed HH", "808 Maracas",
                    "707 Tambourine", "909 Mid tom", "909 Open HH", "909 Ride", "909 High tom", "909 Crash", "707 Cowbell", "808 Claves" } },
                { "Electro", "Very long deep boom, zaps and lasers, the 808 hats",
                  { "Electro Boom", "808 Rimshot", "Electro Snare", "808 Clap", "Electro Zap", "Electro Low laser", "808 Closed HH",
                    "Electro Blip", "Electro High zap", "Electro Mid laser", "808 Open HH", "808 Cowbell", "Electro High laser", "808 Cymbal",
                    "808 Claves", "808 Maracas" } },
                { "Synthwave 84", "In the Linn style: tight kick, the big gated 80s snare, falling toms",
                  { "Synthwave Kick", "Synthwave Sidestick", "Synthwave Big snare", "Synthwave Clap", "Synthwave Tight snare",
                    "Synthwave Low tom", "Synthwave Closed HH", "Synthwave Shaker", "Synthwave Tambourine", "Synthwave Mid tom",
                    "Synthwave Open HH", "Synthwave Cabasa", "Synthwave High tom", "Synthwave Crash", "Synthwave Cowbell", "808 High conga" } },
                { "Drum and bass", "Short hard kick, high crisp snare and ghost notes, very tight hats",
                  { "DnB Kick", "DnB Ghost snare", "DnB Snare", "909 Clap", "DnB Sub kick", "909 Low tom", "DnB Closed HH",
                    "Synthwave Shaker", "707 Tambourine", "909 Mid tom", "DnB Open HH", "DnB Ride", "909 High tom", "909 Crash",
                    "808 Cowbell", "808 Claves" } },
            };
        }
    }

    const std::vector<Sound>& all()
    {
        static const auto list = makeAll();
        return list;
    }

    const Sound* find (const juce::String& id)
    {
        for (const auto& sound : all())
            if (id == sound.id)
                return &sound;

        return nullptr;
    }

    const Sound& defaultFor (int pad)
    {
        const auto* sound = find (kits().front().sounds[(size_t) juce::jlimit (0, DrumKit::numPads - 1, pad)]);
        jassert (sound != nullptr);
        return *sound;
    }

    juce::StringArray machines()
    {
        juce::StringArray names;

        for (const auto& sound : all())
            names.addIfNotAlreadyThere (sound.machine);

        return names;
    }

    std::vector<const Sound*> soundsOf (const juce::String& machine)
    {
        std::vector<const Sound*> list;

        for (const auto& sound : all())
            if (machine == sound.machine)
                list.push_back (&sound);

        return list;
    }

    const std::vector<Kit>& kits()
    {
        static const auto list = makeKits();
        return list;
    }

    const Kit* findKit (const juce::String& name)
    {
        for (const auto& kit : kits())
            if (name == kit.name)
                return &kit;

        return nullptr;
    }
}

namespace DrumSounds
{
    namespace
    {
        // La famiglia di un suono dal suo nome inglese: serve a ENGINE (e a GENERATE)
        juce::String familyOf (const juce::String& name)
        {
            const auto lower = name.toLowerCase();

            for (const auto& [word, family] : { std::pair { "kick", "Kick" }, { "boom", "Kick" }, { "snare", "Snare" }, { "rim", "Snare" },
                                                { "sidestick", "Snare" }, { "clap", "Clap" }, { "hh", "Hat" }, { "hat", "Hat" },
                                                { "cymbal", "Hat" }, { "crash", "Hat" }, { "ride", "Hat" }, { "tom", "Tom" },
                                                { "laser", "FX" }, { "zap", "FX" }, { "blip", "FX" } })
                if (lower.contains (word))
                    return family;

            return "Perc";
        }

        // I 12 della 808 di sempre come ricette: suonano quasi uguali, e da lì ENGINE li cambia
        Recipe classicRecipe (Classic sound)
        {
            Recipe r;

            switch (sound)
            {
                case Classic::kick:
                    kick (r, 50.0f, 3.5f, 0.055f, 0.25f, 0.0f);
                    break;
                case Classic::rimshot:
                    r.body = 1700.0f; r.bodyLevel = 0.45f; r.second = 455.0f; r.secondLevel = 0.4f; r.noise = 1.0f; r.filter = 'b';
                    r.noiseHz = 1700.0f; r.noiseQ = 2.0f; r.noiseSeconds = 0.01f; r.knob = Knob::tone; r.balance = 0.6f;
                    break;
                case Classic::snare:
                    snare (r, 185.0f, 330.0f, 0.15f, 0.75f, 'h', 1500.0f);
                    break;
                case Classic::clap:
                    clap (r, 4, 0.011f, 1100.0f, 1.5f);
                    break;
                case Classic::lowTom:  tom (r, 95.0f, 0.4f, 0.08f); break;
                case Classic::midTom:  tom (r, 140.0f, 0.4f, 0.08f); break;
                case Classic::highTom: tom (r, 200.0f, 0.4f, 0.08f); break;
                case Classic::closedHat:
                case Classic::openHat:
                    hat (r, 1.0f, 1.0f, 8000.0f, 0.0f, 8000.0f); r.balance = 0.6f;
                    break;
                case Classic::cymbal:
                    hat (r, 1.0f, 1.3f, 6000.0f, 0.15f, 6000.0f); r.balance = 0.48f;
                    break;
                case Classic::cowbell:
                    bell (r, 540.0f, 800.0f);
                    break;
                case Classic::claves:
                    r.body = 2500.0f; r.bodyLevel = 0.85f; r.knob = Knob::tone; r.balance = 0.6f;
                    break;
                case Classic::sample:
                case Classic::synth:
                case Classic::none:
                    break;
            }

            return r;
        }

        constexpr auto soundExtension = ".soldrumsound";

        juce::String waveName (Recipe::Wave wave)
        {
            switch (wave)
            {
                case Recipe::Wave::triangle: return "triangle";
                case Recipe::Wave::square:   return "square";
                case Recipe::Wave::saw:      return "saw";
                case Recipe::Wave::table:    return "table";
                case Recipe::Wave::sine:     break;
            }

            return "sine";
        }

        Recipe::Wave waveFrom (const juce::String& name)
        {
            return name == "triangle" ? Recipe::Wave::triangle : name == "square" ? Recipe::Wave::square
                 : name == "saw"      ? Recipe::Wave::saw      : name == "table"  ? Recipe::Wave::table : Recipe::Wave::sine;
        }

        const juce::StringArray& knobNames()
        {
            static const juce::StringArray names { "drop", "noise", "bright", "hands", "drive", "tone" };
            return names;
        }

        // I nomi nel file (non cambiano anche se cambiano quelli nella finestra)
        const juce::StringArray& targetIds()
        {
            static const juce::StringArray names { "tone1Pitch", "tone2Pitch", "fm", "position1", "position2", "noiseColor",
                                                   "noiseCutoff", "filterCutoff", "level", "width", "crush" };
            return names;
        }

        const juce::StringArray& shapeIds()
        {
            static const juce::StringArray names { "sine", "triangle", "square", "random" };
            return names;
        }

        const juce::StringArray& spaceIds()
        {
            static const juce::StringArray names { "", "room", "plate", "echo" };
            return names;
        }
    }

    const std::vector<Division>& syncDivisions()
    {
        static const std::vector<Division> divisions { { "2 bars", 8.0 }, { "1/1", 4.0 }, { "1/2", 2.0 }, { "1/4 T", 4.0 / 3.0 }, { "1/4", 1.0 },
                                                       { "1/8 T", 2.0 / 3.0 }, { "1/8", 0.5 }, { "1/16 T", 1.0 / 3.0 }, { "1/16", 0.25 },
                                                       { "1/32", 0.125 } };
        return divisions;
    }

    const juce::StringArray& modTargetNames()
    {
        static const juce::StringArray names { "Tone 1 pitch", "Tone 2 pitch", "FM", "WT position (Tone 1)", "WT position (Tone 2)",
                                               "Noise color", "Noise cutoff", "Filter cutoff", "Level", "Width", "Crush" };
        return names;
    }

    const juce::StringArray& spaceNames()
    {
        static const juce::StringArray names { "Off", "Room", "Plate", "Echo" };
        return names;
    }

    Custom customFrom (const Sound& sound)
    {
        Custom custom;
        custom.name = juce::String (sound.machine) + " " + sound.name;
        custom.shortName = sound.shortName;
        custom.family = familyOf (sound.name);
        custom.decaySeconds = sound.decaySeconds;
        custom.chokeGroup = sound.chokeGroup;
        custom.character = sound.character;
        custom.recipe = sound.classic == Classic::synth ? sound.recipe : classicRecipe (sound.classic);
        custom.recipe.decay = sound.decaySeconds;
        return custom;
    }

    std::unique_ptr<juce::XmlElement> toXml (const Custom& sound)
    {
        auto xml = std::make_unique<juce::XmlElement> ("SolDrumSound");
        const auto& r = sound.recipe;
        xml->setAttribute ("name", sound.name);
        xml->setAttribute ("short", sound.shortName);
        xml->setAttribute ("family", sound.family);
        xml->setAttribute ("decay", sound.decaySeconds);
        xml->setAttribute ("choke", sound.chokeGroup);
        xml->setAttribute ("character", sound.character);

        auto number = [&xml] (const char* name, double value) { xml->setAttribute (name, value); };
        number ("body", r.body); number ("bodyLevel", r.bodyLevel); number ("drop", r.drop); number ("dropSeconds", r.dropSeconds);
        number ("bodySeconds", r.bodySeconds); number ("drive", r.drive);
        number ("second", r.second); number ("secondLevel", r.secondLevel); number ("secondSeconds", r.secondSeconds); number ("fm", r.fm);
        number ("noise", r.noise); number ("noiseHz", r.noiseHz); number ("noiseQ", r.noiseQ); number ("noiseSeconds", r.noiseSeconds);
        number ("color", r.color); number ("metal", r.metal); number ("metalScale", r.metalScale); number ("metalHz", r.metalHz);
        number ("click", r.click); number ("clickSeconds", r.clickSeconds); number ("clickHz", r.clickHz);
        number ("hands", r.hands); number ("handSpacing", r.handSpacing);
        number ("postHz", r.postHz); number ("postQ", r.postQ); number ("postEnv", r.postEnv); number ("postEnvSeconds", r.postEnvSeconds);
        number ("outDrive", r.outDrive); number ("crush", r.crush); number ("gate", r.gate); number ("balance", r.balance);
        number ("recipeDecay", r.decay);
        xml->setAttribute ("bodyWave", waveName (r.bodyWave));
        xml->setAttribute ("secondWave", waveName (r.secondWave));

        for (const auto& [prefix, table] : { std::pair<const char*, const Recipe::Table*> { "body", &r.bodyTable }, { "second", &r.secondTable } })
        {
            xml->setAttribute (juce::String (prefix) + "Table", table->index);
            xml->setAttribute (juce::String (prefix) + "Position", table->position);
            xml->setAttribute (juce::String (prefix) + "Sweep", table->sweep);
            xml->setAttribute (juce::String (prefix) + "SweepSeconds", table->sweepSeconds);
        }
        xml->setAttribute ("ring", r.ring);
        xml->setAttribute ("digital", r.digital);
        xml->setAttribute ("filter", juce::String::charToString ((juce::juce_wchar) r.filter));
        xml->setAttribute ("post", r.post != 0 ? juce::String::charToString ((juce::juce_wchar) r.post) : juce::String());
        xml->setAttribute ("knob", knobNames()[(int) r.knob]);
        number ("combHz", r.combHz); number ("combFeedback", r.combFeedback); number ("width", r.width);
        xml->setAttribute ("space", spaceIds()[(int) r.space]);
        number ("spaceSize", r.spaceSize); number ("spaceMix", r.spaceMix);

        for (size_t i = 0; i < r.mods.size(); ++i)
        {
            const auto& mod = r.mods[i];
            const auto prefix = "mod" + juce::String ((int) i + 1);
            xml->setAttribute (prefix + "On", mod.on);
            xml->setAttribute (prefix + "Source", mod.source == Recipe::Mod::Source::envelope ? "env" : "lfo");
            xml->setAttribute (prefix + "Shape", shapeIds()[(int) mod.shape]);
            xml->setAttribute (prefix + "Rate", mod.rate);
            xml->setAttribute (prefix + "Sync", mod.sync);
            xml->setAttribute (prefix + "Division", juce::String (syncDivisions()[(size_t) mod.division].name));
            xml->setAttribute (prefix + "Attack", mod.attack);
            xml->setAttribute (prefix + "Decay", mod.decay);
            xml->setAttribute (prefix + "Amount", mod.amount);
            xml->setAttribute (prefix + "Target", targetIds()[(int) mod.target]);
        }

        return xml;
    }

    std::optional<Custom> fromXml (const juce::XmlElement& xml)
    {
        if (! xml.hasTagName ("SolDrumSound"))
            return std::nullopt;

        Custom sound;
        Recipe& r = sound.recipe;
        const Recipe d;
        sound.name = xml.getStringAttribute ("name", sound.name).substring (0, 60);
        sound.shortName = xml.getStringAttribute ("short", sound.shortName).substring (0, 3).paddedRight (' ', 3);
        sound.family = xml.getStringAttribute ("family", sound.family);
        sound.decaySeconds = juce::jlimit (0.01f, DrumKit::maxDecaySeconds, (float) xml.getDoubleAttribute ("decay", sound.decaySeconds));
        sound.chokeGroup = juce::jlimit (0, DrumKit::numChokeGroups, xml.getIntAttribute ("choke"));
        sound.character = xml.getStringAttribute ("character", sound.character);

        auto number = [&xml] (const char* name, float fallback, float low, float high)
        {
            return juce::jlimit (low, high, (float) xml.getDoubleAttribute (name, fallback));
        };

        r.body = number ("body", d.body, 0.0f, 20000.0f);
        r.bodyLevel = number ("bodyLevel", d.bodyLevel, 0.0f, 2.0f);
        r.drop = number ("drop", d.drop, 0.0f, 20.0f);
        r.dropSeconds = number ("dropSeconds", d.dropSeconds, 0.001f, 2.0f);
        r.bodySeconds = number ("bodySeconds", d.bodySeconds, 0.0f, 10.0f);
        r.drive = number ("drive", d.drive, 0.0f, 20.0f);
        r.second = number ("second", d.second, 0.0f, 20000.0f);
        r.secondLevel = number ("secondLevel", d.secondLevel, 0.0f, 2.0f);
        r.secondSeconds = number ("secondSeconds", d.secondSeconds, 0.0f, 10.0f);
        r.fm = number ("fm", d.fm, 0.0f, 20.0f);
        r.noise = number ("noise", d.noise, 0.0f, 2.0f);
        r.noiseHz = number ("noiseHz", d.noiseHz, 20.0f, 20000.0f);
        r.noiseQ = number ("noiseQ", d.noiseQ, 0.3f, 20.0f);
        r.noiseSeconds = number ("noiseSeconds", d.noiseSeconds, 0.0f, 10.0f);
        r.color = number ("color", d.color, -1.0f, 1.0f);
        r.metal = number ("metal", d.metal, 0.0f, 2.0f);
        r.metalScale = number ("metalScale", d.metalScale, 0.1f, 10.0f);
        r.metalHz = number ("metalHz", d.metalHz, 20.0f, 20000.0f);
        r.click = number ("click", d.click, 0.0f, 2.0f);
        r.clickSeconds = number ("clickSeconds", d.clickSeconds, 0.0005f, 0.1f);
        r.clickHz = number ("clickHz", d.clickHz, 0.0f, 20000.0f);
        r.hands = juce::jlimit (0, 8, xml.getIntAttribute ("hands", d.hands));
        r.handSpacing = number ("handSpacing", d.handSpacing, 0.002f, 0.05f);
        r.postHz = number ("postHz", d.postHz, 20.0f, 20000.0f);
        r.postQ = number ("postQ", d.postQ, 0.3f, 20.0f);
        r.postEnv = number ("postEnv", d.postEnv, -8.0f, 8.0f);
        r.postEnvSeconds = number ("postEnvSeconds", d.postEnvSeconds, 0.001f, 4.0f);
        r.outDrive = number ("outDrive", d.outDrive, 0.0f, 1.0f);
        r.crush = number ("crush", d.crush, 0.0f, 1.0f);
        r.gate = number ("gate", d.gate, 0.0f, 4.0f);
        r.balance = number ("balance", d.balance, 0.0f, 2.0f);
        r.decay = number ("recipeDecay", sound.decaySeconds, 0.0f, DrumKit::maxDecaySeconds);
        r.bodyWave = waveFrom (xml.getStringAttribute ("bodyWave"));
        r.secondWave = waveFrom (xml.getStringAttribute ("secondWave"));

        for (const auto& [prefix, table] : { std::pair<const char*, Recipe::Table*> { "body", &r.bodyTable }, { "second", &r.secondTable } })
        {
            const juce::String name (prefix);
            table->index = juce::jlimit (0, 7, xml.getIntAttribute (name + "Table"));
            table->position = number ((name + "Position").toRawUTF8(), 0.0f, 0.0f, 1.0f);
            table->sweep = number ((name + "Sweep").toRawUTF8(), 0.0f, -1.0f, 1.0f);
            table->sweepSeconds = number ((name + "SweepSeconds").toRawUTF8(), 0.1f, 0.001f, 4.0f);
        }
        r.ring = xml.getBoolAttribute ("ring");
        r.digital = xml.getBoolAttribute ("digital");

        const auto filter = xml.getStringAttribute ("filter", "h");
        r.filter = filter == "l" || filter == "b" ? (char) filter[0] : 'h';
        const auto post = xml.getStringAttribute ("post");
        r.post = post == "l" || post == "h" || post == "b" || post == "n" || post == "c" ? (char) post[0] : 0;
        r.knob = (Recipe::Knob) juce::jmax (0, knobNames().indexOf (xml.getStringAttribute ("knob", "tone")));
        r.combHz = number ("combHz", d.combHz, 20.0f, 5000.0f);
        r.combFeedback = number ("combFeedback", d.combFeedback, 0.0f, 0.95f);
        r.width = number ("width", d.width, 0.0f, 1.0f);
        r.space = (Recipe::Space) juce::jmax (0, spaceIds().indexOf (xml.getStringAttribute ("space")));
        r.spaceSize = number ("spaceSize", d.spaceSize, 0.0f, 1.0f);
        r.spaceMix = number ("spaceMix", d.spaceMix, 0.0f, 1.0f);

        for (size_t i = 0; i < r.mods.size(); ++i)
        {
            auto& mod = r.mods[i];
            const auto& fallback = d.mods[i];
            const auto prefix = "mod" + juce::String ((int) i + 1);
            auto modNumber = [&] (const char* name, float value, float low, float high) { return number ((prefix + name).toRawUTF8(), value, low, high); };
            mod.on = xml.getBoolAttribute (prefix + "On", fallback.on);
            mod.source = xml.getStringAttribute (prefix + "Source", fallback.source == Recipe::Mod::Source::envelope ? "env" : "lfo") == "env"
                             ? Recipe::Mod::Source::envelope : Recipe::Mod::Source::lfo;
            mod.shape = (Recipe::Mod::Shape) juce::jmax (0, shapeIds().indexOf (xml.getStringAttribute (prefix + "Shape", "sine")));
            mod.rate = modNumber ("Rate", fallback.rate, 0.05f, 60.0f);
            mod.sync = xml.getBoolAttribute (prefix + "Sync", fallback.sync);
            mod.division = fallback.division;
            const auto division = xml.getStringAttribute (prefix + "Division");

            for (size_t k = 0; k < syncDivisions().size(); ++k)
                if (division == syncDivisions()[k].name)
                    mod.division = (int) k;

            mod.attack = modNumber ("Attack", fallback.attack, 0.0f, 2.0f);
            mod.decay = modNumber ("Decay", fallback.decay, 0.001f, 4.0f);
            mod.amount = modNumber ("Amount", fallback.amount, -1.0f, 1.0f);
            const auto target = targetIds().indexOf (xml.getStringAttribute (prefix + "Target"));
            mod.target = target >= 0 ? (Recipe::Mod::Target) target : fallback.target;
        }

        return sound;
    }

    juce::File soundsFolder()
    {
        return ProjectFile::defaultFolder().getChildFile ("Preset").getChildFile ("Sol Drum").getChildFile ("Sounds");
    }

    juce::Array<juce::File> mySounds()
    {
        juce::Array<juce::File> files;

        for (const auto& entry : juce::RangedDirectoryIterator (soundsFolder(), false, juce::String ("*") + soundExtension, juce::File::findFiles))
            files.add (entry.getFile());

        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
                   { return a.getFileName().compareNatural (b.getFileName()) < 0; });
        return files;
    }

    bool saveMySound (const Custom& sound, juce::File& written)
    {
        const auto folder = soundsFolder();

        if (! folder.createDirectory())
            return false;

        const auto name = juce::File::createLegalFileName (sound.name.trim());
        written = folder.getChildFile ((name.isNotEmpty() ? name : juce::String ("My sound")) + soundExtension);
        return toXml (sound)->writeTo (written);
    }

    std::optional<Custom> readMySound (const juce::File& file)
    {
        if (const auto xml = juce::XmlDocument::parse (file); xml != nullptr)
            return fromXml (*xml);

        return std::nullopt;
    }

    bool isFavourite (const juce::File& file)
    {
        const auto xml = juce::XmlDocument::parse (file);
        return xml != nullptr && xml->getBoolAttribute ("favourite");
    }

    bool setFavourite (const juce::File& file, bool favourite)
    {
        const auto xml = juce::XmlDocument::parse (file);

        if (xml == nullptr || ! xml->hasTagName ("SolDrumSound"))
            return false;

        if (favourite)
            xml->setAttribute ("favourite", true);
        else
            xml->removeAttribute ("favourite");

        return xml->writeTo (file);
    }

    juce::String shortNameFor (const juce::String& name)
    {
        juce::String letters;

        for (auto character : name)
            if (juce::CharacterFunctions::isLetterOrDigit (character) && letters.length() < 3)
                letters << juce::String::charToString (character);

        return letters.toUpperCase().paddedRight (' ', 3);
    }

    namespace
    {
        // Un file con quel nome che non c'è ancora: "Neon kick", poi "Neon kick 2"...
        juce::File freeFileFor (const juce::File& folder, const juce::String& name)
        {
            const auto legal = juce::File::createLegalFileName (name.trim());
            const auto base = legal.isNotEmpty() ? legal : juce::String ("My sound");
            auto file = folder.getChildFile (base + soundExtension);

            for (int i = 2; file.exists(); ++i)
                file = folder.getChildFile (base + " " + juce::String (i) + soundExtension);

            return file;
        }

        bool writeWithName (const juce::XmlElement& original, const juce::String& name, const juce::File& file)
        {
            juce::XmlElement xml (original);
            xml.setAttribute ("name", name.substring (0, 60));
            xml.setAttribute ("short", shortNameFor (name));
            return xml.writeTo (file);
        }
    }

    bool renameMySound (juce::File& file, const juce::String& newName)
    {
        const auto xml = juce::XmlDocument::parse (file);
        const auto name = newName.trim();

        if (xml == nullptr || name.isEmpty())
            return false;

        if (name == file.getFileNameWithoutExtension())
            return writeWithName (*xml, name, file);

        const auto renamed = freeFileFor (file.getParentDirectory(), name);

        if (! writeWithName (*xml, name, renamed))
            return false;

        file.deleteFile(); // il suono è già nel file nuovo
        file = renamed;
        return true;
    }

    juce::File duplicateMySound (const juce::File& file)
    {
        const auto xml = juce::XmlDocument::parse (file);

        if (xml == nullptr)
            return {};

        const auto name = xml->getStringAttribute ("name", file.getFileNameWithoutExtension()) + " copy";
        const auto copy = freeFileFor (file.getParentDirectory(), name);
        juce::XmlElement fresh (*xml);
        fresh.removeAttribute ("favourite");
        return writeWithName (fresh, name, copy) ? copy : juce::File();
    }

    bool deleteMySound (const juce::File& file)
    {
        return file.existsAsFile() && file.moveToTrash();
    }

    juce::var dragDescription (const juce::File& mine)   { return "soldrumsound\n" + mine.getFullPathName(); }
    juce::var dragDescription (const Sound& factory)     { return "soldrumsound\nfactory:" + juce::String (factory.id); }

    std::optional<Custom> fromDragDescription (const juce::var& description)
    {
        const auto text = description.toString();

        if (! text.startsWith ("soldrumsound\n"))
            return std::nullopt;

        const auto what = text.fromFirstOccurrenceOf ("\n", false, false);

        if (what.startsWith ("factory:"))
        {
            if (const auto* sound = find (what.fromFirstOccurrenceOf ("factory:", false, false)))
                return customFrom (*sound);

            return std::nullopt;
        }

        return juce::File::isAbsolutePath (what) ? readMySound (juce::File (what)) : std::nullopt;
    }
}
