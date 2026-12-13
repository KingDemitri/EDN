// Eden Alter circuits: two "Alter 1" slots and one "Alter 2", seven effects each.
// Each Alter runs its effect at a variable internal clock, like the hardware's DSP clock:
// lower clock = longer times, darker and grittier sound.
#pragma once
#include "EdnDsp.h"

namespace edn
{
enum AlterKind { kAlter1 = 0, kAlter2 = 1 };
static constexpr int kAlterModes = 7;

struct AlterParams
{
    int on = 1;
    int mode = 0;
    float gain = 1.0f;   // 0 (mute) .. 4
    float mix = 0.5f;
    float x = 0.5f, y = 0.5f;
    float filter = 0.5f;
    float clock = 1.0f;  // 0 .. 1 -> internal rate 1/16 .. 1
};

inline const char* alterModeName (int kind, int mode)
{
    static const char* a1[kAlterModes] = { "Long Delay", "Granular Delay", "Huge Plate", "Shimmer",
                                           "Dist + Filter", "Pitch Delay", "Stutter Glitch" };
    static const char* a2[kAlterModes] = { "Analog Delay", "Infinite Reverb", "Choral Reverb", "Palindrome",
                                           "Time Stretch", "Pitch Shift", "Stretch Glitch" };
    mode = std::clamp (mode, 0, kAlterModes - 1);
    return kind == kAlter1 ? a1[mode] : a2[mode];
}

// What X, Y and Filter do in each mode (shown on the panel and in help tips).
inline void alterKnobNames (int kind, int mode, const char*& xn, const char*& yn, const char*& fn)
{
    static const char* a1[kAlterModes][3] = {
        { "Time", "Feedback", "Tone" }, { "Grain", "Intervals", "Tone" }, { "Decay", "Size", "Damping" },
        { "Decay", "Shimmer", "Damping" }, { "Drive", "LP-BP-HP", "Cutoff" }, { "Pitch", "Feedback", "Tone" },
        { "Slice", "Chaos", "Tone" } };
    static const char* a2[kAlterModes][3] = {
        { "Time", "Feedback", "Darkness" }, { "Decay", "Size", "LP / HP" }, { "Decay", "Chorus", "Damping" },
        { "Length", "Feedback", "Tone" }, { "Stretch", "Grain", "Tone" }, { "Pitch", "Feedback", "Tone" },
        { "Chaos", "Grain", "Tone" } };
    mode = std::clamp (mode, 0, kAlterModes - 1);
    const char* const* r = kind == kAlter1 ? a1[mode] : a2[mode];
    xn = r[0]; yn = r[1]; fn = r[2];
}

// Equal-power Mix law: keeps loudness steady for echoes and reverbs.
inline float mixDry (float m) { return std::cos (0.5f * kPi * clampf (m, 0.0f, 1.0f)); }
inline float mixWet (float m) { return std::sin (0.5f * kPi * clampf (m, 0.0f, 1.0f)); }

// Soft knee above 0.8, never above 1.2: the "hot preamp" stage.
inline float hotClip (float x)
{
    const float a = std::fabs (x);
    if (a <= 0.8f) return x;
    const float y = 0.8f + 0.4f * std::tanh ((a - 0.8f) / 0.4f);
    return x < 0.0f ? -y : y;
}

// Dattorro-style plate. Runs one step per internal clock tick.
class Plate
{
public:
    float decay = 0.7f, size = 1.0f, predelay = 0.0f, modDepth = 1.0f;
    bool freeze = false;

    void prepare (float sampleRate)
    {
        sr = sampleRate;
        scale = sr / 29761.0f;
        const float mx = scale * 1.6f;
        auto al = [mx] (Allpass& a, float base, float g) { a.alloc ((int) (base * mx) + 64); a.g = g; };
        al (in1, 142, 0.75f); al (in2, 107, 0.75f); al (in3, 379, 0.625f); al (in4, 277, 0.625f);
        al (tm1, 672, 0.7f); al (tm2, 908, 0.7f); al (td1, 1800, 0.5f); al (td2, 2656, 0.5f);
        dl1.alloc ((int) (4453 * mx) + 64); dl2.alloc ((int) (3720 * mx) + 64);
        dl3.alloc ((int) (4217 * mx) + 64); dl4.alloc ((int) (3163 * mx) + 64);
        pre.alloc ((int) (sr * 0.3f) + 16);
        bw.setHz (9000.0f, sr);
        setDamping (8000.0f);
        clear();
    }
    void clear()
    {
        for (Allpass* a : { &in1, &in2, &in3, &in4, &tm1, &tm2, &td1, &td2 }) a->d.clear();
        dl1.clear(); dl2.clear(); dl3.clear(); dl4.clear(); pre.clear();
        bw.reset(); dp1.reset(); dp2.reset();
        fbL = fbR = 0.0f; lfo = 0.0f; sSize = size;
    }
    void setDamping (float hz) { dp1.setHz (hz, sr); dp2.setHz (hz, sr); }

