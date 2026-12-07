#include "PluginEditor.h"
#include "Engine/Generator.h"
#include "Engine/DrumSynth.h"

namespace
{
    constexpr int editorW = 1120, editorH = 682;

    const juce::StringArray audioExtensions { ".wav", ".mp3", ".aif", ".aiff", ".flac", ".ogg" };

    bool isAudioFile (const juce::String& path)
    {
        for (auto& e : audioExtensions)
            if (path.endsWithIgnoreCase (e)) return true;
        return false;
    }

    void styleGroupLabel (juce::Label& l)
    {
        l.setFont (theme::font (11.0f, true));
        l.setColour (juce::Label::textColourId, theme::dim);
        l.setJustificationType (juce::Justification::bottomLeft);
        l.setBorderSize ({ 0, 2, 2, 0 });
    }

    void segmented (std::initializer_list<juce::TextButton*> buttons, int group)
    {
        const int n = (int) buttons.size();
        int i = 0;
        for (auto* b : buttons)
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (group);
            int edges = 0;
            if (i > 0) edges |= juce::Button::ConnectedOnLeft;
            if (i < n - 1) edges |= juce::Button::ConnectedOnRight;
            b->setConnectedEdges (edges);
            ++i;
        }
    }

    //==========================================================================
    class SettingsPanel : public juce::Component
    {
    public:
        explicit SettingsPanel (BeatFlipProcessor& p) : proc (p)
        {
            auto addRow = [this] (juce::Label& l, const juce::String& text, juce::Component& c)
            {
                l.setText (text, juce::dontSendNotification);
                l.setFont (theme::font (14.0f));
                addAndMakeVisible (l);
                addAndMakeVisible (c);
            };

            addRow (lengthL, "Length", length);
            length.addItemList ({ "16 bars", "32 bars", "64 bars" }, 1);
            length.setSelectedId (proc.params.totalBars == 16 ? 1 : (proc.params.totalBars == 64 ? 3 : 2), juce::dontSendNotification);
            length.onChange = [this] { const int v[] = { 16, 32, 64 }; proc.params.totalBars = v[length.getSelectedId() - 1]; };

            addRow (swingL, "Swing", swing);
            swing.addItem ("Kit default", 1);
            for (int s = 50; s <= 66; s += 2) swing.addItem (juce::String (s) + " %", s);
            swing.setSelectedId (proc.params.swing >= 50 ? proc.params.swing : 1, juce::dontSendNotification);
            swing.onChange = [this] { proc.params.swing = swing.getSelectedId() >= 50 ? swing.getSelectedId() : 0; };

            addRow (rangeL, "Tempo range", range);
            range.addItem ("60 - 120 BPM", 60);
            range.addItem ("70 - 140 BPM", 70);
            range.addItem ("80 - 160 BPM", 80);
            range.setSelectedId ((int) proc.getMinBpm(), juce::dontSendNotification);
            range.onChange = [this] { proc.setMinBpm (range.getSelectedId()); };

            for (auto* t : { &lowCut, &duck })
            {
                addAndMakeVisible (*t);
                t->setColour (juce::ToggleButton::textColourId, theme::text);
            }
            lowCut.setButtonText ("Cut sample lows under the drums");
            duck.setButtonText ("Duck sample under the kick");
            lowCut.setToggleState (proc.params.lowCut, juce::dontSendNotification);
            duck.setToggleState (proc.params.ducking, juce::dontSendNotification);
            lowCut.onClick = [this] { proc.params.lowCut = lowCut.getToggleState(); };
            duck.onClick = [this] { proc.params.ducking = duck.getToggleState(); };

            folderL.setText ("Render folder", juce::dontSendNotification);
            folderL.setFont (theme::font (14.0f));
            addAndMakeVisible (folderL);
            addAndMakeVisible (folder);
            folder.setButtonText (proc.getRenderFolder().getFullPathName());
            folder.setTooltip ("Where dragged and exported files are written");
            folder.onClick = [this]
            {
                chooser = std::make_unique<juce::FileChooser> ("Render folder", proc.getRenderFolder());
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                      [this] (const juce::FileChooser& fc)
                                      {
                                          if (fc.getResult() != juce::File())
                                          {
                                              proc.setRenderFolder (fc.getResult());
                                              folder.setButtonText (fc.getResult().getFullPathName());
                                          }
                                      });
            };

            note.setText ("Length, swing and the switches apply to the next Generate.", juce::dontSendNotification);
            note.setFont (theme::font (12.0f));
            note.setColour (juce::Label::textColourId, theme::dim);
            addAndMakeVisible (note);
            setSize (420, 290);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (16);
            auto row = [&] (juce::Label& l, juce::Component& c)
            {
                auto line = r.removeFromTop (30);
                l.setBounds (line.removeFromLeft (120));
                c.setBounds (line);
                r.removeFromTop (8);
            };
            row (lengthL, length);
            row (swingL, swing);
            row (rangeL, range);
            lowCut.setBounds (r.removeFromTop (26));
            duck.setBounds (r.removeFromTop (26));
            r.removeFromTop (8);
            row (folderL, folder);
            note.setBounds (r.removeFromTop (20));
        }

    private:
        BeatFlipProcessor& proc;
        juce::Label lengthL, swingL, rangeL, folderL, note;
        juce::ComboBox length, swing, range;
        juce::ToggleButton lowCut, duck;
        juce::TextButton folder;
        std::unique_ptr<juce::FileChooser> chooser;
    };
}

