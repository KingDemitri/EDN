// Eden "Garden" engine: physical models of the Resonant Garden's objects.
// Strings, bars on springs and plates are played by real exciter models (mallet contact,
// bow friction, positioned pluck, wind over wires), all shake one shared box (with coupling
// back into the objects and sympathetic strings), heard through a contact mic.
// The Classic engine (EdnPanels.h) is untouched. Research notes: audio-dsp-knowledge skill.
#pragma once
#include "EdnPanels.h"

namespace edn
{
enum Mallet { kFelt = 0, kRubber, kWood, kMetal, kNumMallets };
enum Shape { kShapePlate = 0, kShapeBowl, kShapeBell, kShapeMembrane, kShapeTube, kNumShapes };
enum SmpMode { kSmpPlay = 0, kSmpObject, kSmpBoth };
enum Chord { kChordOctaves = 0, kChordFifths, kChordMajor, kChordMinor, kChordSus, kChordPenta, kNumChords };

struct GardenParams
{
    int mallet = kFelt;
    float pressure = 0.5f;   // bow force
    float wind = 0.4f;       // wind speed: which harmonic the wires sing
    float gust = 0.3f;       // how much the wind wanders
    float hitPos = 0.28f;    // where objects are struck / bowed / plucked (0 edge .. 1 centre)
    float micPos = 0.3f;     // where the contact mic sits
    float stiffness = 0.15f; // strings: inharmonicity
    float glide = 0.25f;     // strings: pitch glide on hard hits (tension modulation)
    float boing = 0.35f;     // bars: spring chirp
    float wobble = 0.3f;     // bars: swing on the spring
    int shape = kShapePlate; // plates
    float tone = 0.5f;       // brightness tilt of every object
    float box = 0.5f;        // how much the shared box rings and is heard
    float coupling = 0.3f;   // how much the box shakes the objects back
    float sympathy = 0.0f;   // sympathetic strings
    int symKey = 0;          // C..B
    int symChord = kChordFifths;
    float rattle = 0.0f;     // loose bars and box buzz
    int smpMode = kSmpPlay;  // Panel IV: play the sample, play it as an object, or both
};

inline int chordNotes (int chord, int* out)
{
    static const int tab[kNumChords][6] = { { 0, 12, 24, -12, 36, 0 }, { 0, 7, 12, 19, 24, -5 }, { 0, 4, 7, 12, 16, 19 },
                                            { 0, 3, 7, 12, 15, 19 }, { 0, 5, 7, 12, 17, 19 }, { 0, 2, 4, 7, 9, 12 } };
    const int c = std::clamp (chord, 0, kNumChords - 1);
    for (int i = 0; i < 6; ++i) out[i] = tab[c][i];
    return 6;
}

// ------------------------------------------------------------------ shapes
struct ShapeData
{
    int n = 0;
    float ratio[32] {}, amp[32] {};
};

inline void freeBarModes (ShapeData& s, int count)
{
    s.n = std::min (count, 32);
    const float b1 = 4.7300408f;
    for (int k = 0; k < s.n; ++k)
    {
        const float b = k == 0 ? b1 : (k == 1 ? 7.8532046f : (k == 2 ? 10.9956078f : (2.0f * (float) k + 3.0f) * kPi * 0.5f));
        s.ratio[k] = (b / b1) * (b / b1);
        s.amp[k] = 1.0f / std::sqrt ((float) k + 1.0f);
    }
}

inline void shapeModes (int shape, ShapeData& s)
{
    s.n = 0;
    auto add = [&s] (float r, float a) { if (s.n < 32) { s.ratio[s.n] = r; s.amp[s.n] = a; ++s.n; } };
    switch (shape)
    {
        case kShapeBowl: // n(n^2-1)/sqrt(n^2+1), each mode a close doublet (beating, like a singing bowl)
        {
            const float r2 = 2.0f * 3.0f / std::sqrt (5.0f);
            for (int n = 2; n < 18 && s.n < 32; ++n)
            {
                const float nn = (float) n;
                const float r = nn * (nn * nn - 1.0f) / std::sqrt (nn * nn + 1.0f) / r2;
                const float a = 1.0f / (nn - 1.0f);
                add (r * 0.9985f, a); add (r * 1.0015f, a * 0.8f);
            }
            break;
        }
        case kShapeBell: // church bell partials relative to the prime
        {
            static const float b[] = { 0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f, 4.166f, 5.433f, 6.796f,
                                       8.215f, 9.668f, 11.15f, 12.66f, 14.2f };
            static const float a[] = { 0.7f, 1.0f, 0.8f, 0.5f, 0.9f, 0.5f, 0.45f, 0.35f, 0.3f, 0.25f, 0.2f, 0.16f, 0.13f, 0.1f, 0.08f, 0.07f };
            for (int k = 0; k < 16; ++k) { add (b[k] * 0.9993f, a[k]); add (b[k] * 1.0011f, a[k] * 0.6f); }
            break;
        }
        case kShapeMembrane: // circular membrane (Bessel zeros / j01)
        {
            static const float m[] = { 1.0f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f, 3.6f, 3.652f, 4.06f, 4.154f,
                                       4.23f, 4.601f, 4.832f, 4.903f, 5.131f, 5.412f, 5.54f, 5.652f, 5.982f, 6.064f, 6.164f, 6.208f };
            for (int k = 0; k < 24; ++k) add (m[k], 1.0f / std::sqrt ((float) k + 1.0f));
            break;
        }
        case kShapeTube:
            for (int k = 1; k <= 32; ++k) add ((float) k, 1.0f / (float) k);
            break;
        case kShapePlate:
        default: // simply supported rectangular plate, aspect 1.37
        {
            struct M { float r; int m, n; };
            M list[64];
            int c = 0;
            const float a = 1.37f;
            for (int mm = 1; mm <= 8; ++mm)
                for (int nn = 1; nn <= 8; ++nn) list[c++] = { (float) (mm * mm) + (float) (nn * nn) * a * a, mm, nn };
            std::sort (list, list + c, [] (const M& x, const M& y) { return x.r < y.r; });
            for (int k = 0; k < 32; ++k) add (list[k].r / list[0].r, 1.0f / std::sqrt ((float) k + 1.0f));
            break;
        }
    }
}

// position weight of mode k (ratio r) at position x in 0..1 for each family
inline float positionWeight (int family, int k, float r, float x)
{
    x = clampf (x, 0.02f, 0.98f);
    switch (family)
    {
        case 0: return std::cos (((float) k + 1.5f) * kPi * x * 0.5f);              // free bar (ends are antinodes), x = edge..centre
        case 1: return std::sin (kPi * std::sqrt (r) * (0.15f + 0.85f * x) * 0.5f + 0.4f * (float) k); // plate-like
        case 2: return std::cos ((float) (k / 2 + 2) * kPi * x * 0.5f);             // bowl / bell: angle around the rim
        case 3: return std::cos (r * kPi * x * 0.8f);                               // membrane: radius
        case 4: default: return std::sin ((float) (k + 1) * kPi * (0.05f + 0.45f * x)); // tube / string-like
    }
}

inline int shapeFamily (int shape)
{
    switch (shape) { case kShapeBowl: case kShapeBell: return 2; case kShapeMembrane: return 3; case kShapeTube: return 4; default: return 1; }
}

// ------------------------------------------------------------------ modal object
struct ModalObject
{
    static constexpr int kMax = 32;
    int n = 0, family = 1;
    bool learnedObj = false; // a sample's own partials: no position pattern
    Mode m[kMax];
    float ratio[kMax] {}, amp[kMax] {}, t60mul[kMax] {}, hitW[kMax] {}, micL[kMax] {}, micR[kMax] {};
    bool active[kMax] {};
    float f0 = 100.0f, decayS = 2.0f, velScale = 1.0f;

