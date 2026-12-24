#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cstring>

// ================================================================ settings shared by all instances
namespace
{
juce::CriticalSection settingsLock;
juce::PropertiesFile& settingsFile()
{
    static juce::PropertiesFile f (EdenSettings::folder().getChildFile ("settings.xml"),
                                   [] { juce::PropertiesFile::Options o; o.storageFormat = juce::PropertiesFile::storeAsXML; o.millisecondsBeforeSaving = 0; return o; }());
    return f;
}
const char* presetExt() { return eden::isFx ? ".ednfx" : ".eden"; }
} // namespace

namespace EdenSettings
{
juce::File folder() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Eden"); }
juce::File presetsFolder() { auto f = folder().getChildFile (eden::isFx ? "Presets FX" : "Presets"); f.createDirectory(); return f; }
bool helpTips() { const juce::ScopedLock l (settingsLock); return settingsFile().getBoolValue ("helpTips", true); }
void setHelpTips (bool b) { const juce::ScopedLock l (settingsLock); settingsFile().setValue ("helpTips", b); }
float defaultScale()
{
    const juce::ScopedLock l (settingsLock);
    return (float) juce::jlimit (0.6, 1.5, settingsFile().getDoubleValue (eden::isFx ? "defaultScaleFx" : "defaultScale", 1.0));
}
void setDefaultScale (float s) { const juce::ScopedLock l (settingsLock); settingsFile().setValue (eden::isFx ? "defaultScaleFx" : "defaultScale", s); }
} // namespace EdenSettings

// ================================================================ parameters
static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (auto& d : eden::paramTable())
    {
        const juce::ParameterID pid { d.id, 1 };
        const float def = eden::defaultFor (d);
        if (d.kind == ParamDef::Choice)
            layout.add (std::make_unique<juce::AudioParameterChoice> (pid, d.name, d.choices, (int) def));
        else
        {
            juce::NormalisableRange<float> r (d.lo, d.hi);
            if (d.centre > 0) r.setSkewForCentre (d.centre);
            layout.add (std::make_unique<juce::AudioParameterFloat> (pid, d.name, r, def,
                juce::AudioParameterFloatAttributes().withLabel (d.unit)));
        }
    }
    return layout;
}

juce::AudioProcessor::BusesProperties EdenProcessor::makeBuses()
{
    if (eden::isFx)
        return juce::AudioProcessor::BusesProperties()
            .withInput ("Input", juce::AudioChannelSet::stereo(), true)
            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    return juce::AudioProcessor::BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
}

EdenProcessor::EdenProcessor()
    : AudioProcessor (makeBuses()), apvts (*this, nullptr, "PARAMS", makeLayout())
{
    for (auto& d : eden::paramTable())
    {
        if (d.id == "bypass") { bypassParam = apvts.getParameter ("bypass"); bypassRaw = apvts.getRawParameterValue ("bypass"); continue; }
        defs.push_back (&d);
        raw.push_back (apvts.getRawParameterValue (d.id));
    }
    formats.registerBasicFormats();
    editorScale = EdenSettings::defaultScale(); // a saved project overrides this
    startTimer (100); // undo history
}

EdenProcessor::~EdenProcessor()
{
    *alive = false;
    stopTimer();
}

bool EdenProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    if (eden::isFx) return l.getMainInputChannelSet() == out;
    return l.getMainInputChannelSet().isDisabled();
}

void EdenProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    const int block = std::max (32, samplesPerBlock);
    engine.prepare (sampleRate, std::min (block, 2048));
    dry.setSize (2, block);
    bypassMix = (bypassRaw != nullptr && bypassRaw->load() > 0.5f) ? 1.0f : 0.0f;
    const juce::SpinLock::ScopedLockType l (sampleLock);
    engine.setSample (pendingSample);
    sampleDirty = false;
}

edn::Params EdenProcessor::snapshotParams() const
{
    edn::Params p;
    for (size_t i = 0; i < defs.size(); ++i) defs[i]->apply (p, raw[i]->load());
    return p;
}

void EdenProcessor::playUiNote (int note, bool on)
{
    int s1, z1, s2, z2;
    uiNoteFifo.prepareToWrite (1, s1, z1, s2, z2);
    if (z1 > 0) uiNotes[(size_t) s1] = { note, on };
    else if (z2 > 0) uiNotes[(size_t) s2] = { note, on };
    uiNoteFifo.finishedWrite (z1 + z2);
}

