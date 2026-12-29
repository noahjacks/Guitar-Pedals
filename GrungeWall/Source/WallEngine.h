#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <vector>

/*  One guitar in, a stack of six "takes" out:
      0,1  Boogie   high-gain amp, two takes
      2,3  Pedal    DS-1 or Rat style pedal into a Bassman-style amp, two takes
      4    Fuzz     Super Grunge / Big Muff style, scooped mids
      5    Clean    keeps the pick attack and chord notes clear

    Copies of the same signal only get louder, not bigger. So each take is given its own wandering
    delay (a player is never exactly on time, and the drift bends the pitch by a few cents), its
    own drive, and its own speaker tone, all BEFORE the distortion, as with real separate takes.   */

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    float operator() (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void clear() { z1 = z2 = 0; }
    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0);
        a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    static double angle (double fs, double hz) { return juce::MathConstants<double>::twoPi * juce::jmin (hz, fs * 0.45) / fs; }
    void lowpass (double fs, double hz, double q = 0.707)
    {
        const double w = angle (fs, hz), c = std::cos (w), a = std::sin (w) / (2 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + a, -2 * c, 1 - a);
    }
    void highpass (double fs, double hz, double q = 0.707)
    {
        const double w = angle (fs, hz), c = std::cos (w), a = std::sin (w) / (2 * q);
        set ((1 + c) / 2, -1 - c, (1 + c) / 2, 1 + a, -2 * c, 1 - a);
    }
    void peak (double fs, double hz, double db, double q)
    {
        const double w = angle (fs, hz), c = std::cos (w), a = std::sin (w) / (2 * q), A = std::pow (10.0, db / 40);
        set (1 + a * A, -2 * c, 1 - a * A, 1 + a / A, -2 * c, 1 - a / A);
    }
};

class WallEngine
{
public:
    static constexpr int takes = 6;
    struct Settings
    {
        float drive = 0.5f;                              // 0..1
        float tight = 0.6f;                              // 0..1, how close together the takes are played
        float width = 1.0f;                              // 0..1
        float tone = 0.0f;                               // -1 dark .. 1 bright
        float gate = 0.3f;                               // 0..1
        std::array<float, 4> group { 1, 1, 1, 0.5f };    // Boogie, Pedal, Fuzz, Clean
        bool rat = false, cab = true;
    };