    void reset() { for (auto& x : m) x.reset(); }
    void setShape (const ShapeData& s, int fam)
    {
        n = s.n; family = fam; learnedObj = false;
        for (int k = 0; k < n; ++k) { ratio[k] = s.ratio[k]; amp[k] = s.amp[k]; t60mul[k] = 1.0f; }
    }
    void setLearned (const LearnedModes& lm, float refHz)
    {
        n = std::min ((int) lm.hz.size(), kMax); family = 4; learnedObj = true;
        for (int k = 0; k < n; ++k)
        {
            ratio[k] = lm.hz[(size_t) k] / std::max (refHz, 1.0f);
            amp[k] = lm.amp[(size_t) k];
            t60mul[k] = lm.t60[(size_t) k] / 3.0f; // the Decay knob at 3 s plays the recording's own decays
        }
    }
    void setPositions (float hit, float mic)
    {
        for (int k = 0; k < n; ++k)
        {
            hitW[k] = learnedObj ? 1.0f : positionWeight (family, k, ratio[k], hit);
            const float l = positionWeight (family, k, ratio[k], mic), r = positionWeight (family, k, ratio[k], clampf (mic + 0.17f, 0.0f, 1.0f));
            micL[k] = 0.35f + 0.65f * std::fabs (l);
            micR[k] = 0.35f + 0.65f * std::fabs (r);
        }
    }
    // material: 0 wood (highs die fast) .. 1 metal/glass (everything rings); tone: brightness tilt
    void tune (float hz, float decay, float material, float tone, float sr, float release = -1.0f)
    {
        f0 = hz; decayS = decay; velScale = sr / (kTwoPi * std::max (hz, 1.0f));
        const float kMat = 1.6f * (1.0f - clampf (material, 0.0f, 1.0f)) + 0.12f;
        const float tilt = (clampf (tone, 0.0f, 1.0f) - 0.5f) * 2.0f;
        // Tone tilts the balance of partials but keeps the total energy, so it never gets louder
        double e0 = 0.0, e1 = 0.0;
        for (int k = 0; k < n; ++k)
        {
            const float f = hz * ratio[k];
            active[k] = f > 20.0f && f < 0.45f * sr;
            if (! active[k]) continue;
            const float r = std::max (ratio[k], 0.05f), a1 = amp[k] * std::pow (r, 0.5f * tilt);
            e0 += (double) amp[k] * amp[k]; e1 += (double) a1 * a1;
        }
        const float norm = e1 > 1e-12 ? (float) std::sqrt (e0 / e1) : 1.0f;
        for (int k = 0; k < n; ++k)
        {
            if (! active[k]) continue;
            const float r = std::max (ratio[k], 0.05f);
            float t = decay * t60mul[k] * std::pow (r, -kMat);
            if (release > 0.0f) t = std::min (t, release);
            m[k].set (hz * ratio[k], std::max (t, 0.01f), sr, amp[k] * std::pow (r, 0.5f * tilt) * norm);
        }
    }
    void tick (float fi, float fc, float& L, float& R)
    {
        for (int k = 0; k < n; ++k)
        {
            if (! active[k]) continue;
            float y = m[k].tick (fi * hitW[k], fc * hitW[k]);
            if (std::fabs (y) > 8.0f) { m[k].y1 *= 0.5f; m[k].y2 *= 0.5f; y *= 0.5f; } // safety: no mode can run away
            L += y * micL[k];
            R += y * micR[k];
        }
    }
    float velocityAtHit() const
    {
        float v = 0.0f;
        for (int k = 0; k < n; ++k) if (active[k]) v += (m[k].y1 - m[k].y2) * hitW[k];
        return v * velScale; // in amplitude units at f0, so it can be compared with the bow's speed
    }
    float displacement() const
    {
        float d = 0.0f;
        for (int k = 0; k < std::min (n, 4); ++k) if (active[k]) d += m[k].y1;
        return d;
    }
};

// ------------------------------------------------------------------ string (two segments around the hit/bow point)
struct GString
{
    Delay neck, bridge;
    FirstOrderAllpass d1, d2;
    float Ln = 50, Lb = 10, s = 0.3f, g = 0.99f, prevB = 0.0f, energy = 0.0f, slowEnergy = 0.0f, glide = 0.0f, t60 = 3.0f, hz = 100.0f;