//==============================================================================
void IconButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    auto c = getToggleState() ? theme::accent2 : fill;
    if (! isEnabled()) c = c.withMultipliedAlpha (0.5f);
    if (down) c = c.darker (0.15f); else if (over) c = c.brighter (0.08f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (theme::outline);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);

    const auto cx = r.getCentreX(), cy = r.getCentreY();
    const float s = 6.0f;
    juce::Path p;
    switch (icon)
    {
        case Icon::play:    p.addTriangle (cx - s * 0.7f, cy - s, cx - s * 0.7f, cy + s, cx + s, cy); break;
        case Icon::stop:    p.addRectangle (cx - s * 0.8f, cy - s * 0.8f, s * 1.6f, s * 1.6f); break;
        case Icon::prev:    p.addTriangle (cx + s * 0.6f, cy - s, cx + s * 0.6f, cy + s, cx - s * 0.8f, cy); break;
        case Icon::next:    p.addTriangle (cx - s * 0.6f, cy - s, cx - s * 0.6f, cy + s, cx + s * 0.8f, cy); break;
        case Icon::toStart: p.addRectangle (cx - s, cy - s, 2.0f, s * 2); p.addTriangle (cx + s * 0.8f, cy - s, cx + s * 0.8f, cy + s, cx - s * 0.6f, cy); break;
        case Icon::toEnd:   p.addRectangle (cx + s - 2.0f, cy - s, 2.0f, s * 2); p.addTriangle (cx - s * 0.8f, cy - s, cx - s * 0.8f, cy + s, cx + s * 0.6f, cy); break;
    }
    g.setColour (fill == theme::accent ? theme::bg : theme::text);
    g.fillPath (p);
}

