// Messprogramm für FH Clarity - läuft im Release-CI, Release nur wenn alles grün ist.
#include "ClarityDsp.h"
#include "PbTest.h"

using namespace juce;

namespace
{
    /** Mittlere Leistung (dB) im Bereich f1..f2 über ein gemitteltes Spektrum (Hann, 8192 Punkte, halb überlappt). */
    float bandDb (const pbtest::Buffer& b, int start, int length, double sr, float f1, float f2, int channel = 0)
    {
        constexpr int order = 13, size = 1 << order;
        dsp::FFT fft (order);
        std::vector<float> work (2 * size), win (size);
        for (int n = 0; n < size; ++n)
            win[(size_t) n] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * n / size);
        double sum = 0.0;
        int frames = 0;
        for (int s = start; s + size <= start + length; s += size / 2, ++frames)
        {
            std::fill (work.begin(), work.end(), 0.0f);
            for (int n = 0; n < size; ++n)
                work[(size_t) n] = b.getSample (channel, s + n) * win[(size_t) n];
            fft.performRealOnlyForwardTransform (work.data(), true);
            for (int k = (int) (f1 * size / sr); k <= (int) (f2 * size / sr); ++k)
                sum += (double) work[(size_t) (2 * k)] * work[(size_t) (2 * k)] + (double) work[(size_t) (2 * k + 1)] * work[(size_t) (2 * k + 1)];
        }
        return 10.0f * std::log10 ((float) (sum / jmax (1, frames)) + 1.0e-20f);
    }

    pbtest::Buffer pink (double seconds, double sr, float amp, int seed = 7)
    {
        auto b = pbtest::silence (seconds, sr);
        Random rng (seed);
        float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float w = rng.nextFloat() * 2.0f - 1.0f;
            b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f; b2 = 0.96900f * b2 + w * 0.1538520f;
            b3 = 0.86650f * b3 + w * 0.3104856f; b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
            const float v = amp * 0.11f * (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f);
            b6 = w * 0.115926f;
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        return b;
    }

    /** Laute Töne bei 500 Hz und 1 kHz über leisem Rauschen: das Rauschen dazwischen und darüber ist verdeckt. */
    pbtest::Buffer masked (double seconds, double sr)
    {
        auto b = pbtest::noise (seconds, sr, 0.004f, 2, 11);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (ch, i, b.getSample (ch, i) + 0.3f * (float) std::sin (MathConstants<double>::twoPi * 500.0 * i / sr)
                                                        + 0.2f * (float) std::sin (MathConstants<double>::twoPi * 1000.0 * i / sr));
        return b;
    }

    void run (ClarityDsp& dsp, pbtest::Buffer& x, const ClarityDsp::Settings& s, int block = 512)
    {
        for (int pos = 0; pos < x.getNumSamples(); pos += block)
        {
            const int n = jmin (block, x.getNumSamples() - pos);
            pbtest::Buffer view (x.getArrayOfWritePointers(), x.getNumChannels(), pos, n);
            dsp.process (view, s);
        }
    }

    float maxBoost (const ClarityDsp& d, float f1, float f2)
    {
        float v = -100.0f;
        for (int b = 0; b < ClarityDsp::numBands; ++b)
            if (ClarityDsp::bandCentreHz (b) >= f1 && ClarityDsp::bandCentreHz (b) <= f2)
                v = jmax (v, d.meter.boost[(size_t) b].load());
        return v;
    }
}