// ================================================================ audio
void EdenProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    if (n <= 0) return;
    for (size_t i = 0; i < defs.size(); ++i) defs[i]->apply (params, raw[i]->load());

    // a new sample from the message thread
    if (sampleDirty.load())
    {
        const juce::SpinLock::ScopedTryLockType l (sampleLock);
        if (l.isLocked()) { engine.setSample (pendingSample); sampleDirty = false; }
    }

    float bpm = 120.0f;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm()) bpm = (float) *b;

    const int numCh = buffer.getNumChannels();
    float* L = buffer.getWritePointer (0);
    float* R = numCh > 1 ? buffer.getWritePointer (1) : L;

    if (eden::isFx)
    {
        if (dry.getNumSamples() < n) dry.setSize (2, n, false, false, true); // only if the host broke its promise
        dry.copyFrom (0, 0, L, n);
        dry.copyFrom (1, 0, R, n);
        engine.process (dry.getReadPointer (0), dry.getReadPointer (1), L, R, n, params, bpm);

        // bypass: crossfade (~20 ms) to the untouched input (no latency to align)
        const float target = (bypassRaw != nullptr && bypassRaw->load() > 0.5f) ? 1.0f : 0.0f;
        const float step = 1.0f / (0.02f * (float) sr);
        if (target > 0.5f && bypassMix >= 1.0f)
        {
            juce::FloatVectorOperations::copy (L, dry.getReadPointer (0), n);
            if (R != L) juce::FloatVectorOperations::copy (R, dry.getReadPointer (1), n);
        }
        else if (bypassMix > 0.0f || target > 0.5f)
        {
            const float* dl = dry.getReadPointer (0);
            const float* dr = dry.getReadPointer (1);
            for (int i = 0; i < n; ++i)
            {
                bypassMix = target > bypassMix ? std::min (target, bypassMix + step) : std::max (target, bypassMix - step);
                L[i] = L[i] * (1.0f - bypassMix) + dl[i] * bypassMix;
                if (R != L) R[i] = R[i] * (1.0f - bypassMix) + dr[i] * bypassMix;
            }
        }
    }
    else
    {
        // instrument: split the block at each MIDI event
        int pos = 0;
        auto renderTo = [&] (int end)
        {
            if (end > pos) engine.process (nullptr, nullptr, L + pos, R + pos, end - pos, params, bpm);
            pos = end;
        };
        {   // clicks on the editor's audition key
            int s1, z1, s2, z2;
            uiNoteFifo.prepareToRead (uiNoteFifo.getNumReady(), s1, z1, s2, z2);
            for (int i = 0; i < z1 + z2; ++i)
            {
                const auto& e = uiNotes[(size_t) (i < z1 ? s1 + i : s2 + i - z1)];
                if (e.second) engine.noteOn (e.first, 0.8f, params); else engine.noteOff (e.first, params);
            }
            uiNoteFifo.finishedRead (z1 + z2);
        }
        for (const auto m : midi)
        {
            const auto msg = m.getMessage();
            renderTo (juce::jlimit (pos, n, m.samplePosition));
            if (msg.isNoteOn()) engine.noteOn (msg.getNoteNumber(), msg.getFloatVelocity(), params);
            else if (msg.isNoteOff()) engine.noteOff (msg.getNoteNumber(), params);
            else if (msg.isAllNotesOff() || msg.isAllSoundOff()) engine.allNotesOff (params);
        }
        renderTo (n);
        midi.clear();
    }
    if (numCh == 1) { /* mono out: engine wrote L twice; nothing else to do */ }
    for (int ch = 2; ch < numCh; ++ch) buffer.clear (ch, 0, n);

    micPeak = std::max (micPeak.load() * 0.9f, engine.micPeak);
    for (int a = 0; a < 3; ++a) alterPeak[a] = std::max (alterPeak[a].load() * 0.9f, engine.alterPeak (a));
    tailSec = engine.tailSeconds (params);
}

// ================================================================ parameters by id
void EdenProcessor::setParam (const juce::String& id, float plainValue)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
}

float EdenProcessor::getParam (const juce::String& id) const
{
    if (auto* v = apvts.getRawParameterValue (id)) return v->load();
    return 0.0f;
}

// ================================================================ Panel IV sample
juce::String EdenProcessor::loadSample (const juce::File& f)
{
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
    if (r == nullptr) return "Can't read " + f.getFileName();
    const double sec = (double) r->lengthInSamples / r->sampleRate;
    if (sec > 60.0) return f.getFileName() + " is longer than 60 seconds";
    if (sec < 0.01) return f.getFileName() + " is too short";
    juce::AudioBuffer<float> b ((int) std::min (2u, std::max (1u, r->numChannels)), (int) r->lengthInSamples);
    r->read (&b, 0, (int) r->lengthInSamples, 0, true, b.getNumChannels() > 1);
    if (! loadSampleFromBuffer (b, r->sampleRate, f.getFileNameWithoutExtension())) return "Couldn't load " + f.getFileName();
    return {};
}