//==============================================================================
StemButton::StemButton (BeatFlipProcessor& p, bf::Stem s) : proc (p), stem (s)
{
    setTooltip (stem == bf::Stem::chopsMidi ? "Drag into FL Studio: MIDI for the Chops slices (C5 = chop 1)"
                                            : "Click to preview, drag into FL Studio to drop the audio");
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void StemButton::paint (juce::Graphics& g)
{
    const bool enabled = proc.getRender() != nullptr;
    const bool selected = enabled && stem != bf::Stem::chopsMidi && proc.getPreviewStem() == stem;
    auto r = getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (isMouseOver() && enabled ? theme::panel2.brighter (0.08f) : theme::panel2);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (selected ? theme::accent2 : theme::outline);
    g.drawRoundedRectangle (r, 6.0f, selected ? 1.6f : 1.0f);

    auto icon = r.removeFromLeft (r.getHeight()).reduced (7.0f);
    g.setColour (enabled ? theme::accent : theme::outline);
    g.fillRoundedRectangle (icon, 4.0f);
    juce::Path arrow;
    const auto ic = icon.reduced (icon.getWidth() * 0.28f);
    arrow.startNewSubPath (ic.getX(), ic.getBottom());
    arrow.lineTo (ic.getRight(), ic.getY());
    arrow.startNewSubPath (ic.getX() + ic.getWidth() * 0.35f, ic.getY());
    arrow.lineTo (ic.getRight(), ic.getY());
    arrow.lineTo (ic.getRight(), ic.getY() + ic.getHeight() * 0.65f);
    g.setColour (enabled ? theme::bg : theme::dim);
    g.strokePath (arrow, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour (enabled ? theme::text : theme::dim);
    g.setFont (theme::font (14.0f));
    g.drawText (bf::stemLabel (stem), r.reduced (4, 0), juce::Justification::centredLeft);
}

void StemButton::mouseDown (const juce::MouseEvent&) { dragging = false; }

void StemButton::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || proc.getRender() == nullptr)
        return;
    dragging = true;
    const auto file = proc.getStemFile (stem);
    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void StemButton::mouseUp (const juce::MouseEvent&)
{
    if (! dragging && proc.getRender() != nullptr && stem != bf::Stem::chopsMidi)
        proc.setPreviewStem (stem);
    dragging = false;
}

//==============================================================================
void Logo::paint (juce::Graphics& g)
{
    auto f = juce::Font (juce::FontOptions (34.0f, juce::Font::bold | juce::Font::italic)).withExtraKerningFactor (0.04f);
    g.setFont (f);
    auto r = getLocalBounds();
    g.setColour (theme::accent2);
    g.drawText ("BEATFLIP", r.translated (3, 2), juce::Justification::centredLeft);
    g.setColour (theme::accent);
    g.drawText ("BEATFLIP", r, juce::Justification::centredLeft);
}

void InfoBox::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (theme::panel);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (theme::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);

    juce::String title, sub;
    if (auto rnd = proc.getRender())
    {
        const auto* e = proc.getCurrentEntry();
        title = rnd->sampleName + (e != nullptr ? "  #" + juce::String (e->number) : juce::String());
        juce::String structure;
        for (auto& s : rnd->sections) structure << juce::String::charToString ((juce::juce_wchar) s.letter);
        sub = juce::String (rnd->numBars) + " bars  -  " + juce::String (rnd->bpm, 1) + " BPM  -  "
            + (rnd->params.drums == bf::DrumsMode::none ? juce::String ("no drums")
                                                        : "kit " + juce::String (rnd->kit).paddedLeft ('0', 2) + " " + bf::DrumKit::kitName (rnd->kit))
            + "  -  " + structure + "  -  " + juce::String ((int) rnd->chopList.size()) + " chops";
    }
    else if (auto a = proc.getAnalysis())
    {
        title = a->file.getFileName();
        sub = "Detected " + juce::String (a->bpm, 1) + " BPM  -  " + juce::String (a->numBars()) + " bars  -  press Generate";
    }
    else
    {
        title = "No sample loaded";
        sub = "Load or drop a sample (wav, mp3, aiff, flac, ogg)";
    }

    auto inner = getLocalBounds().reduced (12, 6);
    g.setColour (theme::text);
    g.setFont (theme::font (14.5f, true));
    g.drawText (title, inner.removeFromTop (inner.getHeight() / 2), juce::Justification::bottomLeft, true);
    g.setColour (theme::dim);
    g.setFont (theme::font (12.5f));
    g.drawText (sub, inner, juce::Justification::topLeft, true);
}

