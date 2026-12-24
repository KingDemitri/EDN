// Garden engine checks: levels per object and exciter, tuning, mallet brightness, bow and wind pitch, CPU.
// Usage: garden levels | tune | behave | fuzz | cpu
#include <cstdlib>
#include "../engine/EdnEngine.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

using namespace edn;
static const float SR = 48000.0f;

struct Out { std::vector<float> l, r; };

static Out playGarden (PanelParams pp, GardenParams gp, int note, float vel, float hold, float total, std::shared_ptr<const SampleData> smp = nullptr)
{
    Garden g;
    g.prepare (SR);
    if (smp) g.setSample (smp);
    const int N = (int) (total * SR), off = (int) (hold * SR);
    Out o; o.l.assign ((size_t) N, 0.0f); o.r.assign ((size_t) N, 0.0f);
    for (int pos = 0; pos < N; pos += 256)
    {
        const int n = std::min (256, N - pos);
        if (pos == 0) g.noteOn (note, vel, pp, gp);
        if (off >= pos && off < pos + n) g.noteOff (note, pp, gp);
        g.render (o.l.data() + pos, o.r.data() + pos, n, pp, gp);
    }
    return o;
}

static double rmsDb (const Out& o, size_t a, size_t b)
{
    double s = 0; size_t c = 0;
    for (size_t i = a; i < std::min (b, o.l.size()); ++i) { s += 0.5 * ((double) o.l[i] * o.l[i] + (double) o.r[i] * o.r[i]); ++c; }
    return 10 * std::log10 (s / std::max<size_t> (c, 1) + 1e-20);
}
static double peakDb (const Out& o)
{
    float p = 0; for (size_t i = 0; i < o.l.size(); ++i) p = std::max (p, std::max (std::fabs (o.l[i]), std::fabs (o.r[i])));
    return 20 * std::log10 (p + 1e-12);
}
static bool finite (const Out& o) { for (size_t i = 0; i < o.l.size(); ++i) if (! std::isfinite (o.l[i]) || ! std::isfinite (o.r[i])) return false; return true; }

static float centroid (const Out& o, size_t start, size_t len)
{
    // spectral centroid by a slow DFT on 1024 log-spaced bins (fine for a check)
    double num = 0, den = 0;
    for (int b = 0; b < 200; ++b)
    {
        const double f = 60.0 * std::pow (12000.0 / 60.0, b / 199.0);
        double re = 0, im = 0;
        for (size_t i = 0; i < len && start + i < o.l.size(); ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2 * M_PI * i / (len - 1));
            const double x = (o.l[start + i] + o.r[start + i]) * w;
            re += x * std::cos (2 * M_PI * f * i / SR); im -= x * std::sin (2 * M_PI * f * i / SR);
        }
        const double m = std::sqrt (re * re + im * im);
        num += f * m; den += m;
    }
    return (float) (num / (den + 1e-20));
}

static PanelParams only (int panel)
{
    PanelParams p;
    p.strings = p.springs = p.plates = p.sample = 0.0f;
    (panel == 0 ? p.strings : panel == 1 ? p.springs : p.plates) = 1.0f;
    p.decay = 3.0f; p.release = 1.5f; p.hardness = 0.55f; p.material = 0.5f;
    return p;
}
static GardenParams quietBox() { GardenParams g; g.box = 0.0f; g.sympathy = 0.0f; g.coupling = 0.0f; return g; }

