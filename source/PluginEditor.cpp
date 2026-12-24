#include "PluginEditor.h"

using namespace juce;

static const char* kAudioWildcard = "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg";
// File::hasFileExtension takes extensions (".wav"), not wildcard patterns: with "*.wav" it
// treats the "*" literally and rejects every file, which broke drag-and-drop on the Sample panel
static const char* kAudioExtensions = ".wav;.aif;.aiff;.flac;.mp3;.ogg";

// ============================================================ look & feel
EdenLook::EdenLook()
{
    setColour (ResizableWindow::backgroundColourId, pal::bg);
    setColour (Label::textColourId, pal::text);
    setColour (Slider::textBoxTextColourId, pal::dim);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::textBoxHighlightColourId, pal::accent.withAlpha (0.4f));
    setColour (PopupMenu::backgroundColourId, Colour (0xff181d1a));
    setColour (PopupMenu::textColourId, pal::text);
    setColour (PopupMenu::highlightedBackgroundColourId, pal::accent.withAlpha (0.85f));
    setColour (PopupMenu::highlightedTextColourId, Colours::black);
    setColour (PopupMenu::headerTextColourId, pal::dim);
    setColour (TextButton::buttonColourId, pal::panelHi);
    setColour (TextButton::buttonOnColourId, pal::accent);
    setColour (TextButton::textColourOffId, pal::text);
    setColour (TextButton::textColourOnId, Colours::black);
    setColour (ToggleButton::textColourId, pal::text);
    setColour (TextEditor::backgroundColourId, pal::panelHi);
    setColour (TextEditor::textColourId, pal::text);
    setColour (TextEditor::outlineColourId, pal::border);
    setColour (TextEditor::highlightColourId, pal::accent.withAlpha (0.4f));
    setColour (CaretComponent::caretColourId, pal::accent);
    setColour (AlertWindow::backgroundColourId, pal::panel);
    setColour (AlertWindow::textColourId, pal::text);
    setColour (AlertWindow::outlineColourId, pal::border);
    setColour (TooltipWindow::backgroundColourId, Colour (0xff222a25));
    setColour (TooltipWindow::textColourId, pal::text);
    setColour (TooltipWindow::outlineColourId, pal::accent.withAlpha (0.6f));
}

void EdenLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
    const auto c = b.getCentre();
    const float ang = a0 + pos * (a1 - a0);
    const float stroke = jmax (3.0f, r * 0.17f);
    const auto col = (bool) s.getProperties().getWithDefault ("copper", false) ? pal::copperHi : pal::accent;
    Path trackArc; trackArc.addCentredArc (c.x, c.y, r - stroke * 0.5f, r - stroke * 0.5f, 0, a0, a1, true);
    g.setColour (pal::track); g.strokePath (trackArc, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    Path val; val.addCentredArc (c.x, c.y, r - stroke * 0.5f, r - stroke * 0.5f, 0, a0, ang, true);
    g.setColour (s.isEnabled() ? col : pal::dim); g.strokePath (val, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    const float inner = r - stroke * 1.9f;
    g.setGradientFill (ColourGradient (Colour (0xff2a322d), c.x, c.y - inner, Colour (0xff121513), c.x, c.y + inner, false));
    g.fillEllipse (Rectangle<float> (inner * 2, inner * 2).withCentre (c));
    g.setColour (pal::border); g.drawEllipse (Rectangle<float> (inner * 2, inner * 2).withCentre (c), 1.0f);
    g.setColour (pal::text);
    g.drawLine ({ c.getPointOnCircumference (inner * 0.25f, ang), c.getPointOnCircumference (inner * 0.82f, ang) }, 2.2f);
}

void EdenLook::drawToggleButton (Graphics& g, ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? pal::accent : (highlighted ? pal::panelHi.brighter (0.1f) : pal::panelHi));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? pal::accent : pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (on ? Colours::black : (b.isEnabled() ? pal::text : pal::dim));
    g.setFont (pal::font (14.0f, true));
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), Justification::centred, 1);
}

void EdenLook::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    auto col = on ? pal::accent : pal::panelHi;
    if (! on && highlighted) col = col.brighter (0.12f);
    if (down) col = col.darker (0.1f);
    g.setColour (col); g.fillRoundedRectangle (r, 6.0f);
    g.setColour (on ? pal::accent : pal::border); g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

// ============================================================ controls
Knob::Knob (AudioProcessorValueTreeState& s, const String& id, const String& label, bool isCompact)
    : paramId (id), compact (isCompact)
{
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::TextBoxBelow, false, 84, 18);
    slider.setMouseDragSensitivity (220);
    att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    slider.setTooltip (edenhelp::helpFor (id));
    if (auto* p = s.getParameter (id))
    {
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        const auto unit = p->getLabel();
        slider.textFromValueFunction = [unit] (double v)
        {
            const double a = std::abs (v);
            const int dec = (unit == "%" || a >= 100) ? 0 : (a >= 10 ? 1 : 2);
            String t = String (v, dec);
            if (unit == "ms" && v >= 1000) return String (v / 1000.0, 2) + " s";
            return unit.isNotEmpty() ? t + " " + unit : t;
        };
        slider.valueFromTextFunction = [unit] (const String& t)
        {
            double v = t.retainCharacters ("-0123456789.").getDoubleValue();
            if (unit == "ms" && t.trimEnd().endsWithIgnoreCase ("s") && ! t.containsIgnoreCase ("ms")) v *= 1000.0;
            return v;
        };
        slider.updateText();
    }
    name.setText (label.toUpperCase(), dontSendNotification);
    name.setFont (pal::font (compact ? 11.5f : 13.0f, true));
    name.setJustificationType (Justification::centred);
    name.setColour (Label::textColourId, pal::dim.brighter (0.3f));
    name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (slider);
    addAndMakeVisible (name);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (compact ? 14 : 18));
    slider.setTextBoxStyle (Slider::TextBoxBelow, false, r.getWidth(), compact ? 15 : 18);
    slider.setBounds (r);
}

ParamToggle::ParamToggle (AudioProcessorValueTreeState& s, const String& id, const String& buttonText)
{
    setButtonText (buttonText);
    setTooltip (edenhelp::helpFor (id));
    att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (s, id, *this);
}

