// Eden garden panels: Strings, Springs, Plates and the Sample panel, as MIDI voices.
#pragma once
#include "EdnDsp.h"
#include "EdnModes.h"
#include <memory>

namespace edn
{
enum Excite { kPluck = 0, kStrike, kBow, kWind, kNumExcite };

struct SampleData
{
    std::vector<float> l, r;
    double sampleRate = 48000.0;
    PitchInfo pitch;     // filled in when the sample loads
    LearnedModes modes;  // the sample as a playable object (Garden engine, Panel IV "Object")
    size_t length() const { return l.size(); }
};

struct PanelParams
{
    float strings = 0.8f, springs = 0.5f, plates = 0.5f, sample = 0.7f;
    int excite = kPluck;
    float hardness = 0.5f;   // 0 soft .. 1 hard pick / mallet
    float attack = 0.0f;     // seconds
    float decay = 3.0f;      // ring time, seconds
    float release = 1.5f;    // seconds
    float material = 0.5f;   // plates: 0 wood .. 1 brass
    int sampleExcite = 1;
    int sampleLoop = 0;
    int sampleMatch = 1;     // shift the sample so its detected pitch lands on the played note (within half an octave)
    float sampleTune = 0.0f; // manual offset, semitones
};

// Karplus-Strong style wire with stiffness (dispersion) and fine tuning.
struct Wire
{
    Delay d;
    int n = 100;
    float s = 0.3f, g = 0.99f, prev = 0.0f, contScale = 0.1f;
    FirstOrderAllpass disp1, disp2, tuneAp;

    void alloc (int maxLen) { d.alloc (maxLen + 8); }
    void reset() { d.clear(); prev = 0.0f; disp1.reset(); disp2.reset(); tuneAp.reset(); }
    void tune (float hz, float sr, float t60, float bright)
    {
        const float L = sr / clampf (hz, 20.0f, sr * 0.25f);
        s = clampf (0.5f - 0.45f * bright, 0.05f, 0.5f);
        const float c = L > 60.0f ? -0.45f : (L > 24.0f ? -0.25f : 0.0f);
        disp1.a = disp2.a = c;
        const float dDisp = 2.0f * (1.0f - c) / (1.0f + c);
        float rest = L - s - dDisp;
        if (rest < 2.0f) rest = 2.0f;
        n = (int) std::floor (rest - 0.2f);
        if (n < 1) n = 1;
        if (n > (int) d.maxDelay() - 2) n = (int) d.maxDelay() - 2;
        const float frac = rest - (float) n; // ~[0.2, 1.2)
        tuneAp.a = (1.0f - frac) / (1.0f + frac);
        g = std::pow (10.0f, -3.0f / (std::max (t60, 0.05f) * hz));
        contScale = std::sqrt (std::max (1.0f - g * g, 1.0e-6f));
    }
    float tick (float xi, float xc)
    {
        const float out = d.tap (n - 1);
        float f = (1.0f - s) * out + s * prev;
        prev = out;
        f *= g;
        f = disp1.tick (f);
        f = disp2.tick (f);
        f = tuneAp.tick (f);
        f += xi + xc * contScale;
        if (std::fabs (f) > 2.0f) f = 2.0f * std::tanh (f * 0.5f);
        d.write (f);
        return out;
    }
};

// Dispersive feedback loop: the "boing" chirp of a spring.
struct Coil
{
    Delay d;
    FirstOrderAllpass ap[6];
    int n = 200;
    float fb = 0.7f;
    OnePole lp;
    void alloc (int maxLen) { d.alloc (maxLen + 8); }
    void reset() { d.clear(); for (auto& a : ap) a.reset(); lp.reset(); }
    void tune (float hz, float sr, float t60)
    {
        n = (int) clampf (sr / hz * 2.0f, 8.0f, d.maxDelay() - 2.0f);
        for (auto& a : ap) a.a = 0.62f;
        const float loopT = (float) n / sr;
        fb = std::pow (10.0f, -3.0f * loopT / std::max (t60 * 0.5f, 0.05f));
        fb = std::min (fb, 0.93f);
        lp.setHz (7000.0f, sr);
    }
    float tick (float x)
    {
        float y = d.tap (n - 1);
        float v = y;
        for (auto& a : ap) v = a.tick (v);
        v = lp.lp (v) * fb + x;
        if (std::fabs (v) > 2.0f) v = 2.0f * std::tanh (v * 0.5f);
        d.write (v);
        return y;
    }
};

struct Envelope
{
    float level = 0.0f, attackInc = 1.0f, releaseMul = 0.999f;
    bool gate = false;
    void set (float attackS, float releaseS, float sr)
    {
        attackInc = attackS <= 0.0005f ? 1.0f : 1.0f / (attackS * sr);
        releaseMul = std::exp (-6.9078f / (std::max (releaseS, 0.01f) * sr));
    }
    float tick()
    {
        if (gate) { level += attackInc; if (level > 1.0f) level = 1.0f; }
        else level *= releaseMul;
        return level;
    }
};

struct Voice
{
    static constexpr int kSpringModes = 4, kPlateModes = 6;
    bool active = false;
    int note = 60;
    float vel = 1.0f, hz = 261.6f;
    uint64_t age = 0;
    Envelope env;
    Rng rng;