//==============================================================================
BeatFlipEditor::BeatFlipEditor (BeatFlipProcessor& p)
    : AudioProcessorEditor (p), proc (p), info (p),
      stemBeat (p, bf::Stem::beat), stemNoDrums (p, bf::Stem::noDrums),
      stemChops (p, bf::Stem::chops), stemMidi (p, bf::Stem::chopsMidi),
      historyPanel (p)
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);

    addAndMakeVisible (logo);
    for (auto* b : { &modeBeat, &modeChops }) addAndMakeVisible (*b);
    segmented ({ &modeBeat, &modeChops }, 1);
    modeBeat.setTooltip ("Straight loops of the sample");
    modeChops.setTooltip ("Re-arranged chops (MPC style)");
    modeBeat.onClick = [this] { proc.params.mode = bf::Mode::beat; };
    modeChops.onClick = [this] { proc.params.mode = bf::Mode::chops; };

    addAndMakeVisible (info);
    addAndMakeVisible (settingsBtn);
    addAndMakeVisible (libraryBtn);
    settingsBtn.onClick = [this] { showSettings(); };
    libraryBtn.setTooltip ("Open the folder with rendered files");
    libraryBtn.onClick = [this]
    {
        auto f = proc.getRenderFolder();
        f.createDirectory();
        f.startAsProcess();
    };

    // transport
    for (auto* b : { &toStart, &prevBtn, &playBtn, &nextBtn, &toEnd }) addAndMakeVisible (*b);
    playBtn.fill = theme::accent;
    toStart.setTooltip ("To start");
    prevBtn.setTooltip ("Previous section");
    playBtn.setTooltip ("Play / Stop  (Space)");
    nextBtn.setTooltip ("Next section");
    toEnd.setTooltip ("Last section");
    toStart.onClick = [this] { proc.seekToSample (0); };
    prevBtn.onClick = [this] { jumpSection (-1); };
    nextBtn.onClick = [this] { jumpSection (1); };
    toEnd.onClick = [this] { jumpSection (100); };
    playBtn.onClick = [this] { proc.togglePlay(); };

    addAndMakeVisible (loopBtn);
    loopBtn.setClickingTogglesState (true);
    loopBtn.setToggleState (proc.getLoop(), juce::dontSendNotification);
    loopBtn.onClick = [this] { proc.setLoop (loopBtn.getToggleState()); };

    addAndMakeVisible (outLabel);
    outLabel.setFont (theme::font (14.0f));
    outLabel.setColour (juce::Label::textColourId, theme::dim);
    addAndMakeVisible (outSlider);
    outSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    outSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    outSlider.setRange (-36.0, 6.0, 0.1);
    outSlider.setDoubleClickReturnValue (true, 0.0);
    outSlider.setValue (proc.getOutputGainDb(), juce::dontSendNotification);
    outSlider.onValueChange = [this]
    {
        proc.setOutputGainDb ((float) outSlider.getValue());
        outDb.setText (juce::String (outSlider.getValue(), 1) + " dB", juce::dontSendNotification);
    };
    addAndMakeVisible (outDb);
    outDb.setFont (theme::font (13.0f));
    outDb.setJustificationType (juce::Justification::centred);
    outDb.setColour (juce::Label::outlineColourId, theme::outline);
    outDb.setText (juce::String (proc.getOutputGainDb(), 1) + " dB", juce::dontSendNotification);

    // sample panel
    addAndMakeVisible (sampleLabel);
    sampleLabel.setFont (theme::font (14.0f));
    sampleLabel.setColour (juce::Label::textColourId, theme::dim);
    addAndMakeVisible (loadBtn);
    loadBtn.onClick = [this] { chooseSample(); };
    addAndMakeVisible (fileLabel);
    fileLabel.setFont (theme::font (14.0f));
    fileLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (generateBtn);
    generateBtn.setColour (juce::TextButton::buttonColourId, theme::accent);
    generateBtn.setColour (juce::TextButton::textColourOffId, theme::bg);
    generateBtn.setTooltip ("Make a new beat from the sample");
    generateBtn.onClick = [this] { proc.generateNew(); };

    for (auto* l : { &drumsLabel, &bpmLabel, &loopLabel, &varLabel, &secLabel, &outputLabel })
    {
        styleGroupLabel (*l);
        addAndMakeVisible (*l);
    }

    for (auto* b : { &drumsKit, &drumsBreak, &drumsOff }) addAndMakeVisible (*b);
    segmented ({ &drumsKit, &drumsBreak, &drumsOff }, 2);
    drumsKit.setTooltip ("Programmed drums with the selected kit");
    drumsBreak.setTooltip ("Busier breakbeat-style drums");
    drumsOff.setTooltip ("No drums, sample only");
    drumsKit.onClick = [this] { proc.params.drums = bf::DrumsMode::kit; kitBox.setEnabled (true); };
    drumsBreak.onClick = [this] { proc.params.drums = bf::DrumsMode::breakbeat; kitBox.setEnabled (true); };
    drumsOff.onClick = [this] { proc.params.drums = bf::DrumsMode::none; kitBox.setEnabled (false); };

    addAndMakeVisible (kitBox);
    kitBox.addItem ("Rnd", 1);
    for (int k = 1; k <= bf::DrumKit::numKits(); ++k)
        kitBox.addItem (juce::String (k).paddedLeft ('0', 2) + " " + bf::DrumKit::kitName (k), k + 1);
    kitBox.setTooltip ("Drum kit");
    kitBox.onChange = [this] { proc.params.kit = kitBox.getSelectedId() - 1; };

    addAndMakeVisible (bpmBox);
    bpmBox.addItem ("Auto", 1);
    for (int b = 60; b <= 140; ++b) bpmBox.addItem (juce::String (b), b);
    bpmBox.setTooltip ("Auto keeps the sample's own tempo; a number varispeeds it (pitch follows)");
    bpmBox.onChange = [this] { const int id = bpmBox.getSelectedId(); proc.params.bpm = id >= 60 ? id : 0; };

    addAndMakeVisible (loopBox);
    loopBox.addItem ("Auto", 1);
    loopBox.addItem ("1 bar", 2);
    loopBox.addItem ("2 bars", 3);
    loopBox.addItem ("4 bars", 5);
    loopBox.setTooltip ("Length of the sample loop in each section");
    loopBox.onChange = [this] { const int id = loopBox.getSelectedId(); proc.params.loopBars = id == 1 ? 0 : id - 1; };

    addAndMakeVisible (varBox);
    varBox.addItem ("None", 1);
    varBox.addItem ("4th bar", 4);
    varBox.addItem ("8th bar", 8);
    varBox.setTooltip ("Add stutters, drops and drum fills every Nth bar");
    varBox.onChange = [this] { const int id = varBox.getSelectedId(); proc.params.variation = id == 1 ? 0 : id; };

    addAndMakeVisible (secBox);
    secBox.addItemList (bf::structureNames(), 1);
    secBox.setTooltip ("Arrangement of the sections");
    secBox.onChange = [this] { proc.params.structure = secBox.getSelectedId() - 1; };

    for (auto* b : { &stereoBtn, &monoBtn }) addAndMakeVisible (*b);
    segmented ({ &stereoBtn, &monoBtn }, 3);
    stereoBtn.onClick = [this] { proc.params.stereo = true; };
    monoBtn.onClick = [this] { proc.params.stereo = false; };

    addAndMakeVisible (waveform);
    addAndMakeVisible (overview);
    waveform.onSeek = [this] (double pos) { proc.seekToSample (pos); };
    overview.setTooltip ("The whole sample: coloured parts are the chops in use");

    for (auto* s : { &stemBeat, &stemNoDrums, &stemChops, &stemMidi }) addAndMakeVisible (*s);
    addAndMakeVisible (exportBtn);
    exportBtn.setTooltip ("Save all four files to a folder");
    exportBtn.onClick = [this] { exportAll(); };

    addAndMakeVisible (statusLabel);
    statusLabel.setFont (theme::font (13.0f));

    addAndMakeVisible (historyPanel);

    syncControlsFromParams();
    proc.addChangeListener (this);
    refreshFromProcessor();
    setSize (editorW, editorH);
    startTimerHz (30);

   #if BEATFLIP_DEV_HOOKS
    // Development only: BEATFLIP_DEV_SAMPLE=<file> BEATFLIP_DEV_SNAPSHOT=<png> loads, generates and saves a screenshot.
    const auto devSample = juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_SAMPLE", {});
    if (devSample.isNotEmpty())
    {
        proc.loadSample (juce::File (devSample));
        devTicks = 0;
    }
   #endif
}