ChoiceBox::ChoiceBox (AudioProcessorValueTreeState& s, const String& id)
{
    if (auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (id)))
        addItemList (p->choices, 1);
    setTooltip (edenhelp::helpFor (id));
    setColour (ComboBox::backgroundColourId, pal::panelHi);
    setColour (ComboBox::outlineColourId, pal::border);
    setColour (ComboBox::textColourId, pal::text);
    setColour (ComboBox::arrowColourId, pal::accent);
    att = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (s, id, *this);
}

Segmented::Segmented (AudioProcessorValueTreeState& s, const String& id)
{
    auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (id));
    jassert (p != nullptr);
    for (int i = 0; p != nullptr && i < p->choices.size(); ++i)
    {
        auto* b = buttons.add (new TextButton (p->choices[i]));
        b->setClickingTogglesState (false);
        b->setTooltip (edenhelp::helpFor (id));
        b->onClick = [this, i] { if (att) att->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (b);
    }
    if (p != nullptr)
    {
        att = std::make_unique<ParameterAttachment> (*p, [this] (float v) { show ((int) std::lround (v)); });
        att->sendInitialUpdate();
    }
}

void Segmented::show (int index)
{
    for (int i = 0; i < buttons.size(); ++i) buttons[i]->setToggleState (i == index, dontSendNotification);
}

void Segmented::resized()
{
    auto r = getLocalBounds();
    const int n = jmax (1, buttons.size());
    const int w = (r.getWidth() - (n - 1) * 4) / n;
    for (auto* b : buttons) { b->setBounds (r.removeFromLeft (w)); r.removeFromLeft (4); }
}

void PeakLed::tick()
{
    const float v = level.load();
    level = v * 0.6f; // decay between UI frames
    if (v > 0.99f) hold = 1.0f; else hold = std::max (0.0f, hold - 0.05f);
    const float s = jlimit (0.0f, 1.0f, v);
    if (std::abs (s - shown) > 0.01f || hold > 0.0f) { shown = s; repaint(); }
}

void PeakLed::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    const float d = jmin (r.getWidth(), r.getHeight());
    auto c = Rectangle<float> (d, d).withCentre (r.getCentre());
    Colour col = hold > 0.0f ? pal::warn : pal::accent.withAlpha (0.15f + 0.85f * shown);
    g.setColour (col.withAlpha (0.25f)); g.fillEllipse (c.expanded (2.0f));
    g.setColour (col); g.fillEllipse (c);
}

// ------------------------------------------------------------ hexagon picker
HexPicker::HexPicker (AudioProcessorValueTreeState& s, const String& id, int alterIndex) : alter (alterIndex)
{
    setTooltip (edenhelp::helpFor ("ui.hex"));
    if (auto* p = s.getParameter (id))
    {
        att = std::make_unique<ParameterAttachment> (*p, [this] (float v) { current = jlimit (0, 6, (int) std::lround (v)); repaint(); });
        att->sendInitialUpdate();
    }
}

Path HexPicker::cell (int i) const
{
    // flat-topped hexagons: mode 1 in the centre, 2-7 clockwise from the top
    const auto b = getLocalBounds().toFloat();
    const float r = jmin (b.getWidth() / 5.4f, b.getHeight() / (3.0f * 1.7320508f) * 1.0f);
    const auto c0 = b.getCentre();
    Point<float> c = c0;
    if (i > 0)
    {
        const float ang = degreesToRadians (-90.0f + 60.0f * (float) (i - 1));
        c = c0 + Point<float> (std::cos (ang), std::sin (ang)) * (r * 1.7320508f * 1.02f);
    }
    Path p;
    for (int k = 0; k < 6; ++k)
    {
        const float a = degreesToRadians (60.0f * (float) k);
        const auto v = c + Point<float> (std::cos (a), std::sin (a)) * (r * 0.95f);
        if (k == 0) p.startNewSubPath (v); else p.lineTo (v);
    }
    p.closeSubPath();
    return p;
}

Point<float> HexPicker::cellCentre (int i) const { return cell (i).getBounds().getCentre(); }

int HexPicker::hitCell (Point<float> pt) const
{
    for (int i = 0; i < 7; ++i) if (cell (i).contains (pt)) return i;
    return -1;
}

void HexPicker::paint (Graphics& g)
{
    for (int i = 0; i < 7; ++i)
    {
        const auto p = cell (i);
        const bool sel = i == current, hov = i == hover;
        const auto bb = p.getBounds();
        if (sel) g.setGradientFill (ColourGradient (pal::copperHi, bb.getX(), bb.getY(), pal::copper.darker (0.3f), bb.getRight(), bb.getBottom(), false));
        else g.setColour (hov ? pal::copper.withAlpha (0.35f) : pal::copper.withAlpha (0.13f));
        g.fillPath (p);
        g.setColour (sel ? pal::copperHi : pal::copper.withAlpha (0.6f));
        g.strokePath (p, PathStrokeType (sel ? 2.0f : 1.2f));
        g.setColour (sel ? Colours::black : pal::text.withAlpha (0.85f));
        g.setFont (pal::font (bb.getHeight() * 0.34f, true));
        g.drawText (String (i + 1), bb, Justification::centred);
    }
}

void HexPicker::mouseDown (const MouseEvent& e)
{
    const int i = hitCell (e.position);
    if (i >= 0 && att) att->setValueAsCompleteGesture ((float) i);
}

void HexPicker::mouseMove (const MouseEvent& e)
{
    const int i = hitCell (e.position);
    if (i != hover)
    {
        hover = i;
        setTooltip (i >= 0 ? String (i + 1) + ": " + edn::alterModeName (eden::alterKind (alter), i) : edenhelp::helpFor ("ui.hex"));
        repaint();
    }
}