    // excitation state
    int burst = 0, burstLen = 1, excite = kPluck;
    OnePole exLp, breathLp, dcBlock;
    Svf windBp;
    float bowPhase = 0.0f;

    Wire wire[2];
    Mode spring[kSpringModes];
    Coil coil;
    Mode plate[kPlateModes];
    float springPan[kSpringModes] = { -0.6f, 0.5f, -0.2f, 0.7f };
    float platePan[kPlateModes] = { 0.0f, -0.3f, 0.3f, -0.5f, 0.5f, 0.0f };

    // sample playback
    double spos = 0.0, sstep = 1.0;
    bool sPlaying = false;

    float quiet = 0.0f; // seconds of near-silence, for voice freeing
    float kStr = 1.0f, kSpr = 1.0f, kPla = 1.0f; // level trims for this note + excite mode

    void alloc (float sr)
    {
        const int maxLen = (int) (sr / 20.0f) + 16;
        wire[0].alloc (maxLen); wire[1].alloc (maxLen);
        coil.alloc (maxLen * 2 + 16);
    }
    void reset()
    {
        wire[0].reset(); wire[1].reset(); coil.reset();
        for (auto& m : spring) m.reset();
        for (auto& m : plate) m.reset();
        exLp.reset(); breathLp.reset(); dcBlock.reset(); windBp.reset();
        active = false; env.level = 0.0f; env.gate = false;
    }
};

inline bool changed (float a, float b) { return std::fabs (a - b) > 1.0e-7f; }

class Panels
{
public:
    static constexpr int kVoices = 8;

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        for (int i = 0; i < kVoices; ++i)
        {
            voices[i].alloc (sr);
            voices[i].reset();
            voices[i].rng.seed (0x1234u + (uint32_t) i * 7919u);
        }
    }
    void setSample (std::shared_ptr<const SampleData> s) { sample = std::move (s); }
    const std::shared_ptr<const SampleData>& getSample() const { return sample; }