    void step (float x, float& oL, float& oR)
    {
        sSize += (clampf (size, 0.5f, 1.6f) - sSize) * 0.0005f;
        const float k = scale * sSize;
        pre.write (x);
        float v = pre.read (std::max (0.0f, predelay * sr - 1.0f));
        v = bw.lp (v);
        in1.len = 142 * k; in2.len = 107 * k; in3.len = 379 * k; in4.len = 277 * k;
        v = in4.step (in3.step (in2.step (in1.step (v))));
        float dec = clampf (decay, 0.0f, 0.998f);
        if (freeze) { v = 0.0f; dec = 1.0f; }

        lfo += 1.0f / sr;
        if (lfo > 1000.0f) lfo -= 1000.0f;
        const float ex = 12.0f * scale * modDepth;
        const float m1 = ex * std::sin (kTwoPi * 0.9f * lfo);
        const float m2 = ex * std::cos (kTwoPi * 0.73f * lfo);

        tm1.len = 672 * k; tm2.len = 908 * k; td1.len = 1800 * k; td2.len = 2656 * k;
        // left half
        float l = v + fbR;
        l = tm1.step (l, m1);
        const float d1o = dl1.read (4453 * k - 1.0f);
        dl1.write (l);
        float t = freeze ? d1o : dp1.lp (d1o);
        t = td1.step (t * dec);
        const float d2o = dl2.read (3720 * k - 1.0f);
        dl2.write (t);
        // right half
        float r = v + fbL;
        r = tm2.step (r, m2);
        const float d3o = dl3.read (4217 * k - 1.0f);
        dl3.write (r);
        float u = freeze ? d3o : dp2.lp (d3o);
        u = td2.step (u * dec);
        const float d4o = dl4.read (3163 * k - 1.0f);
        dl4.write (u);

        fbL = finiteOr0 (d2o * dec);
        fbR = finiteOr0 (d4o * dec);

        auto T = [k] (const Delay& d, float base) { return d.tap ((int) (base * k)); };
        oL = 0.3f * (T (dl3, 266) + T (dl3, 2974) - T (td2.d, 1913) + T (dl4, 1996)
                     - T (dl1, 1990) - T (td1.d, 187) - T (dl2, 1066));
        oR = 0.3f * (T (dl1, 353) + T (dl1, 3627) - T (td1.d, 1228) + T (dl2, 2673)
                     - T (dl3, 2111) - T (td2.d, 335) - T (dl4, 121));
    }

private:
    float sr = 48000.0f, scale = 1.0f, sSize = 1.0f, fbL = 0.0f, fbR = 0.0f, lfo = 0.0f;
    Allpass in1, in2, in3, in4, tm1, tm2, td1, td2;
    Delay dl1, dl2, dl3, dl4, pre;
    OnePole bw, dp1, dp2;
};

struct Grain
{
    bool on = false;
    float pos = 0.0f, speed = 1.0f, gl = 0.5f, gr = 0.5f;
    int len = 1, t = 0;
};

class Alter
{
public:
    float inputPeak = 0.0f; // for the PEAK light (linear, decays in the UI)

    void prepare (double sampleRate, AlterKind k)
    {
        kind = k;
        sr = (float) sampleRate;
        bufL.alloc ((int) (sr * 8.5f));
        bufR.alloc ((int) (sr * 8.5f));
        plate.prepare (sr);
        shL.alloc ((int) (sr * 0.1f)); shR.alloc ((int) (sr * 0.1f));
        shL.win = 0.05f * sr; shR.win = 0.047f * sr;
        chL.alloc ((int) (sr * 0.05f)); chR.alloc ((int) (sr * 0.05f));
        rng.seed (k == kAlter1 ? 0xA1A1u : 0xA2A2u);
        reset();
    }
    void reseed (uint32_t s) { rng.seed (s); }

