#include "ClarityDsp.h"

using namespace juce;

namespace
{
    constexpr float silenceDb = -150.0f;
    constexpr float floorDb = -96.0f;       // darunter wird nichts angehoben
    constexpr float rangeBelowLoudest = 72.0f;
    constexpr float depthFactor = 0.7f;     // Anteil der Verdeckung, der bei Amount 100 % ausgeglichen wird

    inline float smoothStep (float x) { x = jlimit (0.0f, 1.0f, x); return x * x * (3.0f - 2.0f * x); }
}

ClarityDsp::Meter::Meter()
{
    for (auto& v : boost)  v.store (0.0f);
    for (auto& v : input)  v.store (silenceDb);
    for (auto& v : output) v.store (silenceDb);
}

float ClarityDsp::hzToErb (float hz)  { return 21.4f * std::log10 (1.0f + 0.00437f * hz); }
float ClarityDsp::erbToHz (float erb) { return (std::pow (10.0f, erb / 21.4f) - 1.0f) / 0.00437f; }

float ClarityDsp::bandCentreHz (int band)
{
    const float lo = hzToErb (lowestHz), hi = hzToErb (highestHz);
    return erbToHz (lo + (hi - lo) * (float) band / (float) (numBands - 1));
}

float ClarityDsp::regionWeight (float hz, float lowHz, float highHz)
{
    hz = jmax (1.0f, hz);
    constexpr float edge = 1.0f / 3.0f;   // Übergang 1/3 Oktave, zur Hälfte innerhalb
    const float lowW  = lowHz <= 20.5f    ? 1.0f : smoothStep ((std::log2 (hz / lowHz) + 0.5f * edge) / edge);
    const float highW = highHz >= 19900.0f ? 1.0f : smoothStep ((std::log2 (highHz / hz) + 0.5f * edge) / edge);
    return lowW * highW;
}

float ClarityDsp::toneWeight (float hz, float tone)
{
    // ±1 Oktave um 1 kHz zählt halb so viel/mehr; bei 10 kHz und Tone +100 % fast doppelt
    return jlimit (0.0f, 2.0f, 1.0f + 0.3f * jlimit (-1.0f, 1.0f, tone) * std::log2 (jmax (20.0f, hz) / 1000.0f));
}

int ClarityDsp::fftSizeFor (double sr)
{
    return sr <= 50000.0 ? 2048 : (sr <= 100000.0 ? 4096 : 8192);
}

void ClarityDsp::prepare (double sr, int, int numChannels)
{
    engine.prepare (sr, fftSizeFor (sr), overlap, numChannels);
    std::vector<float> centres ((size_t) numBands);
    for (int b = 0; b < numBands; ++b)
    {
        centres[(size_t) b] = bandCentreHz (b);
        centreErb[(size_t) b] = hzToErb (centres[(size_t) b]);
    }
    layout.prepare (engine.binHz, centres, [] (float hz) { return hzToErb (hz); });

    // Im Bass sind die Bänder kaum breiter als ein Bin: je nach Lage bekommt ein Band mehr oder weniger Bins ab.
    // Normieren auf die ideale Bandbreite, damit ein glattes Spektrum auch glatt misst (sonst "Löcher" = falsche Anhebung).
    std::vector<float> ones (engine.binHz.size(), 1.0f);
    std::array<float, numBands> binsPerBand {};
    layout.toBands (ones, binsPerBand.data());
    const float spacing = (hzToErb (highestHz) - hzToErb (lowestHz)) / (float) (numBands - 1);
    const float binWidth = (float) (sr / engine.fftSize);
    for (int b = 0; b < numBands; ++b)
    {
        const float hzPerErb = std::log (10.0f) * (1.0f + 0.00437f * centres[(size_t) b]) / (21.4f * 0.00437f);
        const float ideal = spacing * hzPerErb / binWidth;
        bandNorm[(size_t) b] = binsPerBand[(size_t) b] > 0.05f ? ideal / binsPerBand[(size_t) b] : 0.0f;
    }
    outGain.reset (sr, 0.03);
    reset();
}

void ClarityDsp::reset()
{
    engine.reset();
    smoothPower.fill (0.0f);
    envelope.fill (0.0f);
    level.fill (silenceDb);
    compDb = 0.0f;
    outGain.setCurrentAndTargetValue (outGain.getTargetValue());
}

void ClarityDsp::process (AudioBuffer<float>& buffer, const Settings& s)
{
    ScopedNoDenormals noDenormals;
    engine.process (buffer, s.delta, nullptr, [this, &s] { processFrame (s); });

    outGain.setTargetValue (Decibels::decibelsToGain (s.outputDb));
    if (outGain.isSmoothing() || std::abs (outGain.getTargetValue() - 1.0f) > 1.0e-7f)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float g = outGain.getNextValue();
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.getWritePointer (ch)[i] *= g;
        }
}