    void noteOn (int note, float velocity, const PanelParams& p)
    {
        Voice* v = nullptr;
        for (auto& c : voices) if (c.active && c.note == note) { v = &c; break; }
        if (! v) for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (! v)
        {
            v = &voices[0];
            for (auto& c : voices) if (c.age < v->age) v = &c;
        }
        const bool wasActive = v->active;
        if (! wasActive) v->reset();
        v->active = true;
        v->note = note;
        v->vel = clampf (velocity, 0.0f, 1.0f);
        v->hz = 440.0f * std::pow (2.0f, ((float) note - 69.0f) / 12.0f);
        v->age = ++ageCounter;
        v->quiet = 0.0f;
        v->excite = p.excite;
        v->env.gate = true;
        if (! wasActive) v->env.level = 0.0f;
        v->env.set (p.attack, p.release, sr);
        tuneVoice (*v, p);

        // excitation burst
        const float hard = clampf (p.hardness, 0.0f, 1.0f);
        if (p.excite == kPluck) v->burstLen = std::max (8, (int) (sr * (0.006f - 0.004f * hard)));
        else if (p.excite == kStrike) v->burstLen = std::max (3, (int) std::min (sr * (0.0025f - 0.0021f * hard), 0.4f * sr / v->hz));
        else v->burstLen = std::max (4, (int) (sr * 0.002f));
        v->burst = 0;
        v->exLp.setHz (expMap (hard, 900.0f, 14000.0f) * (0.6f + 0.4f * v->vel), sr);
        v->breathLp.setHz (3500.0f, sr);
        v->dcBlock.setHz (25.0f, sr);
        v->windBp.set (std::min (v->hz * 3.0f, sr * 0.4f), 1.5f, sr);

        // sample voice
        if (sample && sample->length() > 16)
        {
            v->spos = 0.0;
            v->sstep = sampleStep (note, p);
            v->sPlaying = true;
        }
        else v->sPlaying = false;
    }

    void noteOff (int note)
    {
        for (auto& v : voices) if (v.active && v.note == note) v.env.gate = false;
    }
    void allNotesOff() { for (auto& v : voices) v.env.gate = false; }
    void kill() { for (auto& v : voices) v.reset(); }
    int activeVoices() const { int c = 0; for (auto& v : voices) c += v.active ? 1 : 0; return c; }

