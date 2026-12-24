#include <numeric>
// Headless tests: drive the real processor and editor the way a host does.
// Built twice: EdenTest (instrument) and EdnFxTest (EDN_FX=1).
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <thread>
#if JUCE_LINUX
#include <X11/Xlib.h>
#endif

using namespace juce;

static int failures = 0;
#define CHECK(cond, msg) do { if (! (cond)) { ++failures; std::cout << "FAIL: " << msg << "  (" #cond ")" << std::endl; } else std::cout << "ok: " << msg << std::endl; } while (0)

struct FakeHead : AudioPlayHead
{
    double bpm = 110.0, ppq = 0.0; bool playing = true;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing);
        return p;
    }
};

// a tap-and-scrape test sound for Panel IV, synthesized here (no audio files in the repo)
static AudioBuffer<float> makeTap (double sr)
{
    AudioBuffer<float> b (2, (int) (0.6 * sr));
    Random r (5);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr;
        const float v = (float) ((r.nextFloat() * 2 - 1) * std::exp (-t / 0.015) * 0.8
                                 + std::sin (2 * MathConstants<double>::pi * 730 * t) * std::exp (-t / 0.12) * 0.4);
        b.setSample (0, i, v); b.setSample (1, i, v * 0.9f);
    }
    return b;
}

// a short drum-ish input for the effect
static float testInput (int i, double sr)
{
    const double t = std::fmod (i / sr, 0.5);
    uint32 h = (uint32) i * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; // same noise for the same sample index
    const double nz = (double) (h & 0xffffff) / 8388608.0 - 1.0;
    return (float) (std::sin (2 * MathConstants<double>::pi * 110 * t) * std::exp (-t / 0.08) * 0.5
                    + nz * std::exp (-t / 0.01) * 0.3);
}

struct Stats { double peak = 0, rms = 0, activeRms = 0; bool finite = true; };

// plays notes (instrument) or feeds test input (FX) for 'seconds'; notes are released at 'releaseAt'
static Stats run (EdenProcessor& p, double seconds, double sr = 48000, int block = 512, std::vector<float>* capture = nullptr,
                  bool playNotes = true, double releaseAt = 1.6, std::vector<float>* inCapture = nullptr)
{
    Stats st;
    AudioBuffer<float> buf (2, block);
    const int total = (int) (seconds * sr);
    double sum = 0, aSum = 0, wSum = 0; long long cnt = 0, aCnt = 0; int wCnt = 0; const int win = (int) (0.05 * sr);
    const int notes[] = { 50, 57, 62, 65, 69, 74 };
    for (int pos = 0; pos < total; pos += block)
    {
        MidiBuffer midi;
        buf.clear();
        if (! eden::isFx && playNotes)
        {
            for (int k = 0; k < 6; ++k)
            {
                const int on = (int) (k * 0.2 * sr), off = (int) (releaseAt * sr);
                if (on >= pos && on < pos + block) midi.addEvent (MidiMessage::noteOn (1, notes[k], (uint8) 100), on - pos);
                if (off >= pos && off < pos + block) midi.addEvent (MidiMessage::noteOff (1, notes[k]), off - pos);
            }
        }
        if (eden::isFx && playNotes && pos < (int) (releaseAt * sr))
            for (int i = 0; i < block; ++i) { const float v = testInput (pos + i, sr); buf.setSample (0, i, v); buf.setSample (1, i, v); }
        if (inCapture) for (int i = 0; i < block; ++i) inCapture->push_back (buf.getSample (0, i));
        p.processBlock (buf, midi);
        for (int i = 0; i < block; ++i)
        {
            const float l = buf.getSample (0, i), r = buf.getSample (1, i);
            if (! std::isfinite (l) || ! std::isfinite (r)) st.finite = false;
            st.peak = std::max (st.peak, (double) std::max (std::abs (l), std::abs (r)));
            const double m = 0.5 * ((double) l * l + (double) r * r);
            sum += m; ++cnt;
            wSum += m;
            if (++wCnt == win) { if (wSum / win > 1e-5) { aSum += wSum; aCnt += win; } wSum = 0; wCnt = 0; }
            if (capture) capture->push_back (l);
        }
    }
    st.rms = std::sqrt (sum / std::max (1LL, cnt));
    st.activeRms = std::sqrt (aSum / std::max (1LL, aCnt));
    return st;
}