bool EdenProcessor::loadSampleFromBuffer (const juce::AudioBuffer<float>& b, double sampleRate, const juce::String& name)
{
    if (b.getNumSamples() < 16 || sampleRate < 1000.0) return false;
    auto s = std::make_shared<edn::SampleData>();
    s->sampleRate = sampleRate;
    const int n = b.getNumSamples();
    s->l.assign (b.getReadPointer (0), b.getReadPointer (0) + n);
    if (b.getNumChannels() > 1) s->r.assign (b.getReadPointer (1), b.getReadPointer (1) + n);
    else s->r = s->l;
    for (auto* v : { &s->l, &s->r }) for (auto& x : *v) if (! std::isfinite (x)) x = 0.0f;
    s->pitch = edn::detectPitch (s->l, s->r, sampleRate); // message thread, once per load
    s->modes = edn::analyzeModes (s->l, s->r, sampleRate);

    // keep a FLAC copy so the sample is saved inside the project
    juce::MemoryBlock flac;
    {
        auto os = std::make_unique<juce::MemoryOutputStream> (flac, false);
        std::unique_ptr<juce::OutputStream> stream (os.release());
        juce::FlacAudioFormat fmt;
        const double wr = juce::jlimit (8000.0, 192000.0, sampleRate);
        if (auto w = fmt.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (wr)
                                                     .withNumChannels (b.getNumChannels() > 1 ? 2 : 1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, n);
    }
    setSampleShared (s, std::make_shared<const juce::MemoryBlock> (std::move (flac)), name);
    return true;
}

void EdenProcessor::setSampleShared (std::shared_ptr<const edn::SampleData> s, std::shared_ptr<const juce::MemoryBlock> flac, const juce::String& name)
{
    {
        const juce::ScopedLock l (stateLock);
        sampleFlac = s ? std::move (flac) : nullptr;
        sampleFileName = s ? name : juce::String();
    }
    pushSampleToAudio (s);
    ++stateVersion;
}

void EdenProcessor::clearSample() { setSampleShared (nullptr, nullptr, {}); }

void EdenProcessor::pushSampleToAudio (std::shared_ptr<const edn::SampleData> s)
{
    {
        const juce::SpinLock::ScopedLockType l (sampleLock);
        if (ownedSample) retired.push_back (ownedSample); // the audio thread may still be using it
        ownedSample = s;
        pendingSample = s;
        sampleDirty = true;
    }
    collectGarbage();
}

void EdenProcessor::collectGarbage()
{
    // a retired sample nobody else holds (use_count 1) is no longer used by the audio thread
    const juce::SpinLock::ScopedLockType l (sampleLock);
    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [] (const std::shared_ptr<const edn::SampleData>& p) { return p.use_count() <= 1; }),
                   retired.end());
}

juce::String EdenProcessor::sampleName() const
{
    const juce::ScopedLock l (stateLock);
    return sampleFileName;
}

std::shared_ptr<const edn::SampleData> EdenProcessor::currentSample() const
{
    const juce::SpinLock::ScopedLockType l (sampleLock);
    return ownedSample;
}

