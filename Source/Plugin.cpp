#include "PbPlugin.h"
#include "ClarityDsp.h"
#include "ProEditor.h"

using namespace juce;

/** FH Clarity: holt verdeckte Details und Höhen heraus, indem es spektrale Maskierung ausgleicht (STFT, 48 Bänder,
    linearphasig). Amount, Tone, Focus, Speed, Max Boost, Wirkbereich, Level Match, Delta.
    Latenz = FFT-Größe (2048 Samples bis 50 kHz), wird dem Host gemeldet. */
class ClarityProcessor : public pb::Processor
{
public:
    ClarityProcessor() : pb::Processor (createLayout())
    {
        const auto raw = [this] (const String& id) { return params.getRawParameterValue (id); };
        amount = raw ("amount"); tone = raw ("tone"); focus = raw ("focus"); speed = raw ("speed");
        maxBoost = raw ("maxBoost"); lo = raw ("lo"); hi = raw ("hi"); levelMatch = raw ("levelMatch");
        delta = raw ("delta"); output = raw ("output");
    }

    // Reihenfolge und IDs nie ändern (gespeicherte Projekte); neue Parameter nur hinten anhängen.
    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::percentParam ("amount", "param.amount", 0.5f));
        layout.add (pb::floatParam ("tone", "param.tone", -100.0f, 100.0f, 0.0f, "%", 0.0f, 0));
        layout.add (pb::percentParam ("focus", "param.focus", 0.5f));
        layout.add (pb::msParam ("speed", "param.speed", 5.0f, 500.0f, 50.0f));
        layout.add (pb::dbParam ("maxBoost", "param.maxBoost", 0.0f, 18.0f, 9.0f));
        layout.add (pb::hzParam ("lo", "param.lo", 20.0f, 20000.0f, 150.0f));
        layout.add (pb::hzParam ("hi", "param.hi", 20.0f, 20000.0f, 16000.0f));
        layout.add (pb::boolParam ("levelMatch", "param.levelMatch", true));
        layout.add (pb::boolParam ("delta", "param.delta", false));
        layout.add (pb::dbParam ("output", "param.output", -12.0f, 12.0f, 0.0f));
        return layout;
    }

    StringArray getEditorParameters() const override { return {}; }   // eigener Editor (createEditor)

    // Akzent der Profi-Linie (palette.json): FH Clarity
    Colour getPluginColour() const override { return pb::pro::accentFor ("Clarity").dark; }

    // Werks-Presets: je Kategorie von zurückhaltend bis kräftig. Nur Abweichungen vom Standard
    // (Amount 50 %, Tone 0, Focus 50 %, Speed 50 ms, Max Boost 9 dB, Bereich 150 Hz - 16 kHz, Level Match an).
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "cat.master", "preset.subtle",     { { "amount", 25 }, { "maxBoost", 5 }, { "speed", 80 } } },
            { "cat.master", "preset.master",     { { "amount", 45 }, { "tone", 15 } } },
            { "cat.master", "preset.air",        { { "amount", 55 }, { "tone", 60 }, { "lo", 3000 }, { "hi", 20000 }, { "maxBoost", 8 } } },
            { "cat.master", "preset.dense",      { { "amount", 75 }, { "focus", 30 }, { "maxBoost", 12 } } },

            { "cat.mix",    "preset.vocal",      { { "amount", 50 }, { "tone", 25 }, { "lo", 800 }, { "hi", 12000 }, { "focus", 65 } } },
            { "cat.mix",    "preset.mud",        { { "amount", 55 }, { "tone", -20 }, { "lo", 120 }, { "hi", 2500 }, { "focus", 70 } } },
            { "cat.mix",    "preset.acoustic",   { { "amount", 40 }, { "tone", 30 }, { "speed", 30 }, { "focus", 75 } } },
            { "cat.mix",    "preset.drums",      { { "amount", 55 }, { "speed", 15 }, { "focus", 60 }, { "lo", 60 } } },

            { "cat.repair", "preset.dull",       { { "amount", 70 }, { "tone", 70 }, { "lo", 1500 }, { "maxBoost", 12 } } },
            { "cat.repair", "preset.lofi",       { { "amount", 85 }, { "tone", 40 }, { "focus", 35 }, { "maxBoost", 15 }, { "speed", 25 } } },
        };
    }

    // Editor der FH Profi-Linie (Source/ProEditor.h). Editor-Bild ohne Host: PB_DEMO=1 schickt ein Beispielsignal durch den DSP
    AudioProcessorEditor* createEditor() override
    {
        if (SystemStats::getEnvironmentVariable ("PB_DEMO", {}) == "1")
        {
            // Editor-Bild der Delta-Ansicht: PB_DEMO_VIEW=delta
            if (SystemStats::getEnvironmentVariable ("PB_DEMO_VIEW", {}) == "delta")
                if (auto* d = params.getParameter ("delta"))
                    d->setValueNotifyingHost (1.0f);
            loadDemo();
        }
        return new clarityui::Editor (*this, dsp.meter);
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
        setDspLatency (dsp.getLatency());
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override { dsp.process (buffer, settings()); }

private:
    ClarityDsp::Settings settings() const
    {
        ClarityDsp::Settings s;
        s.amount = amount->load();
        s.tone = tone->load() * 0.01f;
        s.focus = focus->load();
        s.speedMs = speed->load();
        s.maxBoostDb = maxBoost->load();
        s.lowHz = jmin (lo->load(), hi->load());
        s.highHz = jmax (lo->load(), hi->load());
        s.levelMatch = levelMatch->load() > 0.5f;
        s.delta = delta->load() > 0.5f;
        s.outputDb = output->load();
        return s;
    }

    void loadDemo()
    {
        // lauter Bass und Mitten-Akkord über leisem Rauschen und zarten Obertönen: Clarity hebt die verdeckten Bänder
        const double sr = 48000.0;
        dsp.prepare (sr, 1024, 2);
        Random rng (5);
        float b0 = 0, b1 = 0, b2 = 0;
        AudioBuffer<float> buffer (2, 1024);
        auto s = settings();
        s.amount = 0.7f;
        for (int round = 0; round < 160; ++round)
        {
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                const float white = rng.nextFloat() * 2.0f - 1.0f;
                b0 = 0.99765f * b0 + white * 0.0990460f;
                b1 = 0.96300f * b1 + white * 0.2965164f;
                b2 = 0.57000f * b2 + white * 1.0526913f;
                const double t = (round * buffer.getNumSamples() + i) / sr;
                float v = 0.03f * (b0 + b1 + b2 + white * 0.1848f);
                for (double f : { 110.0, 220.0, 330.0, 440.0, 660.0 })
                    v += 0.09f * (float) std::sin (MathConstants<double>::twoPi * f * t);
                v += 0.01f * (float) std::sin (MathConstants<double>::twoPi * 5200.0 * t);
                buffer.setSample (0, i, v);
                buffer.setSample (1, i, 0.97f * v);
            }
            dsp.process (buffer, s);
        }
    }

    std::atomic<float>* amount = nullptr, *tone = nullptr, *focus = nullptr, *speed = nullptr, *maxBoost = nullptr,
                       *lo = nullptr, *hi = nullptr, *levelMatch = nullptr, *delta = nullptr, *output = nullptr;
    ClarityDsp dsp;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ClarityProcessor(); }