    void reset()
    {
        bufL.clear(); bufR.clear(); plate.clear(); shL.clear(); shR.clear(); chL.clear(); chR.clear();
        for (auto& g : grains) g.on = false;
        for (Svf* f : { &mfL, &mfR, &lpL, &lpR, &hpL, &hpR }) f->reset();
        toneL.f.reset(); toneR.f.reset();
        aa0L.reset(); aa0R.reset(); aa1L.reset(); aa1R.reset(); postL.reset(); postR.reset();
        clockPh = 0.0f; heldL = heldR = 0.0f; prevL = prevR = 0.0f;
        sDelay = -1.0f; spawn = 0.0f; seg = 0; segFwd = true; stutCount = 0; stutRepeats = 0;
        stutOn = false; readDelay = 0.0f; absPos = 0; fade = 1.0f; activeMode = -1; lfo = 0.0f;
        lastWetL = lastWetR = 0.0f;
    }

    // In-place: io becomes this Alter's output (gained dry mixed with wet).
    // wetOut (optional) receives the wet signal alone, for parallel routing.
    void process (float* ioL, float* ioR, int n, const AlterParams& p, float bpm, bool sync,
                  bool freezeAll, float* wetOutL = nullptr, float* wetOutR = nullptr)
    {
        const int mode = std::clamp (p.mode, 0, kAlterModes - 1);
        if (activeMode < 0) { activeMode = mode; prepMode (mode); }
        bpmNow = clampf (bpm, 30.0f, 300.0f);
        syncOn = sync;
        freezeIn = freezeAll;

        const float clk = std::pow (2.0f, -4.0f * (1.0f - clampf (p.clock, 0.0f, 1.0f)));
        const bool clocked = clk < 0.999f;
        if (clocked)
        {
            const float aa = clk * sr * 0.42f;
            aa0L.setHz (aa, sr); aa0R.setHz (aa, sr); aa1L.setHz (aa, sr); aa1R.setHz (aa, sr);
            postL.setHz (clk * sr * 0.5f, sr); postR.setHz (clk * sr * 0.5f, sr);
        }
        setupBlock (p);
        const float gain = clampf (p.gain, 0.0f, 4.0f);
        const float mix = clampf (p.mix, 0.0f, 1.0f);
        const float dryG = mixDry (mix), wetG = mixWet (mix);
        const float fadeStep = 1.0f / (0.012f * sr);
        float pk = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            float inL = ioL[i] * gain, inR = ioR[i] * gain;
            pk = std::max (pk, std::max (std::fabs (inL), std::fabs (inR)));
            inL = hotClip (inL); inR = hotClip (inR);

            // switching effects: fade out, clear, fade in
            if (mode != activeMode)
            {
                fade -= fadeStep;
                if (fade <= 0.0f) { fade = 0.0f; activeMode = mode; prepMode (mode); }
            }
            else if (fade < 1.0f) fade = std::min (1.0f, fade + fadeStep);

            float aL = inL, aR = inR;
            if (clocked) { aL = aa1L.lp (aa0L.lp (inL)); aR = aa1R.lp (aa0R.lp (inR)); }
            clockPh += clk;
            while (clockPh >= 1.0f)
            {
                clockPh -= 1.0f;
                stepEffect (aL, aR, heldL, heldR);
            }
            float wL = heldL, wR = heldR;
            if (clocked) { wL = postL.lp (wL); wR = postR.lp (wR); }
            wL *= fade; wR *= fade;
            if (! std::isfinite (wL) || ! std::isfinite (wR)) { wL = wR = 0.0f; reset(); activeMode = mode; prepMode (mode); }
            if (wetOutL) { wetOutL[i] = wL; wetOutR[i] = wR; }
            ioL[i] = inL * dryG + wL * wetG;
            ioR[i] = inR * dryG + wR * wetG;
        }
        inputPeak = std::max (inputPeak * 0.5f, pk);
    }