BeatFlipEditor::~BeatFlipEditor()
{
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void BeatFlipEditor::syncControlsFromParams()
{
    const auto& p = proc.params;
    (p.mode == bf::Mode::chops ? modeChops : modeBeat).setToggleState (true, juce::dontSendNotification);
    (p.drums == bf::DrumsMode::none ? drumsOff : (p.drums == bf::DrumsMode::breakbeat ? drumsBreak : drumsKit))
        .setToggleState (true, juce::dontSendNotification);
    kitBox.setEnabled (p.drums != bf::DrumsMode::none);
    kitBox.setSelectedId (juce::jlimit (0, bf::DrumKit::numKits(), p.kit) + 1, juce::dontSendNotification);
    bpmBox.setSelectedId (p.bpm >= 60 && p.bpm <= 140 ? p.bpm : 1, juce::dontSendNotification);
    loopBox.setSelectedId (p.loopBars == 1 || p.loopBars == 2 || p.loopBars == 4 ? p.loopBars + 1 : 1, juce::dontSendNotification);
    varBox.setSelectedId (p.variation == 4 || p.variation == 8 ? p.variation : 1, juce::dontSendNotification);
    secBox.setSelectedId (juce::jlimit (0, bf::structureNames().size() - 1, p.structure) + 1, juce::dontSendNotification);
    (p.stereo ? stereoBtn : monoBtn).setToggleState (true, juce::dontSendNotification);
}

void BeatFlipEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshFromProcessor();
}