    void alloc (int maxLen) { neck.alloc (maxLen + 8); bridge.alloc (maxLen + 8); }
    void reset() { neck.clear(); bridge.clear(); d1.reset(); d2.reset(); prevB = 0.0f; energy = 0.0f; slowEnergy = 0.0f; }
    void tune (float f, float sr, float decay, float bright, float stiffness, float pos, float glideAmt)
    {
        hz = clampf (f, 20.0f, sr * 0.2f);
        const float L = sr / hz;
        s = clampf (0.5f - 0.45f * bright, 0.04f, 0.5f);
        float a = -0.85f * clampf (stiffness, 0.0f, 1.0f);
        if (L < 60.0f) a *= clampf ((L - 12.0f) / 48.0f, 0.0f, 1.0f); // short high strings: less dispersion room
        d1.a = d2.a = a;
        const float dd = 2.0f * (1.0f - a) / (1.0f + a);
        const float total = std::max (L - s - dd, 6.0f);
        const float beta = clampf (0.04f + 0.42f * clampf (pos, 0.0f, 1.0f), 0.04f, 0.46f);
        Lb = std::max (2.5f, beta * total);
        Ln = std::max (2.5f, total - Lb);
        glide = glideAmt;
        setDecay (decay);
    }
    void setDecay (float t) { t60 = std::max (t, 0.02f); g = std::pow (10.0f, -3.0f / (t60 * hz)); }

    float lastF = 0.0f; // the wave arriving at the bridge after losses (summed across strings for coupling)
    float peekBridge() // call before tick: this sample's bridge wave, for the shared bridge sum
    {
        const float fac = 1.0f + glide * std::min (std::max (0.0f, energy - slowEnergy) * 30.0f, 1.0f) * 0.06f;
        const float bOut = readCubic (bridge, Lb / fac - 1.0f);
        float f = (1.0f - s) * bOut + s * prevB;
        return d2.peek (d1.peek (f)) * g;
    }
    // inject: velocity added at the hit point; bowVel/slope > 0: bow friction at that point;
    // coupleIn: the shared bridge's motion (h x sum of every string's bridge wave): passive, so it only takes energy
    float tick (float inject, float coupleIn, float bowVel, float slope, float& atPoint)
    {
        // tension glide: a sudden surge of energy (a hard hit) bends sharp, then glides down as it decays;
        // steady playing (a held bow) settles back to pitch because the slow baseline catches up
        const float surge = std::max (0.0f, energy - slowEnergy);
        const float fac = 1.0f + glide * std::min (surge * 30.0f, 1.0f) * 0.06f;
        const float bOut = readCubic (bridge, Lb / fac - 1.0f); // read before write: d-1 gives a delay of d
        const float nOut = readCubic (neck, Ln / fac - 1.0f);
        float f = (1.0f - s) * bOut + s * prevB;
        prevB = bOut;
        f = d2.tick (d1.tick (f)) * g;
        lastF = f;
        const float bridgeRefl = -f + coupleIn;
        const float nutRefl = -nOut;
        const float sv = bridgeRefl + nutRefl;
        float nv = inject;
        if (slope > 0.0f)
        {
            const float dv = bowVel - sv;
            float t = std::fabs (dv * slope) + 0.75f;
            t = t * t; t = t * t;
            nv += dv * clampf (1.0f / t, 0.01f, 0.98f);
        }
        float wn = bridgeRefl + nv, wb = nutRefl + nv;
        if (std::fabs (wn) > 3.0f) wn = 3.0f * std::tanh (wn / 3.0f);
        if (std::fabs (wb) > 3.0f) wb = 3.0f * std::tanh (wb / 3.0f);
        neck.write (wn);
        bridge.write (wb);
        energy += (sv * sv - energy) * 0.0007f;
        slowEnergy += (energy - slowEnergy) * 0.00006f;
        atPoint = sv;
        return bOut;
    }
};

// ------------------------------------------------------------------ the shared box (bamboo body + panels)
struct Box
{
    static constexpr int K = 40;
    Mode m[K];
    float wL[K] {}, wR[K] {}, wIn[K] {}, hz[K] {};
    float last = 0.0f, disp = 0.0f, peak = 0.0f;
    OnePole buzzHp;

    void prepare (float sr)
    {
        Rng r; r.seed (0xB0B0u);
        for (int k = 0; k < K; ++k)
        {
            hz[k] = 85.0f * std::exp ((float) k * std::log (64.0f) / (float) (K - 1)) * (0.9f + 0.2f * r.next());
            const float t = 0.7f * std::pow (hz[k] / 85.0f, -0.55f); // wood: short, highs shorter
            m[k].set (std::min (hz[k], sr * 0.45f), t, sr, 1.0f / std::sqrt ((float) k + 1.0f));
            wIn[k] = 0.4f + 0.6f * r.next();
        }
        buzzHp.setHz (500.0f, sr);
        setMic (0.3f);
    }
    void reset() { for (auto& x : m) x.reset(); last = disp = peak = 0.0f; buzzHp.reset(); }
    void setMic (float mic)
    {
        for (int k = 0; k < K; ++k)
        {
            wL[k] = 0.3f + 0.7f * std::fabs (std::sin (((float) k * 1.37f + 1.0f) * kPi * (0.1f + 0.8f * mic)));
            wR[k] = 0.3f + 0.7f * std::fabs (std::sin (((float) k * 1.37f + 1.0f) * kPi * (0.27f + 0.8f * mic)));
        }
    }
    void tick (float in, float rattle, float& L, float& R)
    {
        float l = 0.0f, r = 0.0f, d = 0.0f;
        for (int k = 0; k < K; ++k)
        {
            const float y = m[k].tick (0.0f, in * wIn[k]);
            l += y * wL[k]; r += y * wR[k];
            if (k < 6) d += y;
        }
        disp = d;
        // rattle: a loose panel buzzing against the box when it swings past a gap
        if (rattle > 0.0f)
        {
            peak = std::max (std::fabs (d), peak * 0.99995f);
            const float gap = peak * (1.0f - 0.85f * rattle);
            const float over = std::fabs (d) - gap;
            const float buzz = buzzHp.hp (over > 0.0f ? (d > 0.0f ? over : -over) : 0.0f) * 3.0f * rattle;
            l += buzz; r += buzz;
        }
        last = finiteOr0 (0.5f * (l + r));
        L = l; R = r;
    }
};

// ------------------------------------------------------------------ voice
struct GVoice
{
    static constexpr int kChirpAp = 24;
    bool active = false, gate = false;
    int note = 60, excite = kPluck;
    float vel = 1.0f, hz = 261.6f, pan = 0.0f;
    uint64_t age = 0;
    Envelope env;
    Rng rng;
    // mallet
    bool contact = false;
    float mx = 0.0f, mv = 0.0f, mk = 1.0f, mp = 2.5f, mdamp = 0.0f, mgain = 1.0f;
    float clickG = 1.0f; // per-voice click limiter gain
    // pluck burst
    int burst = 0, burstLen = 1;
    OnePole exLp, noiseLp;
    // wind
    Svf windBp;
    float gustVal = 0.0f, gustTarget = 0.0f;
    int gustCount = 0;
    // objects
    GString str[2];
    ModalObject bar, plate, learned;
    Delay chirp;
    FirstOrderAllpass chirpAp[kChirpAp];
    OnePole chirpLp;
    float wobPh = 0.0f, wobHz = 5.0f, wobEnv = 0.0f, barPeak = 0.0f;
    OnePole rattleHp;
    // sample
    double spos = 0.0, sstep = 1.0;
    bool sPlaying = false;
    float quiet = 0.0f;
    float trim[4] = { 1, 1, 1, 1 }; // strings, bars, plates, learned
    float pluckNorm = 1.0f;