// ------------------------------------------------------------ alter panel
AlterPanel::AlterPanel (EdenProcessor& p, int i)
    : proc (p), index (i),
      on (p.apvts, eden::alterId (i, "on"), "ON"),
      hex (p.apvts, eden::alterId (i, "mode"), i),
      gain (p.apvts, eden::alterId (i, "gain"), "Gain"), mix (p.apvts, eden::alterId (i, "mix"), "Mix"),
      clock (p.apvts, eden::alterId (i, "clock"), "Clock"), x (p.apvts, eden::alterId (i, "x"), "X"),
      y (p.apvts, eden::alterId (i, "y"), "Y"), filter (p.apvts, eden::alterId (i, "filter"), "Filter"),
      led (p.alterPeak[i])
{
    led.setTooltip (edenhelp::helpFor ("ui.alterPeak"));
    effectName.setFont (pal::font (17.0f, true));
    effectName.setColour (Label::textColourId, pal::copperHi);
    effectName.setJustificationType (Justification::centred);
    for (auto* k : { &x, &y, &filter }) k->slider.getProperties().set ("copper", true);
    for (Component* c : std::initializer_list<Component*> { &on, &hex, &gain, &mix, &clock, &x, &y, &filter, &led, &effectName })
        addAndMakeVisible (c);
    tick();
}

void AlterPanel::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::panel); g.fillRoundedRectangle (r, 10.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
    g.setColour (pal::text); g.setFont (pal::font (16.0f, true));
    g.drawText (eden::alterTitle (index), 14, 8, 140, 26, Justification::centredLeft);
}

void AlterPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (28);
    on.setBounds (top.removeFromRight (56));
    top.removeFromRight (8);
    led.setBounds (top.removeFromRight (22));
    r.removeFromTop (6);
    auto left = r.removeFromLeft (jmin (180, r.getWidth() * 44 / 100));
    effectName.setBounds (left.removeFromBottom (30));
    hex.setBounds (left.reduced (2));
    r.removeFromLeft (6);
    const int kh = r.getHeight() / 2, kw = r.getWidth() / 3;
    auto row1 = r.removeFromTop (kh), row2 = r;
    for (auto* k : { &x, &y, &filter }) k->setBounds (row1.removeFromLeft (kw).reduced (2));
    for (auto* k : { &gain, &mix, &clock }) k->setBounds (row2.removeFromLeft (kw).reduced (2));
}

void AlterPanel::tick()
{
    led.tick();
    const int m = hex.selected();
    if (m != shownMode)
    {
        shownMode = m;
        const char *xn, *yn, *fn;
        edn::alterKnobNames (eden::alterKind (index), m, xn, yn, fn);
        x.setLabel (xn); y.setLabel (yn); filter.setLabel (fn);
        const auto nm = String (edn::alterModeName (eden::alterKind (index), m));
        effectName.setText (nm, dontSendNotification);
        const auto fxHelp = edenhelp::table().count ("fx." + nm) ? edenhelp::table().at ("fx." + nm) : String();
        x.slider.setTooltip (String (xn) + ". " + fxHelp);
        y.slider.setTooltip (String (yn) + ". " + fxHelp);
        filter.slider.setTooltip (String (fn) + ". " + fxHelp);
        effectName.setTooltip (fxHelp);
    }
    const bool active = proc.getParam (eden::alterId (index, "on")) > 0.5f;
    if (active != shownActive)
    {
        shownActive = active;
        for (Component* c : std::initializer_list<Component*> { &hex, &gain, &mix, &clock, &x, &y, &filter, &effectName })
            c->setAlpha (active ? 1.0f : 0.45f);
    }
}

// ------------------------------------------------------------ sample panel (IV)
SamplePanel::SamplePanel (EdenProcessor& p)
    : proc (p), loop (p.apvts, "smpLoop", "Loop"), excite (p.apvts, "smpExcite", "Excite"), match (p.apvts, "smpMatch", "Match"),
      level (p.apvts, "sample", "Sample"), tune (p.apvts, "smpTune", "Tune")
{
    setTooltip (edenhelp::helpFor ("ui.wave"));
    load.setTooltip (edenhelp::helpFor ("ui.load"));
    clear.setTooltip (edenhelp::helpFor ("ui.clear"));
    load.onClick = [this] { openLoadDialog(); };
    clear.onClick = [this] { proc.clearSample(); refresh(); };
    tune.slider.getProperties().set ("copper", true);
    for (Component* c : std::initializer_list<Component*> { &load, &clear, &loop, &excite, &match, &level, &tune }) addAndMakeVisible (c);
    refresh();
}

void SamplePanel::refresh()
{
    name = proc.sampleName();
    peaks.clear();
    pitchText.clear();
    if (auto s = proc.currentSample())
    {
        if (s->pitch.hz > 0.0f)
        {
            int oct = 0; float cents = 0.0f;
            const String letter = edn::noteNameFL (s->pitch.hz, oct, cents); // sets oct and cents: call it first
            const String note = letter + String (oct);
            const String c = (cents >= 0 ? "+" : "") + String (roundToInt (cents)) + " c";
            pitchText = s->pitch.pitched ? "Pitch: " + note + " " + c
                                         : "Tone: " + note + " " + c + "  (no clear pitch: strongest tone)";
        }
        else pitchText = "No pitch found";
        const int cols = 240;
        const size_t n = s->length();
        peaks.resize ((size_t) cols, 0.0f);
        for (int c = 0; c < cols; ++c)
        {
            const size_t a = n * (size_t) c / (size_t) cols, b = std::max (a + 1, n * (size_t) (c + 1) / (size_t) cols);
            float m = 0.0f;
            for (size_t i = a; i < b && i < n; ++i) m = std::max (m, std::max (std::abs (s->l[i]), std::abs (s->r[i])));
            peaks[(size_t) c] = m;
        }
        const float mx = std::max (1.0e-4f, *std::max_element (peaks.begin(), peaks.end()));
        for (auto& v : peaks) v /= mx;
    }
    repaint();
}