void BeatFlipEditor::refreshFromProcessor()
{
    const auto busy = proc.getBusy();
    auto a = proc.getAnalysis();
    auto r = proc.getRender();

    waveform.setSource (a);
    waveform.setRender (r, proc.getPreviewStem());
    overview.setSource (a);
    overview.setRender (r, proc.getPreviewStem());
    waveform.setBusyText (busy == BeatFlipProcessor::Busy::idle ? juce::String() : proc.getStatus());

    fileLabel.setText (a != nullptr ? a->file.getFileName() : juce::String ("none"), juce::dontSendNotification);
    fileLabel.setColour (juce::Label::textColourId, a != nullptr ? theme::text : theme::dim);

    generateBtn.setEnabled (a != nullptr && busy == BeatFlipProcessor::Busy::idle);
    generateBtn.setButtonText (busy == BeatFlipProcessor::Busy::generating ? "Generating..." : "Generate");
    loadBtn.setEnabled (busy != BeatFlipProcessor::Busy::loading);
    exportBtn.setEnabled (r != nullptr);

    if (proc.getError().isNotEmpty())
    {
        statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xffff7a7a));
        statusLabel.setText (proc.getError(), juce::dontSendNotification);
    }
    else if (busy != BeatFlipProcessor::Busy::idle)
    {
        statusLabel.setColour (juce::Label::textColourId, theme::dim);
        statusLabel.setText (proc.getStatus(), juce::dontSendNotification);
    }
    else
    {
        statusLabel.setColour (juce::Label::textColourId, theme::dim);
        statusLabel.setText (r != nullptr ? "Drag Beat / No drums / Chops / Chops MIDI into FL Studio (playlist or channel rack). Space = play/stop."
                                          : (a != nullptr ? "Sample ready. Press Generate." : "Load a sample to start."),
                             juce::dontSendNotification);
    }

    for (auto* s : { &stemBeat, &stemNoDrums, &stemChops, &stemMidi }) s->repaint();
    info.repaint();
}