// ================================================================ presets
const std::vector<EdenProcessor::FactoryPreset>& EdenProcessor::factoryPresets()
{
    // values are plain parameter values, applied on top of the defaults
    static const std::vector<FactoryPreset> instrument = {
        // ---- Garden engine (physical models)
        { "Garden Strings", "Wire Garden", { { "outGain", 2.0f }, { "strings", 85 }, { "springs", 30 }, { "plates", 25 }, { "box", 55 }, { "coupling", 40 },
                                             { "sympathy", 25 }, { "a1_mix", 25 }, { "a2_mix", 30 } } },
        { "Garden Strings", "Bowed Wires", { { "outGain", -3.9f }, { "excite", 2 }, { "strings", 90 }, { "springs", 20 }, { "plates", 0 }, { "pressure", 55 },
                                             { "attack", 250 }, { "release", 2.5f }, { "box", 60 }, { "sympathy", 35 }, { "a1_on", 0 }, { "a2_mix", 35 } } },
        { "Garden Strings", "Aeolian", { { "outGain", -6.0f }, { "excite", 3 }, { "strings", 90 }, { "springs", 0 }, { "plates", 0 }, { "wind", 45 }, { "gust", 55 },
                                         { "attack", 800 }, { "release", 3 }, { "box", 50 }, { "sympathy", 40 }, { "a1_on", 0 },
                                         { "a2_mode", 3 }, { "a2_x", 70 }, { "a2_mix", 35 } } },
        { "Garden Strings", "Koto Box", { { "outGain", 5.2f }, { "strings", 90 }, { "springs", 0 }, { "plates", 0 }, { "hardness", 70 }, { "hitPos", 12 },
                                          { "stiffness", 30 }, { "glide", 55 }, { "box", 70 }, { "coupling", 60 }, { "a1_on", 0 }, { "a2_mix", 20 } } },
        { "Garden Strings", "Sitar Buzz", { { "outGain", 2.8f }, { "strings", 90 }, { "springs", 0 }, { "plates", 0 }, { "rattle", 55 }, { "sympathy", 60 },
                                            { "hitPos", 10 }, { "box", 45 }, { "a1_on", 0 }, { "a2_mix", 20 } } },
        { "Bars and Springs", "Sprout Bars", { { "outGain", -2.1f }, { "excite", 1 }, { "mallet", 2 }, { "strings", 0 }, { "springs", 90 }, { "plates", 0 },
                                               { "boing", 45 }, { "wobble", 45 }, { "material", 70 } } },
        { "Bars and Springs", "Spring Boing", { { "outGain", -3.5f }, { "excite", 1 }, { "mallet", 1 }, { "strings", 0 }, { "springs", 90 }, { "plates", 0 },
                                                { "boing", 85 }, { "wobble", 60 }, { "a1_on", 0 } } },
        { "Bars and Springs", "Rattle Sprouts", { { "outGain", -3.0f }, { "excite", 1 }, { "mallet", 3 }, { "strings", 0 }, { "springs", 85 }, { "plates", 0 },
                                                  { "rattle", 60 }, { "boing", 40 } } },
        { "Bars and Springs", "Bowed Bars", { { "outGain", -5.2f }, { "excite", 2 }, { "strings", 0 }, { "springs", 90 }, { "plates", 0 }, { "pressure", 65 },
                                              { "attack", 200 }, { "material", 85 }, { "a1_on", 0 }, { "a2_mix", 35 } } },
        { "Bowls and Bells", "Singing Bowl", { { "outGain", -5.4f }, { "excite", 1 }, { "strings", 0 }, { "springs", 0 }, { "plates", 95 }, { "shape", 1 },
                                               { "material", 95 }, { "decay", 10 }, { "box", 30 }, { "a1_on", 0 }, { "a2_mix", 25 } } },
        { "Bowls and Bells", "Bowed Bowl", { { "outGain", 12.0f }, { "excite", 2 }, { "strings", 0 }, { "springs", 0 }, { "plates", 95 }, { "shape", 1 },
                                             { "material", 95 }, { "decay", 10 }, { "pressure", 60 }, { "attack", 400 }, { "release", 4 },
                                             { "a1_on", 0 }, { "a2_mix", 25 } } },
        { "Bowls and Bells", "Garden Bell", { { "outGain", -5.5f }, { "excite", 1 }, { "mallet", 3 }, { "strings", 0 }, { "springs", 0 }, { "plates", 90 },
                                              { "shape", 2 }, { "material", 90 }, { "decay", 8 }, { "a2_mix", 30 } } },
        { "Bowls and Bells", "Gong Membrane", { { "outGain", -4.7f }, { "excite", 1 }, { "strings", 0 }, { "springs", 0 }, { "plates", 90 }, { "shape", 3 },
                                                { "material", 60 }, { "decay", 5 }, { "box", 60 } } },
        { "Bowls and Bells", "Glass Tubes", { { "outGain", -0.2f }, { "excite", 1 }, { "mallet", 2 }, { "strings", 0 }, { "springs", 0 }, { "plates", 85 },
                                              { "shape", 4 }, { "material", 80 }, { "tone", 70 } } },
        { "The Box", "Whole Garden", { { "outGain", -0.7f }, { "strings", 70 }, { "springs", 60 }, { "plates", 50 }, { "box", 85 }, { "coupling", 70 },
                                       { "sympathy", 50 }, { "rattle", 15 } } },
        { "The Box", "Sympathy Drone", { { "outGain", 0.8f }, { "excite", 2 }, { "strings", 60 }, { "springs", 0 }, { "plates", 40 }, { "box", 70 },
                                         { "sympathy", 85 }, { "symChord", 2 }, { "attack", 600 }, { "release", 4 }, { "a1_on", 0 } } },
        { "The Box", "Wind Through Garden", { { "outGain", -7.2f }, { "excite", 3 }, { "strings", 70 }, { "springs", 40 }, { "plates", 40 }, { "wind", 60 },
                                              { "gust", 70 }, { "box", 70 }, { "sympathy", 50 }, { "attack", 500 }, { "release", 3 } } },
        { "Classic Plucked Garden", "First Light", { { "engine", 0.0f }, { "outGain", 1.5f } } },
        { "Classic Plucked Garden", "Harp Wires", { { "engine", 0.0f }, { "outGain", -1.0f }, { "strings", 90 }, { "springs", 20 }, { "plates", 20 }, { "hardness", 45 }, { "decay", 5 },
                                            { "a1_mode", 1 }, { "a1_mix", 35 }, { "a1_x", 40 }, { "a1_y", 45 }, { "a2_mix", 30 } } },
        { "Classic Plucked Garden", "Kalimba Box", { { "engine", 0.0f }, { "outGain", 6.5f }, { "strings", 30 }, { "springs", 0 }, { "plates", 90 }, { "material", 15 }, { "excite", 1 },
                                             { "hardness", 65 }, { "decay", 1.5f }, { "a1_mode", 5 }, { "a1_x", 79 }, { "a1_y", 40 }, { "a1_mix", 25 },
                                             { "a2_x", 40 }, { "a2_mix", 25 } } },
        { "Classic Plucked Garden", "Glass Harp", { { "engine", 0.0f }, { "strings", 85 }, { "springs", 35 }, { "plates", 25 }, { "material", 90 }, { "hardness", 80 },
                                            { "decay", 7 }, { "a1_mode", 3 }, { "a1_x", 70 }, { "a1_y", 45 }, { "a1_mix", 35 },
                                            { "a2_mode", 2 }, { "a2_x", 55 }, { "a2_mix", 30 } } },
        { "Classic Bowed and Blown", "Bowed Brass", { { "engine", 0.0f }, { "outGain", -1.0f }, { "excite", 2 }, { "plates", 90 }, { "material", 85 }, { "strings", 40 }, { "springs", 30 },
                                              { "attack", 300 }, { "release", 2.5f }, { "a1_on", 0 }, { "a2_mode", 3 }, { "a2_x", 70 }, { "a2_y", 50 },
                                              { "a2_mix", 40 }, { "a3_on", 1 }, { "a3_mode", 2 }, { "a3_mix", 30 }, { "routing", 1 } } },
        { "Classic Bowed and Blown", "Wind Garden", { { "engine", 0.0f }, { "outGain", 0.5f }, { "excite", 3 }, { "strings", 60 }, { "springs", 60 }, { "plates", 50 }, { "attack", 600 },
                                              { "release", 3 }, { "a1_mode", 1 }, { "a1_mix", 40 }, { "a2_x", 85 }, { "a2_mix", 45 } } },
        { "Classic Bowed and Blown", "Drone Field", { { "engine", 0.0f }, { "outGain", 3.0f }, { "excite", 2 }, { "decay", 12 }, { "release", 5 }, { "attack", 1200 }, { "a3_on", 1 },
                                              { "a3_mode", 1 }, { "a3_x", 92 }, { "a3_mix", 45 }, { "a1_x", 60 }, { "a1_y", 70 }, { "a1_mix", 30 },
                                              { "a2_mode", 3 }, { "a2_mix", 35 } } },
        { "Classic Metal and Springs", "Coil Twang", { { "engine", 0.0f }, { "outGain", -3.0f }, { "springs", 95 }, { "strings", 20 }, { "plates", 0 }, { "hardness", 70 },
                                               { "a1_mode", 4 }, { "a1_mix", 40 }, { "a1_x", 35 }, { "a1_y", 50 }, { "a1_filter", 55 }, { "a2_mix", 25 } } },
        { "Classic Metal and Springs", "Struck Rods", { { "engine", 0.0f }, { "outGain", -3.0f }, { "excite", 1 }, { "springs", 80 }, { "plates", 50 }, { "strings", 30 }, { "material", 80 },
                                                { "hardness", 80 }, { "decay", 6 }, { "a1_on", 0 }, { "a2_x", 70 }, { "a2_mix", 35 } } },
        { "Classic Metal and Springs", "Scrap Bells", { { "engine", 0.0f }, { "outGain", -5.0f }, { "excite", 1 }, { "springs", 70 }, { "plates", 70 }, { "strings", 20 }, { "material", 100 },
                                                { "micDrive", 40 }, { "a1_mode", 4 }, { "a1_mix", 30 }, { "a1_x", 50 }, { "a1_y", 30 } } },
        { "Classic Alter Worlds", "Reverse Bloom", { { "engine", 0.0f }, { "outGain", 1.0f }, { "a3_on", 1 }, { "a3_mode", 3 }, { "a3_mix", 55 }, { "a3_x", 45 }, { "a3_y", 55 },
                                             { "a1_mode", 1 }, { "a1_mix", 35 }, { "a2_mix", 40 } } },
        { "Classic Alter Worlds", "Stretched Time", { { "engine", 0.0f }, { "outGain", 2.0f }, { "a3_on", 1 }, { "a3_mode", 4 }, { "a3_mix", 60 }, { "a3_x", 70 }, { "a3_y", 60 },
                                              { "a1_on", 0 }, { "a2_mix", 35 } } },
        { "Classic Alter Worlds", "Low Clock Haze", { { "engine", 0.0f }, { "outGain", 2.5f }, { "a1_clock", 40 }, { "a1_mix", 40 }, { "a1_y", 65 }, { "a2_clock", 55 }, { "a2_mix", 40 } } },
        { "Classic Alter Worlds", "Shimmer Cathedral", { { "engine", 0.0f }, { "outGain", 2.0f }, { "a1_on", 0 }, { "a2_mode", 3 }, { "a2_x", 85 }, { "a2_y", 70 }, { "a2_mix", 50 },
                                                 { "a3_on", 1 }, { "a3_mode", 2 }, { "a3_mix", 30 } } },
        { "Classic Glitch", "Stutter Garden", { { "engine", 0.0f }, { "outGain", 0.5f }, { "a1_mode", 6 }, { "a1_mix", 100 }, { "a1_y", 70 }, { "sync", 1 }, { "a2_mix", 25 } } },
        { "Classic Glitch", "Broken Tape", { { "engine", 0.0f }, { "outGain", 4.5f }, { "a3_on", 1 }, { "a3_mode", 6 }, { "a3_mix", 70 }, { "a3_x", 70 }, { "a1_mode", 5 }, { "a1_x", 25 },
                                     { "a1_y", 50 }, { "a1_mix", 30 } } },
        { "Classic Glitch", "Octave Rain", { { "engine", 0.0f }, { "outGain", 1.0f }, { "a3_on", 1 }, { "a3_mode", 5 }, { "a3_x", 100 }, { "a3_y", 40 }, { "a3_mix", 40 },
                                     { "a1_mode", 1 }, { "a1_y", 80 }, { "a1_mix", 40 } } },
    };
    static const std::vector<FactoryPreset> fx = {
        { "Space", "Init", {} },
        { "Space", "Big Plate", { { "a1_mode", 2 }, { "a1_mix", 35 }, { "a1_x", 70 }, { "a2_on", 0 } } },
        { "Space", "Shimmer Wash", { { "a1_mode", 3 }, { "a1_mix", 40 }, { "a1_x", 75 }, { "a2_on", 0 } } },
        { "Space", "Infinite Hold", { { "a1_on", 0 }, { "a2_on", 0 }, { "a3_on", 1 }, { "a3_mode", 1 }, { "a3_x", 95 }, { "a3_mix", 45 } } },
        { "Space", "Choral Room", { { "a1_on", 0 }, { "a2_on", 0 }, { "a3_on", 1 }, { "a3_mode", 2 }, { "a3_mix", 40 } } },
        { "Echo", "Tape Echo", { { "a1_on", 0 }, { "a2_on", 0 }, { "a3_on", 1 }, { "a3_mode", 0 }, { "a3_mix", 35 }, { "a3_y", 55 } } },
        { "Echo", "Long Loop", { { "outGain", -2.5f }, { "a1_mode", 0 }, { "a1_y", 92 }, { "a1_mix", 40 }, { "a2_on", 0 } } },
        { "Echo", "Palindrome", { { "a1_on", 0 }, { "a2_on", 0 }, { "a3_on", 1 }, { "a3_mode", 3 }, { "a3_mix", 50 } } },
        { "Mangle", "Crushed Clock", { { "outGain", -1.0f }, { "a1_mode", 4 }, { "a1_mix", 50 }, { "a1_x", 45 }, { "a1_clock", 45 }, { "a2_on", 0 } } },
        { "Mangle", "Stutter", { { "outGain", 1.0f }, { "a1_mode", 6 }, { "a1_mix", 100 }, { "a1_y", 65 }, { "sync", 1 }, { "a2_on", 0 } } },
        { "Mangle", "Stretch Glitch", { { "outGain", 3.5f }, { "a1_on", 0 }, { "a2_on", 0 }, { "a3_on", 1 }, { "a3_mode", 6 }, { "a3_mix", 70 }, { "a3_x", 65 } } },
        { "Pitch", "Fifth Cascade", { { "a1_mode", 5 }, { "a1_x", 79 }, { "a1_y", 60 }, { "a1_mix", 35 }, { "a2_on", 0 } } },
        { "Pitch", "Octave Down", { { "a1_on", 0 }, { "a2_on", 0 }, { "a3_on", 1 }, { "a3_mode", 5 }, { "a3_x", 0 }, { "a3_mix", 50 } } },
        { "Pitch", "Grain Choir", { { "outGain", 2.0f }, { "a1_mode", 1 }, { "a1_y", 80 }, { "a1_mix", 50 }, { "a2_mix", 35 } } },
        { "Resonator", "Ringing Strings", { { "resOn", 1 }, { "resObject", 0 }, { "resChord", 1 }, { "resDecay", 4 }, { "resMix", 45 },
                                            { "a1_on", 0 }, { "a2_mix", 25 } } },
        { "Resonator", "Bar Resonance", { { "resOn", 1 }, { "resObject", 1 }, { "resChord", 2 }, { "resDecay", 3 }, { "resMix", 40 }, { "a1_on", 0 } } },
        { "Resonator", "Bowl Halo", { { "resOn", 1 }, { "resObject", 3 }, { "resChord", 0 }, { "resDecay", 8 }, { "resMaterial", 90 },
                                      { "resMix", 40 }, { "a1_on", 0 } } },
        { "Resonator", "Bell Drone", { { "outGain", -11.0f }, { "resOn", 1 }, { "resObject", 4 }, { "resChord", 3 }, { "resDecay", 10 }, { "resMix", 35 },
                                       { "a1_on", 0 }, { "a2_mix", 20 } } },
    };
    return eden::isFx ? fx : instrument;
}