    void prepare (double sampleRate, int maxBlock)
    {
        fs = sampleRate;
        over = std::make_unique<juce::dsp::Oversampling<float>> ((size_t) takes, factorLog2(),
                   juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        block = juce::jmax (1, maxBlock);
        over->initProcessing ((size_t) block);
        hi = fs * (double) (1 << factorLog2());
        lanes.setSize (takes, block);

        int len = 1;
        while (len < (int) (0.08 * fs) + 8) len <<= 1;
        line.assign ((size_t) len, 0.0f);
        mask = len - 1;

        static constexpr double cabLow[]  { 75, 85, 95, 80, 70, 90 };
        static constexpr double cabBump[] { 115, 125, 140, 120, 105, 160 };
        static constexpr double cabBite[] { 2600, 3100, 2300, 2900, 2000, 3400 };
        static constexpr double cabTop[]  { 4800, 5300, 4600, 5600, 4200, 6500 };
        for (int t = 0; t < takes; ++t)
        {
            auto& k = take[(size_t) t];
            const int g = groupOf (t);
            // Before the clipping: tighten the lows so chords stay clear, and push the mids.
            const double tightHz[] { 150, 110, 60, 80 }, midHz[] { 750, 1000, 500, 800 }, midDb[] { 6, 7, 0, 0 };
            k.preHp.highpass (hi, tightHz[g] * (t % 2 ? 1.12 : 1.0));
            k.preMid.peak (hi, midHz[g] * (t % 2 ? 1.15 : 1.0), midDb[g], 0.7);
            k.stageHp.highpass (hi, g == 2 ? 40 : 90);
            k.stageLp.lowpass (hi, g == 2 ? 3200 : 7000);
            const double postHz[] { 650, 900, 850, 400 }, postDb[] { -4, 2, -9, -2 };
            k.post.peak (hi, postHz[g], postDb[g], 0.8);
            k.dsScoop.peak (hi, 500, -9, 0.6);
            k.dsTop.lowpass (hi, 7000);
            k.ratMid.peak (hi, 800, 4, 0.7);
            k.ratLp.lowpass (hi, 2600, 0.6);
            k.cabHp.highpass (fs, cabLow[t], 0.9);
            k.cabBump.peak (fs, cabBump[t], 3.5, 1.1);
            k.cabBite.peak (fs, cabBite[t], 4.5, 1.2);
            k.cabLp1.lowpass (fs, cabTop[t], 0.9);
            k.cabLp2.lowpass (fs, cabTop[t] * 1.15, 0.7);
            k.dc.highpass (fs, 25);
        }
        reset();
    }

    void reset()
    {
        std::fill (line.begin(), line.end(), 0.0f);
        write = 0; env = 0; gateGain = 0; hold = 0;
        random.setSeed (77);
        if (over) over->reset();
        for (int t = 0; t < takes; ++t)
        {
            auto& k = take[(size_t) t];
            for (auto* f : { &k.dsScoop, &k.dsTop, &k.ratMid, &k.ratLp, &k.preHp, &k.preMid, &k.stageHp, &k.stageLp, &k.post, &k.cabHp, &k.cabBump, &k.cabBite, &k.cabLp1, &k.cabLp2, &k.dc }) f->clear();
            k.from = k.to = random.nextFloat() * 2 - 1;
            k.phase = random.nextFloat(); k.rate = 0;
            k.level = 0; k.delay = -1;
        }
        for (auto& f : tilt) f = 0;
    }

    int getLatency() const { return over ? juce::roundToInt (over->getLatencyInSamples()) : 0; }

    // in: mono, outL/outR: stereo. May alias. n <= maxBlock.
    void process (const float* in, float* outL, float* outR, int n, const Settings& s)
    {
        jassert (n <= block);
        const float attack = coef (0.0005), release = coef (0.06), open = coef (0.001), close = coef (0.05), glide = coef (0.03);
        // The gate watches the clean guitar, so it closes on hum but not on a ringing distorted chord.
        const float threshold = s.gate <= 0.001f ? 0.0f : juce::Decibels::decibelsToGain (-70.0f + 50.0f * s.gate);
        const float spread = 0.0015f + 0.0165f * (1 - s.tight);  // seconds of average offset
        const float wander = 0.0006f + 0.0040f * (1 - s.tight);  // seconds of drift

        for (int i = 0; i < n; ++i)
        {
            float x = std::isfinite (in[i]) ? juce::jlimit (-8.0f, 8.0f, in[i]) : 0.0f;
            const float a = std::abs (x);
            env += (a > env ? attack : release) * (a - env);
            if (env > threshold) hold = (int) (0.04 * fs);
            else if (env < threshold * 0.6f && hold > 0) --hold;
            const float goal = (threshold <= 0 || hold > 0) ? 1.0f : 0.0f;
            gateGain += (goal > gateGain ? open : close) * (goal - gateGain);
            line[(size_t) write] = x * gateGain;

            for (int t = 0; t < takes; ++t)
            {
                auto& k = take[(size_t) t];
                k.phase += k.rate;
                if (k.rate <= 0 || k.phase >= 1)
                {
                    k.phase = k.rate <= 0 ? k.phase : 0;
                    k.from = k.to; k.to = random.nextFloat() * 2 - 1;
                    k.rate = (float) (1.0 / (fs * (0.5 + 0.7 * random.nextFloat())));
                }
                const float u = k.phase * k.phase * (3 - 2 * k.phase);
                static constexpr float offset[] { 0.15f, 1.0f, 0.62f, 0.0f, 0.38f, 0.0f };
                const bool still = t == 5; // the clean layer stays exactly on time
                const float want = still ? 0.0f : (float) fs * (spread * offset[t] + wander * 0.5f * (1 + k.from + u * (k.to - k.from)));
                if (k.delay < 0) k.delay = want;
                k.delay += glide * 0.2f * (want - k.delay);
                lanes.setSample (t, i, read (k.delay));
            }
            write = (write + 1) & mask;
        }

        juce::dsp::AudioBlock<float> low (lanes.getArrayOfWritePointers(), (size_t) takes, (size_t) n);
        auto high = over->processSamplesUp (low);
        const int m = (int) high.getNumSamples();
        for (int t = 0; t < takes; ++t)
        {
            auto& k = take[(size_t) t];
            auto* d = high.getChannelPointer ((size_t) t);
            const int g = groupOf (t);
            if (s.group[(size_t) g] <= 0.0001f && k.level < 0.0001f) { juce::FloatVectorOperations::clear (d, m); continue; }
            const float dv = s.drive * (t % 2 ? 0.94f : 1.0f);
            for (int i = 0; i < m; ++i) d[i] = distort (k, g, d[i], dv, s.rat);
        }
        over->processSamplesDown (low);

        const float side = juce::jlimit (0.0f, 1.0f, s.width);
        static constexpr float pan[] { -1.0f, 1.0f, -0.65f, 0.65f, 0.0f, 0.0f };
        static constexpr float trim[] { 0.50f, 0.50f, 0.42f, 0.42f, 0.55f, 0.9f };
        const float tiltCoef = 1 - std::exp (-juce::MathConstants<float>::twoPi * 900.0f / (float) fs);
        const float lowGain = juce::Decibels::decibelsToGain (-5.0f * s.tone), highGain = juce::Decibels::decibelsToGain (5.0f * s.tone);
        for (int i = 0; i < n; ++i)
        {
            float l = 0, r = 0;
            for (int t = 0; t < takes; ++t)
            {
                auto& k = take[(size_t) t];
                float v = k.dc (lanes.getSample (t, i));
                if (s.cab) v = k.cabLp2 (k.cabLp1 (k.cabBite (k.cabBump (k.cabHp (v)))));
                const float angle = (pan[t] * side + 1) * juce::MathConstants<float>::pi * 0.25f;
                k.level += glide * (s.group[(size_t) groupOf (t)] * trim[t] - k.level);
                l += v * k.level * std::cos (angle);
                r += v * k.level * std::sin (angle);
            }
            tilt[0] += tiltCoef * (l - tilt[0]);
            tilt[1] += tiltCoef * (r - tilt[1]);
            outL[i] = ceiling (tilt[0] * lowGain + (l - tilt[0]) * highGain);
            outR[i] = ceiling (tilt[1] * lowGain + (r - tilt[1]) * highGain);
        }
    }

private:
    struct Take
    {
        Biquad dsScoop, dsTop, ratMid, ratLp, preHp, preMid, stageHp, stageLp, post, cabHp, cabBump, cabBite, cabLp1, cabLp2, dc;
        float from = 0, to = 0, phase = 0, rate = 0, delay = -1, level = 0;
    };
    static int groupOf (int t) { return t < 2 ? 0 : t < 4 ? 1 : t == 4 ? 2 : 3; }
    int factorLog2() const { return fs > 100000 ? 0 : fs > 50000 ? 1 : 2; }
    float coef (double seconds) const { return (float) (1 - std::exp (-1.0 / (seconds * fs))); }

    // Stays transparent below about -3 dBFS and never exceeds 0 dBFS.
    static float ceiling (float x)
    {
        const float a = std::abs (x), k = 0.7f;
        return a <= k ? x : std::copysign (k + (1 - k) * std::tanh ((a - k) / (1 - k)), x);
    }
    static float asym (float x) { return x >= 0 ? std::tanh (x) : std::tanh (x * 0.8f) / 0.8f * 0.9f; }

    float distort (Take& k, int g, float x, float drive, bool rat)
    {
        const float gain = std::pow (10.0f, drive * 1.6f); // up to 32 dB on top of each circuit's own gain
        x = k.preMid (k.preHp (x));
        switch (g)
        {
            case 0: // cascaded tube stages: soft, slightly lopsided, thick
                x = asym (x * 6.0f * gain);
                x = asym (k.stageHp (k.stageLp (x)) * 3.5f);
                return 0.8f * k.post (std::tanh (x * 1.6f));
            case 1:
            {   // pedal into a barely driven amp. DS-1: hard symmetric diodes. Rat: slower, rounder knee, more gain.
                x *= (rat ? 14.0f : 8.0f) * gain;
                x = rat ? x / std::pow (1 + std::pow (std::abs (x), 2.5f), 0.4f) : juce::jlimit (-1.0f, 1.0f, x);
                // The DS-1's tone control scoops the mids; the Rat's rolls off the top and keeps them.
                x = k.stageHp (x);
                x = rat ? 1.1f * k.ratLp (k.ratMid (x)) : 1.4f * k.dsTop (k.dsScoop (x));
                return 0.75f * k.post (asym (x * 1.4f));
            }
            case 2: // two soft-clipping stages with filtering between, then the scooped tone control
                x = std::tanh (x * 12.0f * gain);
                x = std::tanh (k.stageLp (k.stageHp (x)) * 5.0f);
                return 0.9f * k.post (x);
            default:
                return k.post (std::tanh (x * 1.2f));
        }
    }

    float read (float delay) const
    {   // 4-point Hermite, so the drift bends pitch smoothly
        const float pos = delay + 2.0f;
        const int i = (int) pos; const float f = pos - (float) i;
        auto at = [&] (int d) { return line[(size_t) ((write - d) & mask)]; };
        const float a = at (i - 1), b = at (i), c = at (i + 1), d = at (i + 2);
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2 * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

    double fs = 44100, hi = 176400;
    int block = 512, write = 0, mask = 0, hold = 0;
    float env = 0, gateGain = 0, tilt[2] {};
    std::vector<float> line;
    juce::AudioBuffer<float> lanes;
    std::array<Take, takes> take;
    std::unique_ptr<juce::dsp::Oversampling<float>> over;
    juce::Random random { 77 };
};