int main (int argc, char** argv)
{
    const std::string what = argc > 1 ? argv[1] : "levels";
    const char* pn[3] = { "Strings", "Bars", "Plates" };
    const char* en[4] = { "Pluck", "Strike", "Bow", "Wind" };

    if (what == "levels")
    {
        // loudness while playing (first 1.5 s), per object and excite, at three notes; trims printed at the end
        double table[3][4] = {};
        for (int pnl = 0; pnl < 3; ++pnl)
            for (int ex = 0; ex < 4; ++ex)
            {
                double sum = 0; std::printf ("%-7s %-6s", pn[pnl], en[ex]);
                for (int note : { 40, 60, 80 })
                {
                    auto pp = only (pnl); pp.excite = ex;
                    auto o = playGarden (pp, quietBox(), note, 0.8f, 1.6f, 2.0f);
                    const double r = rmsDb (o, 0, (size_t) (1.5f * SR));
                    std::printf ("  n%d %6.1f (pk %5.1f)%s", note, r, peakDb (o), finite (o) ? "" : " NaN!");
                    sum += r;
                }
                table[pnl][ex] = sum / 3.0;
                std::printf ("\n");
            }
        std::printf ("\nmean dB per object (cols Pluck Strike Bow Wind): \n");
        for (int pnl = 0; pnl < 3; ++pnl)
        {
            std::printf ("%-7s", pn[pnl]);
            for (int ex = 0; ex < 4; ++ex) std::printf (" %6.1f", table[pnl][ex]);
            std::printf ("\n");
        }
    }
    else if (what == "tune")
    {
        for (int pnl = 0; pnl < 3; ++pnl)
            for (int shape : { 0, 1, 2, 3, 4 })
            {
                if (pnl != 2 && shape > 0) continue;
                std::printf ("%-7s %s", pn[pnl], pnl == 2 ? (const char*[]) { "plate", "bowl", "bell", "membrane", "tube" }[shape] : "");
                for (int note : { 45, 57, 69, 81 })
                {
                    auto pp = only (pnl); pp.excite = kStrike; pp.material = 0.9f;
                    auto g = quietBox(); g.shape = shape; g.hitPos = 0.2f;
                    auto o = playGarden (pp, g, note, 0.8f, 2.0f, 1.5f);
                    std::vector<float> l (o.l.begin() + 4800, o.l.end());
                    // lowest strong spectral peak vs the note
                    const float f0 = 440.0f * std::pow (2.0f, (note - 69) / 12.0f);
                    double best = 0; float bf = 0;
                    for (float f = f0 * 0.8f; f < f0 * 1.25f; f += f0 * 0.0005f)
                    {
                        double re = 0, im = 0;
                        for (size_t i = 0; i < 32768 && i < l.size(); ++i) { re += l[i] * std::cos (2 * M_PI * f * i / SR); im -= l[i] * std::sin (2 * M_PI * f * i / SR); }
                        const double m = re * re + im * im;
                        if (m > best) { best = m; bf = f; }
                    }
                    std::printf ("  n%d %+6.1fc", note, 1200 * std::log2 (bf / f0));
                }
                std::printf ("\n");
            }
    }
    else if (what == "behave")
    {
        // mallet: harder hits should be brighter (shorter contact)
        for (int m = 0; m < kNumMallets; ++m)
        {
            auto pp = only (2); pp.excite = kStrike;
            auto g = quietBox(); g.mallet = m;
            auto soft = playGarden (pp, g, 57, 0.25f, 1.0f, 0.6f), hard = playGarden (pp, g, 57, 1.0f, 1.0f, 0.6f);
            std::printf ("mallet %d: centroid soft %6.0f Hz  hard %6.0f Hz  (level %5.1f / %5.1f dB)\n", m,
                         centroid (soft, 0, 4096), centroid (hard, 0, 4096), rmsDb (soft, 0, 9600), rmsDb (hard, 0, 9600));
        }
        // bow: a held bowed string should settle on its own pitch
        for (float pres : { 0.2f, 0.5f, 0.8f })
        {
            auto pp = only (0); pp.excite = kBow; pp.attack = 0.15f;
            auto g = quietBox(); g.pressure = pres;
            auto o = playGarden (pp, g, 55, 0.8f, 2.0f, 2.0f);
            std::vector<float> l (o.l.begin() + 24000, o.l.begin() + 72000), r (o.r.begin() + 24000, o.r.begin() + 72000);
            const auto pi = detectPitch (l, r, SR);
            std::printf ("bow pressure %.1f: pitch %.1f Hz (note 196.0), clear %d, conf %.2f, level %.1f dB\n", pres, pi.hz, (int) pi.pitched, pi.confidence, rmsDb (o, 24000, 72000));
        }
        // wind: the string should sing a harmonic of its note
        for (float w : { 0.1f, 0.4f, 0.7f })
        {
            auto pp = only (0); pp.excite = kWind; pp.attack = 0.3f;
            auto g = quietBox(); g.wind = w; g.gust = 0.0f;
            auto o = playGarden (pp, g, 45, 0.8f, 3.0f, 3.0f);
            std::vector<float> l (o.l.begin() + 48000, o.l.begin() + 120000), r (o.r.begin() + 48000, o.r.begin() + 120000);
            const auto pi = detectPitch (l, r, SR);
            const float f0 = 110.0f;
            std::printf ("wind %.1f: strongest pitch %.1f Hz = harmonic %.2f of 110 Hz (clear %d), level %.1f dB\n", w, pi.hz, pi.hz / f0, (int) pi.pitched, rmsDb (o, 48000, 120000));
        }
        // box + sympathy: does the box ring and the sympathetic strings answer
        {
            auto pp = only (0); pp.excite = kPluck;
            GardenParams g; g.box = 0.8f; g.sympathy = 0.8f; g.coupling = 0.5f;
            auto a = playGarden (pp, quietBox(), 48, 0.8f, 0.3f, 3.0f), b = playGarden (pp, g, 48, 0.8f, 0.3f, 3.0f);
            std::printf ("box+sympathy: tail 1.5-3 s %.1f dB vs %.1f dB without\n", rmsDb (b, 72000, 144000), rmsDb (a, 72000, 144000));
        }
        // learned object from a synthetic two-partial sound
        {
            auto s = std::make_shared<SampleData>();
            s->sampleRate = SR;
            s->l.resize (48000);
            for (size_t i = 0; i < s->l.size(); ++i)
            {
                const float t = (float) i / SR;
                s->l[i] = 0.5f * std::sin (2 * kPi * 300.0f * t) * std::exp (-t / 0.4f) + 0.3f * std::sin (2 * kPi * 1130.0f * t) * std::exp (-t / 0.15f);
            }
            s->r = s->l;
            s->pitch = detectPitch (s->l, s->r, SR);
            s->modes = analyzeModes (s->l, s->r, SR);
            std::printf ("learned modes (expect 300 Hz T60 %.2f s, 1130 Hz T60 %.2f s):\n", 0.4f * 6.9078f, 0.15f * 6.9078f);
            for (size_t k = 0; k < std::min<size_t> (4, s->modes.hz.size()); ++k)
                std::printf ("   %7.1f Hz  amp %.2f  T60 %.2f s\n", s->modes.hz[k], s->modes.amp[k], s->modes.t60[k]);
        }
    }
    else if (what == "mallet")
    {
        // mean Strike loudness over the three objects and notes 48/60/76, per mallet and hardness; prints the trims that
        // land each at the felt/0.5 level +-4 dB from soft to hard (add them to malletTrimDb)
        double ref = 0; double tab[4][3] = {}; float pks[4][3] = {};
        for (int mal = 0; mal < 4; ++mal)
            for (int hi = 0; hi < 3; ++hi)
            {
                double sum = 0; float pk = -200;
                for (int pnl = 0; pnl < 3; ++pnl)
                    for (int note : { 48, 60, 76 })
                    {
                        auto pp = only (pnl); pp.excite = kStrike; pp.hardness = 0.5f * hi;
                        auto g = quietBox(); g.mallet = mal;
                        auto o = playGarden (pp, g, note, 1.0f, 1.0f, 1.2f);
                        sum += rmsDb (o, 0, (size_t) SR); pk = std::max (pk, (float) peakDb (o));
                    }
                tab[mal][hi] = sum / 9; pks[mal][hi] = pk;
            }
        ref = tab[0][1];
        for (int mal = 0; mal < 4; ++mal)
        {
            std::printf ("mallet %d:", mal);
            for (int hi = 0; hi < 3; ++hi) std::printf ("  h%.1f %6.1f dB (pk %5.1f)", 0.5 * hi, tab[mal][hi], pks[mal][hi]);
            std::printf ("   add { %.1ff, %.1ff, %.1ff }\n", ref - 4 - tab[mal][0], ref - tab[mal][1], ref + 4 - tab[mal][2]);
        }
    }
    else if (what == "hard")
    {
        // Strike loudness vs mallet and hardness (vel 1), and Bow vs velocity and pressure
        for (int pnl = 0; pnl < 3; ++pnl)
        {
            std::printf ("%-7s strike:", pn[pnl]);
            for (int mal = 0; mal < 4; ++mal)
                for (float h : { 0.0f, 0.5f, 1.0f })
                {
                    auto pp = only (pnl); pp.excite = kStrike; pp.hardness = h;
                    auto g = quietBox(); g.mallet = mal;
                    auto o = playGarden (pp, g, 60, 1.0f, 1.0f, 1.2f);
                    std::printf (" m%d/h%.1f %5.1f|%5.1f", mal, h, rmsDb (o, 0, (size_t) SR), peakDb (o));
                }
            std::printf ("\n%-7s bow:   ", pn[pnl]);
            for (float vel : { 0.003f, 0.1f, 0.5f, 1.0f })
                for (float pr : { 0.0f, 0.5f, 1.0f })
                {
                    auto pp = only (pnl); pp.excite = kBow;
                    auto g = quietBox(); g.pressure = pr;
                    auto o = playGarden (pp, g, 60, vel, 2.0f, 2.2f);
                    std::printf (" v%.3f/p%.1f %5.1f|%5.1f", vel, pr, rmsDb (o, 0, (size_t) (2 * SR)), peakDb (o));
                }
            std::printf ("\n");
        }
    }
    else if (what == "learned")
    {
        // Panel IV as an object: loudness per excite mode for three kinds of sample (plates are the reference row)
        auto mk = [] (int kind) {
            auto s = std::make_shared<SampleData>(); s->sampleRate = SR; s->l.resize (72000);
            Rng r; r.seed (3 + (unsigned) kind);
            for (size_t i = 0; i < s->l.size(); ++i)
            {
                const float t = (float) i / SR;
                s->l[i] = kind == 0 ? 0.5f * std::sin (2 * kPi * 300.0f * t) * std::exp (-t / 0.4f) + 0.3f * std::sin (2 * kPi * 1130.0f * t) * std::exp (-t / 0.15f)
                        : kind == 1 ? r.bi() * std::exp (-t * 20.0f) + std::sin (t * 2000.0f) * std::exp (-t * 3.0f)
                                    : 0.4f * (std::sin (2 * kPi * 220.0f * t) + 0.5f * std::sin (2 * kPi * 440.0f * t) + 0.3f * std::sin (2 * kPi * 661.0f * t)) * std::exp (-t / 1.2f);
            }
            s->r = s->l; s->pitch = detectPitch (s->l, s->r, SR); s->modes = analyzeModes (s->l, s->r, SR);
            return std::shared_ptr<const SampleData> (s);
        };
        for (int kind = 0; kind < 3; ++kind)
        {
            auto smp = mk (kind);
            std::printf ("sample %d (%zu modes):", kind, smp->modes.hz.size());
            for (int ex = 0; ex < 4; ++ex)
            {
                double sum = 0; float pk = 0;
                for (int note : { 40, 60, 80 })
                {
                    PanelParams pp; pp.strings = pp.springs = pp.plates = 0.0f; pp.sample = 1.0f; pp.excite = ex;
                    auto g = quietBox(); g.smpMode = kSmpObject;
                    auto o = playGarden (pp, g, note, 0.8f, 1.6f, 2.0f, smp);
                    sum += rmsDb (o, 0, (size_t) (1.5f * SR)); pk = std::max (pk, (float) peakDb (o) + 200.0f);
                }
                std::printf ("  %s %6.1f (pk %5.1f)", en[ex], sum / 3, pk - 200.0f);
            }
            std::printf ("\n");
        }
    }
    else if (what == "res")
    {
        // resonator wet level vs input level, per object (mix 100 %), on drums-like bursts and on a held chord
        for (int o = 0; o < 5; ++o)
        {
            std::printf ("object %d:", o);
            for (float dec : { 0.5f, 3.0f, 20.0f })
            for (int src = 0; src < 2; ++src)
            {
                Resonator rz; rz.prepare (48000.0);
                ResonatorParams rp; rp.on = 1; rp.object = o; rp.mix = 1.0f; rp.decay = dec;
                Rng r; r.seed (7);
                const int N = 48000 * 6;
                std::vector<float> L (512), R (512);
                double ein = 0, eout = 0; float pk = 0;
                for (int b = 0; b * 512 < N; ++b)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const int t = b * 512 + i;
                        float x;
                        if (src == 0) { const float ph = (float) (t % 24000) / 48000.0f; x = 0.5f * r.bi() * std::exp (-ph * 30.0f); }
                        else x = 0.15f * (std::sin (t * 2 * 3.14159f * 130.8f / 48000) + std::sin (t * 2 * 3.14159f * 196.0f / 48000) + std::sin (t * 2 * 3.14159f * 261.6f / 48000));
                        L[(size_t) i] = R[(size_t) i] = x;
                        ein += x * x;
                    }
                    rz.process (L.data(), R.data(), 512, rp);
                    for (int i = 0; i < 512; ++i) { eout += 0.5 * (L[(size_t) i] * L[(size_t) i] + R[(size_t) i] * R[(size_t) i]); pk = std::max (pk, std::fabs (L[(size_t) i])); }
                }
                std::printf ("  d%.1f %s %+5.1f dB (pk %.2f)", dec, src ? "chord" : "drums", 10 * std::log10 (eout / ein), pk);
            }
            std::printf ("\n");
        }
    }
    else if (what == "fuzz")
    {
        int bad = 0; float worst = 0;
        const int only = argc > 2 ? std::atoi (argv[2]) : -1;
        const int nTrials = argc > 3 ? std::atoi (argv[3]) : 120;
        struct Res { float pk, late; bool nan; };
        auto run = [] (Params p, double sr, float vel, unsigned seed) {
            Engine e; e.prepare (sr, 512);
            Rng nr; nr.seed (seed);
            std::vector<float> L (512), R (512);
            Res o { 0, 0, false };
            const int playBlocks = (int) (6.0 * 48000 / 512), totalBlocks = (int) (16.0 * 48000 / 512);
            for (int b = 0; b < totalBlocks; ++b)
            {
                if (b < playBlocks && b % 40 == 0) for (int k = 0; k < 4; ++k) e.noteOn (24 + (int) (nr.next() * 84), vel, p);
                if (b % 40 == 30 || b == playBlocks) e.allNotesOff (p);
                e.process (nullptr, nullptr, L.data(), R.data(), 512, p, 120.0f);
                for (int i = 0; i < 512; ++i)
                {
                    const float x = std::max (std::fabs (L[(size_t) i]), std::fabs (R[(size_t) i]));
                    if (! std::isfinite (x)) o.nan = true;
                    o.pk = std::max (o.pk, x);
                    if (b > totalBlocks - 94) o.late = std::max (o.late, x);
                }
            }
            return o;
        };
        Rng r; r.seed (99);
        for (int trial = 0; trial < nTrials; ++trial)
        {
            Params p;
            p.engineMode = kGardenEngine;
            auto rnd = [&r] { return r.next(); };
            auto ext = [&r] { const float x = r.next(); return x < 0.25f ? 0.0f : (x > 0.75f ? 1.0f : r.next()); };
            auto& g = p.garden;
            g.mallet = (int) (rnd() * 4); g.pressure = ext(); g.wind = ext(); g.gust = ext(); g.hitPos = ext(); g.micPos = ext();
            g.stiffness = ext(); g.glide = ext(); g.boing = ext(); g.wobble = ext(); g.shape = (int) (rnd() * 5); g.tone = ext();
            g.box = ext(); g.coupling = ext(); g.sympathy = ext(); g.symKey = (int) (rnd() * 12); g.symChord = (int) (rnd() * 6); g.rattle = ext();
            p.panels.excite = (int) (rnd() * 4); p.panels.hardness = ext(); p.panels.decay = 0.1f + 19.9f * ext(); p.panels.material = ext();
            p.panels.strings = ext(); p.panels.springs = ext(); p.panels.plates = ext(); p.panels.attack = rnd(); p.panels.release = 0.01f + 9.99f * ext();
            p.micGain = 1.0f; p.micDrive = 0.0f; p.contactEq = 0; p.bodyRes = 0.0f; p.bodyTone = 1.0f;
            for (auto& a : p.alter) a.on = 0;
            p.panels.decay = std::min (p.panels.decay, 6.0f);
            const float vel = trial % 2 ? 1.0f : 0.003f; // loud and near-silent hits
            const double sr = trial % 3 == 0 ? 96000.0 : 48000.0;
            if (only >= 0 && trial != only) continue;
            const Res o = run (p, sr, vel, 1000u + (unsigned) trial);
            const float pk = o.pk;
            worst = std::max (worst, pk);
            // unstable = NaN, absurd level, or still loud 10 s after the last note (decays capped at 6 s, release <= 10 s)
            const bool growing = o.late > 0.5f * pk && o.late > 1.0e-3f && p.panels.release < 9.0f;
            if (growing) std::printf ("  (still ringing: late %.3f vs peak %.3f, release %.1f)\n", o.late, pk, p.panels.release);
            if (o.nan || pk > (vel < 0.01f ? 1.0f : 16.0f) || growing)
            {
                ++bad;
                std::printf ("trial %d: %s peak %.2f (vel %.3f) excite %d mallet %d shape %d box %.2f coup %.2f sym %.2f rattle %.2f pres %.2f str %.2f spr %.2f pl %.2f hard %.2f tone %.2f\n",
                             trial, o.nan ? "NaN" : "", pk, vel, p.panels.excite, g.mallet, g.shape, g.box, g.coupling, g.sympathy, g.rattle, g.pressure,
                             p.panels.strings, p.panels.springs, p.panels.plates, p.panels.hardness, g.tone);
            }
            if (only >= 0)
            {
                auto v = [&] (const char* what2, auto fn) { Params q = p; fn (q); std::printf ("   %-12s peak %.2f\n", what2, run (q, sr, vel, 1000u + (unsigned) trial).pk); };
                v ("as is", [] (Params&) {});
                v ("no sym", [] (Params& q) { q.garden.sympathy = 0; });
                v ("no rattle", [] (Params& q) { q.garden.rattle = 0; });
                v ("no box", [] (Params& q) { q.garden.box = 0; });
                v ("no coupling", [] (Params& q) { q.garden.coupling = 0; });
                v ("strings only", [] (Params& q) { q.panels.springs = 0; q.panels.plates = 0; });
                v ("springs only", [] (Params& q) { q.panels.strings = 0; q.panels.plates = 0; });
                v ("plates only", [] (Params& q) { q.panels.strings = 0; q.panels.springs = 0; });
                v ("tone .5", [] (Params& q) { q.garden.tone = 0.5f; });
                v ("hard .5", [] (Params& q) { q.panels.hardness = 0.5f; });
            }
        }
        std::printf ("fuzz: %d bad of 120, worst peak (relative to velocity) %.2f\n", bad, worst);
    }
    else if (what == "cpu")
    {
        Engine e; e.prepare (48000.0, 512);
        Params p; p.engineMode = kGardenEngine;
        p.panels.strings = p.panels.springs = p.panels.plates = p.panels.sample = 1.0f;
        p.garden.box = 1.0f; p.garden.sympathy = 1.0f; p.garden.rattle = 0.5f; p.garden.smpMode = kSmpBoth; p.garden.shape = kShapeBowl;
        auto s = std::make_shared<SampleData>(); s->sampleRate = SR; s->l.resize (96000);
        Rng r; for (size_t i = 0; i < s->l.size(); ++i) { const float t = (float) i / SR; s->l[i] = r.bi() * std::exp (-t * 20.0f) + std::sin (t * 2000.0f) * std::exp (-t * 3.0f); }
        s->r = s->l; s->pitch = detectPitch (s->l, s->r, SR); s->modes = analyzeModes (s->l, s->r, SR);
        e.setSample (s);
        for (int ex : { kPluck, kBow })
        {
            p.panels.excite = ex;
            for (int a = 0; a < 3; ++a) { p.alter[a].on = 1; p.alter[a].mode = a == 2 ? 1 : 2; }
            std::vector<float> L (512), R (512);
            for (int k = 0; k < 8; ++k) e.noteOn (40 + k * 5, 0.9f, p);
            const auto t0 = std::chrono::steady_clock::now();
            const int blocks = (int) (10.0 * 48000 / 512);
            for (int b = 0; b < blocks; ++b) { if (ex == kPluck && b % 90 == 0) for (int k = 0; k < 8; ++k) e.noteOn (40 + k * 5, 0.9f, p); e.process (nullptr, nullptr, L.data(), R.data(), 512, p, 120.0f); }
            const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            std::printf ("worst case (8 voices, every object, sample object, box, sympathy, rattle, 3 Alters, %s): %.1f%% of one core\n", ex == kPluck ? "plucked" : "bowed", 100.0 * sec / 10.0);
        }
    }
    return 0;
}