static std::unique_ptr<EdenProcessor> make (double sr = 48000, int block = 512)
{
    auto p = std::make_unique<EdenProcessor>();
    p->setPlayConfigDetails (eden::isFx ? 2 : 0, 2, sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

static void pump (int ms)
{
    const auto end = juce::Time::getMillisecondCounter() + (uint32) ms;
    while (juce::Time::getMillisecondCounter() < end) MessageManager::getInstance()->runDispatchLoopUntil (10);
}

static void saveShot (Component& c, const File& f, float scale = 1.0f)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
    f.deleteFile();
    FileOutputStream os (f);
    PNGImageFormat().writeImageToStream (img, os);
}

static double diffDb (const std::vector<float>& a, const std::vector<float>& b, size_t from = 0)
{
    double d = 0, e = 0;
    for (size_t i = from; i < std::min (a.size(), b.size()); ++i) { d += (double) (a[i] - b[i]) * (a[i] - b[i]); e += (double) a[i] * a[i]; }
    return 10 * std::log10 ((d + 1e-20) / (e + 1e-20));
}

// ---------------------------------------------------------------------------------------------
static void testHelpCoverage()
{
    int missing = 0;
    for (auto& d : eden::paramTable()) if (edenhelp::helpFor (d.id).isEmpty()) { ++missing; std::cout << "  no help for " << d.id << std::endl; }
    for (int k = 0; k < 2; ++k)
        for (int m = 0; m < edn::kAlterModes; ++m)
            if (! edenhelp::table().count ("fx." + String (edn::alterModeName (k, m)))) { ++missing; std::cout << "  no help for effect " << edn::alterModeName (k, m) << std::endl; }
    CHECK (missing == 0, "every parameter and every effect has hover help (" + String ((int) eden::paramTable().size()) + " parameters)");
}

static void testPlays()
{
    auto p = make();
    const auto st = run (*p, 2.0);
    CHECK (st.finite && st.peak > 0.01, String (eden::isFx ? "input is processed" : "MIDI notes make sound") + " (peak " + String (st.peak, 3) + ")");
}

static void testSampleExcite()
{
    if (eden::isFx) return;
    auto p = make();
    p->loadSampleFromBuffer (makeTap (48000), 48000, "Test Tap");
    CHECK (p->currentSample() != nullptr && p->sampleName() == "Test Tap", "a sample loads into Panel IV");
    for (auto* id : { "strings", "springs", "plates" }) p->setParam (id, 0.0f);
    p->setParam ("sample", 100.0f);
    p->setParam ("smpExcite", 0.0f);
    const auto raw = run (*p, 1.0);
    CHECK (raw.peak > 0.01, "the sample plays on its own from MIDI");
    p->setParam ("sample", 0.0f);
    p->setParam ("strings", 80.0f);
    const auto off = run (*p, 1.0);
    p->setParam ("strings", 0.0f);
    p->setParam ("smpExcite", 1.0f);
    p->setParam ("strings", 80.0f);
    const auto on = run (*p, 1.0);
    CHECK (on.rms > off.rms * 1.05, "Excite: the sample rings the strings (" + String (Decibels::gainToDecibels (on.rms), 1) + " dB vs " + String (Decibels::gainToDecibels (off.rms), 1) + " dB)");
    p->clearSample();
    CHECK (p->currentSample() == nullptr, "clearing the sample works");
}

static AudioBuffer<float> makeTone (double hz, double sr, double seconds, bool saw)
{
    AudioBuffer<float> b (2, (int) (seconds * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr, ph = std::fmod (hz * t, 1.0);
        double v = saw ? (2.0 * ph - 1.0) * 0.5 : 0.0;
        if (! saw) for (int k = 1; k <= 6; ++k) v += std::sin (2 * MathConstants<double>::pi * hz * k * t) * 0.4 / k;
        v *= std::exp (-t / 0.8);
        b.setSample (0, i, (float) v); b.setSample (1, i, (float) v);
    }
    return b;
}

// one held note through Panel IV alone; returns the pitch Eden's own detector hears in the output
static float playedPitch (EdenProcessor& p, int note)
{
    const double sr = 48000;
    AudioBuffer<float> buf (2, 512);
    std::vector<float> L, R;
    for (int pos = 0; pos < (int) (1.0 * sr); pos += 512)
    {
        MidiBuffer m;
        if (pos == 0) m.addEvent (MidiMessage::noteOn (1, note, (uint8) 100), 0);
        buf.clear();
        p.processBlock (buf, m);
        for (int i = 0; i < 512; ++i) { L.push_back (buf.getSample (0, i)); R.push_back (buf.getSample (1, i)); }
    }
    MidiBuffer off; off.addEvent (MidiMessage::allNotesOff (1), 0); buf.clear(); p.processBlock (buf, off);
    run (p, 0.5, sr, 512, nullptr, false);
    return edn::detectPitch (L, R, sr).hz;
}

static float centsBetween (float a, float b) { return 1200.0f * std::log2 (std::max (a, 1.0f) / std::max (b, 1.0f)); }

static void testPitchMatch()
{
    if (eden::isFx) return;
    // the detector itself
    const auto d4 = makeTone (293.66, 44100, 1.5, false);
    std::vector<float> l (d4.getReadPointer (0), d4.getReadPointer (0) + d4.getNumSamples()), r = l;
    const auto pd = edn::detectPitch (l, r, 44100);
    CHECK (pd.pitched && std::abs (centsBetween (pd.hz, 293.66f)) < 10.0f, "detects a D tone's pitch (" + String (pd.hz, 2) + " Hz)");
    const auto lowSaw = makeTone (98.0, 48000, 1.5, true);
    std::vector<float> l2 (lowSaw.getReadPointer (0), lowSaw.getReadPointer (0) + lowSaw.getNumSamples());
    const auto ps = edn::detectPitch (l2, l2, 48000);
    CHECK (ps.pitched && std::abs (centsBetween (ps.hz, 98.0f)) < 10.0f, "detects a low saw's pitch (" + String (ps.hz, 2) + " Hz)");
    Random rnd (3);
    std::vector<float> nz (48000);
    for (auto& x : nz) x = rnd.nextFloat() * 2 - 1;
    const auto pn = edn::detectPitch (nz, nz, 48000);
    CHECK (! pn.pitched, "white noise is reported as having no clear pitch");
    const auto tap = makeTap (48000);
    std::vector<float> lt (tap.getReadPointer (0), tap.getReadPointer (0) + tap.getNumSamples()), rt (tap.getReadPointer (1), tap.getReadPointer (1) + tap.getNumSamples());
    const auto ptap = edn::detectPitch (lt, rt, 48000);
    CHECK (ptap.hz > 0.0f && std::abs (centsBetween (ptap.hz, 730.0f)) < 50.0f, "finds a tap's ringing tone (" + String (ptap.hz, 1) + " Hz, pitched " + String ((int) ptap.pitched) + ")");

    // playback through the plugin
    auto p = make();
    p->loadSampleFromBuffer (makeTone (293.66, 48000, 1.5, false), 48000, "D tone");
    for (auto* id : { "strings", "springs", "plates" }) p->setParam (id, 0.0f);
    for (int a = 0; a < 3; ++a) p->setParam (eden::alterId (a, "on"), 0.0f);
    p->setParam ("sample", 100.0f);
    p->setParam ("smpExcite", 0.0f);
    p->setParam ("smpMatch", 1.0f);
    const float c5 = 261.63f;
    const float on = playedPitch (*p, 60);
    CHECK (std::abs (centsBetween (on, c5)) < 15.0f, "Pitch Match on: a D sample played on C5 sounds as C (" + String (on, 1) + " Hz)");
    const float onG = playedPitch (*p, 67);
    CHECK (std::abs (centsBetween (onG, c5 * 1.4983f)) < 15.0f, "Pitch Match on: G5 sounds as G (" + String (onG, 1) + " Hz)");
    p->setParam ("smpMatch", 0.0f);
    const float off = playedPitch (*p, 60);
    CHECK (std::abs (centsBetween (off, 293.66f)) < 15.0f, "Pitch Match off: C5 plays the sample as recorded (" + String (off, 1) + " Hz)");
    p->setParam ("smpMatch", 1.0f);
    p->setParam ("smpTune", 2.0f);
    const float tuned = playedPitch (*p, 60);
    CHECK (std::abs (centsBetween (tuned, 293.66f)) < 15.0f, "Tune +2 st moves it up two semitones (" + String (tuned, 1) + " Hz)");
}

static void testUndo()
{
    auto u = make();
    u->checkpoint (false); // the starting state
    const float x0 = u->getParam ("a1_x");
    CHECK (! u->canUndo() && ! u->canRedo(), "a fresh instance has nothing to undo or redo");
    u->setParam ("a1_x", 12.0f); u->checkpoint();                // 1: a knob
    u->applyFactoryPreset (2); u->checkpoint();                  // 2: a preset
    const auto presetAfter = u->presetName;
    const float mixAfterPreset = u->getParam ("a1_mix");
    if (! eden::isFx) { u->loadSampleFromBuffer (makeTap (48000), 48000, "Tap"); u->checkpoint(); } // 3: a sample
    if (! eden::isFx)
    {
        CHECK (u->undo() && u->currentSample() == nullptr, "undo removes the loaded sample");
        CHECK (u->redo() && u->currentSample() != nullptr && u->sampleName() == "Tap", "redo brings the sample back");
        CHECK (u->undo(), "undo the sample again");
    }
    CHECK (u->presetName == presetAfter && std::abs (u->getParam ("a1_mix") - mixAfterPreset) < 1e-3f, "the preset is still there before undoing it");
    CHECK (u->undo() && std::abs (u->getParam ("a1_x") - 12.0f) < 1e-3f && u->presetName == "Init", "undo takes back the preset load (and its name)");
    CHECK (u->undo() && std::abs (u->getParam ("a1_x") - x0) < 1e-3f, "undo restores the knob");
    CHECK (! u->undo(), "undo stops at the start");
    CHECK (u->redo() && std::abs (u->getParam ("a1_x") - 12.0f) < 1e-3f, "redo reapplies the knob");
    CHECK (u->redo() && u->presetName == presetAfter, "redo reaches the preset");
    u->undo();
    u->setParam ("a1_y", 3.0f); u->checkpoint();
    CHECK (! u->canRedo(), "a new edit clears the redo steps");
    // host automation is tracked, not a step of its own
    const int steps = u->historySize();
    u->setParam ("a1_filter", 77.0f); u->checkpoint (false);
    CHECK (u->historySize() == steps, "host automation doesn't add undo steps");
    // the cap
    for (int i = 0; i < EdenProcessor::maxHistory + 20; ++i) { u->setParam ("a1_x", (float) (i % 100)); u->checkpoint(); }
    CHECK (u->historySize() <= EdenProcessor::maxHistory, "history is capped at " + String (EdenProcessor::maxHistory) + " steps");
    // a project load starts over
    MemoryBlock mb; u->getStateInformation (mb);
    u->setStateInformation (mb.getData(), (int) mb.getSize());
    pump (350);
    CHECK (! u->canUndo(), "loading a project starts a fresh undo history");
}

static void testNullAndBypass()
{
    if (! eden::isFx) return;
    auto p = make();
    // neutral: every Alter off, flat input stage
    for (int a = 0; a < 3; ++a) p->setParam (eden::alterId (a, "on"), 0.0f);
    p->setParam ("micGain", 100.0f); p->setParam ("micDrive", 0.0f); p->setParam ("contactEq", 0.0f);
    p->setParam ("bodyTone", 100.0f); p->setParam ("bodyRes", 0.0f); p->setParam ("outGain", 0.0f);
    std::vector<float> in, out;
    run (*p, 1.0, 48000, 512, &out, true, 2.0, &in);
    CHECK (diffDb (in, out) < -80.0, "null test: neutral settings pass the input through untouched (" + String (diffDb (in, out), 1) + " dB)");
    // bypass with everything on
    auto q = make();
    q->applyFactoryPreset (1);
    q->setParam ("bypass", 1.0f);
    std::vector<float> in2, out2;
    run (*q, 1.0, 48000, 512, &out2, true, 2.0, &in2);
    CHECK (diffDb (in2, out2, 4800) < -80.0, "bypass gives the untouched input (" + String (diffDb (in2, out2, 4800), 1) + " dB)");
    CHECK (q->getBypassParameter() != nullptr, "the host sees the bypass parameter");
}

static void testPresets()
{
    auto p = make();
    FakeHead head; p->setPlayHead (&head);
    const auto& fp = EdenProcessor::factoryPresets();
    double minRms = 1e9, maxRms = 0;
    bool allFinite = true, silentAfter = true, anySilent = false, tooLoud = false;
    String quietest, loudest;
    for (int i = 0; i < (int) fp.size(); ++i)
    {
        p->applyFactoryPreset (i);
        const auto st = run (*p, 3.5, 48000, 512, nullptr, true, 3.0);
        allFinite &= st.finite;
        if (st.rms < 1e-4) { anySilent = true; std::cout << "  silent preset: " << fp[(size_t) i].name << std::endl; }
        if (st.peak > 1.4) { tooLoud = true; std::cout << "  loud preset: " << fp[(size_t) i].name << " peak " << st.peak << std::endl; }
        if (st.activeRms < minRms) { minRms = st.activeRms; quietest = fp[(size_t) i].name; }
        if (st.activeRms > maxRms) { maxRms = st.activeRms; loudest = fp[(size_t) i].name; }
        std::cout << "  " << fp[(size_t) i].category << " / " << fp[(size_t) i].name << ": peak " << String (Decibels::gainToDecibels (st.peak), 1)
                  << " dB, rms while playing " << String (Decibels::gainToDecibels (st.activeRms), 1) << " dB, tail " << String (p->getTailLengthSeconds(), 1) << " s" << std::endl;
        // let it ring out: everything must reach silence within the reported tail (Freeze / infinite holds excepted)
        // near-endless settings (Freeze, infinite capture, feedback at the top) report the 60 s cap: they're meant to hold
        const bool holds = p->getParam ("freeze") > 0.5f || p->getTailLengthSeconds() >= 59.9;
        run (*p, p->getTailLengthSeconds() + 0.5, 48000, 512, nullptr, false);
        const auto after = run (*p, 0.3, 48000, 512, nullptr, false);
        if (after.peak > 1e-3 && ! holds) { silentAfter = false; std::cout << "  rings on: " << fp[(size_t) i].name << " " << after.peak << std::endl; }
    }
    CHECK (allFinite, "all factory presets render without NaN/inf");
    CHECK (! anySilent, "no factory preset is silent");
    CHECK (! tooLoud, "no factory preset peaks above +3 dBFS");
    CHECK (silentAfter, "every preset rings out to silence within its reported tail");
    const double spread = Decibels::gainToDecibels (maxRms) - Decibels::gainToDecibels (minRms);
    CHECK (spread < 7.0, "preset loudness within 7 dB (spread " + String (spread, 1) + " dB, quietest " + quietest + ", loudest " + loudest + ")");
    p->setPlayHead (nullptr);
}

static void testStateRoundTrip()
{
    auto a = make();
    a->applyFactoryPreset (3);
    a->setParam ("a1_x", 33.0f);
    a->setParam ("routing", 0.0f);
    if (! eden::isFx) a->loadSampleFromBuffer (makeTap (48000), 48000, "Test Tap");
    a->editorScale = 1.2f;
    MemoryBlock mb; a->getStateInformation (mb);
    auto b = make();
    b->setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (std::abs (b->getParam ("a1_x") - 33.0f) < 0.01f && (int) b->getParam ("routing") == 0, "parameters survive save/reload");
    CHECK (std::abs (b->editorScale.load() - 1.2f) < 1e-3f, "window size is saved with the project");
    if (! eden::isFx)
    {
        auto sa = a->currentSample(), sb = b->currentSample();
        CHECK (sb != nullptr && sb->length() == sa->length() && b->sampleName() == "Test Tap", "the Panel IV sample is saved inside the project");
    }
    // a reload goes through the host's 0-1 parameter values, so it can differ from the original by float rounding;
    // two reloads must match exactly, and match the original in level
    auto c = make();
    c->setStateInformation (mb.getData(), (int) mb.getSize());
    std::vector<float> ca, cb, cc;
    const auto sa = run (*a, 2.0, 48000, 512, &ca), sb = run (*b, 2.0, 48000, 512, &cb);
    run (*c, 2.0, 48000, 512, &cc);
    CHECK (diffDb (cb, cc) < -100.0, "two reloads of a project sound identical (diff " + String (diffDb (cb, cc), 1) + " dB)");
    CHECK (std::abs (Decibels::gainToDecibels (sa.rms) - Decibels::gainToDecibels (sb.rms)) < 0.2,
           "a reloaded project plays at the same level as the original (" + String (Decibels::gainToDecibels (sb.rms) - Decibels::gainToDecibels (sa.rms), 2) + " dB)");
    // user preset round trip
    CHECK (a->saveUserPreset ("EDN Test Preset"), "a user preset saves");
    auto f = EdenSettings::presetsFolder().getChildFile (String ("EDN Test Preset") + (eden::isFx ? ".ednfx" : ".eden"));
    a->resetToDefaults();
    CHECK (a->loadUserPreset (f) && std::abs (a->getParam ("a1_x") - 33.0f) < 0.01f, "the user preset loads back");
    f.deleteFile();
    // presets don't touch the window size
    a->editorScale = 0.8f;
    a->applyFactoryPreset (0);
    CHECK (std::abs (a->editorScale.load() - 0.8f) < 1e-3f, "loading a preset keeps the window size");
}

static void testEngines()
{
    if (! eden::isFx)
    {
        auto a = make();
        CHECK ((int) a->getParam ("engine") == 1, "a fresh Eden starts on the Garden engine");
        // a project saved before the Garden engine has no "engine" value: it must open in Classic and sound the same
        a->setParam ("engine", 0.0f);
        a->setParam ("strings", 70.0f);
        MemoryBlock mb; a->getStateInformation (mb);
        auto xml = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        auto t = ValueTree::fromXml (*xml);
        auto pt = t.getChildWithName ("PARAMS");
        for (auto* id : { "engine", "mallet", "pressure", "wind", "gust", "hitPos", "micPos", "stiffness", "glide", "boing", "wobble", "shape",
                          "tone", "box", "coupling", "sympathy", "symKey", "symChord", "rattle", "smpMode" })
            pt.removeProperty (id, nullptr);
        MemoryBlock old; AudioProcessor::copyXmlToBinary (*t.createXml(), old);
        auto b = make(), c = make();
        b->setStateInformation (old.getData(), (int) old.getSize());
        c->setStateInformation (old.getData(), (int) old.getSize());
        CHECK ((int) b->getParam ("engine") == 0, "a project saved before the Garden engine opens in Classic");
        std::vector<float> ca, cb, cc;
        run (*a, 2.0, 48000, 512, &ca); run (*b, 2.0, 48000, 512, &cb); run (*c, 2.0, 48000, 512, &cc);
        CHECK (diffDb (cb, cc) < -100.0, "old projects reload identically in Classic");
        const auto la = Decibels::gainToDecibels (std::sqrt (std::inner_product (ca.begin(), ca.end(), ca.begin(), 0.0) / (double) ca.size()));
        const auto lb = Decibels::gainToDecibels (std::sqrt (std::inner_product (cb.begin(), cb.end(), cb.begin(), 0.0) / (double) cb.size()));
        CHECK (std::abs (la - lb) < 0.2, "an old project plays at the level it was saved at (" + String (lb - la, 2) + " dB)");
        // Garden vs Classic both make sound, and switching mid-note doesn't blow up
        auto g = make();
        const auto sg = run (*g, 1.5);
        g->setParam ("engine", 0.0f);
        const auto sc = run (*g, 1.5);
        g->setParam ("engine", 1.0f);
        const auto sg2 = run (*g, 1.5);
        CHECK (sg.finite && sc.finite && sg2.finite && sg.peak > 0.01 && sc.peak > 0.01 && sg2.peak > 0.01, "both engines play, and switching between them is clean");
        // every exciter and plate shape in the Garden engine
        bool ok = true;
        for (int ex = 0; ex < 4; ++ex)
            for (int sh = 0; sh < 5; ++sh)
            {
                auto q = make();
                q->setParam ("excite", (float) ex); q->setParam ("shape", (float) sh);
                const auto st = run (*q, 1.5);
                if (! st.finite || st.peak < 1e-3 || st.peak > 1.4) { ok = false; std::cout << "  excite " << ex << " shape " << sh << " peak " << st.peak << std::endl; }
            }
        CHECK (ok, "every Garden exciter and plate shape plays at a sane level");
        // Panel IV sample as an object
        auto s = make();
        s->loadSampleFromBuffer (makeTap (48000), 48000, "Tap");
        s->setParam ("smpMode", 1.0f);
        const auto so = run (*s, 1.5);
        CHECK (so.finite && so.peak > 1e-3, "a sample turned into an object plays (peak " + String (so.peak, 3) + ")");
    }
    else
    {
        auto a = make(), b = make();
        b->setParam ("resOn", 1.0f);
        std::vector<float> ca, cb;
        const auto sa = run (*a, 2.0, 48000, 512, &ca), sb = run (*b, 2.0, 48000, 512, &cb);
        CHECK (sb.finite && diffDb (ca, cb) > -30.0, "the resonator changes the sound when on (diff " + String (diffDb (ca, cb), 1) + " dB)");
        CHECK (std::abs (Decibels::gainToDecibels (sb.rms) - Decibels::gainToDecibels (sa.rms)) < 6.0,
               "the resonator keeps the level within 6 dB (" + String (Decibels::gainToDecibels (sb.rms) - Decibels::gainToDecibels (sa.rms), 1) + " dB)");
        bool ok = true;
        for (int o = 0; o < 5; ++o)
        {
            auto q = make();
            q->setParam ("resOn", 1.0f); q->setParam ("resObject", (float) o); q->setParam ("resMix", 100.0f); q->setParam ("resDecay", 20.0f);
            const auto st = run (*q, 2.0);
            if (! st.finite || st.peak > 1.4) { ok = false; std::cout << "  resonator object " << o << " peak " << st.peak << std::endl; }
        }
        CHECK (ok, "every resonator object stays finite and under +3 dBFS at full mix and decay");
    }
}

static void testInstantDestroy()
{
    auto src = make();
    if (! eden::isFx) src->loadSampleFromBuffer (makeTap (48000), 48000, "Tap");
    MemoryBlock mb; src->getStateInformation (mb);
    const double rates[] = { 44100, 48000, 88200, 96000, 22050 };
    for (int i = 0; i < 20; ++i)
    {
        auto p = std::make_unique<EdenProcessor>();
        p->setPlayConfigDetails (eden::isFx ? 2 : 0, 2, rates[i % 5], 256 << (i % 3));
        p->prepareToPlay (rates[i % 5], 256 << (i % 3));
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        if (i % 2 == 0) { std::unique_ptr<AudioProcessorEditor> ed (p->createEditor()); }
    }
    pump (300);
    CHECK (true, "20 instances created, loaded and destroyed at once without a crash");
}

static void testSampleRatesAndBlocks()
{
    bool ok = true;
    for (double sr : { 22050.0, 44100.0, 96000.0, 192000.0 })
        for (int block : { 1, 17, 64, 4096 })
        {
            auto p = make (sr, block);
            p->applyFactoryPreset (5);
            const auto st = run (*p, 1.0, sr, block);
            if (! st.finite || st.peak < 1e-3 || st.peak > 4.0) { ok = false; std::cout << "  bad at " << sr << " Hz, block " << block << ": peak " << st.peak << std::endl; }
        }
    CHECK (ok, "plays correctly at 22.05-192 kHz and block sizes 1-4096");
}

// ---------------------------------------------------------------------------------------------
struct AudioThread : Thread
{
    EdenProcessor& p;
    explicit AudioThread (EdenProcessor& pp) : Thread ("audio"), p (pp) {}
    void run() override
    {
        AudioBuffer<float> buf (2, 256);
        Random r (77);
        int pos = 0;
        while (! threadShouldExit())
        {
            MidiBuffer m;
            if (! eden::isFx && r.nextInt (30) == 0) m.addEvent (MidiMessage::noteOn (1, 36 + r.nextInt (48), (uint8) 90), 0);
            if (! eden::isFx && r.nextInt (30) == 0) m.addEvent (MidiMessage::allNotesOff (1), 0);
            buf.clear();
            if (eden::isFx) for (int i = 0; i < 256; ++i) { const float v = testInput (pos + i, 48000); buf.setSample (0, i, v); buf.setSample (1, i, v); }
            pos += 256;
            p.processBlock (buf, m);
            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 256; ++i) if (! std::isfinite (buf.getSample (ch, i))) bad = true;
            Thread::sleep (2);
        }
    }
    std::atomic<bool> bad { false };
};

static void testEditor (const File& outDir)
{
    auto p = make();
    if (! eden::isFx) p->loadSampleFromBuffer (makeTap (48000), 48000, "Test Tap");
    p->editorScale = 1.0f;
    std::unique_ptr<EdenEditor> ed (dynamic_cast<EdenEditor*> (p->createEditor()));
    CHECK (ed != nullptr && ed->getWidth() == EdenEditor::W && ed->getHeight() == EdenEditor::H, "editor opens at its saved size");
    int zero = 0;
    std::function<void (Component&)> walk = [&] (Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (ch->isVisible() && (ch->getWidth() <= 0 || ch->getHeight() <= 0)) { ++zero; std::cout << "  0x0: " << typeid (*ch).name() << std::endl; }
            walk (*ch);
        }
    };
    walk (ed->getContent());
    CHECK (zero == 0, "no visible control is 0x0 (" + String (zero) + ")");
    pump (100);
    saveShot (*ed, outDir.getChildFile (String (eden::isFx ? "fx" : "eden") + "_editor.png"));
    ed->setSize (EdenEditor::W * 7 / 10, EdenEditor::H * 7 / 10);
    pump (100);
    saveShot (*ed, outDir.getChildFile (String (eden::isFx ? "fx" : "eden") + "_editor_70pct.png"));
    CHECK (std::abs (p->editorScale.load() - 0.7f) < 0.01f, "resizing stores the new scale");
    MemoryBlock mb; p->getStateInformation (mb);
    ed.reset();
    auto q = make();
    q->setStateInformation (mb.getData(), (int) mb.getSize());
    std::unique_ptr<AudioProcessorEditor> ed2 (q->createEditor());
    CHECK (std::abs (ed2->getWidth() - EdenEditor::W * 0.7) < 2, "editor reopens at the saved smaller size");
}

