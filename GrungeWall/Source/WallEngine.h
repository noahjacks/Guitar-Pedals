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