void SamplePanel::paint (Graphics& g)
{
    auto w = waveArea.toFloat();
    g.setColour (dragOver ? pal::accent.withAlpha (0.15f) : Colour (0xff111412));
    g.fillRoundedRectangle (w, 6.0f);
    g.setColour (dragOver ? pal::accent : pal::border);
    g.drawRoundedRectangle (w.reduced (0.5f), 6.0f, 1.0f);
    if (peaks.empty())
    {
        g.setColour (pal::dim); g.setFont (pal::font (15.0f));
        g.drawFittedText ("Drop a sound here\n(taps, scrapes, foley...)", waveArea, Justification::centred, 2);
        return;
    }
    const float mid = w.getCentreY(), hh = w.getHeight() * 0.42f;
    const float step = w.getWidth() / (float) peaks.size();
    g.setColour (pal::accent.withAlpha (0.8f));
    for (size_t i = 0; i < peaks.size(); ++i)
    {
        const float h = jmax (1.0f, peaks[i] * hh);
        g.fillRect (w.getX() + step * (float) i, mid - h, jmax (1.0f, step - 0.5f), h * 2.0f);
    }
    g.setColour (pal::text); g.setFont (pal::font (13.0f, true));
    g.drawText (name, waveArea.reduced (8, 4), Justification::topLeft);
    g.setColour (pal::copperHi); g.setFont (pal::font (12.5f, true));
    g.drawText (pitchText, waveArea.reduced (8, 4), Justification::bottomLeft);
}

void SamplePanel::resized()
{
    auto r = getLocalBounds();
    auto right = r.removeFromRight (172);
    level.setBounds (right.removeFromLeft (86));
    tune.setBounds (right);
    r.removeFromRight (8);
    auto bottom = r.removeFromBottom (30);
    const int bw = (bottom.getWidth() - 16) / 5;
    load.setBounds (bottom.removeFromLeft (bw)); bottom.removeFromLeft (4);
    clear.setBounds (bottom.removeFromLeft (bw)); bottom.removeFromLeft (4);
    loop.setBounds (bottom.removeFromLeft (bw)); bottom.removeFromLeft (4);
    excite.setBounds (bottom.removeFromLeft (bw)); bottom.removeFromLeft (4);
    match.setBounds (bottom);
    r.removeFromBottom (6);
    waveArea = r;
}

bool SamplePanel::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (File (f).hasFileExtension (kAudioExtensions)) return true;
    return false;
}

void SamplePanel::filesDropped (const StringArray& files, int, int)
{
    dragOver = false;
    for (auto& f : files) if (File (f).hasFileExtension (kAudioExtensions)) { loadFile (File (f)); break; }
    repaint();
}

void SamplePanel::loadFile (const File& f)
{
    proc.noteUserActivity(); // a dropped or chosen file is your edit: it becomes an undo step
    const auto err = proc.loadSample (f);
    if (onMessage) onMessage (err.isEmpty() ? "Loaded " + f.getFileName() : err);
    refresh();
}

void SamplePanel::openLoadDialog()
{
    chooser = std::make_unique<FileChooser> ("Load a sound into Panel IV", File::getSpecialLocation (File::userMusicDirectory), kAudioWildcard);
    Component::SafePointer<SamplePanel> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [safe] (const FileChooser& fc)
                          {
                              if (safe == nullptr) return;
                              const auto f = fc.getResult();
                              if (f.existsAsFile()) safe->loadFile (f);
                          });
}