// drag-and-drop a real file onto the Sample panel, the way the user does (Eden only)
static void testSampleDrop()
{
    if (eden::isFx) return;
    auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("edn_drop_test");
    dir.deleteRecursively(); dir.createDirectory();
    auto wavFile = [&] (const String& name) {
        auto f = dir.getChildFile (name);
        std::unique_ptr<OutputStream> os (f.createOutputStream().release());
        if (auto w = WavAudioFormat().createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24)))
            { auto b = makeTap (48000); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
        return f;
    };
    const auto lower = wavFile ("Dropped Tap.wav"), upper = wavFile ("UPPER TAP.WAV");
    const auto txt = dir.getChildFile ("notes.txt"); txt.replaceWithText ("not audio");
    auto p = make();
    std::unique_ptr<EdenEditor> ed (dynamic_cast<EdenEditor*> (p->createEditor()));
    SamplePanel* panel = nullptr;
    std::function<void (Component&)> find = [&] (Component& c) { for (auto* ch : c.getChildren()) { if (auto* sp = dynamic_cast<SamplePanel*> (ch)) panel = sp; find (*ch); } };
    find (*ed);
    CHECK (panel != nullptr, "the Sample panel is in the editor");
    if (panel == nullptr) return;
    CHECK (panel->isInterestedInFileDrag ({ lower.getFullPathName() }), "Sample panel accepts a dragged .wav");
    CHECK (panel->isInterestedInFileDrag ({ upper.getFullPathName() }), "Sample panel accepts a dragged .WAV (upper case)");
    CHECK (! panel->isInterestedInFileDrag ({ txt.getFullPathName() }), "Sample panel ignores a dragged .txt");
    panel->filesDropped ({ txt.getFullPathName(), lower.getFullPathName() }, 5, 5);
    CHECK (p->sampleName().isNotEmpty(), "dropping a .wav on the Sample panel loads it (" + p->sampleName() + ")");
    ed.reset(); p.reset();
    dir.deleteRecursively();
}