void EdenProcessor::resetToDefaults()
{
    for (auto& d : eden::paramTable())
        if (d.id != "bypass") setParam (d.id, eden::defaultFor (d));
}

void EdenProcessor::applyFactoryPreset (int i)
{
    const auto& all = factoryPresets();
    if (i < 0 || i >= (int) all.size()) return;
    resetToDefaults();
    for (auto& kv : all[(size_t) i].values) setParam (kv.first, kv.second);
    presetName = all[(size_t) i].name;
    factoryIndex = i;
    ++stateVersion;
}

bool EdenProcessor::saveUserPreset (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim()).replace ("&", "and").replace ("/", "-");
    if (clean.isEmpty()) return false;
    juce::ValueTree t;
    {
        const juce::ScopedLock l (stateLock);
        t = stateTree();
    }
    t.removeProperty ("uiScale", nullptr);
    t.removeProperty ("factoryIndex", nullptr);
    auto f = EdenSettings::presetsFolder().getChildFile (clean + presetExt());
    if (auto xml = t.createXml(); xml && xml->writeTo (f))
    {
        presetName = clean;
        factoryIndex = -1;
        ++stateVersion;
        return true;
    }
    return false;
}

bool EdenProcessor::loadUserPreset (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr) return false;
    auto t = juce::ValueTree::fromXml (*xml);
    if (! t.isValid()) return false;
    applyStateTree (t);
    presetName = f.getFileNameWithoutExtension();
    factoryIndex = -1;
    ++stateVersion;
    return true;
}

