// Offline preview renderer for Eden. Writes 16-bit WAVs (-3 dB headroom) and prints level stats per segment.
#include "../engine/EdnEngine.h"
#include <cstdio>
#include <functional>
#include <string>

using namespace edn;

struct Ev { float t; int note; float vel; float dur; };
static const float SR = 48000.0f;

struct Out
{
    std::vector<float> l, r;
    void append (const std::vector<float>& a, const std::vector<float>& b) { l.insert (l.end(), a.begin(), a.end()); r.insert (r.end(), b.begin(), b.end()); }
};

static void writeWav (const std::string& path, const Out& o)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (! f) { std::perror (path.c_str()); return; }
    const uint32_t n = (uint32_t) o.l.size(), bytes = n * 2 * 2;
    auto u32 = [f] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [f] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (1); u16 (2); u32 ((uint32_t) SR); u32 ((uint32_t) SR * 4); u16 (4); u16 (16);
    std::fwrite ("data", 1, 4, f); u32 (bytes);
    for (uint32_t i = 0; i < n; ++i)
        for (float s : { o.l[i], o.r[i] })
        {
            const int v = (int) std::lround (clampf (s * 0.7f, -1.0f, 0.99997f) * 32767.0f); // -3 dB headroom
            const int16_t q = (int16_t) v;
            std::fwrite (&q, 2, 1, f);
        }
    std::fclose (f);
}

static double timeCursor = 0.0;

// Render one segment with a fresh engine; returns stats.
static void scene (Out& out, const char* label, Params p, const std::vector<Ev>& evs, float seconds,
                   std::function<void (Params&, float)> autom = nullptr, const float* inL = nullptr, const float* inR = nullptr)
{
    Engine e;
    e.prepare (SR, 256);
    const int total = (int) (seconds * SR);
    std::vector<float> L ((size_t) total), R ((size_t) total);
    struct Pending { int on, off; int note; float vel; };
    std::vector<Pending> pend;
    for (auto& ev : evs) pend.push_back ({ (int) (ev.t * SR), (int) ((ev.t + ev.dur) * SR), ev.note, ev.vel });
    for (int pos = 0; pos < total; pos += 256)
    {
        const int n = std::min (256, total - pos);
        if (autom) autom (p, (float) pos / SR);
        for (auto& q : pend)
        {
            if (q.on >= pos && q.on < pos + n) e.noteOn (q.note, q.vel, p);
            if (q.off >= pos && q.off < pos + n) e.noteOff (q.note, p);
        }
        e.process (inL ? inL + pos : nullptr, inR ? inR + pos : nullptr, L.data() + pos, R.data() + pos, n, p, 110.0f);
    }
    double sum = 0; float pk = 0; bool bad = false;
    int act = 0;
    for (int i = 0; i < total; ++i)
    {
        if (! std::isfinite (L[(size_t) i]) || ! std::isfinite (R[(size_t) i])) bad = true;
        pk = std::max (pk, std::max (std::fabs (L[(size_t) i]), std::fabs (R[(size_t) i])));
        const double m = 0.5 * ((double) L[(size_t) i] * L[(size_t) i] + (double) R[(size_t) i] * R[(size_t) i]);
        if (m > 1e-6) { sum += m; ++act; }
    }
    const double rms = act ? std::sqrt (sum / act) : 0.0;
    const float tail = std::max (std::fabs (L.back()), std::fabs (R.back()));
    const int mm = (int) (timeCursor / 60.0), ss = (int) timeCursor % 60;
    std::printf ("%d:%02d  %-34s peak %6.1f dB  rms %6.1f dB  end %6.1f dB%s\n", mm, ss, label,
                 20 * std::log10 (pk + 1e-9), 20 * std::log10 (rms + 1e-9), 20 * std::log10 (tail + 1e-9), bad ? "  NaN!" : "");
    timeCursor += seconds;
    out.append (L, R);
}

static std::vector<Ev> motif (float start, float step, std::initializer_list<int> notes, float vel = 0.85f, float dur = 0.4f)
{
    std::vector<Ev> v; float t = start;
    for (int n : notes) { v.push_back ({ t, n, vel, dur }); t += step; }
    return v;
}

static Params basePanels()
{
    Params p;
    p.engineMode = kClassic; // these previews are the Classic engine
    for (auto& a : p.alter) a.on = 0;
    p.panels.strings = 0; p.panels.springs = 0; p.panels.plates = 0; p.panels.sample = 0;
    p.contactEq = 1; p.bodyRes = 0.25f; p.bodyTone = 0.8f; p.micDrive = 0.1f;
    p.panels.decay = 3.0f; p.panels.release = 1.5f; p.panels.hardness = 0.55f;
    return p;
}