    void alloc (float sr)
    {
        const int maxLen = (int) (sr / 20.0f) + 16;
        str[0].alloc (maxLen); str[1].alloc (maxLen);
        chirp.alloc ((int) (sr * 0.06f));
    }
    void reset()
    {
        str[0].reset(); str[1].reset(); bar.reset(); plate.reset(); learned.reset(); clickG = 1.0f;
        chirp.clear(); for (auto& a : chirpAp) a.reset();
        chirpLp.reset(); exLp.reset(); noiseLp.reset(); windBp.reset();
        active = false; gate = false; contact = false; env.level = 0.0f; env.gate = false;
        wobEnv = 0.0f; barPeak = 0.0f; rattleHp.reset(); quiet = 0.0f; sPlaying = false;
    }
};

// ------------------------------------------------------------------ the engine
class Garden
{
public:
    static constexpr int kVoices = 8;

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        clickRel = 1.0f - std::exp (-1.0f / (0.03f * sr));
        for (int i = 0; i < kVoices; ++i)
        {
            voices[i].alloc (sr);
            voices[i].reset();
            voices[i].rng.seed (0x51u + (uint32_t) i * 104729u);
            freeBarModes (barShape, 16);
        }
        box.prepare (sr);
        for (auto& w : sym) w.alloc ((int) (sr / 20.0f) + 16);
        symDirty = true;
    }
    void setSample (std::shared_ptr<const SampleData> s) { sample = std::move (s); }
    void kill() { for (auto& v : voices) v.reset(); box.reset(); for (auto& w : sym) w.reset(); }
    int activeVoices() const { int c = 0; for (auto& v : voices) c += v.active ? 1 : 0; return c; }

    void noteOn (int note, float velocity, const PanelParams& p, const GardenParams& g)
    {
        GVoice* v = nullptr;
        for (auto& c : voices) if (c.active && c.note == note) { v = &c; break; }
        if (! v) for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (! v) { v = &voices[0]; for (auto& c : voices) if (c.age < v->age) v = &c; }
        const bool was = v->active;
        if (! was) v->reset();
        v->active = true; v->gate = true; v->note = note;
        v->vel = clampf (velocity, 0.0f, 1.0f);
        v->hz = 440.0f * std::pow (2.0f, ((float) note - 69.0f) / 12.0f);
        v->age = ++ageCounter;
        v->excite = p.excite;
        v->pan = clampf (((float) note - 60.0f) / 36.0f, -0.6f, 0.6f);
        v->env.gate = true;
        if (! was) v->env.level = 0.0f;
        v->env.set (p.attack, p.release, sr);
        v->quiet = 0.0f;
        {
            const int ex = std::clamp (p.excite, 0, 3);
            const float oct = ((float) note - 60.0f) / 12.0f;
            for (int o = 0; o < 4; ++o) v->trim[o] = dbToGain (trimDb[o][ex] + slopeDb[o][ex] * oct);
        }
        tuneVoice (*v, p, g, false);

        // exciter start
        const float hard = clampf (p.hardness, 0.0f, 1.0f);
        if (p.excite == kStrike) startMallet (*v, g.mallet, hard);
        v->burst = 0;
        v->burstLen = p.excite == kPluck ? std::max (6, (int) (sr * (0.004f - 0.003f * hard))) : 0;
        {
            const float fc = expMap (hard, 1200.0f, 15000.0f) * (0.55f + 0.45f * v->vel);
            v->exLp.setHz (fc, sr);
            v->pluckNorm = std::sqrt (2500.0f / fc); // hardness changes brightness, not loudness
        }
        v->noiseLp.setHz (4000.0f, sr);
        v->wobPh = v->rng.next(); v->wobHz = 3.5f + 3.0f * v->rng.next(); v->wobEnv = 1.0f;
        if (sample && sample->length() > 16 && g.smpMode != kSmpObject)
        {
            v->spos = 0.0; v->sstep = sampleSemis (note, p, true); v->sPlaying = true;
        }
        else v->sPlaying = false;
    }
    void noteOff (int note, const PanelParams& p, const GardenParams& g)
    {
        for (auto& v : voices)
            if (v.active && v.note == note && v.gate)
            {
                v.gate = false; v.env.gate = false;
                tuneVoice (v, p, g, true); // dampers: everything dies within the Release time
            }
    }
    void allNotesOff (const PanelParams& p, const GardenParams& g) { for (auto& v : voices) if (v.active) noteOff (v.note, p, g); }