// ================================================================ state
juce::ValueTree EdenProcessor::stateTree (bool withSample) const
{
    juce::ValueTree root ("EDEN");
    root.setProperty ("version", 1, nullptr);
    juce::ValueTree paramTree ("PARAMS");
    for (auto& d : eden::paramTable())
        if (d.id != "bypass")
            paramTree.setProperty (d.id, getParam (d.id), nullptr);
    root.addChild (paramTree, -1, nullptr);
    root.setProperty ("preset", presetName, nullptr);
    root.setProperty ("factoryIndex", factoryIndex, nullptr);
    root.setProperty ("uiScale", editorScale.load(), nullptr);
    if (withSample && sampleFlac != nullptr && sampleFlac->getSize() > 0)
    {
        root.setProperty ("sampleName", sampleFileName, nullptr);
        root.setProperty ("sample", juce::var (*sampleFlac), nullptr);
    }
    return root;
}

void EdenProcessor::applyStateTree (const juce::ValueTree& root, bool withSample)
{
    auto paramTree = root.getChildWithName ("PARAMS");
    for (auto& d : eden::paramTable())
    {
        if (d.id == "bypass") continue;
        float v = paramTree.isValid() && paramTree.hasProperty (d.id) ? (float) paramTree.getProperty (d.id) : eden::defaultFor (d);
        if (d.id == "engine" && paramTree.isValid() && ! paramTree.hasProperty ("engine")) v = 0.0f; // saved before the Garden engine: keep the Classic sound
        setParam (d.id, v);
    }
    if (! eden::isFx && withSample)
    {
        auto* mb = root.getProperty ("sample").getBinaryData();
        if (mb != nullptr && mb->getSize() > 0)
        {
            juce::FlacAudioFormat fmt;
            std::unique_ptr<juce::AudioFormatReader> r (fmt.createReaderFor (new juce::MemoryInputStream (*mb, true), true));
            if (r != nullptr && r->lengthInSamples > 16)
            {
                juce::AudioBuffer<float> b ((int) std::max (1u, r->numChannels), (int) r->lengthInSamples);
                r->read (&b, 0, (int) r->lengthInSamples, 0, true, b.getNumChannels() > 1);
                loadSampleFromBuffer (b, r->sampleRate, root.getProperty ("sampleName").toString());
            }
        }
        else if (root.hasProperty ("version")) clearSample();
    }
}

void EdenProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const juce::ScopedLock l (stateLock);
    if (auto xml = stateTree().createXml()) copyXmlToBinary (*xml, destData);
}

void EdenProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;
    auto t = juce::ValueTree::fromXml (*xml);
    if (! t.hasType ("EDEN")) return;
    {
        const juce::ScopedLock l (stateLock);
        editorScale = juce::jlimit (0.6f, 1.5f, (float) t.getProperty ("uiScale", editorScale.load()));
        presetName = t.getProperty ("preset", "Init").toString();
        factoryIndex = (int) t.getProperty ("factoryIndex", -1);
    }
    applyStateTree (t);
    historyResetPending = true; // a project load starts a fresh undo history
    ++stateVersion;
}

// ================================================================ undo / redo
uint64_t EdenProcessor::fullHash() const
{
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h] (uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    for (auto* r : raw)
    {
        const float v = r->load();
        uint32_t bits;
        std::memcpy (&bits, &v, sizeof bits);
        mix (bits);
    }
    mix ((uint64_t) (uintptr_t) currentSample().get());
    mix ((uint64_t) presetName.hashCode64());
    return h;
}

EdenProcessor::Snapshot EdenProcessor::makeSnapshot() const
{
    Snapshot s;
    {
        juce::MemoryOutputStream rawOut (s.packed, false);
        juce::GZIPCompressorOutputStream gz (rawOut, 6);
        stateTree (false).writeToStream (gz);
    }
    s.sample = currentSample();
    s.flac = sampleFlac;
    s.sampleName = sampleFileName;
    return s;
}

