// Eden DSP building blocks. Portable C++17, no JUCE.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace edn
{
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf (float x, float lo, float hi)
{
    if (! (x >= lo)) return lo; // also catches NaN
    return x > hi ? hi : x;
}
inline float finiteOr0 (float x) { return std::isfinite (x) ? x : 0.0f; }
inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
inline float expMap (float t, float lo, float hi) { return lo * std::pow (hi / lo, clampf (t, 0.0f, 1.0f)); }

// Gentle saturator: linear-ish up to ~0.5, never exceeds +-1.5.
inline float softClip (float x)
{
    if (! std::isfinite (x)) return 0.0f;
    return 1.5f * std::tanh (x / 1.5f);
}

struct Rng
{
    uint32_t s = 0x9E3779B9u;
    void seed (uint32_t v) { s = v ? v : 0x9E3779B9u; }
    float next() // [0,1)
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return (float) (s >> 8) * (1.0f / 16777216.0f);
    }
    float bi() { return next() * 2.0f - 1.0f; }
};

struct OnePole
{
    float z = 0.0f, a = 0.0f;
    void setHz (float hz, float sr) { a = std::exp (-kTwoPi * clampf (hz, 1.0f, sr * 0.49f) / sr); }
    float lp (float x) { z = x + a * (z - x); return z; }
    float hp (float x) { return x - lp (x); }
    void reset() { z = 0.0f; }
};

// Cytomic-style state variable filter.
struct Svf
{
    float ic1 = 0, ic2 = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    void set (float hz, float q, float sr)
    {
        hz = clampf (hz, 10.0f, sr * 0.45f);
        const float g = std::tan (kPi * hz / sr);
        k = 1.0f / std::max (q, 0.05f);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void tick (float v0, float& lp, float& bp, float& hp)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        lp = v2; bp = v1; hp = v0 - k * v1 - v2;
    }
    float lowpass (float x) { float l, b, h; tick (x, l, b, h); return l; }
    float highpass (float x) { float l, b, h; tick (x, l, b, h); return h; }
    float bandpass (float x) { float l, b, h; tick (x, l, b, h); return b; }
    void reset() { ic1 = ic2 = 0.0f; }
};

// Power-of-two circular delay. Indices are masked, so no read can leave the buffer.
struct Delay
{
    std::vector<float> b;
    int mask = 0, w = 0;
    void alloc (int n)
    {
        int s = 16;
        while (s < n + 8) s <<= 1;
        b.assign ((size_t) s, 0.0f);
        mask = s - 1;
        w = 0;
    }
    void clear() { std::fill (b.begin(), b.end(), 0.0f); }
    int size() const { return mask + 1; }
    float maxDelay() const { return (float) (mask - 4); }
    void write (float x) { b[(size_t) w] = x; w = (w + 1) & mask; }
    // d = 0 is the most recently written sample.
    float tap (int d) const { return b[(size_t) ((w - 1 - d) & mask)]; }
    float read (float d) const
    {
        if (! (d >= 0.0f)) d = 0.0f;
        const float md = maxDelay();
        if (d > md) d = md;
        const int i = (int) d;
        const float f = d - (float) i;
        const float a = b[(size_t) ((w - 1 - i) & mask)];
        const float c = b[(size_t) ((w - 2 - i) & mask)];
        return a + (c - a) * f;
    }
};

// Catmull-Rom read (d >= 1): smoother than linear for modulated string delays.
inline float readCubic (const Delay& dl, float d)
{
    if (! (d >= 1.0f)) d = 1.0f;
    const float md = dl.maxDelay() - 2.0f;
    if (d > md) d = md;
    const int i = (int) d;
    const float f = d - (float) i;
    const float y0 = dl.tap (i - 1), y1 = dl.tap (i), y2 = dl.tap (i + 1), y3 = dl.tap (i + 2);
    return y1 + f * (0.5f * (y2 - y0) + f * ((y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3) + f * (0.5f * (y3 - y0) + 1.5f * (y1 - y2))));
}