int main()
{
    pbtest::Report r ("FH Clarity");
    constexpr double sr = 48000.0;
    ClarityDsp dsp;

    //--- Latenz ------------------------------------------------------------------------
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        dsp.prepare (rate, 512, 2);
        r.check (dsp.getLatency() == ClarityDsp::fftSizeFor (rate), "Latenz gemeldet bei " + String (rate / 1000.0, 1) + " kHz: " + String (dsp.getLatency()));
    }
    {
        dsp.prepare (sr, 512, 2);
        ClarityDsp::Settings s;
        s.amount = 0.0f;
        auto x = pbtest::impulse (3 * dsp.getLatency(), 100);
        run (dsp, x, s);
        r.check (pbtest::indexOfPeak (x) == 100 + dsp.getLatency(), "Impuls kommt genau nach der gemeldeten Latenz (" + String (pbtest::indexOfPeak (x) - 100) + ")");
    }

    //--- neutral bei Amount 0 -----------------------------------------------------------
    {
        dsp.prepare (sr, 512, 2);
        ClarityDsp::Settings s;
        s.amount = 0.0f; s.tone = 1.0f; s.maxBoostDb = 18.0f;
        auto in = masked (3.0, sr);
        auto x = in;
        run (dsp, x, s);
        const int lat = dsp.getLatency();
        float err = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = lat; i < x.getNumSamples(); ++i)
                err = jmax (err, std::abs (x.getSample (ch, i) - in.getSample (ch, i - lat)));
        r.check (err == 0.0f, "Amount 0: Ausgang bitgenau = verzögerter Eingang (max. Abweichung " + String (err) + ")");
    }

    //--- Stille, NaN --------------------------------------------------------------------
    {
        dsp.prepare (sr, 512, 2);
        ClarityDsp::Settings s;
        s.amount = 1.0f;
        auto x = pbtest::silence (1.0, sr);
        run (dsp, x, s);
        r.check (pbtest::peak (x) == 0.0f, "Stille bleibt still");

        s.maxBoostDb = 18.0f; s.focus = 1.0f; s.speedMs = 5.0f; s.tone = 1.0f; s.lowHz = 20.0f; s.highHz = 20000.0f;
        auto n = pbtest::noise (2.0, sr, 1.0f);
        run (dsp, n, s, 37);
        r.check (pbtest::allFinite (n), "lautes Rauschen, extreme Einstellungen, Blöcke zu 37: keine NaN/Inf");
        auto imp = pbtest::impulse ((int) (2 * sr), 1000);
        run (dsp, imp, s);
        r.check (pbtest::allFinite (imp) && pbtest::peak (imp) < 4.0f, "Impuls nach Stille: endlich, Spitze " + pbtest::fmt (pbtest::peakDb (imp), 1) + " dB");

        ClarityDsp mono;
        mono.prepare (sr, 512, 1);
        auto m = pbtest::noise (1.0, sr, 0.5f, 1);
        run (mono, m, s);
        r.check (pbtest::allFinite (m), "Mono: keine NaN/Inf");
    }

    //--- Wirkung: verdeckte Details werden lauter ----------------------------------------
    const int from = (int) (1.0 * sr), len = (int) (2.0 * sr);
    {
        dsp.prepare (sr, 512, 2);
        ClarityDsp::Settings s;
        s.amount = 1.0f; s.levelMatch = false;
        auto in = masked (3.5, sr);
        auto x = in;
        run (dsp, x, s);
        const int lat = dsp.getLatency();
        const float detail = bandDb (x, from + lat, len, sr, 1150, 1600) - bandDb (in, from, len, sr, 1150, 1600);
        const float between = bandDb (x, from + lat, len, sr, 650, 850) - bandDb (in, from, len, sr, 650, 850);
        const float tone = bandDb (x, from + lat, len, sr, 990, 1010) - bandDb (in, from, len, sr, 990, 1010);
        r.check (detail > 3.0f, "verdecktes Rauschen knapp über dem lauten Ton (1,15-1,6 kHz) angehoben: +" + pbtest::fmt (detail, 1) + " dB");
        r.check (between > 2.0f, "verdeckte Lücke zwischen den Tönen (650-850 Hz) angehoben: +" + pbtest::fmt (between, 1) + " dB");
        r.check (std::abs (tone) < 1.5f, "der laute Ton (Maskierer) bleibt fast gleich: " + pbtest::fmt (tone, 2) + " dB");
        r.check (maxBoost (dsp, 20, 20000) <= s.maxBoostDb + 0.01f, "Anhebung höchstens Max Boost (" + pbtest::fmt (maxBoost (dsp, 20, 20000), 1) + " dB)");

        // spektral, kein Shelf: glattes rosa Rauschen hat nichts Verdecktes
        dsp.prepare (sr, 512, 2);
        auto p = pink (3.0, sr, 0.4f);
        run (dsp, p, s);
        r.check (maxBoost (dsp, 200, 15000) < 2.0f, "rosa Rauschen (nichts verdeckt): kaum Anhebung (" + pbtest::fmt (maxBoost (dsp, 200, 15000), 2) + " dB)");

        // Max Boost begrenzt
        dsp.prepare (sr, 512, 2);
        auto s3 = s;
        s3.maxBoostDb = 3.0f;
        auto y = masked (2.0, sr);
        run (dsp, y, s3);
        r.check (maxBoost (dsp, 20, 20000) <= 3.01f, "Max Boost 3 dB hält (" + pbtest::fmt (maxBoost (dsp, 20, 20000), 2) + " dB)");
    }

    //--- Wirkbereich, Tone, Rauschboden ----------------------------------------------------
    {
        dsp.prepare (sr, 512, 2);
        ClarityDsp::Settings s;
        s.amount = 1.0f; s.levelMatch = false; s.lowHz = 150.0f; s.highHz = 1500.0f;
        auto x = masked (2.5, sr);
        run (dsp, x, s);
        r.check (maxBoost (dsp, 3000, 20000) < 0.05f && maxBoost (dsp, 600, 900) > 1.0f,
                 "Wirkbereich bis 1,5 kHz: darüber nichts (" + pbtest::fmt (maxBoost (dsp, 3000, 20000), 2) + " dB), darin schon");

        const auto highs = [&] (float tone)
        {
            ClarityDsp d;
            d.prepare (sr, 512, 2);
            ClarityDsp::Settings t;
            t.amount = 1.0f; t.levelMatch = false; t.tone = tone; t.maxBoostDb = 18.0f;
            auto in = masked (2.5, sr);
            auto o = in;
            run (d, o, t);
            return bandDb (o, from + d.getLatency(), (int) (1.4 * sr), sr, 5000, 12000) - bandDb (in, from, (int) (1.4 * sr), sr, 5000, 12000);
        };
        const float bright = highs (1.0f), dark = highs (-1.0f);
        r.check (bright > dark + 2.0f, "Tone +100 % hebt die Höhen mehr als −100 % (+" + pbtest::fmt (bright, 1) + " gegen +" + pbtest::fmt (dark, 1) + " dB)");

        dsp.prepare (sr, 512, 2);
        auto quiet = pbtest::noise (2.0, sr, 1.0e-5f);   // −100 dB
        run (dsp, quiet, s);
        r.check (maxBoost (dsp, 20, 20000) < 0.05f, "sehr leises Rauschen (−100 dB) wird nicht hochgezogen");
    }

    //--- Level Match, Delta, Output ---------------------------------------------------------
    {
        dsp.prepare (sr, 512, 2);
        ClarityDsp::Settings s;
        s.amount = 1.0f; s.levelMatch = true; s.tone = 0.5f;
        auto in = masked (4.0, sr);
        auto x = in;
        run (dsp, x, s);
        const int lat = dsp.getLatency();
        const float diff = pbtest::rmsDb (x, (int) (2.0 * sr) + lat, (int) sr) - pbtest::rmsDb (in, (int) (2.0 * sr), (int) sr);
        r.check (std::abs (diff) < 0.5f, "Level Match: Lautheit gleich (" + pbtest::fmt (diff, 2) + " dB)");

        ClarityDsp a, b;
        a.prepare (sr, 512, 2);
        b.prepare (sr, 512, 2);
        ClarityDsp::Settings t;
        t.amount = 0.8f; t.levelMatch = false;
        auto wet = in, del = in;
        run (a, wet, t);
        t.delta = true;
        run (b, del, t);
        float err = 0.0f, size = 0.0f;
        for (int i = lat; i < in.getNumSamples(); ++i)
        {
            err = jmax (err, std::abs (wet.getSample (0, i) - in.getSample (0, i - lat) - del.getSample (0, i)));
            size = jmax (size, std::abs (del.getSample (0, i)));
        }
        r.check (err < 1.0e-5f && size > 0.001f, "Delta: genau das, was dazukommt (Rest " + String (err) + ", Delta-Spitze " + pbtest::fmt (pbtest::toDb (size), 1) + " dB)");

        dsp.prepare (sr, 512, 2);
        ClarityDsp::Settings o;
        o.amount = 0.0f; o.outputDb = 6.0f;
        auto sine = pbtest::sine (1000.0, 1.0, sr, 0.25f);
        run (dsp, sine, o);
        r.check (pbtest::near (pbtest::peakDb (sine, (int) (0.5 * sr)), -12.04f + 6.0f, 0.1f), "Output +6 dB (" + pbtest::fmt (pbtest::peakDb (sine, (int) (0.5 * sr)), 2) + " dB)");

        // Amount springt mitten im Signal: keine Knackser
        dsp.prepare (sr, 512, 2);
        ClarityDsp::Settings j;
        j.amount = 0.0f;
        auto y = pbtest::sine (440.0, 3.0, sr, 0.3f);
        const int half = (int) (1.5 * sr);
        pbtest::Buffer first (y.getArrayOfWritePointers(), 2, 0, half), second (y.getArrayOfWritePointers(), 2, half, y.getNumSamples() - half);
        run (dsp, first, j);
        j.amount = 1.0f; j.maxBoostDb = 18.0f; j.lowHz = 20.0f;
        run (dsp, second, j);
        const float limit = 2.0f * (float) (MathConstants<double>::twoPi * 440.0 / sr) * 0.3f * 8.0f;
        r.check (pbtest::maxStep (y) < limit, "Reglersprung: kein Knackser (größter Schritt " + pbtest::fmt (pbtest::maxStep (y), 4) + ")");
    }

    return r.finish();
}