    // Longest tail this Alter can produce with the given settings (seconds).
    float tailSeconds (const AlterParams& p) const
    {
        const float clk = std::pow (2.0f, -4.0f * (1.0f - clampf (p.clock, 0.0f, 1.0f)));
        const float x = clampf (p.x, 0.0f, 1.0f), y = clampf (p.y, 0.0f, 1.0f);
        // plate: half a tank pass takes ~0.36 s x size and loses dec^2
        auto plateRt = [] (float dec, float size) { return 0.36f * size * 3.0f / std::max (1.0e-4f, -2.0f * std::log10 (dec)); };
        auto echoRt = [] (float timeS, float fb) { return fb >= 0.999f ? 60.0f : timeS * std::log (0.001f) / std::log (std::max (0.05f, fb)); };
        float t = 1.5f;
        if (kind == kAlter1)
        {
            switch (p.mode)
            {
                case 0: t = echoRt (2.0f, y * 1.08f) + 2.0f; break;
                case 1: t = 2.5f; break;
                case 2: t = plateRt (0.6f + 0.395f * x, 0.9f + 0.6f * y) + 0.2f; break;
                case 3: t = plateRt (0.5f + 0.47f * x, 1.2f) * (1.0f + 3.0f * y * x) + 0.2f; break;
                case 5: t = echoRt (0.5f, y * 0.92f) + 0.5f; break;
                default: t = 1.5f; break;
            }
        }
        else
        {
            switch (p.mode)
            {
                case 0: t = echoRt (0.8f, y * 1.05f) + 0.5f; break;
                case 1: t = x > 0.97f ? 60.0f : plateRt (0.7f + 0.29f * x, 1.0f + 0.55f * y) + 0.2f; break;
                case 2: t = plateRt (0.6f + 0.38f * x, 1.1f) + 0.3f; break;
                case 3: t = echoRt (2.0f, y * 0.85f) + 1.0f; break;
                case 5: t = echoRt (0.05f, y * 0.85f) + 0.5f; break;
                default: t = 3.0f; break;
            }
        }
        return std::min (t / clk, 60.0f);
    }

private:
    // ---- per-block setup -------------------------------------------------
    float syncedSeconds (float x, int maxDiv) const
    {
        const int idx = (int) std::lround (clampf (x, 0.0f, 1.0f) * (float) maxDiv);
        return divBeats (idx) * 60.0f / bpmNow;
    }

    void setupBlock (const AlterParams& p)
    {
        tx = clampf (p.x, 0.0f, 1.0f);
        ty = clampf (p.y, 0.0f, 1.0f);
        tf = clampf (p.filter, 0.0f, 1.0f);
        const int m = activeMode;
        // tone/filter setup per mode (block rate; filters run at the internal clock)
        if (kind == kAlter1)
        {
            switch (m)
            {
                case 0: toneL.set (tf, sr); toneR.set (tf, sr);
                        delayTarget = (syncOn ? syncedSeconds (tx, kNumDivs - 1) : expMap (tx, 0.03f, 2.0f)) * sr; break;
                case 1: toneL.set (tf, sr); toneR.set (tf, sr); break;
                case 2: plate.decay = 0.6f + 0.395f * tx; plate.size = 0.9f + 0.6f * ty; plate.predelay = 0.12f * ty;
                        plate.modDepth = 1.0f; plate.freeze = false; plate.setDamping (expMap (tf, 1200.0f, 16000.0f)); break;
                case 3: plate.decay = 0.5f + 0.47f * tx; plate.size = 1.2f; plate.predelay = 0.02f;
                        plate.modDepth = 1.5f; plate.freeze = false; plate.setDamping (expMap (tf, 1500.0f, 16000.0f)); break;
                case 4: {
                    const float q = 1.2f + 2.5f * ty * (1.0f - ty) * 4.0f * 0.5f;
                    mfL.set (expMap (tf, 60.0f, 16000.0f), q, sr); mfR.set (expMap (tf, 60.0f, 16000.0f), q, sr); break; }
                case 5: toneL.set (tf, sr); toneR.set (tf, sr);
                        delayTarget = (syncOn ? divBeats (5) * 60.0f / bpmNow : 0.32f) * sr; break;
                case 6: default: toneL.set (tf, sr); toneR.set (tf, sr); break;
            }
        }
        else
        {
            switch (m)
            {
                case 0: lpL.set (expMap (1.0f - tf, 1100.0f, 9000.0f), 0.6f, sr); lpR.set (expMap (1.0f - tf, 1100.0f, 9000.0f), 0.6f, sr);
                        hpL.set (70.0f, 0.6f, sr); hpR.set (70.0f, 0.6f, sr);
                        delayTarget = (syncOn ? syncedSeconds (tx, kNumDivs - 2) : expMap (tx, 0.04f, 0.8f)) * sr; break;
                case 1: plate.decay = 0.7f + 0.29f * tx; plate.size = 1.0f + 0.55f * ty; plate.predelay = 0.03f;
                        plate.modDepth = 0.6f + ty; plate.freeze = (tx > 0.97f) || freezeIn;
                        plate.setDamping (9000.0f); toneL.set (tf, sr); toneR.set (tf, sr); break;
                case 2: plate.decay = 0.6f + 0.38f * tx; plate.size = 1.1f; plate.predelay = 0.015f;
                        plate.modDepth = 2.0f; plate.freeze = false; plate.setDamping (expMap (tf, 1500.0f, 14000.0f)); break;
                case 3: toneL.set (tf, sr); toneR.set (tf, sr);
                        segTarget = (int) ((syncOn ? syncedSeconds (tx, kNumDivs - 2) : expMap (tx, 0.08f, 1.0f)) * sr); break;
                case 4: case 5: case 6: default: toneL.set (tf, sr); toneR.set (tf, sr); break;
            }
        }
    }