void ClarityDsp::processFrame (const Settings& s)
{
    const float frameSec = engine.frameSeconds();
    layout.toBands (engine.linkedPower, bandPower.data());

    float loudest = silenceDb;
    for (int b = 0; b < numBands; ++b)
    {
        // tiefe Bänder: Rahmenleistung schwankt mit der Phase -> mindestens zwei Perioden mitteln
        const float hz = bandCentreHz (b);
        const float k = std::exp (-frameSec * hz * 0.5f);
        auto& p = smoothPower[(size_t) b];
        const float bp = bandPower[(size_t) b] * bandNorm[(size_t) b];
        p = bp + (p - bp) * k;
        if (p < 1.0e-30f) p = 0.0f;
        level[(size_t) b] = p > 1.0e-15f ? 10.0f * std::log10 (p) : silenceDb;
        loudest = jmax (loudest, level[(size_t) b]);
    }

    // Verdeckung je Band: Abstand zum Verlauf der Nachbarn und zur Mithörschwelle der lauteren Bänder
    const float amount = jlimit (0.0f, 1.0f, s.amount);
    const float reach = 6.0f - 4.5f * jlimit (0.0f, 1.0f, s.focus);   // ERB
    const float maxBoost = jlimit (0.0f, 24.0f, s.maxBoostDb);
    const float tone = jlimit (-1.0f, 1.0f, s.tone);
    const float gateLevel = jmax (floorDb, loudest - rangeBelowLoudest);
    for (int b = 0; b < numBands; ++b)
    {
        const float l = level[(size_t) b];
        float t = 0.0f;
        if (amount > 0.0f && l > silenceDb + 1.0f)
        {
            double sum = 0.0, weights = 0.0;
            float masker = silenceDb;
            for (int j = 0; j < numBands; ++j)
            {
                if (j == b || level[(size_t) j] <= silenceDb + 1.0f)
                    continue;
                const float d = centreErb[(size_t) b] - centreErb[(size_t) j];
                const float ad = std::abs (d);
                if (ad < reach)
                {
                    const double w = 1.0 - ad / reach;
                    sum += w * level[(size_t) j];
                    weights += w;
                }
                masker = jmax (masker, level[(size_t) j] - 10.0f - (d > 0.0f ? 10.0f : 24.0f) * ad);
            }
            const float trend = weights > 0.0 ? (float) (sum / weights) : l;
            const float depth = jmax (0.0f, jmax (trend, masker) - l);
            const float hz = bandCentreHz (b);
            const float gate = smoothStep ((l - gateLevel) / 10.0f);
            t = jmin (maxBoost, depthFactor * depth * toneWeight (hz, tone)) * amount * gate;
            // leichte Neigung (Tone), ebenfalls mit Amount
            t += amount * 1.5f * tone * std::log2 (hz / 1000.0f) / 3.3f;
            t *= regionWeight (hz, s.lowHz, s.highHz);
        }
        target[(size_t) b] = t;
    }

    // zeitlich glätten: schnell an, dreimal langsamer zurück
    const float speed = jmax (1.0f, s.speedMs) * 0.001f;
    const float attack = std::exp (-frameSec / speed), release = std::exp (-frameSec / (3.0f * speed));
    for (int b = 0; b < numBands; ++b)
    {
        auto& e = envelope[(size_t) b];
        const float t = target[(size_t) b];
        e = t + (e - t) * (t > e ? attack : release);
        if (std::abs (e) < 1.0e-5f && t == 0.0f)
            e = 0.0f;
    }

    const bool active = layout.toBinGains (envelope.data(), engine.gain);

    // Level Match: Leistung vorher/nachher, geglättet (0,4 s)
    float targetComp = 0.0f;
    if (active && s.levelMatch)
    {
        double in = 0.0, out = 0.0;
        const auto& p = engine.linkedPower;
        for (size_t k = 1; k < p.size(); ++k)
        {
            in += p[k];
            out += p[k] * engine.gain[k] * engine.gain[k];
        }
        if (in > 1.0e-12)
            targetComp = jlimit (-12.0f, 12.0f, -10.0f * (float) std::log10 (out / in));
        else
            targetComp = compDb;   // Stille: halten
    }
    const float ck = std::exp (-frameSec / 0.4f);
    compDb = targetComp + (compDb - targetComp) * ck;
    if (std::abs (compDb) < 1.0e-5f && targetComp == 0.0f)
        compDb = 0.0f;
    if (compDb != 0.0f)
    {
        const float g = std::pow (10.0f, compDb * 0.05f);
        for (auto& v : engine.gain)
            v *= g;
    }

    //--- Anzeige ------------------------------------------------------------------------
    for (int b = 0; b < numBands; ++b)
    {
        meter.boost[(size_t) b].store (envelope[(size_t) b], std::memory_order_relaxed);
        meter.input[(size_t) b].store (level[(size_t) b], std::memory_order_relaxed);
        meter.output[(size_t) b].store (level[(size_t) b] > silenceDb + 1.0f ? level[(size_t) b] + envelope[(size_t) b] + compDb : silenceDb,
                                        std::memory_order_relaxed);
    }
    meter.levelComp.store (compDb, std::memory_order_relaxed);
    meter.frames.fetch_add (1, std::memory_order_relaxed);
}