static void testFuzzWithEditor()
{
    auto p = make();
    if (! eden::isFx) p->loadSampleFromBuffer (makeTap (48000), 48000, "Tap");
    std::unique_ptr<AudioProcessorEditor> ed (p->createEditor());
    AudioThread at (*p);
    at.startThread();
    std::atomic<bool> stop { false };
    std::thread automation ([&]
    {
        Random r (9);
        auto& params = p->getParameters();
        while (! stop) { params[r.nextInt (params.size())]->setValueNotifyingHost (r.nextFloat()); std::this_thread::sleep_for (std::chrono::microseconds (300)); }
    });
    std::thread stateThread ([&]
    {
        // hosts call get/setStateInformation from other threads
        while (! stop) { MemoryBlock mb; p->getStateInformation (mb); p->setStateInformation (mb.getData(), (int) mb.getSize()); std::this_thread::sleep_for (std::chrono::milliseconds (7)); }
    });
    for (int k = 0; k < 40; ++k)
    {
        pump (40);
        if (k % 6 == 0) p->applyFactoryPreset (k % (int) EdenProcessor::factoryPresets().size());
        if (! eden::isFx && k % 9 == 0) p->loadSampleFromBuffer (makeTap (44100), 44100, "Tap " + String (k));
        if (! eden::isFx && k % 13 == 0) p->clearSample();
    }
    stop = true; automation.join(); stateThread.join();
    at.stopThread (2000);
    CHECK (! at.bad.load(), "random automation, state saves and sample swaps from other threads with the editor open: no NaN/inf, no crash");
}

