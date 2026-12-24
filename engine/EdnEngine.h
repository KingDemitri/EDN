// Eden engine: garden panels -> contact-mic stage -> Freeze -> three Alters (routed) -> output.
// The same engine runs Eden (instrument) and EDN FX (effect: audio input instead of panels).
#pragma once
#include "EdnAlter.h"
#include "EdnGarden.h"

namespace edn
{
enum Routing { kParallel = 0, kTwoPlusOne, kSeries, kNumRoutings };

enum EngineMode { kClassic = 0, kGardenEngine = 1 };

struct Params
{
    int engineMode = kGardenEngine; // old projects load as Classic (see the processor)
    PanelParams panels;
    GardenParams garden;
    ResonatorParams res;      // EDN FX: input rings garden objects
    // contact-mic / body stage
    float micGain = 1.0f;    // 0 (mute) .. 4
    float micDrive = 0.0f;   // 0 clean .. 1 crunchy
    int contactEq = 1;       // contact-mic preamp voicing on/off
    float bodyTone = 1.0f;   // 0 dark .. 1 open
    float bodyRes = 0.0f;    // body resonance amount
    AlterParams alter[3];
    int routing = kSeries;
    int freeze = 0;
    float freezeLen = 0.5f;  // 0..1 -> 0.1 .. 2 s
    int sync = 0;
    float outputDb = 0.0f;
};

class Engine
{
public:
    void prepare (double sampleRate, int maxBlockSize)
    {
        sr = (float) sampleRate;
        maxBlock = std::max (16, maxBlockSize);
        panels.prepare (sampleRate);
        garden.prepare (sampleRate);
        resonator.prepare (sampleRate);
        alters[0].prepare (sampleRate, kAlter1);
        alters[1].prepare (sampleRate, kAlter1);
        alters[2].prepare (sampleRate, kAlter2);
        alters[1].reseed (0xB1B1u);
        for (auto* v : { &aL, &aR, &bL, &bR, &cL, &cR, &wL, &wR, &w2L, &w2R })
            v->assign ((size_t) maxBlock, 0.0f);
        frzL.alloc ((int) (sr * 4.3f));
        frzR.alloc ((int) (sr * 4.3f));
        reset();
    }

    void reset()
    {
        panels.kill();
        garden.kill();
        resonator.reset();
        for (auto& a : alters) a.reset();
        hpL.reset(); hpR.reset(); presL.reset(); presR.reset(); toneL.reset(); toneR.reset();
        for (auto& b : bodyL) b.reset();
        for (auto& b : bodyR) b.reset();
        frzL.clear(); frzR.clear();
        frozen = false; frzGain = 0.0f; frzPos = 0; frzLen = 1;
    }

    Panels& getPanels() { return panels; }
    Garden& getGarden() { return garden; }
    void setSample (std::shared_ptr<const SampleData> s) { garden.setSample (s); panels.setSample (std::move (s)); }
    void noteOn (int note, float vel, const Params& p)
    {
        switchEngine (p);
        if (p.engineMode == kClassic) panels.noteOn (note, vel, p.panels);
        else garden.noteOn (note, vel, p.panels, p.garden);
    }
    void noteOff (int note, const Params& p)
    {
        if (p.engineMode == kClassic) panels.noteOff (note);
        else garden.noteOff (note, p.panels, p.garden);
    }
    void allNotesOff (const Params& p) { panels.allNotesOff(); garden.allNotesOff (p.panels, p.garden); }

    float micPeak = 0.0f;
    float alterPeak (int i) const { return alters[std::clamp (i, 0, 2)].inputPeak; }

    float tailSeconds (const Params& p) const
    {
        float t = p.panels.release + p.panels.decay * (p.engineMode == kClassic ? 1.0f : 1.3f)
                  + resonator.tailSeconds (p.res);
        float chain = 0.0f;
        for (int i = 0; i < 3; ++i)
            if (p.alter[i].on)
            {
                const float a = alters[i].tailSeconds (p.alter[i]);
                chain = p.routing == kParallel ? std::max (chain, a) : chain + a;
            }
        return std::min (t + chain, 60.0f);
    }