    // adds the garden into L/R
    void render (float* outL, float* outR, int n, const PanelParams& p, const GardenParams& g)
    {
        const bool retune = changed (p.decay, last.decay) || changed (p.material, last.material) || changed (p.hardness, last.hardness)
                            || changed (g.hitPos, lastG.hitPos) || changed (g.micPos, lastG.micPos) || changed (g.stiffness, lastG.stiffness)
                            || changed (g.glide, lastG.glide) || changed (g.tone, lastG.tone) || g.shape != lastG.shape
                            || changed (p.sampleTune, last.sampleTune) || p.sampleMatch != last.sampleMatch || g.smpMode != lastG.smpMode;
        if (retune) for (auto& v : voices) if (v.active) tuneVoice (v, p, g, ! v.gate);
        if (changed (g.micPos, lastG.micPos)) box.setMic (g.micPos);
        if (symDirty || g.symKey != lastG.symKey || g.symChord != lastG.symChord) tuneSym (g);
        last = p; lastG = g;

        const SampleData* smp = sample.get();
        const float gStr = p.strings * p.strings, gSpr = p.springs * p.springs, gPla = p.plates * p.plates, gSmp = p.sample * p.sample;
        const bool objectMode = smp != nullptr && g.smpMode != kSmpPlay && ! smp->modes.empty();
        const bool playMode = g.smpMode != kSmpObject;
        const float boxAmt = g.box * g.box, symAmt = g.sympathy * g.sympathy;
        const float slope = 5.0f - 4.0f * clampf (g.pressure, 0.0f, 1.0f);
        const float wobDecay = std::exp (-1.0f / (1.2f * sr));
        float maxE = 0.0f;
        for (auto& v : voices) if (v.active) { v.env.set (p.attack, p.release, sr); }

        const float h = 0.02f * clampf (g.coupling, 0.0f, 1.0f); // shared bridge admittance (16 strings x h stays well below 2)
        for (int i = 0; i < n; ++i)
        {
            float bridgeSum = 0.0f;
            if (gStr > 0.0f && h > 0.0f)
                for (auto& v : voices) if (v.active) bridgeSum += v.str[0].peekBridge() + v.str[1].peekBridge();
            const float coupleIn = h * bridgeSum;
            float boxIn = 0.0f, L = 0.0f, R = 0.0f;
            for (auto& v : voices)
            {
                if (! v.active) continue;
                const float e = v.env.tick();
                // ---- exciter
                float inj = 0.0f, cont = 0.0f, bowVel = 0.0f;
                bool bowing = false;
                if (v.excite == kStrike && v.contact) inj = malletStep (v);
                else if (v.excite == kPluck && v.burst < v.burstLen)
                {
                    const float t = (float) v.burst / (float) v.burstLen;
                    inj = v.exLp.lp (v.rng.bi() * (1.0f - t)) * v.vel * 0.8f * v.pluckNorm;
                    ++v.burst;
                }
                else if (v.excite == kBow && v.gate)
                {
                    bowing = true;
                    bowVel = (0.03f + 0.2f * v.vel) * e * std::min (1.0f, v.vel * 2.5f); // soft notes are quiet too
                    cont = 0.2f * v.noiseLp.lp (v.rng.bi()) * bowVel; // rosin noise, as loud as the bow is fast
                }
                else if (v.excite == kWind)
                {
                    if (--v.gustCount <= 0) { v.gustCount = (int) (sr * (0.25f + 0.5f * v.rng.next())); v.gustTarget = v.rng.bi() * g.gust; }
                    v.gustVal += (v.gustTarget - v.gustVal) * (3.0f / sr);
                    if ((i & 31) == 0)
                    {
                        // vortex shedding frequency: the wires sing the harmonic nearest to it (aeolian harp)
                        const float fs = v.hz * std::pow (2.0f, 0.3f + 4.2f * clampf (g.wind, 0.0f, 1.0f) + 1.2f * v.gustVal);
                        v.windBp.set (std::min (fs, sr * 0.4f), 7.0f, sr);
                    }
                    const float speed = (0.35f + 0.65f * g.wind) * (1.0f + 0.6f * v.gustVal);
                    cont = v.windBp.bandpass (v.rng.bi()) * e * v.vel * speed * speed * 2.2f;
                }
                // ---- sample (Panel IV)
                float sl = 0.0f, srr = 0.0f;
                if (v.sPlaying && smp && playMode) playSample (v, *smp, p, sl, srr);
                if (p.sampleExcite) { const float sm = 0.5f * (sl + srr); inj += 0.35f * sm; }

                float vl = 0.0f, vr = 0.0f, mono = 0.0f;
                // ---- strings: two polarisations, bowed or struck at the hit point
                if (gStr > 0.0f)
                {
                    float at0 = 0.0f, at1 = 0.0f;
                    const float bowSlope = bowing ? slope : 0.0f;
                    const float b0 = v.str[0].tick (inj + cont * 0.6f, coupleIn, bowVel, bowSlope, at0);
                    const float b1 = v.str[1].tick ((inj + cont * 0.6f) * 0.85f, coupleIn, bowVel * 0.97f, bowSlope, at1);
                    const float m = clampf (g.micPos, 0.0f, 1.0f);
                    const float s0 = (1.0f - m) * b0 + m * 0.5f * at0, s1 = (1.0f - m) * b1 + m * 0.5f * at1;
                    const float sv = gStr * v.trim[0];
                    vl += sv * (0.75f * s0 + 0.25f * s1); vr += sv * (0.25f * s0 + 0.75f * s1);
                    mono += gStr * (b0 + b1) * 0.5f;
                }
                // ---- bars on springs
                if (gSpr > 0.0f)
                {
                    float force = cont;
                    if (bowing) force += modalBow (v.bar.velocityAtHit(), bowVel, slope) * 0.6f;
                    float bl = 0.0f, br = 0.0f;
                    v.bar.tick (inj, force, bl, br);
                    const float buzz = barRattleStep (v, g.rattle); // loose bar slapping its mount
                    bl += buzz; br += buzz;
                    const float bm = 0.5f * (bl + br);
                    // spring: dispersive chirp driven by the bar, plus the bar swinging toward/away from the mic
                    const float ch = chirpStep (v, bm * g.boing);
                    v.wobEnv *= wobDecay;
                    v.wobPh += v.wobHz / sr; if (v.wobPh > 1.0f) v.wobPh -= 1.0f;
                    const float wob = 1.0f + 0.6f * g.wobble * v.wobEnv * std::sin (kTwoPi * v.wobPh);
                    const float sv = gSpr * v.trim[1];
                    vl += sv * (bl * wob + ch * 1.6f * g.boing); vr += sv * (br * (2.0f - wob) + ch * 1.4f * g.boing);
                    mono += gSpr * bm;
                }
                // ---- plates (shape: plate, bowl, bell, membrane, tube)
                if (gPla > 0.0f)
                {
                    float force = cont;
                    if (bowing) force += modalBow (v.plate.velocityAtHit(), bowVel, slope) * 0.6f;
                    float pl = 0.0f, pr = 0.0f;
                    v.plate.tick (inj, force, pl, pr);
                    const float sv = gPla * v.trim[2];
                    vl += sv * pl; vr += sv * pr;
                    mono += gPla * 0.5f * (pl + pr);
                }
                // ---- Panel IV as an object (the sample's own partials)
                if (objectMode)
                {
                    float force = cont;
                    if (bowing) force += modalBow (v.learned.velocityAtHit(), bowVel, slope) * 0.6f;
                    float ll = 0.0f, lr = 0.0f;
                    v.learned.tick (inj, force, ll, lr);
                    const float sv = std::max (gSmp, 0.05f) * v.trim[3];
                    vl += sv * ll; vr += sv * lr;
                    mono += sv * 0.5f * (ll + lr);
                }
                vl += gSmp * sl; vr += gSmp * srr;
                const float pl = 1.0f - std::max (0.0f, v.pan), pr = 1.0f + std::min (0.0f, v.pan);
                if (! std::isfinite (vl) || ! std::isfinite (vr)) { v.reset(); continue; }
                // click limiter: a hard mallet on a bright string is a few-sample spike (crest ~25 dB). Hold each voice's
                // peaks at -6 dBFS with an instant attack and a 30 ms release; sustained tone sits far below and is untouched.
                {
                    const float pkv = std::max (std::fabs (vl), std::fabs (vr));
                    const float gt = pkv > 0.5f ? 0.5f / pkv : 1.0f;
                    if (gt < v.clickG) v.clickG = gt; else v.clickG += (1.0f - v.clickG) * clickRel;
                    vl *= v.clickG; vr *= v.clickG;
                }
                L += vl * pl; R += vr * pr;
                boxIn += mono;
                const float a = std::fabs (vl) + std::fabs (vr);
                if (a > 1.0e-4f) v.quiet = 0.0f; else v.quiet += 1.0f / sr;
                maxE = std::max (maxE, a);
            }
            // ---- the shared box and the sympathetic strings
            float bl = 0.0f, br = 0.0f;
            box.tick (boxIn * 0.12f * (0.15f + 0.85f * g.box), g.rattle, bl, br);
            bl = 1.2f * std::tanh (bl / 1.2f); br = 1.2f * std::tanh (br / 1.2f); // a wooden box can only ring so loud
            L += bl * boxAmt * 0.9f; R += br * boxAmt * 0.9f;
            if (symAmt > 0.0f || symRinging)
            {
                const float drive = (0.5f * (bl + br) + boxIn * 0.3f) * symAmt * 0.5f;
                float sL = 0.0f, sR = 0.0f;
                for (int k = 0; k < 6; ++k)
                {
                    const float y = sym[k].tick (0.0f, drive);
                    if (k & 1) sR += y; else sL += y;
                }
                L += (sL + 0.3f * sR) * symAmt * 0.35f; R += (sR + 0.3f * sL) * symAmt * 0.35f;
                symRinging = std::fabs (sL) + std::fabs (sR) > 1.0e-6f;
            }
            if (! std::isfinite (L) || ! std::isfinite (R)) { kill(); L = R = 0.0f; }
            outL[i] += L; outR[i] += R;
        }
        // free finished voices
        for (auto& v : voices)
        {
            if (! v.active) continue;
            const bool held = v.gate && (v.excite == kBow || v.excite == kWind);
            if (! held && v.quiet > 0.3f && ! v.contact && v.burst >= v.burstLen && ! v.sPlaying) v.reset();
            else if (! v.gate && v.quiet > 0.3f) v.reset();
        }
    }

