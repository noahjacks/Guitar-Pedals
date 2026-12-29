#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <vector>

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