    void prepMode (int)
    {
        bufL.clear(); bufR.clear(); plate.clear(); shL.clear(); shR.clear(); chL.clear(); chR.clear();
        for (auto& g : grains) g.on = false;
        sDelay = -1.0f; spawn = 0.0f; seg = 0; segFwd = true; stutOn = false; stutCount = 0; stutRepeats = 0;
        readDelay = 0.0f; prevL = prevR = 0.0f;
        for (Svf* f : { &mfL, &mfR, &lpL, &lpR, &hpL, &hpR }) f->reset();
        toneL.f.reset(); toneR.f.reset();
    }

    // ---- grains -------------------------------------------------------------
    void spawnGrain (float pos, float speed, int len, float pan)
    {
        for (auto& g : grains)
            if (! g.on)
            {
                g.on = true; g.pos = pos; g.speed = speed; g.len = std::max (len, 16); g.t = 0;
                g.gl = std::sqrt (0.5f - 0.5f * pan); g.gr = std::sqrt (0.5f + 0.5f * pan);
                return;
            }
    }
    void runGrains (float& oL, float& oR)
    {
        oL = oR = 0.0f;
        const float maxD = bufL.maxDelay() - 2.0f;
        for (auto& g : grains)
        {
            if (! g.on) continue;
            const float e = hann ((float) g.t / (float) g.len);
            const float d = clampf (g.pos, 0.0f, maxD);
            oL += bufL.read (d) * e * g.gl * 1.414f;
            oR += bufR.read (d) * e * g.gr * 1.414f;
            g.pos += 1.0f - g.speed;
            if (++g.t >= g.len || g.pos > maxD) g.on = false;
        }
    }

    // ---- one internal-clock step of the active effect -----------------------
    void stepEffect (float inL, float inR, float& oL, float& oR)
    {
        ++absPos;
        const float sm = 0.0015f;
        sx += (tx - sx) * sm; sy += (ty - sy) * sm; sf += (tf - sf) * sm;
        if (kind == kAlter1)
        {
            switch (activeMode)
            {
                case 0: longDelay (inL, inR, oL, oR); break;
                case 1: granularDelay (inL, inR, oL, oR); break;
                case 2: { float l, r; plate.step (0.5f * (inL + inR), l, r); oL = l; oR = r; break; }
                case 3: shimmer (inL, inR, oL, oR); break;
                case 4: distFilter (inL, inR, oL, oR); break;
                case 5: pitchDelay (inL, inR, oL, oR); break;
                case 6: default: stutter (inL, inR, oL, oR); break;
            }
        }
        else
        {
            switch (activeMode)
            {
                case 0: analogDelay (inL, inR, oL, oR); break;
                case 1: { float l, r; plate.step (0.5f * (inL + inR), l, r); oL = toneL.tick (l); oR = toneR.tick (r); break; }
                case 2: choral (inL, inR, oL, oR); break;
                case 3: palindrome (inL, inR, oL, oR); break;
                case 4: timeStretch (inL, inR, oL, oR); break;
                case 5: pitchShift (inL, inR, oL, oR); break;
                case 6: default: stretchGlitch (inL, inR, oL, oR); break;
            }
        }
    }

    float smoothDelay()
    {
        if (sDelay < 0.0f) sDelay = delayTarget;
        sDelay += (delayTarget - sDelay) * 0.0004f;
        return clampf (sDelay, 4.0f, bufL.maxDelay() - 8.0f);
    }

