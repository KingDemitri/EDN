#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Params.h"

// options that apply to every instance (the logo menu), kept in Documents/Eden/settings.xml
namespace EdenSettings
{
juce::File folder();
juce::File presetsFolder();
bool helpTips();
void setHelpTips (bool);
float defaultScale();
void setDefaultScale (float);
}

class EdenProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    EdenProcessor();
    ~EdenProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return eden::isFx ? "EDN FX" : "Eden"; }
    bool acceptsMidi() const override { return ! eden::isFx; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tailSec.load(); }
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    void setParam (const juce::String& id, float plainValue);
    float getParam (const juce::String& id) const;

    // ---- Panel IV sample (instrument)
    juce::String loadSample (const juce::File&);   // error message, empty on success
    bool loadSampleFromBuffer (const juce::AudioBuffer<float>&, double sampleRate, const juce::String& name);
    void clearSample();
    juce::String sampleName() const;
    std::shared_ptr<const edn::SampleData> currentSample() const;
    void collectGarbage();                         // message thread: frees samples the audio thread let go of

    // ---- presets
    struct FactoryPreset { juce::String category, name; std::vector<std::pair<const char*, float>> values; };
    static const std::vector<FactoryPreset>& factoryPresets();
    void applyFactoryPreset (int i);
    void resetToDefaults();
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File&);
    juce::String presetName { "Init" };
    int factoryIndex = -1;

    // ---- what the editor shows
    std::atomic<float> micPeak { 0.0f }, alterPeak[3] { { 0.0f }, { 0.0f }, { 0.0f } };
    std::atomic<float> editorScale { 1.0f };
    std::atomic<int> stateVersion { 0 };
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    // ---- undo / redo (message thread). Every edit you make in the plugin becomes one step; ~1000 are kept.
    bool undo();
    bool redo();
    bool canUndo() const { return historyPos > 0; }
    bool canRedo() const { return historyPos >= 0 && historyPos + 1 < (int) history.size(); }
    void noteUserActivity() { userTouched = true; }       // the editor calls this on every mouse press
    void checkpoint (bool userEdit = true) { captureIfChanged (userEdit); } // record a pending change now
    int historySize() const { return (int) history.size(); }
    static constexpr int maxHistory = 1000;

    // keyboard-free audition from the editor (instrument)
    void playUiNote (int note, bool on);

    edn::Params snapshotParams() const;

private:
    static BusesProperties makeBuses();
    void pushSampleToAudio (std::shared_ptr<const edn::SampleData>);
    juce::ValueTree stateTree (bool withSample = true) const;
    void applyStateTree (const juce::ValueTree&, bool withSample = true);
    void setSampleShared (std::shared_ptr<const edn::SampleData>, std::shared_ptr<const juce::MemoryBlock> flac, const juce::String& name);

    void timerCallback() override;
    struct Snapshot
    {
        juce::MemoryBlock packed; // gzipped state tree without the sample (parameters, preset name)
        std::shared_ptr<const edn::SampleData> sample;
        std::shared_ptr<const juce::MemoryBlock> flac;
        juce::String sampleName;
    };
    Snapshot makeSnapshot() const;
    void applySnapshot (const Snapshot&);
    void captureIfChanged (bool userEdit);
    uint64_t fullHash() const;
    std::vector<Snapshot> history;
    int historyPos = -1;
    uint64_t baselineHash = 0, pendingHash = 0;
    int pendingTicks = 0;
    std::atomic<bool> userTouched { false }, historyResetPending { true };

    edn::Engine engine;
    std::vector<const ParamDef*> defs;
    std::vector<std::atomic<float>*> raw;
    juce::AudioProcessorParameter* bypassParam = nullptr;
    std::atomic<float>* bypassRaw = nullptr;

    // sample hand-off: message thread writes 'pending' under the spin lock; the audio thread try-locks
    juce::SpinLock sampleLock;
    std::shared_ptr<const edn::SampleData> pendingSample, ownedSample;
    std::atomic<bool> sampleDirty { false };
    std::vector<std::shared_ptr<const edn::SampleData>> retired;
    juce::String sampleFileName;
    std::shared_ptr<const juce::MemoryBlock> sampleFlac; // kept to save the sample inside the project

    juce::CriticalSection stateLock; // hosts call get/setStateInformation from any thread
    juce::AudioFormatManager formats;

    // audio thread
    double sr = 44100.0;
    edn::Params params;
    juce::AudioBuffer<float> dry;
    float bypassMix = 0.0f;
    juce::AbstractFifo uiNoteFifo { 64 };
    std::array<std::pair<int, bool>, 64> uiNotes {};
    std::atomic<double> tailSec { 2.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EdenProcessor)
};