static Params garden() // the source used for the effect demos
{
    Params p = basePanels();
    p.panels.strings = 0.85f; p.panels.springs = 0.55f; p.panels.plates = 0.35f;
    p.panels.excite = kPluck; p.panels.decay = 2.5f;
    return p;
}

static std::vector<Ev> gardenPhrase()
{
    auto v = motif (0.1f, 0.27f, { 62, 69, 74, 72, 69, 65, 67, 74 }, 0.8f, 0.2f);
    auto w = motif (2.4f, 0.0f, { 50 }, 0.9f, 0.6f);
    v.insert (v.end(), w.begin(), w.end());
    return v;
}

int main (int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : "renders";
    const char* exName[4] = { "Pluck", "Strike", "Bow", "Wind" };

    // ---------- 1: panels ----------
    {
        Out o; timeCursor = 0;
        std::printf ("\n== 1 Panels ==\n");
        const char* panelName[3] = { "Strings", "Springs", "Plates" };
        for (int pnl = 0; pnl < 3; ++pnl)
            for (int ex = 0; ex < 4; ++ex)
            {
                Params p = basePanels();
                (pnl == 0 ? p.panels.strings : pnl == 1 ? p.panels.springs : p.panels.plates) = 0.85f;
                p.panels.excite = ex;
                std::vector<Ev> evs;
                if (ex < 2) evs = motif (0.05f, 0.33f, { 48, 55, 60, 63, 67, 72 }, 0.85f, 0.3f);
                else { evs = { { 0.05f, 55, 0.8f, 1.6f }, { 0.05f, 62, 0.7f, 1.6f }, { 1.9f, 60, 0.8f, 1.4f }, { 1.9f, 67, 0.7f, 1.4f } }; }
                if (pnl == 2 && ex == 0) p.panels.material = 0.15f; // wood
                if (pnl == 2 && ex == 1) p.panels.material = 0.9f;  // brass
                char lab[64]; std::snprintf (lab, sizeof lab, "%s / %s%s", panelName[pnl], exName[ex],
                                             pnl == 2 && ex == 0 ? " (wood)" : pnl == 2 && ex == 1 ? " (brass)" : "");
                scene (o, lab, p, evs, 4.5f);
            }
        Params p = basePanels();
        p.panels.strings = 0.8f; p.panels.springs = 0.6f; p.panels.plates = 0.5f;
        for (int ex = 0; ex < 4; ++ex)
        {
            p.panels.excite = ex;
            std::vector<Ev> evs = ex < 2 ? motif (0.05f, 0.33f, { 50, 57, 62, 65, 69, 74 }, 0.85f, 0.3f)
                                         : std::vector<Ev> { { 0.05f, 50, 0.8f, 1.7f }, { 0.05f, 57, 0.7f, 1.7f }, { 0.05f, 65, 0.6f, 1.7f } };
            char lab[64]; std::snprintf (lab, sizeof lab, "All three / %s", exName[ex]);
            scene (o, lab, p, evs, 4.5f);
        }
        writeWav (dir + "/1_Panels.wav", o);
    }

    // ---------- 2/3: Alters ----------
    struct Fx { int mode; float mix, x, y, f; };
    const Fx a1[7] = { { 0, 0.45f, 0.45f, 0.6f, 0.4f }, { 1, 0.6f, 0.4f, 0.65f, 0.5f }, { 2, 0.5f, 0.75f, 0.7f, 0.55f },
                       { 3, 0.55f, 0.7f, 0.6f, 0.6f }, { 4, 1.0f, 0.55f, 0.25f, 0.6f }, { 5, 0.5f, 0.79f, 0.65f, 0.5f },
                       { 6, 1.0f, 0.35f, 0.7f, 0.5f } };
    const Fx a2[7] = { { 0, 0.45f, 0.5f, 0.6f, 0.45f }, { 1, 0.55f, 0.9f, 0.6f, 0.4f }, { 2, 0.5f, 0.6f, 0.7f, 0.55f },
                       { 3, 0.6f, 0.45f, 0.5f, 0.5f }, { 4, 0.8f, 0.6f, 0.5f, 0.5f }, { 5, 0.6f, 0.2f, 0.4f, 0.5f },
                       { 6, 0.8f, 0.6f, 0.4f, 0.5f } };
    for (int k = 0; k < 2; ++k)
    {
        Out o; timeCursor = 0;
        std::printf ("\n== %d Alter %d ==\n", k + 2, k + 1);
        scene (o, "Dry (no effect)", garden(), gardenPhrase(), 4.5f);
        for (int m = 0; m < 7; ++m)
        {
            const Fx& fx = k == 0 ? a1[m] : a2[m];
            Params p = garden();
            AlterParams& a = p.alter[k == 0 ? 0 : 2];
            a.on = 1; a.mode = fx.mode; a.mix = fx.mix; a.x = fx.x; a.y = fx.y; a.filter = fx.f;
            scene (o, alterModeName (k == 0 ? kAlter1 : kAlter2, m), p, gardenPhrase(), 7.0f);
        }
        writeWav (dir + "/" + std::to_string (k + 2) + "_Alter" + std::to_string (k + 1) + ".wav", o);
    }

    // ---------- 4: Clock, routing, freeze ----------
    {
        Out o; timeCursor = 0;
        std::printf ("\n== 4 Clock, routing, freeze ==\n");
        for (float c : { 1.0f, 0.6f, 0.3f })
        {
            Params p = garden();
            p.alter[0].on = 1; p.alter[0].mode = 0; p.alter[0].mix = 0.45f; p.alter[0].x = 0.4f; p.alter[0].y = 0.6f; p.alter[0].clock = c;
            p.alter[1].on = 1; p.alter[1].mode = 2; p.alter[1].mix = 0.4f; p.alter[1].x = 0.6f; p.alter[1].y = 0.6f; p.alter[1].clock = c;
            char lab[64]; std::snprintf (lab, sizeof lab, "Delay > Plate, Clock %d%%", (int) (c * 100));
            scene (o, lab, p, gardenPhrase(), 6.5f);
        }
        {
            Params p = garden();
            p.alter[0].on = 1; p.alter[0].mode = 0; p.alter[0].mix = 0.5f; p.alter[0].x = 0.4f; p.alter[0].y = 0.85f;
            scene (o, "Clock swept down on the echoes", p, gardenPhrase(), 8.0f, [] (Params& q, float t)
                   { q.alter[0].clock = t < 2.5f ? 1.0f : std::max (0.15f, 1.0f - (t - 2.5f) * 0.25f); });
        }
        // full "garden" patch, series: Granular > Huge Plate > Palindrome, bowed chords
        {
            Params p = basePanels();
            p.panels.strings = 0.7f; p.panels.springs = 0.6f; p.panels.plates = 0.6f; p.panels.excite = kBow;
            p.panels.attack = 0.3f; p.panels.release = 2.0f; p.panels.material = 0.8f;
            p.alter[0] = { 1, 1, 1.0f, 0.4f, 0.5f, 0.6f, 0.5f, 1.0f };
            p.alter[1] = { 1, 2, 1.0f, 0.45f, 0.8f, 0.8f, 0.5f, 1.0f };
            p.alter[2] = { 1, 3, 1.0f, 0.35f, 0.4f, 0.4f, 0.5f, 1.0f };
            p.routing = kSeries;
            std::vector<Ev> evs = { { 0.1f, 50, 0.8f, 2.5f }, { 0.1f, 57, 0.7f, 2.5f }, { 0.1f, 64, 0.6f, 2.5f },
                                    { 3.0f, 48, 0.8f, 2.5f }, { 3.0f, 55, 0.7f, 2.5f }, { 3.0f, 62, 0.6f, 2.5f } };
            scene (o, "Series: Granular > Plate > Palindrome", p, evs, 10.0f);
            p.routing = kParallel;
            scene (o, "Same three, Parallel", p, evs, 10.0f);
        }
        // freeze: grab a loop of the plucks, keep playing over it
        {
            Params p = garden();
            p.alter[2] = { 1, 1, 1.0f, 0.45f, 0.75f, 0.6f, 0.45f, 1.0f };
            auto evs = gardenPhrase();
            auto more = motif (3.5f, 0.4f, { 74, 77, 81, 79, 74, 72 }, 0.7f, 0.25f);
            evs.insert (evs.end(), more.begin(), more.end());
            p.freezeLen = 0.55f;
            scene (o, "Freeze at 1.0 s, play on top", p, evs, 9.0f, [] (Params& q, float t) { q.freeze = (t > 1.0f && t < 7.0f) ? 1 : 0; });
        }
        writeWav (dir + "/4_Clock_Routing_Freeze.wav", o);
    }
    return 0;
}