    void longDelay (float inL, float inR, float& oL, float& oR)
    {
        const float d = smoothDelay();
        const float fb = sy * 1.08f;
        const float dl = bufL.read (d - 1.0f), dr = bufR.read (d * 1.012f - 1.0f);
        bufL.write (inL + softClip (toneL.tick (dl) * fb));
        bufR.write (inR + softClip (toneR.tick (dr) * fb));
        oL = dl; oR = dr;
    }

    void granularDelay (float inL, float inR, float& oL, float& oR)
    {
        static const float sets[5][6] = { { 0, 0, 0, 0, 0, 0 }, { 0, 12, 0, 12, 0, 12 }, { 0, 7, 12, 0, 7, 12 },
                                          { -12, 0, 7, 12, 0, 7 }, { -12, 0, 5, 7, 12, 19 } };
        const int len = (int) (expMap (sx, 0.03f, 0.25f) * sr);
        spawn -= 1.0f;
        if (spawn <= 0.0f)
        {
            spawn = (float) len / 2.5f;
            const int set = std::clamp ((int) (sy * 4.99f), 0, 4);
            const float semi = sets[set][std::min (5, (int) (rng.next() * 6.0f))];
            const float speed = std::pow (2.0f, semi / 12.0f);
            float pos = (float) len * 1.2f + rng.next() * (float) len * 1.5f;
            pos = std::max (pos, (speed - 1.0f) * (float) len + 8.0f);
            spawnGrain (pos, speed, len, rng.bi() * 0.8f);
        }
        float gL, gR;
        runGrains (gL, gR);
        gL *= 0.7f; gR *= 0.7f;
        bufL.write (inL + softClip (gL * 0.3f));
        bufR.write (inR + softClip (gR * 0.3f));
        oL = toneL.tick (gL); oR = toneR.tick (gR);
    }

    void shimmer (float inL, float inR, float& oL, float& oR)
    {
        const float back = 0.5f * (prevL + prevR);
        const float up = shL.step (back, 2.0f);
        // cap the octave feedback as the tank gets longer, so every setting still dies away
        const float d = 0.5f + 0.47f * sx;
        const float maxInject = clampf (0.42f - 5.0f * (d - 0.87f), 0.05f, 0.42f);
        const float x = 0.5f * (inL + inR) + std::tanh (up * 0.7f * sy * maxInject);
        plate.step (x, oL, oR);
        prevL = oL; prevR = oR;
    }

    void distFilter (float inL, float inR, float& oL, float& oR)
    {
        const float drive = 1.0f + 40.0f * sx * sx;
        auto shape = [this, drive] (float v)
        {
            const float u = v * drive;
            float y = std::tanh (u + 0.25f) - std::tanh (0.25f);
            if (sx > 0.6f) // fold in at high drive
            {
                const float f = std::sin (u * 0.8f);
                const float b = (sx - 0.6f) / 0.4f;
                y = y * (1.0f - 0.5f * b) + f * 0.5f * b;
            }
            return y / ((1.0f + 1.2f * sx) * (1.0f + 2.5f * sx));
        };
        const float a = shape (inL), b = shape (inR);
        float l1, b1, h1, l2, b2, h2;
        mfL.tick (a, l1, b1, h1);
        mfR.tick (b, l2, b2, h2);
        auto morph = [this] (float l, float bp, float h)
        {
            if (sy < 0.5f) { const float t = sy * 2.0f; return l * (1.0f - t) + bp * t; }
            const float t = (sy - 0.5f) * 2.0f;
            return bp * (1.0f - t) + h * t;
        };
        oL = morph (l1, b1, h1);
        oR = morph (l2, b2, h2);
    }

    void pitchDelay (float inL, float inR, float& oL, float& oR)
    {
        const float d = smoothDelay();
        const float semi = std::round (sx * 24.0f - 12.0f);
        const float ratio = std::pow (2.0f, semi / 12.0f);
        const float fb = sy * 0.92f;
        const float dl = bufL.read (d - 1.0f), dr = bufR.read (d * 1.03f - 1.0f);
        const float pl = toneL.tick (shL.step (dl, ratio));
        const float pr = toneR.tick (shR.step (dr, ratio));
        bufL.write (inL + softClip (pl * fb));
        bufR.write (inR + softClip (pr * fb));
        oL = pl; oR = pr;
    }

