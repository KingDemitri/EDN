#pragma once
// Every automatable parameter is declared once here: id, name, range, default, and how it
// reaches the engine. The parameter layout, the audio-thread read and the presets all use it.
// EDN_FX = 1 builds the effect (no garden panels, audio input instead).
#include <juce_audio_processors/juce_audio_processors.h>
#include "EdnEngine.h"
#include <functional>

#ifndef EDN_FX
#define EDN_FX 0
#endif

struct ParamDef
{
    enum Kind { Float, Choice } kind;
    juce::String id, name;
    float lo = 0, hi = 1, def = 0, centre = 0; // centre > 0: skew so this value sits mid-travel
    juce::String unit;
    juce::StringArray choices;
    std::function<void (edn::Params&, float)> apply; // plain (denormalised) value
    float fxDef = -1.0f;                              // different default in EDN FX (if >= 0)
};

namespace eden
{
constexpr bool isFx = EDN_FX != 0;
inline const juce::StringArray& offOn() { static const juce::StringArray a { "Off", "On" }; return a; }

inline const juce::StringArray& noteNames() { static const juce::StringArray a { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return a; }
inline const juce::StringArray& chordNames() { static const juce::StringArray a { "Octaves", "Fifths", "Major", "Minor", "Sus", "Pentatonic" }; return a; }

inline const char* alterPrefix (int a) { static const char* p[] = { "a1_", "a2_", "a3_" }; return p[std::clamp (a, 0, 2)]; }
inline const char* alterTitle (int a) { static const char* p[] = { "ALTER 1A", "ALTER 1B", "ALTER 2" }; return p[std::clamp (a, 0, 2)]; }
inline edn::AlterKind alterKind (int a) { return a == 2 ? edn::kAlter2 : edn::kAlter1; }
inline juce::String alterId (int a, const char* suffix) { return juce::String (alterPrefix (a)) + suffix; }

inline juce::StringArray modeNames (int a)
{
    juce::StringArray s;
    for (int m = 0; m < edn::kAlterModes; ++m) s.add (edn::alterModeName (alterKind (a), m));
    return s;
}

inline const std::vector<ParamDef>& paramTable()
{
    static const std::vector<ParamDef> table = [] {
        using P = edn::Params;
        std::vector<ParamDef> v;
        auto fl = [&] (juce::String id, juce::String name, float lo, float hi, float def, float centre, juce::String unit,
                       std::function<void (P&, float)> f, float fxDef = -1.0f) {
            v.push_back ({ ParamDef::Float, id, name, lo, hi, def, centre, unit, {}, std::move (f), fxDef });
        };
        auto ch = [&] (juce::String id, juce::String name, juce::StringArray c, int def,
                       std::function<void (P&, float)> f, int fxDef = -1) {
            v.push_back ({ ParamDef::Choice, id, name, 0, (float) c.size() - 1, (float) def, 0, {}, c, std::move (f), (float) fxDef });
        };
        auto idx = [] (float x) { return (int) std::lround (x); };

        // ---- garden panels (instrument only)
        if (! isFx)
        {
            fl ("strings", "Strings", 0, 100, 80, 0, "%", [] (P& p, float x) { p.panels.strings = x / 100; });
            fl ("springs", "Springs", 0, 100, 50, 0, "%", [] (P& p, float x) { p.panels.springs = x / 100; });
            fl ("plates", "Plates", 0, 100, 40, 0, "%", [] (P& p, float x) { p.panels.plates = x / 100; });
            fl ("sample", "Sample", 0, 100, 70, 0, "%", [] (P& p, float x) { p.panels.sample = x / 100; });
            ch ("excite", "Excite", { "Pluck", "Strike", "Bow", "Wind" }, 0, [idx] (P& p, float x) { p.panels.excite = idx (x); });
            fl ("hardness", "Hardness", 0, 100, 55, 0, "%", [] (P& p, float x) { p.panels.hardness = x / 100; });
            fl ("attack", "Attack", 0, 4000, 0, 300, "ms", [] (P& p, float x) { p.panels.attack = x / 1000; });
            fl ("decay", "Decay", 0.1f, 20.0f, 3.0f, 3.0f, "s", [] (P& p, float x) { p.panels.decay = x; });
            fl ("release", "Release", 0.01f, 10.0f, 1.5f, 1.5f, "s", [] (P& p, float x) { p.panels.release = x; });
            fl ("material", "Material", 0, 100, 50, 0, "%", [] (P& p, float x) { p.panels.material = x / 100; });
            ch ("smpExcite", "Sample Excite", offOn(), 1, [idx] (P& p, float x) { p.panels.sampleExcite = idx (x); });
            ch ("smpLoop", "Sample Loop", offOn(), 0, [idx] (P& p, float x) { p.panels.sampleLoop = idx (x); });
            ch ("smpMatch", "Pitch Match", offOn(), 1, [idx] (P& p, float x) { p.panels.sampleMatch = idx (x); });
            fl ("smpTune", "Sample Tune", -12.0f, 12.0f, 0.0f, 0, "st", [] (P& p, float x) { p.panels.sampleTune = x; });
        }

        // ---- contact mic / input stage
        fl ("micGain", isFx ? "Input Gain" : "Mic Gain", 0, 400, 100, 100, "%", [] (P& p, float x) { p.micGain = x / 100; });
        fl ("micDrive", "Mic Drive", 0, 100, 10, 0, "%", [] (P& p, float x) { p.micDrive = x / 100; }, 0.0f);
        ch ("contactEq", "Contact EQ", offOn(), 1, [idx] (P& p, float x) { p.contactEq = idx (x); }, 0);
        fl ("bodyTone", "Body Tone", 0, 100, 80, 0, "%", [] (P& p, float x) { p.bodyTone = x / 100; }, 100.0f);
        fl ("bodyRes", "Resonance", 0, 100, 25, 0, "%", [] (P& p, float x) { p.bodyRes = x / 100; }, 0.0f);

        // ---- global
        ch ("routing", "Routing", { "Parallel", "2 + 1", "Series" }, 2, [idx] (P& p, float x) { p.routing = idx (x); });
        ch ("freeze", "Freeze", offOn(), 0, [idx] (P& p, float x) { p.freeze = idx (x); });
        fl ("freezeLen", "Freeze Length", 0.1f, 2.0f, 0.5f, 0.5f, "s",
            [] (P& p, float x) { p.freezeLen = std::log (std::max (0.1f, x) / 0.1f) / std::log (20.0f); });
        ch ("sync", "Sync", offOn(), 0, [idx] (P& p, float x) { p.sync = idx (x); });
        fl ("outGain", "Output", -36.0f, 12.0f, 0.0f, 0, "dB", [] (P& p, float x) { p.outputDb = x; });

        // ---- three Alters
        for (int a = 0; a < 3; ++a)
        {
            static const char* names[] = { "Alter 1A ", "Alter 1B ", "Alter 2 " };
            const juce::String N = names[a];
            const int on = a == 2 ? 0 : 1;
            const int mode = a == 0 ? 0 : (a == 1 ? 2 : 0);
            ch (alterId (a, "on"), N + "On", offOn(), on, [a, idx] (P& p, float x) { p.alter[a].on = idx (x); });
            ch (alterId (a, "mode"), N + "Effect", modeNames (a), mode, [a, idx] (P& p, float x) { p.alter[a].mode = idx (x); });
            fl (alterId (a, "gain"), N + "Gain", 0, 400, 100, 100, "%", [a] (P& p, float x) { p.alter[a].gain = x / 100; });
            fl (alterId (a, "mix"), N + "Mix", 0, 100, a == 0 ? 30.0f : 35.0f, 0, "%", [a] (P& p, float x) { p.alter[a].mix = x / 100; });
            fl (alterId (a, "x"), N + "X", 0, 100, a == 1 ? 60.0f : 45.0f, 0, "%", [a] (P& p, float x) { p.alter[a].x = x / 100; });
            fl (alterId (a, "y"), N + "Y", 0, 100, a == 1 ? 60.0f : 50.0f, 0, "%", [a] (P& p, float x) { p.alter[a].y = x / 100; });
            fl (alterId (a, "filter"), N + "Filter", 0, 100, 50, 0, "%", [a] (P& p, float x) { p.alter[a].filter = x / 100; });
            fl (alterId (a, "clock"), N + "Clock", 0, 100, 100, 0, "%", [a] (P& p, float x) { p.alter[a].clock = x / 100; });
        }
        // ---- Garden engine (physical models; instrument only). Appended, so older automation keeps its place.
        if (! isFx)
        {
            ch ("engine", "Engine", { "Classic", "Garden" }, 1, [idx] (P& p, float x) { p.engineMode = idx (x); });
            ch ("mallet", "Mallet", { "Felt", "Rubber", "Wood", "Metal" }, 0, [idx] (P& p, float x) { p.garden.mallet = idx (x); });
            fl ("pressure", "Bow Pressure", 0, 100, 50, 0, "%", [] (P& p, float x) { p.garden.pressure = x / 100; });
            fl ("wind", "Wind Speed", 0, 100, 40, 0, "%", [] (P& p, float x) { p.garden.wind = x / 100; });
            fl ("gust", "Gusts", 0, 100, 30, 0, "%", [] (P& p, float x) { p.garden.gust = x / 100; });
            fl ("hitPos", "Hit Position", 0, 100, 28, 0, "%", [] (P& p, float x) { p.garden.hitPos = x / 100; });
            fl ("micPos", "Mic Position", 0, 100, 30, 0, "%", [] (P& p, float x) { p.garden.micPos = x / 100; });
            fl ("stiffness", "String Stiffness", 0, 100, 15, 0, "%", [] (P& p, float x) { p.garden.stiffness = x / 100; });
            fl ("glide", "String Glide", 0, 100, 25, 0, "%", [] (P& p, float x) { p.garden.glide = x / 100; });
            fl ("boing", "Spring Boing", 0, 100, 35, 0, "%", [] (P& p, float x) { p.garden.boing = x / 100; });
            fl ("wobble", "Bar Wobble", 0, 100, 30, 0, "%", [] (P& p, float x) { p.garden.wobble = x / 100; });
            ch ("shape", "Plate Shape", { "Plate", "Bowl", "Bell", "Membrane", "Tube" }, 0, [idx] (P& p, float x) { p.garden.shape = idx (x); });
            fl ("tone", "Tone", 0, 100, 50, 0, "%", [] (P& p, float x) { p.garden.tone = x / 100; });
            fl ("box", "Box", 0, 100, 50, 0, "%", [] (P& p, float x) { p.garden.box = x / 100; });
            fl ("coupling", "Coupling", 0, 100, 30, 0, "%", [] (P& p, float x) { p.garden.coupling = x / 100; });
            fl ("sympathy", "Sympathy", 0, 100, 0, 0, "%", [] (P& p, float x) { p.garden.sympathy = x / 100; });
            ch ("symKey", "Sympathy Key", noteNames(), 0, [idx] (P& p, float x) { p.garden.symKey = idx (x); });
            ch ("symChord", "Sympathy Tuning", chordNames(), 1, [idx] (P& p, float x) { p.garden.symChord = idx (x); });
            fl ("rattle", "Rattle", 0, 100, 0, 0, "%", [] (P& p, float x) { p.garden.rattle = x / 100; });
            ch ("smpMode", "Sample Mode", { "Play", "Object", "Both" }, 0, [idx] (P& p, float x) { p.garden.smpMode = idx (x); });
        }
        else
        {
            ch ("resOn", "Resonator", offOn(), 0, [idx] (P& p, float x) { p.res.on = idx (x); });
            ch ("resObject", "Resonator Object", { "Strings", "Bars", "Plate", "Bowl", "Bell" }, 0, [idx] (P& p, float x) { p.res.object = idx (x); });
            ch ("resKey", "Resonator Key", noteNames(), 0, [idx] (P& p, float x) { p.res.key = idx (x); });
            ch ("resOct", "Resonator Octave", { "1", "2", "3", "4", "5", "6" }, 2, [idx] (P& p, float x) { p.res.octave = idx (x) + 1; });
            ch ("resChord", "Resonator Tuning", chordNames(), 1, [idx] (P& p, float x) { p.res.chord = idx (x); });
            fl ("resDecay", "Resonator Decay", 0.1f, 20.0f, 3.0f, 3.0f, "s", [] (P& p, float x) { p.res.decay = x; });
            fl ("resMaterial", "Resonator Material", 0, 100, 60, 0, "%", [] (P& p, float x) { p.res.material = x / 100; });
            fl ("resMix", "Resonator Mix", 0, 100, 50, 0, "%", [] (P& p, float x) { p.res.mix = x / 100; });
        }
        if (isFx)
            ch ("bypass", "Bypass", offOn(), 0, [] (P&, float) {});
        return v;
    }();
    return table;
}

inline const ParamDef* findParam (const juce::String& id)
{
    for (auto& p : paramTable()) if (p.id == id) return &p;
    return nullptr;
}

inline float defaultFor (const ParamDef& d) { return (isFx && d.fxDef >= 0.0f) ? d.fxDef : d.def; }

// the help key for a parameter: Alter parameters share one entry across the three slots
inline juce::String helpKeyFor (const juce::String& id)
{
    if (id.startsWith ("a1_") || id.startsWith ("a2_") || id.startsWith ("a3_")) return "alter." + id.substring (3);
    return id;
}
} // namespace eden