    // Adds the panels into outL/outR.
    void render (float* outL, float* outR, int n, const PanelParams& p)
    {
        if (changed (p.decay, lastDecay) || changed (p.material, lastMaterial) || changed (p.hardness, lastHard))
        {
            for (auto& v : voices) if (v.active) tuneVoice (v, p);
            lastDecay = p.decay; lastMaterial = p.material; lastHard = p.hardness;
        }
        const SampleData* smp = sample.get();
        const float gStr = p.strings * p.strings, gSpr = p.springs * p.springs;
        const float gPla = p.plates * p.plates, gSmp = p.sample * p.sample;

        const bool retune = smp != nullptr && (changed (p.sampleTune, lastTune) || p.sampleMatch != lastMatch);
        lastTune = p.sampleTune; lastMatch = p.sampleMatch;
        for (auto& v : voices)
        {
            if (! v.active) continue;
            if (retune && v.sPlaying) v.sstep = sampleStep (v.note, p);
            v.env.set (p.attack, p.release, sr);
            const bool cont = (v.excite == kBow || v.excite == kWind);
            const float hard = p.hardness;
            float energy = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float e = v.env.tick();
                // excitation
                float xi = 0.0f, xc = 0.0f;
                if (v.burst < v.burstLen)
                {
                    const float t = (float) v.burst / (float) v.burstLen;
                    if (v.excite == kStrike)
                        xi = std::sin (kPi * t) * (1.0f + 0.3f * hard * v.rng.bi()) * (8.0f / (float) v.burstLen);
                    else if (v.excite == kPluck)
                        xi = v.rng.bi() * (1.0f - t);
                    else
                        xi = 0.15f * v.rng.bi() * (1.0f - t);
                    xi = v.exLp.lp (xi) * v.vel;
                    ++v.burst;
                }
                if (v.excite == kStrike)
                {
                    xi = v.dcBlock.hp (xi);
                }
                if (cont && v.env.gate)
                {
                    if (v.excite == kBow)
                    {
                        v.bowPhase += v.hz / sr;
                        v.bowPhase -= std::floor (v.bowPhase);
                        const float slip = v.bowPhase < 0.3f ? 1.0f : 0.35f; // stick-slip pulsing
                        xc = v.breathLp.lp (v.rng.bi()) * slip * e * v.vel;
                    }
                    else
                    {
                        const float nz = v.rng.bi();
                        xc = (0.9f * v.windBp.bandpass (nz) + 0.35f * v.breathLp.lp (nz)) * e * v.vel;
                    }
                    xc *= 1.5f;
                }
                // sample panel
                float sl = 0.0f, srr = 0.0f;
                if (v.sPlaying && smp)
                {
                    const size_t len = smp->length();
                    if (v.spos >= (double) (len - 2))
                    {
                        if (p.sampleLoop) v.spos = std::fmod (v.spos, (double) (len - 2));
                        else v.sPlaying = false;
                    }
                    if (v.sPlaying)
                    {
                        const size_t i0 = std::min ((size_t) v.spos, len - 2);
                        const float fr = (float) (v.spos - (double) i0);
                        const float* L = smp->l.data();
                        const float* R = smp->r.empty() ? L : smp->r.data();
                        sl = L[i0] + (L[i0 + 1] - L[i0]) * fr;
                        srr = R[i0] + (R[i0 + 1] - R[i0]) * fr;
                        float edge = 1.0f; // short fade at loop seam
                        if (p.sampleLoop)
                        {
                            const double toEnd = (double) (len - 2) - v.spos;
                            const double fade = 0.004 * smp->sampleRate;
                            if (toEnd < fade) edge = (float) (toEnd / fade);
                            if (v.spos < fade) edge = std::min (edge, (float) (v.spos / fade));
                        }
                        sl *= edge * v.vel; srr *= edge * v.vel;
                        v.spos += v.sstep;
                    }
                }
                const float sm = 0.5f * (sl + srr);
                if (p.sampleExcite) xi += 0.35f * sm;

                // resonators
                float L = 0.0f, R = 0.0f;
                if (gStr > 0.0f || p.sampleExcite)
                {
                    const float a = v.wire[0].tick (xi, xc);
                    const float b = v.wire[1].tick (xi * 0.9f, xc * 0.9f);
                    L += gStr * v.kStr * (0.8f * a + 0.2f * b) * 0.9f;
                    R += gStr * v.kStr * (0.2f * a + 0.8f * b) * 0.9f;
                }
                if (gSpr > 0.0f)
                {
                    float sumL = 0.0f, sumR = 0.0f;
                    for (int k = 0; k < Voice::kSpringModes; ++k)
                    {
                        const float y = v.spring[k].tick (xi, xc);
                        sumL += y * (0.5f - 0.5f * v.springPan[k]);
                        sumR += y * (0.5f + 0.5f * v.springPan[k]);
                    }
                    const float c = v.coil.tick ((xi + 0.3f * xc) * 0.5f);
                    L += gSpr * v.kSpr * (sumL * 0.7f + c * 0.45f);
                    R += gSpr * v.kSpr * (sumR * 0.7f + c * 0.35f);
                }
                if (gPla > 0.0f)
                {
                    float sumL = 0.0f, sumR = 0.0f;
                    for (int k = 0; k < Voice::kPlateModes; ++k)
                    {
                        const float y = v.plate[k].tick (xi, xc);
                        sumL += y * (0.5f - 0.5f * v.platePan[k]);
                        sumR += y * (0.5f + 0.5f * v.platePan[k]);
                    }
                    L += gPla * v.kPla * sumL * 0.8f;
                    R += gPla * v.kPla * sumR * 0.8f;
                }
                L *= e; R *= e;
                L += gSmp * sl * e;
                R += gSmp * srr * e;
                if (! std::isfinite (L) || ! std::isfinite (R)) { L = R = 0.0f; v.reset(); break; }
                outL[i] += L;
                outR[i] += R;
                energy = std::max (energy, std::fabs (L) + std::fabs (R));
            }
            if (! v.active) continue;
            // free the voice once released or rung out
            const float blockS = (float) n / sr;
            if (energy < 1.0e-4f && (! v.env.gate || ! cont) && v.burst >= v.burstLen && ! v.sPlaying)
                v.quiet += blockS;
            else
                v.quiet = 0.0f;
            if ((! v.env.gate && v.env.level < 1.0e-4f) || v.quiet > 0.25f) v.reset();
        }
    }