    void stutter (float inL, float inR, float& oL, float& oR)
    {
        bufL.write (inL); bufR.write (inR);
        const int slice = std::max (64, (int) ((syncOn ? syncedSeconds (sx * 0.62f, kNumDivs - 1)
                                                        : expMap (sx, 0.02f, 0.5f)) * sr));
        if (stutCount >= stutLen)
        {
            stutCount = 0;
            if (stutOn && stutRepeats > 0) --stutRepeats;
            else
            {
                stutLen = slice;
                stutOn = rng.next() < 0.1f + 0.8f * sy;
                if (stutOn)
                {
                    stutRepeats = 1 + (int) (rng.next() * (2.0f + 6.0f * sy));
                    stutStart = absPos - (uint64_t) stutLen;
                    stutRev = rng.next() < 0.5f * sy;
                    stutDrop = rng.next() < 0.25f * sy;
                    stutSpeed = 1.0f;
                }
            }
        }
        const int p = stutCount++;
        const float fadeLen = 0.002f * sr;
        const float edge = std::min (1.0f, std::min ((float) p / fadeLen, (float) (stutLen - p) / fadeLen));
        if (stutOn)
        {
            if (stutDrop) stutSpeed = std::max (0.25f, stutSpeed - 0.75f / (float) stutLen);
            const float pp = stutDrop ? (float) p * stutSpeed : (float) p;
            const float idx = stutRev ? (float) stutLen - 1.0f - pp : pp;
            const float d = (float) (absPos - 1 - stutStart) - idx;
            if (d > bufL.maxDelay() - 4.0f || d < 0.0f) { stutOn = false; oL = inL; oR = inR; return; }
            oL = toneL.tick (bufL.read (d) * edge);
            oR = toneR.tick (bufR.read (d) * edge);
        }
        else
        {
            oL = toneL.tick (inL); oR = toneR.tick (inR);
        }
    }

    void analogDelay (float inL, float inR, float& oL, float& oR)
    {
        lfo += 1.0f / sr;
        if (lfo > 1000.0f) lfo -= 1000.0f;
        const float d0 = smoothDelay();
        const float wob = 1.0f + 0.0025f * std::sin (kTwoPi * 0.55f * lfo) + 0.0006f * std::sin (kTwoPi * 6.3f * lfo);
        const float d = d0 * wob;
        const float fb = sy * 1.05f;
        float dl = bufL.read (d - 1.0f), dr = bufR.read (d * 1.008f - 1.0f);
        dl = hpL.highpass (lpL.lowpass (dl));
        dr = hpR.highpass (lpR.lowpass (dr));
        bufL.write (softClip ((inL + dl * fb) * 1.1f) / 1.1f);
        bufR.write (softClip ((inR + dr * fb) * 1.1f) / 1.1f);
        oL = dl; oR = dr;
    }

    void choral (float inL, float inR, float& oL, float& oR)
    {
        float l, r;
        plate.step (0.5f * (inL + inR), l, r);
        lfo += 1.0f / sr;
        if (lfo > 1000.0f) lfo -= 1000.0f;
        chL.write (l); chR.write (r);
        const float base = 0.015f * sr, depth = (0.001f + 0.008f * sy) * sr;
        const float rate = 0.15f + 0.6f * sy;
        float cl = 0.0f, cr = 0.0f;
        for (int k = 0; k < 3; ++k)
        {
            const float ph = kTwoPi * rate * (1.0f + 0.37f * (float) k) * lfo;
            cl += chL.read (base + depth * (0.5f + 0.5f * std::sin (ph + (float) k * 2.1f)));
            cr += chR.read (base + depth * (0.5f + 0.5f * std::sin (ph + (float) k * 2.1f + 1.3f)));
        }
        oL = 0.65f * l + 0.5f * cl;
        oR = 0.65f * r + 0.5f * cr;
    }

    void palindrome (float inL, float inR, float& oL, float& oR)
    {
        if (seg >= segLen)
        {
            seg = 0;
            segFwd = ! segFwd;
            segLen = std::clamp (segTarget, 256, (int) (bufL.maxDelay() / 3.0f));
        }
        const float c = (float) seg++;
        const float d = segFwd ? (float) segLen : 2.0f * c;
        const float fadeLen = std::min (0.005f * sr, (float) segLen * 0.25f);
        const float edge = std::min (1.0f, std::min (c / fadeLen, ((float) segLen - c) / fadeLen));
        const float wl = bufL.read (d) * edge, wr = bufR.read (d * 1.0f) * edge;
        const float fb = sy * 0.85f;
        bufL.write (inL + softClip (wl * fb));
        bufR.write (inR + softClip (wr * fb));
        oL = toneL.tick (wl); oR = toneR.tick (wr);
    }