    // level trims (dB at C5, dB per octave) per object and excite mode (Pluck, Strike, Bow, Wind),
    // measured with tools/garden levels so every combination plays near the same loudness
    float trimDb[4][4] = { { 19.5f, 27.0f, -4.7f, -12.3f },   // strings
                           { -9.0f, -10.6f, 16.4f, -4.9f },   // bars
                           { -12.6f, -9.4f, 5.3f, -18.8f },   // plates
                           { -10.7f, -12.5f, 9.7f, -11.6f } }; // learned (garden learned: three kinds of sample, mean of each)
    float malletTrimDb[4][3] = { { 5.4f, 0.0f, 0.6f }, { 15.7f, 6.5f, 4.8f }, { -4.1f, -3.6f, -1.1f }, { -7.8f, -5.2f, -2.1f } };
    float slopeDb[4][4] = { { -2.0f, -3.1f, 0.2f, -2.6f }, { -0.3f, 1.9f, 3.9f, 0.3f }, { 0.2f, 2.0f, 2.6f, 0.7f }, { 0.2f, 2.0f, 2.6f, 0.7f } };

private:
    double sampleSemis (int note, const PanelParams& p, bool asStep) const
    {
        double semis = (double) note - 60.0 + (double) clampf (p.sampleTune, -24.0f, 24.0f);
        if (sample && p.sampleMatch) semis -= (double) sample->pitch.offsetFromC();
        const double ratio = std::pow (2.0, semis / 12.0);
        return asStep && sample ? ratio * sample->sampleRate / (double) sr : ratio;
    }

    void playSample (GVoice& v, const SampleData& smp, const PanelParams& p, float& sl, float& srr)
    {
        const size_t len = smp.length();
        if (v.spos >= (double) (len - 2))
        {
            if (p.sampleLoop) v.spos = std::fmod (v.spos, (double) (len - 2));
            else { v.sPlaying = false; return; }
        }
        const size_t i0 = std::min ((size_t) v.spos, len - 2);
        const float fr = (float) (v.spos - (double) i0);
        const float* Ld = smp.l.data();
        const float* Rd = smp.r.empty() ? Ld : smp.r.data();
        sl = (Ld[i0] + (Ld[i0 + 1] - Ld[i0]) * fr) * v.vel;
        srr = (Rd[i0] + (Rd[i0 + 1] - Rd[i0]) * fr) * v.vel;
        v.spos += v.sstep;
    }

