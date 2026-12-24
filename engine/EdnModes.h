// Learn a playable object from a recording: split the sound into decaying partials (modes).
// Runs once when a sample loads (never on the audio thread).
// Method: STFT peak picking on the loudest frame, then each peak's decay fitted over later frames
// (a simple, robust stand-in for ESPRIT-style modal analysis; see audio-dsp-knowledge).
#pragma once
#include "EdnPitch.h"

namespace edn
{
struct LearnedModes
{
    std::vector<float> hz, amp, t60; // absolute frequencies of the recording, levels (max 1), decay times
    bool empty() const { return hz.empty(); }
};

inline LearnedModes analyzeModes (const std::vector<float>& l, const std::vector<float>& r, double sampleRate, int maxModes = 32)
{
    LearnedModes out;
    const size_t n = l.size();
    const float fs = (float) sampleRate;
    const size_t N = fs > 70000.0f ? 8192 : 4096, hop = N / 4;
    if (n < N + hop || fs < 8000.0f) return out;
    std::vector<float> m (n);
    for (size_t i = 0; i < n; ++i) m[i] = 0.5f * (l[i] + (r.empty() ? l[i] : r[i]));

    // the loudest frame start
    size_t best = 0;
    double bestE = -1.0;
    for (size_t p = 0; p + N < n; p += hop / 2)
    {
        double e = 0.0;
        for (size_t i = 0; i < N; i += 4) e += (double) m[p + i] * m[p + i];
        if (e > bestE) { bestE = e; best = p; }
    }
    if (bestE < 1.0e-8) return out;
    const size_t start = best + N / 8 < n - N ? best + N / 8 : best; // just past the attack transient

    std::vector<float> win (N);
    for (size_t i = 0; i < N; ++i) win[i] = 0.5f - 0.5f * std::cos (6.28318530718f * (float) i / (float) (N - 1));
    const size_t maxFrames = std::min<size_t> (96, (n - start - N) / hop + 1);
    std::vector<std::vector<float>> mag (maxFrames, std::vector<float> (N / 2, 0.0f));
    std::vector<std::complex<float>> buf (N);
    for (size_t f = 0; f < maxFrames; ++f)
    {
        const size_t p = start + f * hop;
        for (size_t i = 0; i < N; ++i) buf[i] = { m[p + i] * win[i], 0.0f };
        pitchdetail::fft (buf);
        for (size_t k = 0; k < N / 2; ++k) mag[f][k] = std::abs (buf[k]);
    }

    // peaks in the first frame
    const auto& m0 = mag[0];
    float top = 0.0f;
    for (float v : m0) top = std::max (top, v);
    if (top <= 0.0f) return out;
    const float floorLin = top * 0.00316f; // -50 dB
    const size_t lo = std::max<size_t> (2, (size_t) (30.0f * (float) N / fs));
    const size_t hi = std::min (N / 2 - 3, (size_t) (std::min (16000.0f, 0.45f * fs) * (float) N / fs));
    struct Pk { size_t bin; float mag; };
    std::vector<Pk> peaks;
    for (size_t k = lo; k <= hi; ++k)
        if (m0[k] > floorLin && m0[k] >= m0[k - 1] && m0[k] > m0[k + 1] && m0[k] >= m0[k - 2] && m0[k] > m0[k + 2])
            peaks.push_back ({ k, m0[k] });
    std::sort (peaks.begin(), peaks.end(), [] (const Pk& a, const Pk& b) { return a.mag > b.mag; });
    std::vector<Pk> chosen;
    for (const auto& pk : peaks)
    {
        bool close = false;
        for (const auto& c : chosen) if ((pk.bin > c.bin ? pk.bin - c.bin : c.bin - pk.bin) < 3) close = true;
        if (! close) chosen.push_back (pk);
        if ((int) chosen.size() >= maxModes) break;
    }

    const float frameSec = (float) hop / fs;
    for (const auto& pk : chosen)
    {
        const size_t k = pk.bin;
        // interpolated frequency (parabola on log magnitude)
        const float a = std::log (m0[k - 1] + 1e-12f), b = std::log (m0[k] + 1e-12f), c = std::log (m0[k + 1] + 1e-12f);
        const float den = a - 2.0f * b + c;
        const float shift = std::fabs (den) > 1e-9f ? std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f) : 0.0f;
        const float hz = ((float) k + shift) * fs / (float) N;
        // decay: least-squares slope of dB over frames while the peak stays 45 dB above its end
        const float db0 = 20.0f * std::log10 (pk.mag);
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int cnt = 0;
        for (size_t f = 0; f < maxFrames; ++f)
        {
            const float v = std::max (mag[f][k], std::max (mag[f][k - 1], mag[f][k + 1]));
            const float db = 20.0f * std::log10 (v + 1e-12f);
            if (db < db0 - 45.0f) break;
            const double t = (double) f * frameSec;
            sx += t; sy += db; sxx += t * t; sxy += t * db; ++cnt;
        }
        float t60 = 8.0f;
        if (cnt >= 3)
        {
            const double slope = (cnt * sxy - sx * sy) / std::max (1e-12, cnt * sxx - sx * sx); // dB per second
            if (slope < -0.5) t60 = (float) std::clamp (-60.0 / slope, 0.02, 20.0);
        }
        else t60 = 0.05f;
        out.hz.push_back (hz);
        out.amp.push_back (pk.mag / top);
        out.t60.push_back (t60);
    }
    return out;
}
} // namespace edn