    void timeStretch (float inL, float inR, float& oL, float& oR)
    {
        bufL.write (inL); bufR.write (inR);
        const float stretch = expMap (sx, 1.0f, 8.0f);
        const int len = (int) (expMap (sy, 0.04f, 0.3f) * sr);
        if (readDelay < (float) len) readDelay = (float) len * 1.2f;
        readDelay += 1.0f - 1.0f / stretch;
        if (readDelay > bufL.maxDelay() - (float) len * 3.0f) readDelay = (float) len * 1.2f;
        spawn -= 1.0f;
        if (spawn <= 0.0f)
        {
            spawn = (float) len / 4.0f;
            spawnGrain (readDelay + rng.next() * (float) len * 0.15f, 1.0f, len, rng.bi() * 0.5f);
        }
        float gL, gR;
        runGrains (gL, gR);
        oL = toneL.tick (gL * 0.5f); oR = toneR.tick (gR * 0.5f);
    }

    void pitchShift (float inL, float inR, float& oL, float& oR)
    {
        const float semi = std::round (sx * 24.0f - 12.0f);
        const float ratio = std::pow (2.0f, semi / 12.0f);
        const float fb = sy * 0.85f;
        const float a = shL.step (inL + softClip (prevL * fb), ratio);
        const float b = shR.step (inR + softClip (prevR * fb), ratio);
        prevL = a; prevR = b;
        oL = toneL.tick (a); oR = toneR.tick (b);
    }

    void stretchGlitch (float inL, float inR, float& oL, float& oR)
    {
        static const float speeds[8] = { 1.0f, -1.0f, 0.5f, 2.0f, 1.0f, -0.5f, 0.25f, 1.5f };
        bufL.write (inL); bufR.write (inR);
        const int len = (int) (expMap (sy, 0.02f, 0.25f) * sr);
        spawn -= 1.0f;
        if (spawn <= 0.0f)
        {
            spawn = (float) len * (0.35f + 0.4f * rng.next());
            if (! (rng.next() < 0.5f * sx && std::fabs (glitchSpeed) > 0.0f)) // otherwise repeat the last grain
            {
                const int range = 1 + (int) (sx * 7.0f);
                glitchSpeed = speeds[std::min (7, (int) (rng.next() * (float) range))];
                glitchPos = (float) len * 2.0f + rng.next() * (0.2f + 1.3f * sx) * sr;
            }
            const float pos = std::max (glitchPos, (glitchSpeed - 1.0f) * (float) len + 8.0f);
            spawnGrain (pos, glitchSpeed, len, rng.bi() * 0.7f);
        }
        float gL, gR;
        runGrains (gL, gR);
        oL = toneL.tick (gL * 0.6f); oR = toneR.tick (gR * 0.6f);
    }

    AlterKind kind = kAlter1;
    float sr = 48000.0f, bpmNow = 120.0f;
    bool syncOn = false, freezeIn = false;
    int activeMode = -1;
    float fade = 1.0f;
    float tx = 0.5f, ty = 0.5f, tf = 0.5f, sx = 0.5f, sy = 0.5f, sf = 0.5f;
    float clockPh = 0.0f, heldL = 0.0f, heldR = 0.0f, prevL = 0.0f, prevR = 0.0f, lfo = 0.0f;
    float lastWetL = 0.0f, lastWetR = 0.0f;
    OnePole aa0L, aa0R, aa1L, aa1R, postL, postR;

    Delay bufL, bufR, chL, chR;
    Plate plate;
    PitchShifter shL, shR;
    TiltFilter toneL, toneR;
    Svf mfL, mfR, lpL, lpR, hpL, hpR;
    Rng rng;
    Grain grains[16];

    float delayTarget = 4800.0f, sDelay = -1.0f, spawn = 0.0f, readDelay = 0.0f;
    float glitchSpeed = 0.0f, glitchPos = 0.0f;
    int seg = 0, segLen = 4800, segTarget = 4800;
    bool segFwd = true;
    // stutter
    int stutCount = 0, stutLen = 4800, stutRepeats = 0;
    bool stutOn = false, stutRev = false, stutDrop = false;
    float stutSpeed = 1.0f;
    uint64_t absPos = 0, stutStart = 0;
};
} // namespace edn