#if JUCE_LINUX
static Display* keepDisplay = nullptr;
#endif

static void testClickStorm (const File& outDir)
{
    auto p = make();
    if (! eden::isFx) p->loadSampleFromBuffer (makeTap (48000), 48000, "Tap");
    p->editorScale = 1.0f;
    std::unique_ptr<EdenEditor> ed (dynamic_cast<EdenEditor*> (p->createEditor()));
    ed->setOpaque (true);
    ed->addToDesktop (0);
    ed->setVisible (true);
    pump (300);
    auto* peer = ed->getPeer();
    if (peer == nullptr) { CHECK (false, "editor gets a window for the click storm"); return; }
    AudioThread at (*p);
    at.startThread();
    auto click = [&] (Point<float> pos, bool right = false, int dragDx = 0)
    {
        const auto mods = right ? ModifierKeys::rightButtonModifier : ModifierKeys::leftButtonModifier;
        const auto t = juce::Time::currentTimeMillis();
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos, ModifierKeys(), MouseInputSource::defaultPressure, 0.0f, t);
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos, mods, MouseInputSource::defaultPressure, 0.0f, t + 1);
        if (dragDx != 0) for (int k = 1; k <= 6; ++k)
            peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos + Point<float> ((float) (dragDx * k / 6), (float) (-dragDx * k / 6)), mods, MouseInputSource::defaultPressure, 0.0f, t + 1 + k);
        peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pos + Point<float> ((float) dragDx, (float) -dragDx), ModifierKeys(), MouseInputSource::defaultPressure, 0.0f, t + 20);
        MessageManager::getInstance()->runDispatchLoopUntil (15);
    };
    auto centreOf = [&] (Component& c) { return ed->getLocalPoint (&c, c.getLocalBounds().getCentre()).toFloat(); };
    auto closePopups = [&]
    {
        PopupMenu::dismissAllActiveMenus();
        for (int k = Desktop::getInstance().getNumComponents() - 1; k >= 0; --k)
            if (auto* aw = dynamic_cast<AlertWindow*> (Desktop::getInstance().getComponent (k))) aw->exitModalState (0);
        MessageManager::getInstance()->runDispatchLoopUntil (30);
    };

    // 1) prove clicks land
    HexPicker* hex = nullptr;
    Knob* mixKnob = nullptr;
    TextButton* presetButton = nullptr;
    Button* undoButton = nullptr;
    std::function<void (Component&)> find = [&] (Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (auto* h = dynamic_cast<HexPicker*> (ch)) if (hex == nullptr) hex = h;
            if (auto* k = dynamic_cast<Knob*> (ch)) if (k->paramId == "a1_mix") mixKnob = k;
            if (auto* b = dynamic_cast<TextButton*> (ch)) if (b->getTooltip() == edenhelp::helpFor ("ui.preset")) presetButton = b;
            if (auto* b = dynamic_cast<UndoArrowButton*> (ch)) if (b->getTooltip() == edenhelp::helpFor ("ui.undo")) undoButton = b;
            find (*ch);
        }
    };
    find (ed->getContent());
    const int modeBefore = (int) p->getParam ("a1_mode");
    if (hex != nullptr)
    {
        // the top cell is effect 2; the centre is effect 1
        click (ed->getLocalPoint (hex, hex->cellCentre (1)));
    }
    CHECK ((int) p->getParam ("a1_mode") != modeBefore, "click storm: clicking a hexagon cell picks a different effect");
    const float mixBefore = p->getParam ("a1_mix");
    if (mixKnob != nullptr) click (centreOf (mixKnob->slider), false, 40);
    CHECK (std::abs (p->getParam ("a1_mix") - mixBefore) > 0.5f, "click storm: dragging a knob changes its parameter");
    pump (450); // the undo timer records the drag once it has settled
    if (undoButton != nullptr) click (centreOf (*undoButton));
    pump (50);
    CHECK (std::abs (p->getParam ("a1_mix") - mixBefore) < 0.01f, "click storm: the undo arrow takes the knob drag back");
    const int desk0 = Desktop::getInstance().getNumComponents();
    if (presetButton != nullptr) click (centreOf (*presetButton));
    pump (100);
    CHECK (Desktop::getInstance().getNumComponents() > desk0, "click storm: the preset button opens a menu");
    closePopups();

    // 2) storm: random clicks, drags and right-clicks, audio running the whole time
    Random r (1234);
    int clicks = 0, popupClicks = 0;
    const auto loadBtnArea = eden::isFx ? Rectangle<float>() : Rectangle<float> (500.0f, 220.0f, 760.0f, 60.0f);
    auto isTab = [&] (Point<float> pos) {
        auto* c = ed->getComponentAt (pos.toInt());
        auto* tb = dynamic_cast<TextButton*> (c);
        return tb != nullptr && (tb->getButtonText() == "PANELS" || tb->getButtonText() == "PHYSICS" || tb->getButtonText() == "BOX");
    };
    auto findTab = [&] (const String& name) -> TextButton* {
        std::function<TextButton* (Component&)> f = [&] (Component& c) -> TextButton* {
            if (auto* tb = dynamic_cast<TextButton*> (&c); tb != nullptr && tb->getButtonText() == name) return tb;
            for (auto* ch : c.getChildren()) if (auto* x = f (*ch)) return x;
            return nullptr;
        };
        return f (*ed);
    };
    for (int k = 0; k < 600; ++k)
    {
        if (! eden::isFx && k % 200 == 0)
            if (auto* tab = findTab (k == 0 ? "PANELS" : (k == 200 ? "PHYSICS" : "BOX")))
            {
                click (centreOf (*tab));
                CHECK (tab->getToggleState(), "click storm: the " + tab->getButtonText() + " page tab opens its page");
            }
        const Point<float> pos ((float) r.nextInt (ed->getWidth()), (float) r.nextInt (ed->getHeight()));
        if (isTab (pos)) continue; // page tabs are clicked at the start of each sweep
        // skip the controls that open OS dialogs (file chooser, folder) and the logo menu's folder item
        if (loadBtnArea.contains (pos) || (pos.y < 70 && pos.x < 110)) continue;
        const int kind = r.nextInt (10);
        click (pos, kind == 0, kind == 1 ? r.nextInt (60) - 30 : 0);
        ++clicks;
        for (int d = 0; d < Desktop::getInstance().getNumComponents(); ++d)
        {
            auto* c = Desktop::getInstance().getComponent (d);
            if (c == ed.get() || dynamic_cast<TooltipWindow*> (c) != nullptr || c->getPeer() == nullptr) continue;
            if (dynamic_cast<AlertWindow*> (c) != nullptr) continue; // the save dialog: closed below
            const auto b = c->getLocalBounds();
            if (b.isEmpty()) continue;
            const Point<float> pp ((float) (b.getX() + 10 + r.nextInt (std::max (1, b.getWidth() - 20))), (float) (b.getY() + 10 + r.nextInt (std::max (1, b.getHeight() - 20))));
            const auto t = juce::Time::currentTimeMillis();
            c->getPeer()->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pp, ModifierKeys::leftButtonModifier, 1.0f, 0.0f, t);
            c->getPeer()->handleMouseEvent (MouseInputSource::InputSourceType::mouse, pp, ModifierKeys(), 1.0f, 0.0f, t + 5);
            ++popupClicks;
            break;
        }
        MessageManager::getInstance()->runDispatchLoopUntil (5);
        if (k % 10 == 9) closePopups();
    }
    closePopups();
    ed->setSize (EdenEditor::W * 9 / 10, EdenEditor::H * 9 / 10);
    for (int k = 0; k < 60; ++k) click ({ (float) r.nextInt (ed->getWidth()), (float) (80 + r.nextInt (ed->getHeight() - 80)) });
    closePopups();
    saveShot (*ed, outDir.getChildFile (String (eden::isFx ? "fx" : "eden") + "_after_storm.png"), 0.5f);
    at.stopThread (2000);
    std::cout << "  " << clicks << " clicks, " << popupClicks << " inside popups" << std::endl;
    CHECK (popupClicks > 0, "click storm reached inside popup menus");
    CHECK (! at.bad.load(), "click storm with audio running: no NaN/inf, no crash");
    ed->removeFromDesktop();
}