void UndoArrowButton::paintButton (Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (pal::panelHi.brighter (down ? 0.2f : over ? 0.1f : 0.0f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (pal::border); g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    const auto col = isEnabled() ? (over ? pal::accent : pal::text) : pal::text.withAlpha (0.25f);
    // a U-turn arrow: head on the left (undo), mirrored for redo
    const float cx = r.getCentreX(), cy = r.getCentreY(), u = r.getHeight() * 0.07f;
    Path p;
    p.startNewSubPath (cx - 3.2f * u, cy - 1.6f * u);
    p.lineTo (cx + 1.2f * u, cy - 1.6f * u);
    p.addCentredArc (cx + 1.2f * u, cy + 0.4f * u, 2.0f * u, 2.0f * u, 0.0f, 0.0f, MathConstants<float>::pi, false);
    p.lineTo (cx - 1.0f * u, cy + 2.4f * u);
    Path head;
    head.addTriangle (cx - 4.6f * u, cy - 1.6f * u, cx - 2.6f * u, cy - 3.3f * u, cx - 2.6f * u, cy + 0.1f * u);
    if (isRedo)
    {
        const auto flip = AffineTransform::scale (-1.0f, 1.0f, cx, cy);
        p.applyTransform (flip); head.applyTransform (flip);
    }
    g.setColour (col);
    g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
    g.fillPath (head);
}

// ============================================================ editor
EdenEditor::EdenEditor (EdenProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      routing (p.apvts, "routing"),
      sync (p.apvts, "sync", "Sync"), freeze (p.apvts, "freeze", "Freeze"),
      freezeLen (p.apvts, "freezeLen", "Length", true), out (p.apvts, "outGain", "Output", true),
      micGain (p.apvts, "micGain", eden::isFx ? "Input" : "Mic Gain"), micDrive (p.apvts, "micDrive", "Drive"),
      bodyTone (p.apvts, "bodyTone", "Body Tone"), bodyRes (p.apvts, "bodyRes", "Resonance"),
      contactEq (p.apvts, "contactEq", "Contact EQ"), micLed (p.micPeak)
{
    const float savedScale = jlimit (0.6f, 1.5f, proc.editorScale.load()); // read before setResizable() can resize us
    content.setLookAndFeel (&look);
    content.painter = [this] (Graphics& g) { paintContent (g); };
    addAndMakeVisible (content);
    content.setBounds (0, 0, W, H);

    logo.setTooltip (edenhelp::helpFor ("ui.logo"));
    logo.onClick = [this] { showLogoMenu(); };
    logo.setColour (TextButton::textColourOffId, pal::accent);
    presetBtn.setTooltip (edenhelp::helpFor ("ui.preset"));
    presetBtn.onClick = [this] { showPresetMenu(); };
    prev.setTooltip (edenhelp::helpFor ("ui.prev"));
    next.setTooltip (edenhelp::helpFor ("ui.next"));
    prev.onClick = [this] { stepPreset (-1); };
    next.onClick = [this] { stepPreset (1); };
    save.setTooltip (edenhelp::helpFor ("ui.save"));
    save.onClick = [this] { askPresetName(); };
    undoBtn.setTooltip (edenhelp::helpFor ("ui.undo"));
    redoBtn.setTooltip (edenhelp::helpFor ("ui.redo"));
    undoBtn.onClick = [this] { doUndo (false); };
    redoBtn.onClick = [this] { doUndo (true); };
    activitySpy.onDown = [this] { proc.noteUserActivity(); };
    help.setTooltip (edenhelp::helpFor ("ui.help"));
    help.setClickingTogglesState (true);
    help.onClick = [this] { setHelp (help.getToggleState()); };
    micLed.setTooltip (edenhelp::helpFor ("ui.micPeak"));
    message.setFont (pal::font (14.0f, true));
    message.setColour (Label::textColourId, pal::copperHi);
    message.setJustificationType (Justification::centredRight);

    for (Component* c : std::initializer_list<Component*> { &logo, &presetBtn, &prev, &next, &save, &undoBtn, &redoBtn, &help, &routing, &sync, &freeze,
                                                             &freezeLen, &out, &micGain, &micDrive, &bodyTone, &bodyRes, &contactEq, &micLed, &message })
        content.addAndMakeVisible (c);

    if (! eden::isFx)
    {
        strings = std::make_unique<Knob> (p.apvts, "strings", "Strings");
        springs = std::make_unique<Knob> (p.apvts, "springs", "Springs");
        plates = std::make_unique<Knob> (p.apvts, "plates", "Plates");
        material = std::make_unique<Knob> (p.apvts, "material", "Material");
        hardness = std::make_unique<Knob> (p.apvts, "hardness", "Hardness");
        attack = std::make_unique<Knob> (p.apvts, "attack", "Attack");
        decay = std::make_unique<Knob> (p.apvts, "decay", "Decay");
        release = std::make_unique<Knob> (p.apvts, "release", "Release");
        excite = std::make_unique<Segmented> (p.apvts, "excite");
        samplePanel = std::make_unique<SamplePanel> (p);
        samplePanel->onMessage = [this] (const String& s) { flash (s); };
        material->slider.getProperties().set ("copper", true);

        // ---- Garden engine: engine switch, page tabs, Physics and Box pages
        engineSel = std::make_unique<Segmented> (p.apvts, "engine");
        content.addAndMakeVisible (*engineSel);
        const char* tabs[] = { "PANELS", "PHYSICS", "BOX" };
        for (int i = 0; i < 3; ++i)
        {
            auto* b = pageTabs.add (new TextButton (tabs[i]));
            b->setTooltip (edenhelp::helpFor ("ui.page"));
            b->onClick = [this, i] { showPage (i); };
            content.addAndMakeVisible (b);
        }
        malletBox = std::make_unique<ChoiceBox> (p.apvts, "mallet");
        shapeBox = std::make_unique<ChoiceBox> (p.apvts, "shape");
        symKeyBox = std::make_unique<ChoiceBox> (p.apvts, "symKey");
        symChordBox = std::make_unique<ChoiceBox> (p.apvts, "symChord");
        smpMode = std::make_unique<Segmented> (p.apvts, "smpMode");
        struct KD { const char* id; const char* label; };
        for (auto kd : { KD { "pressure", "Pressure" }, { "wind", "Wind" }, { "gust", "Gusts" }, { "hitPos", "Hit" }, { "micPos", "Mic" },
                         KD { "stiffness", "Stiffness" }, { "glide", "Glide" }, { "boing", "Boing" }, { "wobble", "Wobble" }, { "tone", "Tone" } })
            physKnobs.add (new Knob (p.apvts, kd.id, kd.label));
        for (auto kd : { KD { "box", "Box" }, { "coupling", "Coupling" }, { "rattle", "Rattle" }, { "sympathy", "Sympathy" } })
            boxKnobs.add (new Knob (p.apvts, kd.id, kd.label));
        for (auto* k : physKnobs) { content.addChildComponent (k); pageComps[1].push_back (k); }
        for (auto* k : boxKnobs) { content.addChildComponent (k); pageComps[2].push_back (k); }
        for (Component* c : std::initializer_list<Component*> { malletBox.get(), shapeBox.get() }) { content.addChildComponent (c); pageComps[1].push_back (c); }
        for (Component* c : std::initializer_list<Component*> { symKeyBox.get(), symChordBox.get(), smpMode.get() }) { content.addChildComponent (c); pageComps[2].push_back (c); }
        for (Component* c : std::initializer_list<Component*> { strings.get(), springs.get(), plates.get(), material.get(), samplePanel.get() })
            pageComps[0].push_back (c);
        for (Component* c : std::initializer_list<Component*> { strings.get(), springs.get(), plates.get(), material.get(), hardness.get(),
                                                                 attack.get(), decay.get(), release.get(), excite.get(), samplePanel.get() })
            content.addAndMakeVisible (c);
    }
    else
    {
        bypass = std::make_unique<ParamToggle> (p.apvts, "bypass", "Bypass");
        content.addAndMakeVisible (*bypass);
        resOn = std::make_unique<ParamToggle> (p.apvts, "resOn", "Resonator");
        resObject = std::make_unique<ChoiceBox> (p.apvts, "resObject");
        resKey = std::make_unique<ChoiceBox> (p.apvts, "resKey");
        resOct = std::make_unique<ChoiceBox> (p.apvts, "resOct");
        resChord = std::make_unique<ChoiceBox> (p.apvts, "resChord");
        resDecay = std::make_unique<Knob> (p.apvts, "resDecay", "Decay");
        resMaterial = std::make_unique<Knob> (p.apvts, "resMaterial", "Material");
        resMix = std::make_unique<Knob> (p.apvts, "resMix", "Mix");
        for (Component* c : std::initializer_list<Component*> { resOn.get(), resObject.get(), resKey.get(), resOct.get(), resChord.get(),
                                                                 resDecay.get(), resMaterial.get(), resMix.get() })
            content.addAndMakeVisible (c);
    }
    for (int a = 0; a < 3; ++a) content.addAndMakeVisible (alters.add (new AlterPanel (p, a)));

    content.addMouseListener (&activitySpy, true);
    setWantsKeyboardFocus (true);
    layout();
    if (! eden::isFx) { showPage (0); shownGarden = ! (proc.getParam ("engine") > 0.5f); }
    help.setToggleState (EdenSettings::helpTips(), dontSendNotification);
    setHelp (help.getToggleState());

    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) W / H);
    setResizeLimits (W * 6 / 10, H * 6 / 10, W * 15 / 10, H * 15 / 10);
    setSize (roundToInt (W * savedScale), roundToInt (H * savedScale));
    sizeReady = true;
    timerCallback();
    startTimerHz (30);
}

EdenEditor::~EdenEditor()
{
    stopTimer();
    content.removeMouseListener (&activitySpy);
    tips.reset();
    content.setLookAndFeel (nullptr);
}

void EdenEditor::layout()
{
    // ---- top bar
    auto bar = Rectangle<int> (12, 6, W - 24, 60);
    auto btn = [&] (Component& c, int w, int gap = 6) { c.setBounds (bar.removeFromLeft (w).withSizeKeepingCentre (w, 38)); bar.removeFromLeft (gap); };
    btn (logo, eden::isFx ? 96 : 84, 14);
    btn (prev, 34, 4); btn (presetBtn, 250, 4); btn (next, 34, 8); btn (save, 60, 10);
    btn (undoBtn, 36, 4); btn (redoBtn, 36, 18);
    help.setBounds (bar.removeFromRight (38).withSizeKeepingCentre (38, 38)); bar.removeFromRight (10);
    out.setBounds (bar.removeFromRight (70)); bar.removeFromRight (6);
    freezeLen.setBounds (bar.removeFromRight (66)); bar.removeFromRight (2);
    freeze.setBounds (bar.removeFromRight (80).withSizeKeepingCentre (80, 38)); bar.removeFromRight (12);
    sync.setBounds (bar.removeFromRight (66).withSizeKeepingCentre (66, 38)); bar.removeFromRight (12);
    const int rw = std::min (300, bar.getWidth());
    routing.setBounds (bar.removeFromRight (rw).withSizeKeepingCentre (rw, 38));

    const int kw = 92, kh = 112;
    if (! eden::isFx)
    {
        // ---- garden: four panels
        gardenArea = { 12, 76, W - 24, 190 };
        auto g = gardenArea.reduced (10, 0).withTrimmedTop (30).withTrimmedBottom (10);
        panelCards[0] = g.removeFromLeft (130); g.removeFromLeft (10);
        panelCards[1] = g.removeFromLeft (130); g.removeFromLeft (10);
        panelCards[2] = g.removeFromLeft (230); g.removeFromLeft (10);
        panelCards[3] = g;
        strings->setBounds (panelCards[0].reduced (14, 8).withTrimmedTop (16));
        springs->setBounds (panelCards[1].reduced (14, 8).withTrimmedTop (16));
        {
            auto c = panelCards[2].reduced (10, 8).withTrimmedTop (16);
            plates->setBounds (c.removeFromLeft (c.getWidth() / 2));
            material->setBounds (c);
        }
        samplePanel->setBounds (panelCards[3].reduced (12, 8).withTrimmedTop (18));

        // header: engine switch + page tabs
        engineSel->setBounds (gardenArea.getX() + 150, gardenArea.getY() + 4, 200, 24);
        for (int i = 0; i < 3; ++i) pageTabs[i]->setBounds (gardenArea.getRight() - 10 - (3 - i) * 104, gardenArea.getY() + 4, 100, 24);

        // Physics page: exciter | position | strings | bars | plates
        {
            auto r = gardenArea.reduced (10, 0).withTrimmedTop (34).withTrimmedBottom (8);
            pageSections[1].clear();
            const int kw2 = 88, cw = 108, gap = 14;
            auto section = [&] (int w, const char* title) { auto a = r.removeFromLeft (w); r.removeFromLeft (gap); pageSections[1].push_back ({ a, title }); return a.reduced (6, 4).withTrimmedTop (16); };
            auto ex = section (cw + 3 * kw2 + 12, "EXCITER");
            malletBox->setBounds (ex.removeFromLeft (cw).withSizeKeepingCentre (cw - 6, 30));
            for (int k = 0; k < 3; ++k) physKnobs[k]->setBounds (ex.removeFromLeft (kw2));
            auto po = section (2 * kw2 + 12, "POSITION");
            for (int k = 3; k < 5; ++k) physKnobs[k]->setBounds (po.removeFromLeft (kw2));
            auto st = section (2 * kw2 + 12, "STRINGS");
            for (int k = 5; k < 7; ++k) physKnobs[k]->setBounds (st.removeFromLeft (kw2));
            auto ba = section (2 * kw2 + 12, "BARS ON SPRINGS");
            for (int k = 7; k < 9; ++k) physKnobs[k]->setBounds (ba.removeFromLeft (kw2));
            auto pl = section (r.getWidth(), "PLATES");
            shapeBox->setBounds (pl.removeFromLeft (cw).withSizeKeepingCentre (cw - 6, 30));
            physKnobs[9]->setBounds (pl.removeFromLeft (kw2));
        }
        // Box page: box | sympathetic strings | panel IV
        {
            auto r = gardenArea.reduced (10, 0).withTrimmedTop (34).withTrimmedBottom (8);
            pageSections[2].clear();
            const int kw2 = 88, cw = 120, gap = 14;
            auto section = [&] (int w, const char* title) { auto a = r.removeFromLeft (w); r.removeFromLeft (gap); pageSections[2].push_back ({ a, title }); return a.reduced (6, 4).withTrimmedTop (16); };
            auto bx = section (3 * kw2 + 12, "BOX");
            for (int k = 0; k < 3; ++k) boxKnobs[k]->setBounds (bx.removeFromLeft (kw2));
            auto sy = section (kw2 + 2 * cw + 18, "SYMPATHETIC STRINGS");
            boxKnobs[3]->setBounds (sy.removeFromLeft (kw2));
            symKeyBox->setBounds (sy.removeFromLeft (cw).withSizeKeepingCentre (cw - 8, 30));
            symChordBox->setBounds (sy.removeFromLeft (cw).withSizeKeepingCentre (cw - 8, 30));
            auto sm = section (380, "PANEL IV SAMPLE");
            smpMode->setBounds (sm.withSizeKeepingCentre (sm.getWidth() - 10, 36));
        }

        // ---- play + contact mic
        playArea = { 12, 274, 600, 150 };
        auto pa = playArea.reduced (12, 0).withTrimmedTop (30).withTrimmedBottom (8);
        auto ex = pa.removeFromLeft (196);
        excite->setBounds (ex.withSizeKeepingCentre (196, 96));
        // two rows of excite buttons
        {
            auto eb = excite->getBounds();
            auto rowA = eb.removeFromTop (46), rowB = eb.withTrimmedTop (4);
            for (int i = 0; i < 4; ++i)
            {
                auto& row = i < 2 ? rowA : rowB;
                excite->buttons[i]->setBounds ((i % 2 == 0 ? row.removeFromLeft (96) : row.removeFromRight (96)).translated (-excite->getX(), -excite->getY()));
            }
        }
        pa.removeFromLeft (10);
        for (auto* k : { hardness.get(), attack.get(), decay.get(), release.get() }) k->setBounds (pa.removeFromLeft (kw).withSizeKeepingCentre (kw, kh));
        micArea = { 620, 274, W - 632, 150 };
    }
    else
    {
        inputArea = { 12, 76, W - 24, 150 };
        micArea = inputArea;
    }
    {
        auto ma = micArea.reduced (12, 0).withTrimmedTop (30).withTrimmedBottom (8);
        micLed.setBounds (ma.removeFromLeft (22).withSizeKeepingCentre (18, 18).translated (0, -24));
        for (auto* k : { &micGain, &micDrive, &bodyTone, &bodyRes }) k->setBounds (ma.removeFromLeft (kw).withSizeKeepingCentre (kw, kh));
        ma.removeFromLeft (10);
        contactEq.setBounds (ma.removeFromLeft (eden::isFx ? 104 : 120).withSizeKeepingCentre (eden::isFx ? 104 : 120, 38));
        if (bypass)
        {
            ma.removeFromLeft (12);
            bypass->setBounds (ma.removeFromLeft (96).withSizeKeepingCentre (96, 38));
            // resonator block on the right of the input strip
            resArea = { ma.getX() + 14, micArea.getY() + 6, micArea.getRight() - ma.getX() - 20, micArea.getHeight() - 12 };
            auto ra = resArea.reduced (8, 0).withTrimmedTop (24).withTrimmedBottom (2);
            auto colA = ra.removeFromLeft (112);
            resOn->setBounds (colA.removeFromTop (colA.getHeight() / 2).withSizeKeepingCentre (108, 32));
            resObject->setBounds (colA.withSizeKeepingCentre (108, 28));
            ra.removeFromLeft (6);
            auto colB = ra.removeFromLeft (104);
            auto rowB = colB.removeFromTop (colB.getHeight() / 2);
            resKey->setBounds (rowB.removeFromLeft (50).withSizeKeepingCentre (48, 28));
            resOct->setBounds (rowB.withSizeKeepingCentre (50, 28));
            resChord->setBounds (colB.withSizeKeepingCentre (102, 28));
            ra.removeFromLeft (6);
            const int rk = std::min (80, ra.getWidth() / 3);
            for (auto* k : { resDecay.get(), resMaterial.get(), resMix.get() }) k->setBounds (ra.removeFromLeft (rk).withSizeKeepingCentre (rk, 112));
        }
    }

    // ---- alters
    const int top = eden::isFx ? 234 : 432;
    alterArea = { 12, top, W - 24, H - top - 12 };
    auto aa = alterArea;
    const int aw = (aa.getWidth() - 20) / 3;
    for (int i = 0; i < 3; ++i) { alters[i]->setBounds (aa.removeFromLeft (aw)); aa.removeFromLeft (10); }
    message.setBounds (micArea.getRight() - 520, micArea.getY() + 4, 506, 22);
}

void EdenEditor::paintContent (Graphics& g)
{
    g.fillAll (pal::bg);
    auto section = [&] (Rectangle<int> r, const String& title)
    {
        g.setColour (pal::panel); g.fillRoundedRectangle (r.toFloat(), 10.0f);
        g.setColour (pal::border); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, 1.0f);
        g.setColour (pal::dim); g.setFont (pal::font (13.0f, true));
        g.drawText (title, r.getX() + 14, r.getY() + 6, 400, 20, Justification::centredLeft);
    };
    if (! eden::isFx)
    {
        section (gardenArea, "GARDEN");
        if (page != 0)
        {
            for (auto& sec : pageSections[page])
            {
                g.setColour (pal::panelHi); g.fillRoundedRectangle (sec.first.toFloat(), 8.0f);
                g.setColour (pal::text.withAlpha (0.8f)); g.setFont (pal::font (12.5f, true));
                g.drawText (sec.second, sec.first.getX() + 10, sec.first.getY() + 4, sec.first.getWidth() - 12, 16, Justification::centredLeft);
            }
            if (proc.getParam ("engine") < 0.5f)
            {
                g.setColour (pal::copperHi); g.setFont (pal::font (14.0f, true));
                g.drawText ("Garden engine only: switch Engine to Garden to use these", gardenArea.getX() + 360, gardenArea.getY() + 6, 460, 20, Justification::centredLeft);
            }
        }
        const char* names[] = { "I  STRINGS", "II  SPRINGS", "III  PLATES", "IV  SAMPLE" };
        for (int i = 0; i < 4 && page == 0; ++i)
        {
            g.setColour (pal::panelHi); g.fillRoundedRectangle (panelCards[i].toFloat(), 8.0f);
            g.setColour (pal::text.withAlpha (0.8f)); g.setFont (pal::font (13.0f, true));
            g.drawText (names[i], panelCards[i].getX() + 10, panelCards[i].getY() + 4, 200, 18, Justification::centredLeft);
        }
        section (playArea, "PLAY");
        section (micArea, "CONTACT MIC");
    }
    else
    {
        section (inputArea, "INPUT");
        g.setColour (pal::panelHi); g.fillRoundedRectangle (resArea.toFloat(), 8.0f);
        g.setColour (pal::text.withAlpha (0.8f)); g.setFont (pal::font (12.5f, true));
        g.drawText ("RESONATOR: your audio rings garden objects", resArea.getX() + 10, resArea.getY() + 4, resArea.getWidth() - 12, 16, Justification::centredLeft);
    }
}

