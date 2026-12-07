#pragma once

#include "StftEngine.h"
#include <atomic>

/** DSP von FH Clarity - ohne JUCE-Processor, damit der Test ihn direkt messen kann.

    Holt verdeckte Details heraus, indem es spektrale Maskierung ausgleicht (spektral, kein Shelf):
      - 48 Bänder gleichmäßig auf der ERB-Skala (30 Hz bis 18 kHz), dreieckige Gewichte, keine Crossover.
      - Je Band und STFT-Rahmen: wie tief liegt es unter seinen Nachbarn (gewichtetes Mittel im Abstand "Focus")
        und unter der Mithörschwelle der lauteren Bänder (10 dB unter dem Maskierer, Abfall 10 dB/ERB nach oben,
        24 dB/ERB nach unten)? So weit wird es angehoben - höchstens "Max Boost".
      - Tone neigt die Wirkung Richtung Höhen (+) oder Tiefen (−) und gibt eine leichte Neigung dazu.
      - Wirkbereich (unten/oben, weiche Kanten): nur dort wird angehoben.
      - Bänder weit unter dem lautesten (> 72 dB) oder unter −96 dB bleiben in Ruhe (kein Rauschen hochziehen).
      - Level Match hält die Lautheit gleich (Verhältnis Ausgang/Eingang je Rahmen, geglättet), damit man nur den
        Klang vergleicht. Delta: nur das hören, was dazukommt.
    Verstärkung reell je Bin (linearphasig). Amount 0 = bitgenau neutral (verzögert). Latenz = FFT-Größe:
    2048 bis 50 kHz, 4096 bis 100 kHz, 8192 darüber. */
class ClarityDsp
{
public:
    static constexpr int numBands = 48;
    static constexpr float lowestHz = 30.0f, highestHz = 18000.0f;
    static constexpr int overlap = 8;

    struct Settings
    {
        float amount = 0.5f;          // 0..1
        float tone = 0.0f;            // -1..1
        float focus = 0.5f;           // 0..1 (fein)
        float speedMs = 50.0f;        // Ansprechzeit
        float maxBoostDb = 9.0f;
        float lowHz = 150.0f, highHz = 16000.0f;
        bool levelMatch = true;
        bool delta = false;
        float outputDb = 0.0f;
    };

    struct Meter
    {
        Meter();
        std::array<std::atomic<float>, numBands> boost, input, output;   // dB
        std::atomic<float> levelComp { 0.0f };                           // dB, Level Match
        std::atomic<unsigned> frames { 0 };
    };

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();
    void process (juce::AudioBuffer<float>&, const Settings&);

    int getLatency() const noexcept { return engine.fftSize; }
    static int fftSizeFor (double sampleRate);

    static float hzToErb (float hz);
    static float erbToHz (float erb);
    static float bandCentreHz (int band);
    static float regionWeight (float hz, float lowHz, float highHz);
    static float toneWeight (float hz, float tone);

    Meter meter;

private:
    void processFrame (const Settings&);

    StftEngine engine;
    BandLayout layout;
    std::array<float, numBands> centreErb {}, bandNorm {}, bandPower {}, smoothPower {}, level {}, envelope {}, target {};
    float compDb = 0.0f;
    juce::SmoothedValue<float> outGain { 1.0f };
};