// Schroeder allpass on a Delay, optional fractional length modulation.
struct Allpass
{
    Delay d;
    float len = 1.0f, g = 0.5f;
    void alloc (int maxLen) { d.alloc (maxLen + 64); }
    float step (float x, float mod = 0.0f)
    {
        const float dv = d.read (len - 1.0f + mod);
        const float wv = x + g * dv;
        d.write (wv);
        return dv - g * wv;
    }
};

// Two-pole resonator (one modal partial). Separate gains for impulse-like and continuous drive.
struct Mode
{
    float c = 0, r2 = 0, y1 = 0, y2 = 0, gImp = 0, gCont = 0;
    void set (float hz, float t60, float sr, float gain)
    {
        hz = clampf (hz, 20.0f, sr * 0.45f);
        const float r = std::exp (-6.9078f / (std::max (t60, 0.01f) * sr));
        const float w = kTwoPi * hz / sr;
        c = 2.0f * r * std::cos (w);
        r2 = r * r;
        gImp = gain * std::sin (w);
        gCont = gain * std::sin (w) * std::sqrt (4.0f * (1.0f - r));
    }
    float tick (float xi, float xc)
    {
        const float y = gImp * xi + gCont * xc + c * y1 - r2 * y2;
        y2 = y1; y1 = y;
        return y;
    }
    void reset() { y1 = y2 = 0.0f; }
};

struct FirstOrderAllpass
{
    float a = 0, x1 = 0, y1 = 0;
    float tick (float x) { const float y = a * x + x1 - a * y1; x1 = x; y1 = y; return y; }
    float peek (float x) const { return a * x + x1 - a * y1; } // the output tick() would give, without advancing
    void reset() { x1 = y1 = 0.0f; }
};

// Delay-line pitch shifter: two crossfaded taps sweeping across a window.
struct PitchShifter
{
    Delay d;
    float ph = 0.0f, win = 2400.0f;
    void alloc (int maxWin) { d.alloc (maxWin + 8); }
    void clear() { d.clear(); ph = 0.0f; }
    float step (float x, float ratio)
    {
        d.write (x);
        ph += (1.0f - ratio) / win;
        ph -= std::floor (ph);
        float p2 = ph + 0.5f;
        p2 -= std::floor (p2);
        const float a = d.read (ph * win + 1.0f);
        const float b = d.read (p2 * win + 1.0f);
        return a * std::sin (kPi * ph) + b * std::sin (kPi * p2);
    }
};

// Post filter shared by most effects: below 0.5 a low-pass closes, above 0.5 a high-pass opens.
struct TiltFilter
{
    Svf f;
    float mode = 0.0f; // -1 LP, +1 HP, 0 open
    void set (float knob, float sr)
    {
        knob = clampf (knob, 0.0f, 1.0f);
        if (knob < 0.48f) { mode = -1.0f; f.set (expMap (knob / 0.48f, 250.0f, 18000.0f), 0.8f, sr); }
        else if (knob > 0.52f) { mode = 1.0f; f.set (expMap ((knob - 0.52f) / 0.48f, 20.0f, 3000.0f), 0.8f, sr); }
        else mode = 0.0f;
    }
    float tick (float x)
    {
        float l, b, h;
        f.tick (x, l, b, h);
        if (mode < 0.0f) return l;
        if (mode > 0.0f) return h;
        return x;
    }
};

inline float hann (float t) { return 0.5f - 0.5f * std::cos (kTwoPi * clampf (t, 0.0f, 1.0f)); }

// Note-length divisions for Sync, in beats.
static constexpr int kNumDivs = 13;
inline float divBeats (int i)
{
    static const float d[kNumDivs] = { 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f, 0.5f, 2.0f / 3.0f,
                                       0.75f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f, 4.0f };
    return d[std::clamp (i, 0, kNumDivs - 1)];
}
inline const char* divName (int i)
{
    static const char* n[kNumDivs] = { "1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T",
                                       "1/8D", "1/4", "1/2T", "1/4D", "1/2", "1 bar" };
    return n[std::clamp (i, 0, kNumDivs - 1)];
}
} // namespace edn