    void startMallet (GVoice& v, int type, float hard)
    {
        // contact law F = k x^p (Hertz 3/2 for hard, ~2.5-3 for felt); contact time sets brightness
        static const float pexp[kNumMallets] = { 2.8f, 2.0f, 1.5f, 1.5f };
        static const float tms[kNumMallets] = { 2.2f, 3.5f, 0.8f, 0.35f };  // contact time at full speed (ms)
        static const float damp[kNumMallets] = { 0.2f, 1.5f, 0.05f, 0.0f };
        const int t = std::clamp (type, 0, kNumMallets - 1);
        // high notes get a quicker contact, like the harder mallets players use up there
        const float h = clampf (hard, 0.0f, 1.0f);
        const float T = std::max (0.00015f, tms[t] * 0.001f * std::pow (2.2f, 1.0f - 2.0f * h) * clampf (std::pow (v.hz / 261.6f, -0.5f), 0.35f, 2.5f));
        // level per mallet and hardness (dB at hardness 0, .5, 1; garden mallet), so harder is a little louder
        // and brighter rather than 30 dB louder; interpolated through the three points
        const float* c = malletTrimDb[t];
        const float a = c[0], b = c[1], d = c[2];
        const float dB = a * (1 - 2 * h) * (1 - h) + b * 4 * h * (1 - h) + d * h * (2 * h - 1);
        v.mgain = std::pow (10.0f, dB / 20.0f);
        v.mp = pexp[t];
        v.mk = std::pow (3.0f / T, v.mp + 1.0f); // unit mass, unit speed: contact time ~ 3 (m/k)^(1/(p+1))
        v.mdamp = damp[t];
        v.mx = 0.0f;
        v.mv = 0.08f + 0.92f * v.vel; // hammer speed: soft touches are slower, so longer contact and darker
        v.mgain *= (0.01f + 0.99f * v.vel) / v.mv; // ...but the softest touches can be near silent
        v.contact = true;
    }
    float malletStep (GVoice& v)
    {
        const int sub = 4;
        const float dt = 1.0f / (sr * (float) sub);
        float fsum = 0.0f;
        for (int s = 0; s < sub; ++s)
        {
            const float x = std::max (v.mx, 0.0f);
            float F = v.mk * std::pow (x, v.mp) * (1.0f + v.mdamp * v.mv);
            if (F < 0.0f) F = 0.0f;
            v.mv -= F * dt;
            v.mx += v.mv * dt;
            fsum += F;
            if (v.mx < 0.0f && v.mv < 0.0f) { v.contact = false; break; }
        }
        return fsum / ((float) sub * sr) * 1.4f * v.mgain; // force integrated over the sample (total impulse ~ 2 x speed)
    }

    float modalBow (float vObj, float bowVel, float slope) const
    {
        const float dv = bowVel - vObj;
        float t = std::fabs (dv * slope) + 0.75f;
        t = t * t; t = t * t;
        const float lim = 1.5f * bowVel; // friction can't push harder than the bow drives (no floor: a soft bow stays soft)
        return clampf (dv * clampf (1.0f / t, 0.01f, 0.98f), -lim, lim);
    }

    // rattle: the bar slaps its mount when it swings past a gap (set from its own recent peak);
    // heard as a buzz that follows the motion, never fed back, so it can't run away
    float barRattleStep (GVoice& v, float rattle)
    {
        if (rattle <= 0.0f) return 0.0f;
        const float d = v.bar.displacement();
        v.barPeak = std::max (std::fabs (d), v.barPeak * 0.99995f);
        const float gap = v.barPeak * (1.0f - 0.85f * rattle);
        const float over = std::fabs (d) - gap;
        const float ex = over > 0.0f ? (d > 0.0f ? over : -over) : 0.0f;
        return v.rattleHp.hp (ex) * 4.0f * rattle;
    }

    float chirpStep (GVoice& v, float in)
    {
        const float y = v.chirp.tap ((int) (sr * 0.031f));
        float u = y;
        for (auto& a : v.chirpAp) u = a.tick (u);
        u = v.chirpLp.lp (u) * 0.72f + in;
        if (std::fabs (u) > 2.0f) u = 2.0f * std::tanh (u * 0.5f);
        v.chirp.write (u);
        return y;
    }

    void tuneVoice (GVoice& v, const PanelParams& p, const GardenParams& g, bool released)
    {
        const float decay = clampf (p.decay, 0.1f, 20.0f);
        const float rel = released ? clampf (p.release, 0.01f, 10.0f) : -1.0f;
        const float bright = clampf (0.3f + 0.5f * p.hardness + 0.4f * (g.tone - 0.5f), 0.0f, 1.0f);
        const float strDecay = rel > 0.0f ? std::min (decay, rel) : decay;
        v.str[0].tune (v.hz, sr, strDecay, bright, g.stiffness, g.hitPos, g.glide);
        v.str[1].tune (v.hz * 1.0012f, sr, strDecay * 0.8f, bright, g.stiffness, g.hitPos * 0.9f + 0.05f, g.glide);
        v.bar.setShape (barShape, 0);
        v.bar.setPositions (g.hitPos, g.micPos);
        v.bar.tune (v.hz, decay * 1.2f, 0.35f + 0.65f * p.material, g.tone, sr, rel);
        ShapeData ps;
        shapeModes (g.shape, ps);
        v.plate.setShape (ps, shapeFamily (g.shape));
        v.plate.setPositions (g.hitPos, g.micPos);
        const float plateHz = g.shape == kShapeBell ? v.hz * 0.5f : v.hz;
        v.plate.tune (plateHz, decay, p.material, g.tone, sr, rel);
        for (int k = 0; k < GVoice::kChirpAp; ++k) v.chirpAp[k].a = 0.62f;
        v.chirpLp.setHz (4500.0f, sr);
        v.rattleHp.setHz (700.0f, sr);
        if (sample && ! sample->modes.empty())
        {
            const float ref = sample->pitch.hz > 0.0f ? sample->pitch.hz : sample->modes.hz.front();
            v.learned.setLearned (sample->modes, ref);
            v.learned.setPositions (g.hitPos, g.micPos);
            v.learned.tune (ref * (float) sampleSemis (v.note, p, false), decay, 1.0f, g.tone, sr, rel);
        }
        else v.learned.n = 0;
    }