int main (int argc, char** argv)
{
#if JUCE_LINUX
    // Xvfb drops atoms when its last client disconnects: keep one connection open with JUCE's atoms made
    keepDisplay = XOpenDisplay (nullptr);
    if (keepDisplay != nullptr)
        for (auto* a : { "WM_PROTOCOLS", "WM_DELETE_WINDOW", "WM_TAKE_FOCUS", "_NET_WM_STATE", "_NET_WM_STATE_HIDDEN", "_NET_WM_STATE_FULLSCREEN",
                         "_MOTIF_WM_HINTS", "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NORMAL", "_NET_WM_WINDOW_TYPE_DIALOG", "_NET_WM_PING",
                         "_NET_WM_ICON", "_NET_WM_PID", "_NET_FRAME_EXTENTS", "XdndAware", "_NET_ACTIVE_WINDOW", "_NET_WM_NAME", "UTF8_STRING", "_NET_WM_STATE_SKIP_TASKBAR" })
            XInternAtom (keepDisplay, a, False);
#endif
    ScopedJuceInitialiser_GUI gui;
    const File outDir (argc > 1 ? File::getCurrentWorkingDirectory().getChildFile (argv[1]) : File::getCurrentWorkingDirectory().getChildFile ("testout"));
    outDir.createDirectory();
    const bool quick = SystemStats::getEnvironmentVariable ("EDN_QUICK", {}).isNotEmpty();
    std::cout << "==== " << (eden::isFx ? "EDN FX" : "Eden") << " ====" << std::endl;

    testHelpCoverage();
    testPlays();
    testSampleExcite();
    testPitchMatch();
    testUndo();
    testNullAndBypass();
    testStateRoundTrip();
    testEngines();
    testEditor (outDir);
    testSampleDrop();
    if (! quick)
    {
        testPresets();
        testSampleRatesAndBlocks();
        testInstantDestroy();
        testFuzzWithEditor();
        testClickStorm (outDir);
    }
    std::cout << (failures == 0 ? "ALL PASSED" : String (failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