void EdenEditor::paint (Graphics& g) { g.fillAll (pal::bg); }

void EdenEditor::resized()
{
    const float scale = (float) getWidth() / (float) W;
    content.setTransform (AffineTransform::scale (scale));
    if (sizeReady) proc.editorScale = scale;
}

void EdenEditor::setHelp (bool on)
{
    if (on && tips == nullptr) tips = std::make_unique<TooltipWindow> (this, 450);
    if (! on) tips.reset();
    EdenSettings::setHelpTips (on);
}

void EdenEditor::flash (const String& s)
{
    message.setText (s, dontSendNotification);
    messageTicks = 90;
}

void EdenEditor::timerCallback()
{
    micLed.tick();
    for (auto* a : alters) a->tick();
    const int v = proc.stateVersion.load();
    if (v != seenVersion)
    {
        seenVersion = v;
        const auto& fp = EdenProcessor::factoryPresets();
        const int fi = proc.factoryIndex;
        presetBtn.setButtonText (fi >= 0 && fi < (int) fp.size() ? fp[(size_t) fi].category + " / " + fp[(size_t) fi].name : proc.presetName);
        if (samplePanel) samplePanel->refresh();
    }
    if (messageTicks > 0 && --messageTicks == 0) message.setText ({}, dontSendNotification);
    if (! eden::isFx)
    {
        const bool garden = proc.getParam ("engine") > 0.5f;
        if (garden != shownGarden)
        {
            shownGarden = garden;
            for (int pg = 1; pg < 3; ++pg) for (auto* c : pageComps[pg]) c->setAlpha (garden ? 1.0f : 0.4f);
            content.repaint();
        }
    }
    undoBtn.setEnabled (proc.canUndo());
    redoBtn.setEnabled (proc.canRedo());
    proc.collectGarbage();
}

