// Pitch / tone detection for Panel IV samples. Runs once when a sample loads (never on the audio thread).
// Pitched sounds: YIN over the loudest frames, median of the confident ones.
// Unpitched sounds (taps, scrapes): the strongest spectral peak, so "match" still lines up the main tone.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace edn
{
struct PitchInfo
{
    float hz = 0.0f;          // detected fundamental, or strongest tone if not pitched; 0 = nothing found
    bool pitched = false;     // true: a clear, steady pitch
    float confidence = 0.0f;  // share of analysed frames with a clear pitch (0..1)
    // semitones from the nearest C, in [-6, 6): how far Pitch Match shifts the sample
    float offsetFromC() const
    {
        if (hz <= 0.0f) return 0.0f;
        const float semis = 12.0f * std::log2 (hz / 261.6256f);
        float o = semis - 12.0f * std::round (semis / 12.0f);
        if (o >= 6.0f) o -= 12.0f;
        return o;
    }
};

namespace pitchdetail
{
inline void fft (std::vector<std::complex<float>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const float ang = -6.28318530718f / (float) len;
        const std::complex<float> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<float> w (1.0f, 0.0f);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// YIN on one frame; returns frequency (0 if none) and the dip depth (lower = clearer)
inline float yinFrame (const float* x, int w, int tauMin, int tauMax, float fs, float& dip)
{
    std::vector<float> d ((size_t) tauMax + 2, 0.0f);
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        double s = 0.0;
        for (int i = 0; i < w; ++i) { const double e = (double) x[i] - x[i + tau]; s += e * e; }
        d[(size_t) tau] = (float) s;
    }
    // cumulative mean normalised difference
    std::vector<float> c (d.size(), 1.0f);
    double run = 0.0;
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        run += d[(size_t) tau];
        c[(size_t) tau] = run > 0.0 ? (float) (d[(size_t) tau] * tau / run) : 1.0f;
    }
    int best = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau)
        if (c[(size_t) tau] < 0.2f)
        {
            while (tau + 1 <= tauMax && c[(size_t) tau + 1] < c[(size_t) tau]) ++tau;
            best = tau;
            break;
        }
    if (best < 0)
    {
        best = tauMin;
        for (int tau = tauMin; tau <= tauMax; ++tau) if (c[(size_t) tau] < c[(size_t) best]) best = tau;
    }
    dip = c[(size_t) best];
    const float a = c[(size_t) best - 1], b = c[(size_t) best], e = c[(size_t) best + 1];
    const float den = a - 2.0f * b + e;
    const float shift = std::fabs (den) > 1.0e-9f ? std::clamp (0.5f * (a - e) / den, -0.5f, 0.5f) : 0.0f;
    return fs / ((float) best + shift);
}
} // namespace pitchdetail

inline PitchInfo detectPitch (const std::vector<float>& l, const std::vector<float>& r, double sampleRate)
{
    PitchInfo info;
    const size_t n = l.size();
    const float fs = (float) sampleRate;
    if (n < 1024 || fs < 4000.0f) return info;
    std::vector<float> m (n);
    for (size_t i = 0; i < n; ++i) m[i] = 0.5f * (l[i] + (r.empty() ? l[i] : r[i]));

    const int w = std::max (512, (int) (fs * 0.04f));          // 40 ms window
    const int tauMin = std::max (2, (int) (fs / 2000.0f));     // up to 2 kHz
    const int tauMax = std::min ((int) (fs / 40.0f), w);       // down to 40 Hz
    const int hop = w / 2;
    if ((int) n < w + tauMax + 2) return info;

    // pick the loudest frames (at most 24) so silence and fade-outs don't vote
    struct F { size_t pos; double rms; };
    std::vector<F> frames;
    for (size_t p = 0; p + (size_t) (w + tauMax + 2) < n; p += (size_t) hop)
    {
        double s = 0.0;
        for (int i = 0; i < w; ++i) s += (double) m[p + (size_t) i] * m[p + (size_t) i];
        frames.push_back ({ p, std::sqrt (s / w) });
    }
    if (frames.empty()) return info;
    std::sort (frames.begin(), frames.end(), [] (const F& a, const F& b) { return a.rms > b.rms; });
    const double loudest = frames.front().rms;
    if (loudest < 1.0e-5) return info;
    std::vector<float> pitches;
    int used = 0;
    for (const auto& f : frames)
    {
        if (used >= 24 || f.rms < loudest * 0.25) break;
        ++used;
        float dip = 1.0f;
        const float hz = pitchdetail::yinFrame (m.data() + f.pos, w, tauMin, tauMax, fs, dip);
        if (dip < 0.15f && hz > 35.0f && hz < 2100.0f) pitches.push_back (12.0f * std::log2 (hz / 440.0f));
    }
    info.confidence = used > 0 ? (float) pitches.size() / (float) used : 0.0f;
    if (info.confidence >= 0.5f)
    {
        std::nth_element (pitches.begin(), pitches.begin() + (std::ptrdiff_t) (pitches.size() / 2), pitches.end());
        info.hz = 440.0f * std::pow (2.0f, pitches[pitches.size() / 2] / 12.0f);
        info.pitched = true;
        return info;
    }

    // no clear pitch: strongest spectral peak (40 Hz - 5 kHz) around the loudest moment
    size_t fftN = 1;
    while (fftN < (size_t) (fs * 0.17f)) fftN <<= 1; // ~8192 at 48 kHz
    const size_t centre = frames.front().pos + (size_t) w / 2;
    const size_t start = centre > fftN / 2 ? std::min (centre - fftN / 2, n > fftN ? n - fftN : 0) : 0;
    std::vector<std::complex<float>> buf (fftN);
    for (size_t i = 0; i < fftN; ++i)
    {
        const float x = start + i < n ? m[start + i] : 0.0f;
        const float win = 0.5f - 0.5f * std::cos (6.28318530718f * (float) i / (float) (fftN - 1));
        buf[i] = { x * win, 0.0f };
    }
    pitchdetail::fft (buf);
    const size_t lo = std::max<size_t> (2, (size_t) (40.0f * (float) fftN / fs));
    const size_t hi = std::min (fftN / 2 - 2, (size_t) (5000.0f * (float) fftN / fs));
    size_t best = lo;
    float bestMag = 0.0f;
    for (size_t k = lo; k <= hi; ++k)
        if (std::abs (buf[k]) > bestMag) { bestMag = std::abs (buf[k]); best = k; }
    if (bestMag <= 0.0f) return info;
    const float a = std::log (std::abs (buf[best - 1]) + 1e-12f), b = std::log (bestMag), c = std::log (std::abs (buf[best + 1]) + 1e-12f);
    const float den = a - 2.0f * b + c;
    const float shift = std::fabs (den) > 1.0e-9f ? std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f) : 0.0f;
    info.hz = ((float) best + shift) * fs / (float) fftN;
    info.pitched = false;
    return info;
}

inline const char* noteNameFL (float hz, int& octaveOut, float& centsOut)
{
    // FL Studio names middle C (MIDI 60) "C5"
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const float midi = 69.0f + 12.0f * std::log2 (std::max (hz, 1.0f) / 440.0f);
    const int nearest = (int) std::lround (midi);
    centsOut = (midi - (float) nearest) * 100.0f;
    octaveOut = nearest / 12;
    return names[((nearest % 12) + 12) % 12];
}
} // namespace edn