void BeatFlipEditor::timerCallback()
{
   #if BEATFLIP_DEV_HOOKS
    const auto snap = juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_SNAPSHOT", {});
    if (snap.isNotEmpty() && devTicks >= 0 && proc.getBusy() == BeatFlipProcessor::Busy::idle)
    {
        if (proc.getAnalysis() != nullptr && proc.getRender() == nullptr && devTicks == 0)
        {
            const auto stem = juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_STEM", "0").getIntValue();
            if (juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_MODE", {}) == "chops") proc.params.mode = bf::Mode::chops;
            proc.generateNew();
            proc.setPreviewStem ((bf::Stem) stem);
            devTicks = 1;
        }
        else if (proc.getRender() != nullptr && ++devTicks > 25)
        {
            auto img = createComponentSnapshot (getLocalBounds(), true, 2.0f);
            juce::File f (snap);
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (img, out);
            out.flush();
            std::exit (0);
        }
    }
   #endif

    const double pos = proc.getPlayPosition();
    waveform.setPlayhead (pos);
    overview.setPlayhead (pos);
    playBtn.setIcon (proc.isPlaying() ? IconButton::Icon::stop : IconButton::Icon::play);
}

void BeatFlipEditor::jumpSection (int direction)
{
    auto r = proc.getRender();
    if (r == nullptr || r->sections.empty() || proc.getPreviewStem() == bf::Stem::chops)
        return;
    const double pos = proc.getPlayPosition(), spBar = r->samplesPerBar();
    int current = 0;
    for (int i = 0; i < (int) r->sections.size(); ++i)
        if (pos >= r->sections[(size_t) i].startBar * spBar - 1) current = i;
    const int target = juce::jlimit (0, (int) r->sections.size() - 1, current + direction);
    proc.seekToSample (r->sections[(size_t) target].startBar * spBar);
}

void BeatFlipEditor::chooseSample()
{
    auto start = proc.getAnalysis() != nullptr ? proc.getAnalysis()->file.getParentDirectory()
                                               : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Load sample", start, "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (fc.getResult().existsAsFile())
                                  proc.loadSample (fc.getResult());
                          });
}

void BeatFlipEditor::exportAll()
{
    chooser = std::make_unique<juce::FileChooser> ("Export to folder", proc.getRenderFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto dir = fc.getResult();
                              if (dir == juce::File()) return;
                              const bool ok = proc.exportAll (dir);
                              statusLabel.setText (ok ? "Exported to " + dir.getFullPathName() : "Export failed: " + dir.getFullPathName(),
                                                   juce::dontSendNotification);
                          });
}

void BeatFlipEditor::showSettings()
{
    auto panel = std::make_unique<SettingsPanel> (proc);
    juce::CallOutBox::launchAsynchronously (std::move (panel), settingsBtn.getScreenBounds(), nullptr);
}

bool BeatFlipEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        proc.togglePlay();
        return true;
    }
    return false;
}

bool BeatFlipEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && isAudioFile (files[0]);
}

void BeatFlipEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    repaint();
    if (files.size() > 0 && isAudioFile (files[0]))
        proc.loadSample (juce::File (files[0]));
}

//==============================================================================
void BeatFlipEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg);
    g.setColour (theme::panel);
    g.fillRoundedRectangle (samplePanel.toFloat(), 8.0f);
    g.setColour (theme::outline);
    g.drawRoundedRectangle (samplePanel.toFloat().reduced (0.5f), 8.0f, 1.0f);

    if (dropHover)
    {
        g.setColour (theme::accent2.withAlpha (0.12f));
        g.fillRect (getLocalBounds());
        g.setColour (theme::accent2);
        g.drawRect (getLocalBounds(), 3);
    }
}