private:
    // playback speed for a note: C5 (MIDI 60) plays the sample as recorded, unless Pitch Match moves it onto the key
    double sampleStep (int note, const PanelParams& p) const
    {
        if (! sample) return 1.0;
        double semis = (double) note - 60.0 + (double) clampf (p.sampleTune, -24.0f, 24.0f);
        if (p.sampleMatch) semis -= (double) sample->pitch.offsetFromC();
        return std::pow (2.0, semis / 12.0) * sample->sampleRate / (double) sr;
    }

    void tuneVoice (Voice& v, const PanelParams& p)
    {
        // Level trims measured per panel and excite mode (see tools/levels), so every
        // combination plays at about the same loudness. Strings also get an octave slope.
        static const float trimDb[3][kNumExcite] = { { 13.3f, 19.2f, 0.5f, -3.1f },
                                                      { -10.7f, -10.9f, -5.8f, -7.4f },
                                                      { -10.6f, -10.9f, -7.7f, -9.9f } };
        static const float strSlope[kNumExcite] = { -1.8f, -3.1f, 0.0f, 0.0f };
        const int ex = std::clamp (v.excite, 0, kNumExcite - 1);
        const float oct = ((float) v.note - 60.0f) / 12.0f;
        v.kStr = dbToGain (trimDb[0][ex] + strSlope[ex] * oct - 4.0f);
        v.kSpr = dbToGain (trimDb[1][ex] - 4.0f);
        v.kPla = dbToGain (trimDb[2][ex] - 4.0f);
        const float decay = clampf (p.decay, 0.1f, 20.0f);
        const float bright = clampf (0.35f + 0.65f * p.hardness, 0.0f, 1.0f);
        v.wire[0].tune (v.hz, sr, decay, bright);
        v.wire[1].tune (v.hz * 1.0035f, sr, decay * 0.9f, bright);

        static const float sRatio[Voice::kSpringModes] = { 1.0f, 2.756f, 5.404f, 8.933f };
        static const float sGain[Voice::kSpringModes] = { 1.0f, 0.6f, 0.4f, 0.25f };
        static const float sT[Voice::kSpringModes] = { 1.2f, 0.9f, 0.6f, 0.4f };
        for (int k = 0; k < Voice::kSpringModes; ++k)
            v.spring[k].set (v.hz * sRatio[k], decay * sT[k], sr, sGain[k] * 0.7f);
        v.coil.tune (v.hz, sr, decay);

        const float m = clampf (p.material, 0.0f, 1.0f);
        for (int k = 0; k < Voice::kPlateModes; ++k)
        {
            const float nn = (float) (k + 1);
            // wood: harmonic, short, steep rolloff. brass: slightly stretched, long, rich.
            const float stretch = 1.0f + (0.0015f + 0.004f * m) * (nn * nn - 1.0f);
            const float t60 = decay * (0.18f + 0.82f * m) / (1.0f + (1.6f - 1.2f * m) * (nn - 1.0f) * 0.5f);
            const float gain = std::pow (nn, -(1.6f - 0.9f * m));
            v.plate[k].set (v.hz * nn * stretch, t60, sr, gain);
        }
    }

    float sr = 48000.0f;
    Voice voices[kVoices];
    uint64_t ageCounter = 0;
    std::shared_ptr<const SampleData> sample;
    float lastDecay = -1.0f, lastMaterial = -1.0f, lastHard = -1.0f, lastTune = 0.0f;
    int lastMatch = 1;
};
} // namespace edn
