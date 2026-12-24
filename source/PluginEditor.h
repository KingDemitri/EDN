#pragma once
#include "PluginProcessor.h"
#include "HelpText.h"

// ============================================================ look
namespace pal
{
const juce::Colour bg { 0xff0e100f }, panel { 0xff161a18 }, panelHi { 0xff1e2420 }, border { 0xff2c3530 },
    text { 0xffe9eee8 }, dim { 0xff8d998f }, accent { 0xff7fe0a0 }, copper { 0xffc8794a }, copperHi { 0xfff0a46c },
    track { 0xff272e2a }, warn { 0xffff5a4a };
inline juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
}

class EdenLook : public juce::LookAndFeel_V4
{
public:
    EdenLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    juce::Font getPopupMenuFont() override { return pal::font (16.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return pal::font (15.0f, true); }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
};

// ============================================================ parameter-bound controls
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState&, const juce::String& id, const juce::String& label, bool compact = false);
    void resized() override;
    void setLabel (const juce::String& s) { name.setText (s.toUpperCase(), juce::dontSendNotification); }
    juce::Slider slider;
    juce::Label name;
    const juce::String paramId;
private:
    bool compact;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// an Off/On choice parameter as a toggle button
class ParamToggle : public juce::ToggleButton
{
public:
    ParamToggle (juce::AudioProcessorValueTreeState&, const juce::String& id, const juce::String& text);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

// a choice parameter as a drop-down
class ChoiceBox : public juce::ComboBox
{
public:
    ChoiceBox (juce::AudioProcessorValueTreeState&, const juce::String& id);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

// a choice parameter as a row of buttons
class Segmented : public juce::Component
{
public:
    Segmented (juce::AudioProcessorValueTreeState&, const juce::String& id);
    void resized() override;
    juce::OwnedArray<juce::TextButton> buttons;
private:
    void show (int index);
    std::unique_ptr<juce::ParameterAttachment> att;
};

class PeakLed : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit PeakLed (std::atomic<float>& src) : level (src) {}
    void paint (juce::Graphics&) override;
    void tick();
private:
    std::atomic<float>& level;
    float shown = 0.0f, hold = 0.0f;
};

// the copper hexagon: seven cells, one per effect
class HexPicker : public juce::Component, public juce::SettableTooltipClient
{
public:
    HexPicker (juce::AudioProcessorValueTreeState&, const juce::String& id, int alterIndex);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    int selected() const { return current; }
    juce::Point<float> cellCentre (int i) const;
private:
    juce::Path cell (int i) const;
    int hitCell (juce::Point<float>) const;
    std::unique_ptr<juce::ParameterAttachment> att;
    int current = 0, hover = -1, alter = 0;
};

class AlterPanel : public juce::Component
{
public:
    AlterPanel (EdenProcessor&, int index);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
private:
    EdenProcessor& proc;
    const int index;
    ParamToggle on;
    HexPicker hex;
    Knob gain, mix, clock, x, y, filter;
    PeakLed led;
    juce::Label effectName;
    int shownMode = -1;
    bool shownActive = true;
};

class SamplePanel : public juce::Component, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient
{
public:
    explicit SamplePanel (EdenProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void refresh();
    std::function<void (const juce::String&)> onMessage;
private:
    void openLoadDialog();
    void loadFile (const juce::File&);
    EdenProcessor& proc;
    juce::TextButton load { "Load" }, clear { "Clear" };
    ParamToggle loop, excite, match;
    Knob level, tune;
    std::vector<float> peaks;
    juce::String name, pitchText;
    bool dragOver = false;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> waveArea;
};

// small icon button: curved undo / redo arrow (same drawing as Tailform's)
class UndoArrowButton : public juce::Button
{
public:
    explicit UndoArrowButton (bool redoArrow) : juce::Button (redoArrow ? "Redo" : "Undo"), isRedo (redoArrow) {}
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    bool isRedo;
};

// ============================================================ editor
class EdenEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    static constexpr int W = 1240;
    static constexpr int H = eden::isFx ? 600 : 790;

    explicit EdenEditor (EdenProcessor&);
    ~EdenEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    juce::Component& getContent() { return content; }

private:
    struct Content : juce::Component
    {
        std::function<void (juce::Graphics&)> painter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
    };
    void layout();
    void paintContent (juce::Graphics&);
    void timerCallback() override;
    void setHelp (bool on);
    void showLogoMenu();
    void showPresetMenu();
    void stepPreset (int delta);
    void askPresetName();
    void savePresetNamed (const juce::String&);
    void flash (const juce::String&);
    void doUndo (bool redo);

    EdenProcessor& proc;
    EdenLook look;
    Content content;
    juce::TextButton logo { eden::isFx ? "EDN FX" : "EDEN" }, presetBtn, prev { "<" }, next { ">" }, save { "Save" }, help { "?" };
    Segmented routing;
    ParamToggle sync, freeze;
    Knob freezeLen, out;
    // garden (instrument)
    std::unique_ptr<Knob> strings, springs, plates, material, hardness, attack, decay, release;
    std::unique_ptr<Segmented> excite;
    std::unique_ptr<SamplePanel> samplePanel;
    // contact mic / input
    Knob micGain, micDrive, bodyTone, bodyRes;
    ParamToggle contactEq;
    PeakLed micLed;
    std::unique_ptr<ParamToggle> bypass;
    // Garden engine pages (instrument)
    void showPage (int p);
    int page = 0;
    std::unique_ptr<Segmented> engineSel, smpMode;
    juce::OwnedArray<juce::TextButton> pageTabs;
    std::unique_ptr<ChoiceBox> malletBox, shapeBox, symKeyBox, symChordBox;
    juce::OwnedArray<Knob> physKnobs, boxKnobs;
    std::vector<juce::Component*> pageComps[3];
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> pageSections[3];
    bool shownGarden = true;
    // EDN FX resonator
    std::unique_ptr<ParamToggle> resOn;
    std::unique_ptr<ChoiceBox> resObject, resKey, resOct, resChord;
    std::unique_ptr<Knob> resDecay, resMaterial, resMix;
    juce::Rectangle<int> resArea;
    juce::OwnedArray<AlterPanel> alters;
    juce::Label message;
    UndoArrowButton undoBtn { false }, redoBtn { true };
    struct ActivitySpy : juce::MouseListener
    {
        std::function<void()> onDown;
        void mouseDown (const juce::MouseEvent&) override { if (onDown) onDown(); }
    } activitySpy;
    std::unique_ptr<juce::TooltipWindow> tips;
    bool sizeReady = false;
    int seenVersion = -1;
    int messageTicks = 0;
    juce::Rectangle<int> gardenArea, panelCards[4], playArea, micArea, alterArea, inputArea;
};