void BeatFlipEditor::resized()
{
    const int pad = 16;
    const int rightW = 300;
    auto all = getLocalBounds().reduced (pad);
    auto right = all.removeFromRight (rightW);
    all.removeFromRight (pad);
    auto left = all;

    // header
    auto header = left.removeFromTop (46);
    logo.setBounds (header.removeFromLeft (196));
    header.removeFromLeft (14);
    auto modes = header.removeFromLeft (180).withSizeKeepingCentre (180, 36);
    modeBeat.setBounds (modes.removeFromLeft (90));
    modeChops.setBounds (modes);
    header.removeFromLeft (14);
    info.setBounds (header);

    auto rheader = right.removeFromTop (46).withSizeKeepingCentre (rightW, 36);
    settingsBtn.setBounds (rheader.removeFromLeft (rightW / 2 - 5));
    rheader.removeFromLeft (10);
    libraryBtn.setBounds (rheader);
    right.removeFromTop (14);
    historyPanel.setBounds (right);

    left.removeFromTop (14);

    // transport
    auto tr = left.removeFromTop (34);
    for (auto* b : { &toStart, &prevBtn })
    {
        b->setBounds (tr.removeFromLeft (40));
        tr.removeFromLeft (6);
    }
    playBtn.setBounds (tr.removeFromLeft (64));
    tr.removeFromLeft (6);
    for (auto* b : { &nextBtn, &toEnd })
    {
        b->setBounds (tr.removeFromLeft (40));
        tr.removeFromLeft (6);
    }
    tr.removeFromLeft (8);
    loopBtn.setBounds (tr.removeFromLeft (68));
    outDb.setBounds (tr.removeFromRight (74).reduced (0, 3));
    tr.removeFromRight (8);
    outSlider.setBounds (tr.removeFromRight (170));
    outLabel.setBounds (tr.removeFromRight (40));

    left.removeFromTop (12);

    // sample panel
    samplePanel = left.removeFromTop (124);
    auto sp = samplePanel.reduced (12, 12);
    auto row1 = sp.removeFromTop (38);
    sampleLabel.setBounds (row1.removeFromLeft (62));
    loadBtn.setBounds (row1.removeFromLeft (128));
    generateBtn.setBounds (row1.removeFromRight (200));
    row1.removeFromLeft (12);
    fileLabel.setBounds (row1.reduced (0, 0).withTrimmedRight (12));
    sp.removeFromTop (8);

    auto labels = sp.removeFromTop (20);
    auto ctrls = sp.removeFromTop (34);
    auto group = [&] (juce::Label& l, int w)
    {
        l.setBounds (labels.removeFromLeft (w));
        labels.removeFromLeft (10);
        auto c = ctrls.removeFromLeft (w);
        ctrls.removeFromLeft (10);
        return c;
    };

    auto drums = group (drumsLabel, 232);
    drumsKit.setBounds (drums.removeFromLeft (44));
    drumsBreak.setBounds (drums.removeFromLeft (52));
    drumsOff.setBounds (drums.removeFromLeft (40));
    drums.removeFromLeft (6);
    kitBox.setBounds (drums);
    bpmBox.setBounds (group (bpmLabel, 84));
    loopBox.setBounds (group (loopLabel, 92));
    varBox.setBounds (group (varLabel, 100));
    secBox.setBounds (group (secLabel, 92));
    auto out = group (outputLabel, ctrls.getWidth());
    stereoBtn.setBounds (out.removeFromLeft (out.getWidth() / 2));
    monoBtn.setBounds (out);

    left.removeFromTop (12);

    // bottom rows
    statusLabel.setBounds (left.removeFromBottom (22));
    left.removeFromBottom (8);
    auto stems = left.removeFromBottom (40);
    exportBtn.setBounds (stems.removeFromRight (120));
    stems.removeFromRight (10);
    const int sw = (stems.getWidth() - 30) / 4;
    for (auto* s : { &stemBeat, &stemNoDrums, &stemChops, &stemMidi })
    {
        s->setBounds (stems.removeFromLeft (sw));
        stems.removeFromLeft (10);
    }
    left.removeFromBottom (12);
    overview.setBounds (left.removeFromBottom (30));
    left.removeFromBottom (8);
    waveform.setBounds (left);
}