    // instrument: inL/inR may be null. FX: pass the input; panels still sound if notes are played.
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const Params& p, float bpm)
    {
        int done = 0;
        while (done < n)
        {
            const int c = std::min (maxBlock, n - done);
            processChunk (inL ? inL + done : nullptr, inR ? inR + done : nullptr, outL + done, outR + done, c, p, bpm);
            done += c;
        }
    }

private:
    void processChunk (const float* inL, const float* inR, float* outL, float* outR, int n, const Params& p, float bpm)
    {
        float* L = aL.data();
        float* R = aR.data();
        for (int i = 0; i < n; ++i)
        {
            L[i] = inL ? inL[i] : 0.0f;
            R[i] = inR ? inR[i] : (inL ? inL[i] : 0.0f);
        }
        switchEngine (p);
        if (p.engineMode == kClassic) panels.render (L, R, n, p.panels);
        else garden.render (L, R, n, p.panels, p.garden);

        micStage (L, R, n, p);
        resonator.process (L, R, n, p.res);
        freezeStage (L, R, n, p);

        // routing
        const bool on0 = p.alter[0].on != 0, on1 = p.alter[1].on != 0, on2 = p.alter[2].on != 0;
        if (p.routing == kSeries)
        {
            if (on0) alters[0].process (L, R, n, p.alter[0], bpm, p.sync != 0, p.freeze != 0);
            if (on1) alters[1].process (L, R, n, p.alter[1], bpm, p.sync != 0, p.freeze != 0);
            if (on2) alters[2].process (L, R, n, p.alter[2], bpm, p.sync != 0, p.freeze != 0);
        }
        else if (p.routing == kTwoPlusOne)
        {
            // (1A -> 1B) in parallel with 2
            std::copy (L, L + n, cL.data()); std::copy (R, R + n, cR.data());
            if (on0) alters[0].process (L, R, n, p.alter[0], bpm, p.sync != 0, p.freeze != 0);
            if (on1) alters[1].process (L, R, n, p.alter[1], bpm, p.sync != 0, p.freeze != 0);
            if (on2)
            {
                alters[2].process (cL.data(), cR.data(), n, p.alter[2], bpm, p.sync != 0, p.freeze != 0, wL.data(), wR.data());
                const float dg = mixDry (p.alter[2].mix), wg = mixWet (p.alter[2].mix);
                for (int i = 0; i < n; ++i)
                {
                    L[i] = L[i] * dg + wL[(size_t) i] * wg;
                    R[i] = R[i] * dg + wR[(size_t) i] * wg;
                }
            }
        }
        else // parallel: dry scaled by the biggest Mix, plus each Alter's wet
        {
            float maxMix = 0.0f;
            std::fill (bL.begin(), bL.begin() + (std::ptrdiff_t) n, 0.0f);
            std::fill (bR.begin(), bR.begin() + (std::ptrdiff_t) n, 0.0f);
            for (int k = 0; k < 3; ++k)
            {
                if (! p.alter[k].on) continue;
                std::copy (L, L + n, cL.data()); std::copy (R, R + n, cR.data());
                alters[k].process (cL.data(), cR.data(), n, p.alter[k], bpm, p.sync != 0, p.freeze != 0, wL.data(), wR.data());
                const float m = clampf (p.alter[k].mix, 0.0f, 1.0f), wg = mixWet (m);
                maxMix = std::max (maxMix, m);
                for (size_t i = 0; i < (size_t) n; ++i) { bL[i] += wL[i] * wg; bR[i] += wR[i] * wg; }
            }
            const float dg = mixDry (maxMix);
            for (int i = 0; i < n; ++i)
            {
                L[i] = L[i] * dg + bL[(size_t) i];
                R[i] = R[i] * dg + bR[(size_t) i];
            }
        }

        const float og = dbToGain (clampf (p.outputDb, -36.0f, 12.0f));
        bool bad = false;
        for (int i = 0; i < n; ++i)
        {
            const float l = L[i] * og, r = R[i] * og;
            if (! std::isfinite (l) || ! std::isfinite (r)) bad = true;
            outL[i] = l; outR[i] = r;
        }
        if (bad)
        {
            std::fill (outL, outL + n, 0.0f);
            std::fill (outR, outR + n, 0.0f);
            reset();
        }
    }