    void tuneSym (const GardenParams& g)
    {
        int iv[6];
        chordNotes (g.symChord, iv);
        for (int k = 0; k < 6; ++k)
        {
            const float note = 48.0f + (float) g.symKey + (float) iv[k];
            sym[k].tune (440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f), sr, 7.0f, 0.55f);
        }
        symDirty = false;
    }

    float sr = 48000.0f, clickRel = 0.001f;
    GVoice voices[kVoices];
    Box box;
    Wire sym[6];
    bool symDirty = true, symRinging = false;
    ShapeData barShape;
    uint64_t ageCounter = 0;
    std::shared_ptr<const SampleData> sample;
    PanelParams last;
    GardenParams lastG;
};

// ------------------------------------------------------------------ EDN FX resonator: the input rings garden objects
struct ResonatorParams
{
    int on = 0;
    int object = 0;     // Strings, Bars, Plate, Bowl, Bell
    int key = 0;        // C..B
    int octave = 3;
    int chord = kChordFifths;
    float decay = 3.0f;
    float material = 0.6f;
    float mix = 0.5f;
};

class Resonator
{
public:
    static constexpr int kNotes = 4;
    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        for (auto& s : str) s.alloc ((int) (sr / 20.0f) + 16);
        dirty = true;
        reset();
    }
    void reset() { for (auto& s : str) s.reset(); for (auto& o : obj) o.reset(); fade = 0.0f; envIn = envW = 0.0f; ring = 1.0f; }

    void process (float* L, float* R, int n, const ResonatorParams& p)
    {
        if (p.object != lastP.object || p.key != lastP.key || p.octave != lastP.octave || p.chord != lastP.chord
            || changed (p.decay, lastP.decay) || changed (p.material, lastP.material) || dirty)
            setup (p);
        lastP = p;
        const float target = p.on ? 1.0f : 0.0f;
        if (target <= 0.0f && fade <= 0.0f) return;
        const float step = 1.0f / (0.02f * sr);
        const float dg = mixDry (p.mix), wg = mixWet (p.mix) * trim[std::clamp (p.object, 0, 4)];
        // Ring ceiling: input tuned onto a partial builds up to +40 dB over the input (measured). The wet may sit at most
        // +6 dB over the input's peak level; the input follower falls at the resonator's own decay rate, so free tails
        // are untouched and only the build-up is held back.
        const float relIn = std::pow (10.0f, -3.0f / (clampf (p.decay, 0.1f, 20.0f) * sr));
        const float gDown = 1.0f - std::exp (-1.0f / (0.002f * sr)), gUp = 1.0f - std::exp (-1.0f / (0.25f * sr));
        for (int i = 0; i < n; ++i)
        {
            fade = target > fade ? std::min (target, fade + step) : std::max (target, fade - step);
            const float in = 0.5f * (L[i] + R[i]);
            float wl = 0.0f, wr = 0.0f;
            for (int k = 0; k < kNotes; ++k)
            {
                if (p.object == 0)
                {
                    float at = 0.0f;
                    const float y = str[k].tick (in * 0.25f, 0.0f, 0.0f, 0.0f, at);
                    if (k & 1) { wr += y; wl += 0.4f * y; } else { wl += y; wr += 0.4f * y; }
                }
                else obj[k].tick (0.0f, in, wl, wr);
            }
            if (! std::isfinite (wl) || ! std::isfinite (wr)) { reset(); wl = wr = 0.0f; }
            wl *= wg; wr *= wg;
            envIn = std::max (std::fabs (in), envIn * relIn);
            envW = std::max (std::max (std::fabs (wl), std::fabs (wr)), envW * relIn);
            const float gt = envW > 2.0f * envIn + 1.0e-9f ? 2.0f * envIn / envW : 1.0f;
            ring += (gt - ring) * (gt < ring ? gDown : gUp);
            wl = 1.2f * std::tanh (wl * ring / 1.2f);
            wr = 1.2f * std::tanh (wr * ring / 1.2f);
            const float d = 1.0f - fade * (1.0f - dg);
            L[i] = L[i] * d + wl * fade;
            R[i] = R[i] * d + wr * fade;
        }
    }
    float tailSeconds (const ResonatorParams& p) const { return p.on ? clampf (p.decay, 0.1f, 20.0f) * 1.3f : 0.0f; }
    // measured: wet vs input on drum-like bursts at decay 3 s (garden res), so each object lands near the input level
    float trim[5] = { 0.56f, 0.57f, 0.37f, 0.75f, 0.27f };

private:
    void setup (const ResonatorParams& p)
    {
        int iv[6];
        chordNotes (p.chord, iv);
        for (int k = 0; k < kNotes; ++k)
        {
            const float note = 12.0f * (float) (p.octave + 1) + (float) p.key + (float) iv[k];
            const float hz = 440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f);
            if (p.object == 0) str[k].tune (hz, sr, p.decay, 0.45f + 0.4f * p.material, 0.1f, 0.3f, 0.0f);
            else
            {
                ShapeData s;
                int fam = 1;
                if (p.object == 1) { freeBarModes (s, 16); fam = 0; }
                else { const int shp = p.object == 2 ? kShapePlate : (p.object == 3 ? kShapeBowl : kShapeBell); shapeModes (shp, s); fam = shapeFamily (shp); }
                obj[k].setShape (s, fam);
                obj[k].setPositions (0.3f + 0.1f * (float) k, 0.35f);
                obj[k].tune (p.object == 4 ? hz * 0.5f : hz, p.decay, p.material, 0.5f, sr);
            }
        }
        dirty = false;
    }
    float sr = 48000.0f, fade = 0.0f, envIn = 0.0f, envW = 0.0f, ring = 1.0f;
    bool dirty = true;
    GString str[kNotes];
    ModalObject obj[kNotes];
    ResonatorParams lastP;
};
} // namespace edn