void EdenEditor::showPage (int pg)
{
    page = std::clamp (pg, 0, 2);
    for (int i = 0; i < 3; ++i)
    {
        for (auto* c : pageComps[i]) c->setVisible (i == page);
        pageTabs[i]->setToggleState (i == page, dontSendNotification);
    }
    content.repaint();
}

void EdenEditor::doUndo (bool redo)
{
    const bool done = redo ? proc.redo() : proc.undo();
    if (! done) flash (redo ? "Nothing to redo" : "Nothing to undo");
    if (samplePanel) samplePanel->refresh();
    timerCallback();
}

bool EdenEditor::keyPressed (const KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (! mods.isCommandDown()) return false;
    const int c = k.getKeyCode();
    if ((c == 'Z' || c == 'z') && mods.isShiftDown()) { doUndo (true); return true; }
    if (c == 'Z' || c == 'z') { doUndo (false); return true; }
    if (c == 'Y' || c == 'y') { doUndo (true); return true; }
    return false;
}

// ------------------------------------------------------------ menus
void EdenEditor::showLogoMenu()
{
    PopupMenu m;
    m.addSectionHeader (eden::isFx ? "EDN FX" : "Eden");
    m.addItem (1, "Help tips on hover", true, help.getToggleState());
    m.addItem (2, "Open new windows at this size");
    m.addItem (3, "Reset window size");
    m.addItem (4, "Open the Eden folder (presets, settings)");
    Component::SafePointer<EdenEditor> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&logo),
                     [safe] (int r)
                     {
                         if (safe == nullptr) return;
                         auto& e = *safe;
                         if (r == 1) { e.help.setToggleState (! e.help.getToggleState(), dontSendNotification); e.setHelp (e.help.getToggleState()); }
                         else if (r == 2) { EdenSettings::setDefaultScale ((float) e.getWidth() / (float) W); e.flash ("New windows will open at this size"); }
                         else if (r == 3) e.setSize (W, H);
                         else if (r == 4) { EdenSettings::folder().createDirectory(); EdenSettings::folder().startAsProcess(); }
                     });
}