void EdenProcessor::applySnapshot (const Snapshot& s)
{
    juce::MemoryInputStream in (s.packed, false);
    juce::GZIPDecompressorInputStream gz (in);
    auto tree = juce::ValueTree::readFromStream (gz);
    if (! tree.isValid()) return;
    if (! eden::isFx && s.sample != currentSample()) setSampleShared (s.sample, s.flac, s.sampleName);
    applyStateTree (tree, false);
    presetName = tree.getProperty ("preset", "Init").toString();
    factoryIndex = (int) tree.getProperty ("factoryIndex", -1);
    ++stateVersion;
    baselineHash = pendingHash = fullHash();
    pendingTicks = 0;
    userTouched = false;
}

void EdenProcessor::captureIfChanged (bool userEdit)
{
    const auto h = fullHash();
    if (historyPos >= 0 && h == baselineHash) return;
    if (historyPos < 0 || ! userEdit) // the first state, or a change nobody made in the plugin (host automation): just track it
    {
        if (historyPos < 0) { history.clear(); history.push_back (makeSnapshot()); historyPos = 0; }
        else history[(size_t) historyPos] = makeSnapshot();
    }
    else
    {
        history.erase (history.begin() + historyPos + 1, history.end());
        history.push_back (makeSnapshot());
        if ((int) history.size() > maxHistory) history.erase (history.begin());
        historyPos = (int) history.size() - 1;
    }
    baselineHash = pendingHash = fullHash();
    pendingTicks = 0;
}

bool EdenProcessor::undo()
{
    const juce::ScopedLock l (stateLock);
    captureIfChanged (true); // an edit still settling becomes its own step first
    if (! canUndo()) return false;
    applySnapshot (history[(size_t) --historyPos]);
    return true;
}

bool EdenProcessor::redo()
{
    const juce::ScopedLock l (stateLock);
    captureIfChanged (true);
    if (! canRedo()) return false;
    applySnapshot (history[(size_t) ++historyPos]);
    return true;
}

void EdenProcessor::timerCallback()
{
    const juce::ScopedTryLock tl (stateLock);
    if (! tl.isLocked()) return; // the host is saving or loading right now: try again next tick
    if (historyResetPending.exchange (false)) { history.clear(); historyPos = -1; captureIfChanged (false); return; }
    const auto h = fullHash();
    if (h == baselineHash || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;
    if (h != pendingHash) { pendingHash = h; pendingTicks = 0; }
    else if (++pendingTicks >= 2) { captureIfChanged (userTouched.load()); userTouched = false; }
}

// ================================================================ editor + factory
juce::AudioProcessorEditor* EdenProcessor::createEditor() { return new EdenEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EdenProcessor(); }