    void micStage (float* L, float* R, int n, const Params& p)
    {
        if (changed (p.bodyTone, lastTone) || changed (p.bodyRes, lastRes) || p.contactEq != lastEq)
        {
            lastTone = p.bodyTone; lastRes = p.bodyRes; lastEq = p.contactEq;
            hpL.set (95.0f, 0.7f, sr); hpR.set (95.0f, 0.7f, sr);
            presL.set (2600.0f, 1.2f, sr); presR.set (2600.0f, 1.2f, sr);
            const float lp = expMap (p.bodyTone, 900.0f, 20000.0f);
            toneL.set (lp, 0.7f, sr); toneR.set (lp, 0.7f, sr);
            static const float bodyHz[3] = { 190.0f, 470.0f, 1250.0f };
            const float shift = expMap (p.bodyTone, 0.7f, 1.5f);
            for (int k = 0; k < 3; ++k)
            {
                bodyL[k].set (bodyHz[k] * shift, 6.0f, sr);
                bodyR[k].set (bodyHz[k] * shift * 1.04f, 6.0f, sr);
            }
        }
        const float g = clampf (p.micGain, 0.0f, 4.0f);
        const float drive = clampf (p.micDrive, 0.0f, 1.0f);
        const float res = clampf (p.bodyRes, 0.0f, 1.0f) * 2.2f;
        const bool toneOn = p.bodyTone < 0.985f;
        const bool eq = p.contactEq != 0;
        float pk = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float l = L[i] * g, r = R[i] * g;
            if (eq)
            {
                // contact-mic preamp: cut rumble, lift presence
                l = hpL.highpass (l); r = hpR.highpass (r);
                l += 0.6f * presL.bandpass (l);
                r += 0.6f * presR.bandpass (r);
            }
            if (res > 0.0f)
            {
                float bl = 0.0f, br = 0.0f;
                for (int k = 0; k < 3; ++k) { bl += bodyL[k].bandpass (l); br += bodyR[k].bandpass (r); }
                l += res * bl; r += res * br;
            }
            if (toneOn) { l = toneL.lowpass (l); r = toneR.lowpass (r); }
            pk = std::max (pk, std::max (std::fabs (l), std::fabs (r)));
            if (drive > 0.0f)
            {
                const float dg = 1.0f + 12.0f * drive * drive;
                const float norm = 1.0f / (1.0f + 1.5f * drive);
                l = (std::tanh (l * dg + 0.1f * drive) - std::tanh (0.1f * drive)) * norm;
                r = (std::tanh (r * dg + 0.1f * drive) - std::tanh (0.1f * drive)) * norm;
            }
            L[i] = l; R[i] = r;
        }
        micPeak = std::max (micPeak * 0.5f, pk);
    }

    // Freeze: hold a short loop of what's coming in and keep it playing under the live sound.
    void freezeStage (float* L, float* R, int n, const Params& p)
    {
        const bool want = p.freeze != 0;
        const float fadeStep = 1.0f / (0.02f * sr);
        for (int i = 0; i < n; ++i)
        {
            if (want && ! frozen)
            {
                frozen = true;
                frzLen = std::max (256, (int) (expMap (p.freezeLen, 0.1f, 2.0f) * sr));
                frzLen = std::min (frzLen, (int) (frzL.maxDelay() / 2.0f) - 8);
                frzPos = 0;
                frzStart = frzLen; // loop covers the last frzLen samples
            }
            if (! want && frozen && frzGain <= 0.0f) frozen = false;
            frzGain = want ? std::min (1.0f, frzGain + fadeStep) : std::max (0.0f, frzGain - fadeStep);

            if (! frozen) { frzL.write (L[i]); frzR.write (R[i]); continue; }

            // read the held loop (buffer is no longer written while frozen)
            const float xf = 0.006f * sr;
            const int pos = frzPos;
            const float d = (float) (frzStart - 1 - pos);
            float l = frzL.read (d), r = frzR.read (d);
            if ((float) pos > (float) frzLen - xf) // fade the loop's end into the audio just before its start
            {
                const float t = ((float) pos - ((float) frzLen - xf)) / xf;
                l = l * (1.0f - t) + frzL.read (d + (float) frzLen) * t;
                r = r * (1.0f - t) + frzR.read (d + (float) frzLen) * t;
            }
            if (++frzPos >= frzLen) frzPos = 0;
            L[i] += l * frzGain;
            R[i] += r * frzGain;
        }
    }

    void switchEngine (const Params& p)
    {
        if (p.engineMode == lastEngine) return;
        lastEngine = p.engineMode;
        panels.kill();
        garden.kill();
    }

    float sr = 48000.0f;
    int maxBlock = 512;
    int lastEngine = -1;
    Panels panels;
    Garden garden;
    Resonator resonator;
    Alter alters[3];
    std::vector<float> aL, aR, bL, bR, cL, cR, wL, wR, w2L, w2R;
    Svf hpL, hpR, presL, presR, toneL, toneR, bodyL[3], bodyR[3];
    float lastTone = -1.0f, lastRes = -1.0f;
    int lastEq = -1;
    Delay frzL, frzR;
    bool frozen = false;
    float frzGain = 0.0f;
    int frzPos = 0, frzLen = 1, frzStart = 1;
};
} // namespace edn