void EdenEditor::showPresetMenu()
{
    PopupMenu m;
    const auto& fp = EdenProcessor::factoryPresets();
    StringArray cats;
    for (auto& f : fp) cats.addIfNotAlreadyThere (f.category);
    for (auto& c : cats)
    {
        PopupMenu sub;
        for (int i = 0; i < (int) fp.size(); ++i)
            if (fp[(size_t) i].category == c) sub.addItem (1 + i, fp[(size_t) i].name, true, i == proc.factoryIndex);
        m.addSubMenu (c, sub);
    }
    const auto files = EdenSettings::presetsFolder().findChildFiles (File::findFiles, false, eden::isFx ? "*.ednfx" : "*.eden");
    PopupMenu user;
    for (int i = 0; i < files.size(); ++i) user.addItem (1000 + i, files[i].getFileNameWithoutExtension());
    if (files.isEmpty()) user.addItem (999, "(none yet: use Save)", false);
    m.addSeparator();
    m.addSubMenu ("Your presets", user);
    m.addItem (900, "Reset to defaults");
    Component::SafePointer<EdenEditor> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetBtn),
                     [safe, files] (int r)
                     {
                         if (safe == nullptr || r == 0) return;
                         auto& e = *safe;
                         if (r >= 1000 && r - 1000 < files.size()) e.proc.loadUserPreset (files[r - 1000]);
                         else if (r == 900) { e.proc.resetToDefaults(); e.proc.presetName = "Init"; e.proc.factoryIndex = -1; ++e.proc.stateVersion; }
                         else if (r >= 1 && r < 900) e.proc.applyFactoryPreset (r - 1);
                     });
}

void EdenEditor::stepPreset (int delta)
{
    const int n = (int) EdenProcessor::factoryPresets().size();
    const int cur = proc.factoryIndex < 0 ? (delta > 0 ? -1 : 0) : proc.factoryIndex;
    proc.applyFactoryPreset (((cur + delta) % n + n) % n);
}

void EdenEditor::askPresetName()
{
    auto* w = new AlertWindow ("Save preset", "Name your preset:", MessageBoxIconType::NoIcon);
    w->setLookAndFeel (&look);
    w->addTextEditor ("name", proc.presetName == "Init" ? String() : proc.presetName);
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    Component::SafePointer<EdenEditor> safe (this);
    w->enterModalState (true, ModalCallbackFunction::create ([safe, w] (int r)
                        {
                            const auto name = w->getTextEditorContents ("name");
                            w->setLookAndFeel (nullptr);
                            if (safe != nullptr && r == 1) safe->savePresetNamed (name);
                        }), true);
}

void EdenEditor::savePresetNamed (const String& name)
{
    flash (proc.saveUserPreset (name) ? "Saved " + name : "Couldn't save that name");
}
