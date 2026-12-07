#include <iostream>
#include "PluginEditor.h"
#include "Engine/Generator.h"
#include "Engine/DrumSynth.h"
#include "Engine/Separator.h"

namespace
{
    constexpr int editorW = 1320, editorH = 808;

    const juce::StringArray audioExtensions { ".wav", ".mp3", ".aif", ".aiff", ".flac", ".ogg" };

    bool isAudioFile (const juce::String& path)
    {
        for (auto& e : audioExtensions)
            if (path.endsWithIgnoreCase (e)) return true;
        return false;
    }

    void styleGroupLabel (juce::Label& l)
    {
        l.setFont (theme::mono (10.5f, true));
        l.setColour (juce::Label::textColourId, theme::dim);
        l.setJustificationType (juce::Justification::bottomLeft);
        l.setBorderSize ({ 0, 1, 3, 0 });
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

    juce::String seedText (juce::uint32 s) { return juce::String::toHexString ((int) (s & 0xffff)).paddedLeft ('0', 4).toUpperCase(); }

    //==========================================================================
    class SettingsPanel : public juce::Component
    {
    public:
        explicit SettingsPanel (BeatFlipProcessor& p) : proc (p)
        {
            auto addRow = [this] (juce::Label& l, const juce::String& text, juce::Component& c)
            {
                l.setText (text, juce::dontSendNotification);
                l.setFont (theme::mono (12.5f));
                addAndMakeVisible (l);
                addAndMakeVisible (c);
            };

            addRow (swingL, "SWING", swing);
            swing.addItem ("Groove default", 1);
            for (int s = 50; s <= 66; s += 2) swing.addItem (juce::String (s) + " %", s);
            swing.setSelectedId (proc.params.swing >= 50 ? proc.params.swing : 1, juce::dontSendNotification);
            swing.onChange = [this] { proc.params.swing = swing.getSelectedId() >= 50 ? swing.getSelectedId() : 0; };

            addRow (rangeL, "TEMPO RANGE", range);
            range.addItem ("60 - 120 BPM", 60);
            range.addItem ("70 - 140 BPM", 70);
            range.addItem ("80 - 160 BPM", 80);
            range.setSelectedId ((int) proc.getMinBpm(), juce::dontSendNotification);
            range.onChange = [this] { proc.setMinBpm (range.getSelectedId()); };

            for (auto* t : { &lowCut, &duck, &autoSep }) addAndMakeVisible (*t);
            autoSep.setButtonText ("Separate AI stems automatically");
            autoSep.setToggleState (proc.getAutoSeparate(), juce::dontSendNotification);
            autoSep.onClick = [this] { proc.setAutoSeparate (autoSep.getToggleState()); };
            lowCut.setButtonText ("Cut sample lows under the drums");
            duck.setButtonText ("Duck sample under the kick");
            lowCut.setToggleState (proc.params.lowCut, juce::dontSendNotification);
            duck.setToggleState (proc.params.ducking, juce::dontSendNotification);
            lowCut.onClick = [this] { proc.params.lowCut = lowCut.getToggleState(); };
            duck.onClick = [this] { proc.params.ducking = duck.getToggleState(); };

            folderL.setText ("RENDER FOLDER", juce::dontSendNotification);
            folderL.setFont (theme::mono (12.5f));
            addAndMakeVisible (folderL);
            addAndMakeVisible (folder);
            folder.setButtonText (proc.getRenderFolder().getFileName());
            folder.setTooltip (proc.getRenderFolder().getFullPathName());
            folder.onClick = [this]
            {
                chooser = std::make_unique<juce::FileChooser> ("Render folder", proc.getRenderFolder());
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                      [this] (const juce::FileChooser& fc)
                                      {
                                          if (fc.getResult() != juce::File())
                                          {
                                              proc.setRenderFolder (fc.getResult());
                                              folder.setButtonText (fc.getResult().getFileName());
                                              folder.setTooltip (fc.getResult().getFullPathName());
                                          }
                                      });
            };

            note.setText ("Applies to the next generation (or instantly with LIVE on).", juce::dontSendNotification);
            note.setFont (theme::mono (11.0f));
            note.setColour (juce::Label::textColourId, theme::dim);
            addAndMakeVisible (note);
            setSize (440, 274);
        }

        void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (16);
            auto row = [&] (juce::Label& l, juce::Component& c)
            {
                auto line = r.removeFromTop (30);
                l.setBounds (line.removeFromLeft (130));
                c.setBounds (line);
                r.removeFromTop (8);
            };
            row (swingL, swing);
            row (rangeL, range);
            lowCut.setBounds (r.removeFromTop (26));
            duck.setBounds (r.removeFromTop (26));
            autoSep.setBounds (r.removeFromTop (26));
            r.removeFromTop (8);
            row (folderL, folder);
            note.setBounds (r.removeFromTop (20));
        }

    private:
        BeatFlipProcessor& proc;
        juce::Label swingL, rangeL, folderL, note;
        juce::ComboBox swing, range;
        juce::ToggleButton lowCut, duck, autoSep;
        juce::TextButton folder;
        std::unique_ptr<juce::FileChooser> chooser;
    };
}

//==============================================================================
void IconButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    auto c = primary ? theme::accent : theme::panel2;
    if (! isEnabled()) c = c.withMultipliedAlpha (0.5f);
    if (down) c = c.darker (0.2f); else if (over) c = c.brighter (0.1f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (primary ? c : theme::outline.brighter (0.15f));
    g.drawRoundedRectangle (r, 3.0f, 1.0f);

    const auto cx = r.getCentreX(), cy = r.getCentreY();
    const float s = 5.5f;
    juce::Path p;
    switch (icon)
    {
        case Icon::play:    p.addTriangle (cx - s * 0.7f, cy - s, cx - s * 0.7f, cy + s, cx + s, cy); break;
        case Icon::stop:    p.addRectangle (cx - s * 0.8f, cy - s * 0.8f, s * 1.6f, s * 1.6f); break;
        case Icon::prev:    p.addTriangle (cx + s * 0.6f, cy - s, cx + s * 0.6f, cy + s, cx - s * 0.8f, cy); break;
        case Icon::next:    p.addTriangle (cx - s * 0.6f, cy - s, cx - s * 0.6f, cy + s, cx + s * 0.8f, cy); break;
        case Icon::toStart: p.addRectangle (cx - s, cy - s, 2.0f, s * 2); p.addTriangle (cx + s * 0.8f, cy - s, cx + s * 0.8f, cy + s, cx - s * 0.6f, cy); break;
        case Icon::toEnd:   p.addRectangle (cx + s - 2.0f, cy - s, 2.0f, s * 2); p.addTriangle (cx - s * 0.8f, cy - s, cx - s * 0.8f, cy + s, cx + s * 0.6f, cy); break;
        case Icon::heart:
        {
            const float h = s * 1.1f;
            p.startNewSubPath (cx, cy + h);
            p.cubicTo (cx - h * 2.0f, cy - h * 0.2f, cx - h * 0.9f, cy - h * 1.6f, cx, cy - h * 0.55f);
            p.cubicTo (cx + h * 0.9f, cy - h * 1.6f, cx + h * 2.0f, cy - h * 0.2f, cx, cy + h);
            p.closeSubPath();
            g.setColour (filled ? theme::accent2 : theme::text);
            if (filled) g.fillPath (p);
            else g.strokePath (p, juce::PathStrokeType (1.6f));
            return;
        }
        case Icon::cross:
        {
            const float c = s * 0.85f;
            p.startNewSubPath (cx - c, cy - c); p.lineTo (cx + c, cy + c);
            p.startNewSubPath (cx + c, cy - c); p.lineTo (cx - c, cy + c);
            g.setColour (theme::text);
            g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
            return;
        }
    }
    g.setColour (primary ? theme::bg : theme::text);
    g.fillPath (p);
}

//==============================================================================
StemButton::StemButton (BeatFlipProcessor& p, bf::Stem s) : proc (p), stem (s)
{
    if (stem == bf::Stem::chopsMidi)      setTooltip ("Drag: MIDI for the Chops slices (C5 = chop 1)");
    else if (stem == bf::Stem::drumsMidi) setTooltip ("Drag: drum MIDI (GM: kick 36, snare 38, closed hat 42, open hat 46)");
    else                                  setTooltip ("Click: preview  //  Drag: drop the WAV into FL Studio");
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void StemButton::paint (juce::Graphics& g)
{
    const bool enabled = proc.getRender() != nullptr;
    const bool midi = bf::isMidi (stem);
    const bool selected = enabled && ! midi && proc.getPreviewStem() == stem;
    auto r = getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (isMouseOver() && enabled ? theme::panel2.brighter (0.1f) : theme::panel2);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (selected ? theme::accent : theme::outline.brighter (0.15f));
    g.drawRoundedRectangle (r, 3.0f, selected ? 1.6f : 1.0f);

    auto icon = r.removeFromLeft (r.getHeight()).reduced (8.0f);
    const auto ic = midi ? theme::accent2 : theme::accent;
    g.setColour (enabled ? ic : theme::outline);
    g.fillRect (icon);
    juce::Path arrow;
    const auto a = icon.reduced (icon.getWidth() * 0.26f);
    arrow.startNewSubPath (a.getX(), a.getBottom());
    arrow.lineTo (a.getRight(), a.getY());
    arrow.startNewSubPath (a.getX() + a.getWidth() * 0.35f, a.getY());
    arrow.lineTo (a.getRight(), a.getY());
    arrow.lineTo (a.getRight(), a.getY() + a.getHeight() * 0.65f);
    g.setColour (enabled ? theme::bg : theme::dim);
    g.strokePath (arrow, juce::PathStrokeType (1.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));

    g.setColour (enabled ? theme::text : theme::dim);
    g.setFont (theme::mono (12.0f, true));
    g.drawText (bf::stemLabel (stem).toUpperCase(), r.reduced (2, 0), juce::Justification::centredLeft);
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
    if (! dragging && proc.getRender() != nullptr && ! bf::isMidi (stem))
        proc.setPreviewStem (stem);
    dragging = false;
}

//==============================================================================
void StemsBadge::paint (juce::Graphics& g)
{
    using S = BeatFlipProcessor::StemState;
    const auto st = proc.getStemState();
    const bool hasSample = proc.getAnalysis() != nullptr;
    auto r = getLocalBounds().toFloat().reduced (0.5f);

    const bool ready = st == S::ready;
    const bool working = st == S::separating || st == S::downloading || st == S::loadingCache;
    auto base = ready ? theme::accent.withAlpha (0.14f) : theme::panel2;
    if (isMouseOver() && hasSample) base = base.brighter (0.08f);
    g.setColour (base);
    g.fillRoundedRectangle (r, 3.0f);

    if (working && st != S::loadingCache)
    {
        g.setColour (theme::accent2.withAlpha (0.35f));
        g.fillRoundedRectangle (r.withWidth (r.getWidth() * juce::jlimit (0.0f, 1.0f, proc.getStemProgress())), 3.0f);
    }
    g.setColour (ready ? theme::accent : (st == S::failed ? theme::accent2 : theme::outline.brighter (0.15f)));
    g.drawRoundedRectangle (r, 3.0f, 1.0f);

    juce::String text;
    switch (st)
    {
        case S::ready:        text = "AI STEMS ON"; break;
        case S::separating:   text = "SPLIT " + juce::String (juce::roundToInt (proc.getStemProgress() * 100)) + "%"; break;
        case S::downloading:  text = "MODEL " + juce::String (juce::roundToInt (proc.getStemProgress() * 100)) + "%"; break;
        case S::loadingCache: text = "AI STEMS ..."; break;
        case S::noModel:      text = "GET AI MODEL"; break;
        case S::failed:       text = "AI STEMS: RETRY"; break;
        case S::off:
        default:              text = hasSample ? "SPLIT STEMS" : "AI STEMS"; break;
    }
    g.setFont (theme::mono (11.5f, true));
    g.setColour (ready ? theme::accent : (hasSample ? theme::text : theme::dim));
    auto tr = getLocalBounds().reduced (8, 0);
    // status dot
    auto dot = tr.removeFromLeft (8).toFloat().withSizeKeepingCentre (7.0f, 7.0f);
    g.setColour (ready ? theme::accent : (working ? theme::accent2 : theme::outline.brighter (0.3f)));
    g.fillEllipse (dot);
    tr.removeFromLeft (6);
    g.setColour (ready ? theme::accent : (hasSample ? theme::text : theme::dim));
    g.drawText (text, tr, juce::Justification::centredLeft, true);
}

void StemsBadge::mouseUp (const juce::MouseEvent& e)
{
    using S = BeatFlipProcessor::StemState;
    if (! getLocalBounds().contains (e.getPosition()) || proc.getAnalysis() == nullptr) return;
    switch (proc.getStemState())
    {
        case S::separating:
        case S::downloading:
            proc.cancelSeparation();
            break;
        case S::noModel:
        {
            auto* proc_ = &proc;
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "AI stem separation",
                "BeatFlip separates the sample into drums, bass, melody and vocals with Demucs v4 (MIT licence, runs offline on the CPU).\n\n"
                "The model (84 MB) is not installed. Download it now from huggingface.co?\n\n"
                "It is saved to:\n" + bf::separator::userModelFile().getParentDirectory().getFullPathName(),
                "Download", "Cancel", nullptr,
                juce::ModalCallbackFunction::create ([proc_] (int result) { if (result == 1) proc_->downloadModel(); }));
            break;
        }
        case S::ready:
        case S::loadingCache:
            break;
        case S::off:
        case S::failed:
        default:
            proc.startSeparation();
            break;
    }
}

//==============================================================================
TastePanel::TastePanel (BeatFlipProcessor& p) : proc (p)
{
    addAndMakeVisible (amount);
    amount.setSliderStyle (juce::Slider::LinearHorizontal);
    amount.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    amount.setRange (0.0, 100.0, 1.0);
    amount.setColour (juce::Slider::rotarySliderFillColourId, theme::accent2);
    amount.setTooltip ("How strongly your learned taste steers the automatic choices (0 = ignore it)");
    amount.onValueChange = [this]
    {
        amountValue.setText (juce::String ((int) amount.getValue()) + "%", juce::dontSendNotification);
        if (onAmountChanged) onAmountChanged();
    };
    for (auto* l : { &amountLabel, &amountValue })
    {
        addAndMakeVisible (*l);
        l->setFont (theme::mono (11.0f, true));
        l->setColour (juce::Label::textColourId, theme::dim);
    }
    amountValue.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (resetBtn);
    resetBtn.setTooltip ("Forget everything learned");
    resetBtn.onClick = [this]
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Reset taste", "Forget everything BeatFlip has learned about your taste?",
                                            "Reset", "Cancel", this,
                                            juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) proc.resetTaste(); }));
    };
}

void TastePanel::refresh() { repaint(); }

void TastePanel::resized()
{
    auto r = getLocalBounds().withTrimmedTop (8).reduced (12, 12);
    auto top = r.removeFromTop (22);
    amountLabel.setBounds (top.removeFromLeft (52));
    amountValue.setBounds (top.removeFromRight (40));
    amount.setBounds (top);
    resetBtn.setBounds (getLocalBounds().reduced (12, 10).removeFromBottom (24).removeFromRight (70));
}

void TastePanel::paint (juce::Graphics& g)
{
    theme::drawModule (g, getLocalBounds().withTrimmedTop (8), "06 // TASTE", theme::accent2);
    auto r = getLocalBounds().withTrimmedTop (8).reduced (12, 12);
    r.removeFromTop (28);
    const auto& t = proc.getTaste();
    const auto ins = t.insights (4);

    g.setFont (theme::mono (11.0f));
    if (ins.empty())
    {
        g.setColour (theme::dim);
        g.drawFittedText (t.getNumSignals() == 0 ? "LEARNS FROM STARS, DRAGS INTO FL,\nNOPE, SKIPS AND RE-ROLLS."
                                                 : "NOT SURE YET. KEEP RATING.",
                          r.removeFromTop (34), juce::Justification::topLeft, 2);
    }
    for (auto& i : ins)
    {
        auto line = r.removeFromTop (17);
        g.setColour (i.score > 0 ? theme::accent : theme::accent2);
        g.drawText (i.score > 0 ? "+" : "-", line.removeFromLeft (14), juce::Justification::centredLeft);
        g.setColour (theme::text);
        g.drawText (i.text.toUpperCase(), line, juce::Justification::centredLeft, true);
    }
    g.setColour (theme::dim);
    g.setFont (theme::mono (10.5f));
    g.drawText (juce::String (t.getNumSignals()) + " SIGNALS", getLocalBounds().reduced (12, 10).removeFromBottom (24), juce::Justification::centredLeft);
}

//==============================================================================
Knob::Knob (const juce::String& n, juce::Colour c) : name (n), colour (c)
{
    addAndMakeVisible (slider);
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange (0.0, 100.0, 1.0);
    slider.setDoubleClickReturnValue (true, 0.0);
    slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    r.removeFromBottom (30);
    slider.setBounds (r);
}

void Knob::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().removeFromBottom (30);
    g.setFont (theme::mono (10.5f, true));
    g.setColour (slider.getValue() > 0 ? theme::text : theme::dim);
    g.drawText (name.toUpperCase(), r.removeFromTop (14), juce::Justification::centred);
    g.setFont (theme::mono (10.5f));
    g.setColour (slider.getValue() > 0 ? colour : theme::dim);
    g.drawText (juce::String ((int) slider.getValue()) + "%", r, juce::Justification::centred);
}

//==============================================================================
void Logo::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (r.getHeight() * 2 / 3);
    auto block = top.removeFromLeft (top.getHeight()).reduced (7);
    g.setColour (theme::accent);
    g.fillRect (block);
    g.setColour (theme::bg);
    g.fillRect (block.getX() + block.getWidth() / 2, block.getY(), block.getWidth() / 2, block.getHeight() / 2);
    top.removeFromLeft (4);
    g.setColour (theme::text);
    g.setFont (theme::mono (26.0f, true));
    g.drawText ("BEATFLIP", top, juce::Justification::centredLeft);
    g.setColour (theme::dim);
    g.setFont (theme::mono (10.0f));
    g.drawText ("SAMPLE > BEAT  //  AI 0.5", r.withTrimmedLeft (7), juce::Justification::topLeft);
}

void LcdDisplay::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (theme::lcd);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    for (int y = 1; y < getHeight(); y += 3) g.fillRect (1, y, getWidth() - 2, 1);
    g.setColour (theme::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);

    juce::String title, l2, l3;
    if (auto rnd = proc.getRender())
    {
        const auto* e = proc.getCurrentEntry();
        title = rnd->sampleName.toUpperCase() + (e != nullptr ? "  #" + juce::String (e->number) : juce::String());
        l2 = "BPM " + juce::String (rnd->bpm, 1) + "   BARS " + juce::String (rnd->numBars) + "   "
           + (rnd->params.drums == bf::DrumsMode::none ? juce::String ("NO DRUMS")
              : rnd->noKit ? juce::String ("NO KIT YET: KIT > + ADD MY KIT")
                           : "KIT " + bf::DrumKit::kitName (rnd->kit).toUpperCase() + "   GROOVE " + rnd->grooveName.toUpperCase());
        l3 = "FORM " + rnd->structure + "   SRC " + rnd->sourceName.toUpperCase() + "   CHOPS " + juce::String ((int) rnd->chopList.size())
           + "   FX " + juce::String (rnd->numFxSlots)
           + "   SEED " + seedText (rnd->params.seed) + "/" + seedText (rnd->params.drumSeed);
    }
    else if (auto a = proc.getAnalysis())
    {
        title = a->file.getFileName().toUpperCase();
        l2 = "DETECTED " + juce::String (a->bpm, 1) + " BPM   " + juce::String (a->numBars()) + " BARS";
        l3 = "READY  >  PRESS GENERATE";
    }
    else
    {
        title = "NO SAMPLE";
        l2 = "LOAD OR DROP: WAV MP3 AIFF FLAC OGG";
        l3 = "> _";
    }

    auto inner = getLocalBounds().reduced (12, 6);
    const int lh = inner.getHeight() / 3;
    auto row1 = inner.removeFromTop (lh);
    g.setColour (proc.isPlaying() ? theme::lcdText : theme::lcdText.withAlpha (0.4f));
    g.setFont (theme::mono (11.0f, true));
    g.drawText (proc.isPlaying() ? "> PLAY" : "# STOP", row1.removeFromRight (64), juce::Justification::centredRight);
    g.setColour (theme::lcdText);
    g.setFont (theme::mono (14.0f, true));
    g.drawText (title, row1, juce::Justification::centredLeft, true);
    g.setColour (theme::lcdText.withAlpha (0.8f));
    g.setFont (theme::mono (11.5f));
    g.drawText (l2, inner.removeFromTop (lh), juce::Justification::centredLeft, true);
    g.drawText (l3, inner, juce::Justification::centredLeft, true);
}

//==============================================================================
BeatFlipEditor::BeatFlipEditor (BeatFlipProcessor& p)
    : AudioProcessorEditor (p), proc (p), lcd (p), stemsBadge (p), historyPanel (p), tastePanel (p), kitEditor (p)
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);

    addAndMakeVisible (logo);
    for (auto* b : { &modeBeat, &modeChops }) addAndMakeVisible (*b);
    segmented ({ &modeBeat, &modeChops }, 1);
    modeBeat.setTooltip ("Straight loops of the sample");
    modeChops.setTooltip ("Re-arranged chops (MPC style)");
    modeBeat.onClick = [this] { proc.params.mode = bf::Mode::beat; paramsEdited(); };
    modeChops.onClick = [this] { proc.params.mode = bf::Mode::chops; paramsEdited(); };

    addAndMakeVisible (lcd);
    addAndMakeVisible (likeBtn);
    addAndMakeVisible (nopeBtn);
    likeBtn.setTooltip ("Like: star this beat. BeatFlip learns from it  (L)");
    nopeBtn.setTooltip ("Nope: not my taste, make the next one  (N)");
    likeBtn.onClick = [this] { likeCurrent(); };
    nopeBtn.onClick = [this] { if (proc.getBusy() == BeatFlipProcessor::Busy::idle) proc.nope(); };
    addAndMakeVisible (settingsBtn);
    addAndMakeVisible (libraryBtn);
    addAndMakeVisible (kitsBtn);
    kitsBtn.setClickingTogglesState (true);
    kitsBtn.setTooltip ("Your own one-shots and drum kits  (K)");
    kitsBtn.onClick = [this] { showKits (kitsBtn.getToggleState()); };
    addChildComponent (kitEditor);
    kitEditor.onClose = [this] { showKits (false); };
    kitEditor.onUseKit = [this] (int id)
    {
        proc.params.kit = id;
        if (proc.params.drums == bf::DrumsMode::none) proc.params.drums = bf::DrumsMode::kit;
        syncControlsFromParams();
        kitEditor.refresh();
        paramsEdited();
    };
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
    playBtn.primary = true;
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

    for (auto* b : { &loopBtn, &syncBtn, &liveBtn })
    {
        addAndMakeVisible (*b);
        b->setClickingTogglesState (true);
    }
    loopBtn.setToggleState (proc.getLoop(), juce::dontSendNotification);
    syncBtn.setToggleState (proc.getSyncToHost(), juce::dontSendNotification);
    liveBtn.setToggleState (proc.getLive(), juce::dontSendNotification);
    loopBtn.onClick = [this] { proc.setLoop (loopBtn.getToggleState()); };
    syncBtn.setTooltip ("Follow FL Studio's transport and song position");
    syncBtn.onClick = [this] { proc.setSyncToHost (syncBtn.getToggleState()); };
    liveBtn.setTooltip ("Re-render instantly when a setting or LAB knob changes (same seeds)");
    liveBtn.onClick = [this] { proc.setLive (liveBtn.getToggleState()); };
    addAndMakeVisible (proBtn);
    proBtn.setClickingTogglesState (true);
    proBtn.setTooltip ("PRO: all settings, LAB effects and the TASTE panel. Off: only what you need to make a beat.");
    proBtn.onClick = [this] { setProMode (proBtn.getToggleState()); };

    auto setupLevel = [this] (juce::Label& label, juce::Slider& s, juce::Label& value, double min, double max, double initial)
    {
        addAndMakeVisible (label);
        label.setFont (theme::mono (11.0f, true));
        label.setColour (juce::Label::textColourId, theme::dim);
        label.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (s);
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRange (min, max, 0.1);
        s.setDoubleClickReturnValue (true, 0.0);
        s.setValue (initial, juce::dontSendNotification);
        addAndMakeVisible (value);
        value.setFont (theme::mono (11.5f));
        value.setJustificationType (juce::Justification::centredLeft);
        value.setText (juce::String (initial, 1) + " dB", juce::dontSendNotification);
    };
    setupLevel (drumLabel, drumSlider, drumValue, -30.0, 6.0, proc.getDrumLevelDb());
    setupLevel (outLabel, outSlider, outValue, -36.0, 6.0, proc.getOutputGainDb());
    drumSlider.setTooltip ("Drums level, live (also used for the dragged Beat file)");
    drumSlider.onValueChange = [this]
    {
        proc.setDrumLevelDb ((float) drumSlider.getValue());
        drumValue.setText (juce::String (drumSlider.getValue(), 1) + " dB", juce::dontSendNotification);
    };
    outSlider.onValueChange = [this]
    {
        proc.setOutputGainDb ((float) outSlider.getValue());
        outValue.setText (juce::String (outSlider.getValue(), 1) + " dB", juce::dontSendNotification);
    };

    // engine
    addAndMakeVisible (loadBtn);
    loadBtn.setTooltip ("Load a sample (or drop a file anywhere on the plugin)");
    loadBtn.onClick = [this] { chooseSample(); };
    addAndMakeVisible (fileLabel);
    fileLabel.setFont (theme::mono (12.5f));
    fileLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (stemsBadge);
    stemsBadge.setTooltip ("AI stem separation (Demucs v4): use the sample without its drums, only the melody or the vocals, "
                           "and a drum kit cut from the sample's own drums. Runs once per sample in the background.");

    addAndMakeVisible (generateBtn);
    generateBtn.setColour (juce::TextButton::buttonColourId, theme::accent);
    generateBtn.setColour (juce::TextButton::textColourOffId, theme::bg);
    generateBtn.setTooltip ("New arrangement and new drums  (Enter)");
    generateBtn.onClick = [this] { proc.generateNew(); };

    addAndMakeVisible (mutateBtn);
    mutateBtn.setColour (juce::TextButton::buttonColourId, theme::accent2);
    mutateBtn.setColour (juce::TextButton::textColourOffId, theme::bg);
    mutateBtn.setTooltip ("Step away from the current beat: new material, nudged settings and LAB  (M)");
    mutateBtn.onClick = [this] { proc.mutate(); };

    addAndMakeVisible (rerollDrumsBtn);
    rerollDrumsBtn.setTooltip ("Keep the sample arrangement, roll new drums  (D)");
    rerollDrumsBtn.onClick = [this] { proc.rerollDrums(); };
    addAndMakeVisible (rerollChopsBtn);
    rerollChopsBtn.setTooltip ("Keep the drums, roll a new sample arrangement  (C)");
    rerollChopsBtn.onClick = [this] { proc.rerollChops(); };

    for (auto* l : { &drumsLabel, &bpmLabel, &loopLabel, &varLabel, &secLabel, &grooveLabel, &lengthLabel, &outputLabel, &sourceLabel })
    {
        styleGroupLabel (*l);
        addAndMakeVisible (*l);
    }

    for (auto* b : { &drumsKit, &drumsBreak, &drumsOff }) addAndMakeVisible (*b);
    segmented ({ &drumsKit, &drumsBreak, &drumsOff }, 2);
    drumsKit.setTooltip ("Programmed drums with the selected kit");
    drumsBreak.setTooltip ("Busier breakbeat-style drums");
    drumsOff.setTooltip ("No drums, sample only");
    drumsKit.onClick = [this] { proc.params.drums = bf::DrumsMode::kit; kitBox.setEnabled (true); paramsEdited(); };
    drumsBreak.onClick = [this] { proc.params.drums = bf::DrumsMode::breakbeat; kitBox.setEnabled (true); paramsEdited(); };
    drumsOff.onClick = [this] { proc.params.drums = bf::DrumsMode::none; kitBox.setEnabled (false); paramsEdited(); };

    auto addBox = [this] (juce::ComboBox& b, const juce::String& tip)
    {
        addAndMakeVisible (b);
        b.setTooltip (tip);
    };

    addBox (kitBox, "Drum kit");
    rebuildKitBox();
    kitBox.onChange = [this]
    {
        if (kitBox.getSelectedId() == manageKitsItem) { showKits (true); syncControlsFromParams(); return; }
        if (kitBox.getSelectedId() == addKitItem) { syncControlsFromParams(); addMyKit(); return; }
        proc.params.kit = kitBox.getSelectedId() - 1;
        kitEditor.refresh();
        paramsEdited();
    };

    addBox (bpmBox, "AUTO = the sample's tempo, HOST = FL Studio's tempo, a number = varispeed (pitch follows)");
    bpmBox.addItem ("AUTO", 1);
    bpmBox.addItem ("HOST", 2);
    for (int b = 60; b <= 140; ++b) bpmBox.addItem (juce::String (b), b);
    bpmBox.onChange = [this]
    {
        const int id = bpmBox.getSelectedId();
        proc.params.bpm = id >= 60 ? id : (id == 2 ? -1 : 0);
        paramsEdited();
    };

    addBox (loopBox, "Length of the sample loop in each section");
    loopBox.addItem ("AUTO", 1);
    loopBox.addItem ("1 BAR", 2);
    loopBox.addItem ("2 BARS", 3);
    loopBox.addItem ("4 BARS", 5);
    loopBox.onChange = [this] { const int id = loopBox.getSelectedId(); proc.params.loopBars = id == 1 ? 0 : id - 1; paramsEdited(); };

    addBox (varBox, "Stutters, drops and drum fills every Nth bar");
    varBox.addItem ("NONE", 1);
    varBox.addItem ("4TH", 4);
    varBox.addItem ("8TH", 8);
    varBox.onChange = [this] { const int id = varBox.getSelectedId(); proc.params.variation = id == 1 ? 0 : id; paramsEdited(); };

    addBox (secBox, "Arrangement of the sections");
    {
        auto names = bf::structureNames();
        for (int i = 0; i < names.size(); ++i) secBox.addItem (names[i].toUpperCase(), i + 1);
    }
    secBox.onChange = [this] { proc.params.structure = secBox.getSelectedId() - 1; paramsEdited(); };

    addBox (grooveBox, "Micro-timing: STRAIGHT, SWING (MPC), LAZY (late snare), DRUNK (per-step offsets)");
    {
        auto names = bf::grooveNames();
        for (int i = 0; i < names.size(); ++i) grooveBox.addItem (names[i].toUpperCase(), i + 1);
    }
    grooveBox.onChange = [this] { proc.params.groove = (bf::Groove) (grooveBox.getSelectedId() - 1); paramsEdited(); };

    addBox (sourceBox, "Which part of the sample is used (needs AI stems): FULL, NO DRUMS (bass + melody + vocals), MELODY (no drums, no bass), VOCALS");
    {
        auto names = bf::sourceNames();
        for (int i = 0; i < names.size(); ++i) sourceBox.addItem (names[i].toUpperCase(), i + 1);
    }
    sourceBox.onChange = [this] { proc.params.source = (bf::Source) (sourceBox.getSelectedId() - 1); paramsEdited(); };

    addBox (lengthBox, "Length of the beat in bars");
    lengthBox.addItem ("16", 16);
    lengthBox.addItem ("32", 32);
    lengthBox.addItem ("64", 64);
    lengthBox.onChange = [this] { proc.params.totalBars = lengthBox.getSelectedId(); paramsEdited(); };

    for (auto* b : { &stereoBtn, &monoBtn }) addAndMakeVisible (*b);
    segmented ({ &stereoBtn, &monoBtn }, 3);
    stereoBtn.onClick = [this] { proc.params.stereo = true; paramsEdited(); };
    monoBtn.onClick = [this] { proc.params.stereo = false; paramsEdited(); };

    // pitch of the sample, turned by hand
    addAndMakeVisible (pitchLabel);
    pitchLabel.setFont (theme::mono (11.0f, true));
    pitchLabel.setColour (juce::Label::textColourId, theme::dim);
    addAndMakeVisible (pitchValue);
    pitchValue.setFont (theme::mono (12.0f, true));
    pitchValue.setColour (juce::Label::textColourId, theme::accent);
    pitchValue.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (pitchSlider);
    pitchSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    pitchSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pitchSlider.setRange (-12.0, 12.0, 0.01);
    pitchSlider.setDoubleClickReturnValue (true, 0.0);
    pitchSlider.setVelocityBasedMode (false);
    pitchSlider.setTooltip ("Pitch of the sample in semitones. Drag = whole semitones, hold Shift (or Ctrl) for cents. Double-click = 0.");
    pitchSlider.onValueChange = [this]
    {
        double v = pitchSlider.getValue();
        if (! juce::ModifierKeys::currentModifiers.isShiftDown() && ! juce::ModifierKeys::currentModifiers.isCtrlDown())
        {
            v = std::round (v);
            if (std::abs (v - pitchSlider.getValue()) > 1.0e-6) { pitchSlider.setValue (v, juce::dontSendNotification); }
        }
        proc.params.pitch = (float) v;
        pitchValue.setText ((v > 0.0049 ? "+" : "") + juce::String (v, std::abs (v - std::round (v)) > 0.005 ? 2 : 0) + " st", juce::dontSendNotification);
        paramsEdited();
    };
    for (auto* b : { &pitchTape, &pitchKey }) addAndMakeVisible (*b);
    segmented ({ &pitchTape, &pitchKey }, 4);
    pitchTape.setTooltip ("TAPE: like speeding up a record - pitch and tempo move together (with BPM on AUTO)");
    pitchKey.setTooltip ("KEY: only the pitch moves, the tempo stays");
    pitchTape.onClick = [this] { proc.params.pitchKeepsTempo = false; paramsEdited(); };
    pitchKey.onClick = [this] { proc.params.pitchKeepsTempo = true; paramsEdited(); };

    // lab
    {
        const auto names = bf::labNames();
        const char* tips[] =
        {
            "Plays chops backwards",
            "Retriggers chops in 1/2 .. 1/16 rolls",
            "Shifts chops by octaves, fifths and fourths (MPC-style repitch)",
            "Smears chops into a cloud of tiny grains",
            "Tape-stop slowdowns at the end of phrases",
            "Bit and sample-rate reduction on the sample",
            "Tape wow and flutter on the sample",
            "Polyrhythmic hats, displaced kicks, random percussion",
        };
        for (int i = 0; i < bf::Lab::numParams; ++i)
        {
            auto k = std::make_unique<Knob> (names[i], i == bf::Lab::numParams - 1 ? theme::accent : theme::accent2);
            k->slider.setTooltip (tips[i]);
            auto* kn = k.get();
            k->slider.onValueChange = [this, i, kn]
            {
                proc.params.lab[i] = (float) kn->slider.getValue() / 100.0f;
                kn->repaint();
                paramsEdited();
            };
            addAndMakeVisible (*k);
            labKnobs.push_back (std::move (k));
        }
    }
    addAndMakeVisible (diceBtn);
    addAndMakeVisible (zeroBtn);
    diceBtn.setColour (juce::TextButton::textColourOffId, theme::accent2);
    diceBtn.setTooltip ("Random LAB settings");
    zeroBtn.setTooltip ("All LAB knobs to zero");
    diceBtn.onClick = [this] { diceLab(); };
    zeroBtn.onClick = [this] { zeroLab(); };

    addAndMakeVisible (waveform);
    addAndMakeVisible (overview);
    waveform.onSeek = [this] (double pos) { proc.seekToSample (pos); };
    overview.setTooltip ("The whole sample: highlighted parts are the chops in use");

    for (auto s : { bf::Stem::beat, bf::Stem::noDrums, bf::Stem::drums, bf::Stem::chops, bf::Stem::chopsMidi, bf::Stem::drumsMidi })
    {
        stemButtons.push_back (std::make_unique<StemButton> (proc, s));
        addAndMakeVisible (*stemButtons.back());
    }
    addAndMakeVisible (exportBtn);
    exportBtn.setTooltip ("Save all six files to a folder");
    exportBtn.onClick = [this] { exportAll(); };

    addAndMakeVisible (statusLabel);
    statusLabel.setFont (theme::mono (11.5f));

    addAndMakeVisible (historyPanel);
    addAndMakeVisible (tastePanel);
    tastePanel.onAmountChanged = [this] { proc.params.taste = (float) tastePanel.amount.getValue() / 100.0f; };

    syncControlsFromParams();
    seenParamsVersion = proc.getParamsVersion();
    proc.addChangeListener (this);
    refreshFromProcessor();
    // resizable: the whole interface scales with the window (fixed proportions, 60 % to 200 %)
    const double scale = juce::jlimit (0.6, 2.0, proc.getUiScale());   // read before the limits resize the window
   #if BEATFLIP_DEV_HOOKS
    std::cerr << "restoring scale " << scale << "\n";
   #endif
    setResizable (true, true);
    setResizeLimits (editorW * 6 / 10, editorH * 6 / 10, editorW * 2, editorH * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) editorW / (double) editorH);
    setSize (juce::roundToInt (editorW * scale), juce::roundToInt (editorH * scale));
    startTimerHz (30);
    setProMode (proc.getProMode());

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
    kitBox.setSelectedId ((p.kit >= bf::userkits::firstUserKitId && proc.getUserKitInfo (p.kit) != nullptr ? p.kit : 0) + 1,
                          juce::dontSendNotification);
    sourceBox.setSelectedId ((int) p.source + 1, juce::dontSendNotification);
    tastePanel.amount.setValue (std::round (p.taste * 100.0f), juce::sendNotificationSync);
    bpmBox.setSelectedId (p.bpm >= 60 && p.bpm <= 140 ? p.bpm : (p.bpm < 0 ? 2 : 1), juce::dontSendNotification);
    loopBox.setSelectedId (p.loopBars == 1 || p.loopBars == 2 || p.loopBars == 4 ? p.loopBars + 1 : 1, juce::dontSendNotification);
    varBox.setSelectedId (p.variation == 4 || p.variation == 8 ? p.variation : 1, juce::dontSendNotification);
    secBox.setSelectedId (juce::jlimit (0, bf::structureNames().size() - 1, p.structure) + 1, juce::dontSendNotification);
    grooveBox.setSelectedId ((int) p.groove + 1, juce::dontSendNotification);
    lengthBox.setSelectedId (p.totalBars == 16 || p.totalBars == 64 ? p.totalBars : 32, juce::dontSendNotification);
    (p.stereo ? stereoBtn : monoBtn).setToggleState (true, juce::dontSendNotification);
    (p.pitchKeepsTempo ? pitchKey : pitchTape).setToggleState (true, juce::dontSendNotification);
    pitchSlider.setValue (p.pitch, juce::dontSendNotification);
    pitchValue.setText ((p.pitch > 0.0049f ? "+" : "") + juce::String (p.pitch, std::abs (p.pitch - std::round (p.pitch)) > 0.005f ? 2 : 0) + " st",
                        juce::dontSendNotification);
    for (int i = 0; i < (int) labKnobs.size(); ++i)
    {
        labKnobs[(size_t) i]->slider.setValue (std::round (p.lab[i] * 100.0f), juce::dontSendNotification);
        labKnobs[(size_t) i]->repaint();
    }
}

void BeatFlipEditor::paramsEdited()
{
    if (proc.getLive() && proc.getRender() != nullptr)
        rerenderAt = juce::Time::getMillisecondCounter() + 220;
}

void BeatFlipEditor::diceLab()
{
    // the bins (off / low / mid / high) are weighted by what the user liked before
    auto& rng = juce::Random::getSystemRandom();
    const float base[4] = { 0.55f, 0.15f, 0.15f, 0.15f };
    const float lo[4] = { 0.0f, 0.12f, 0.35f, 0.65f }, hi[4] = { 0.0f, 0.35f, 0.65f, 0.95f };
    for (int i = 0; i < bf::Lab::numParams; ++i)
    {
        float w[4], total = 0;
        for (int b = 0; b < 4; ++b)
        {
            w[b] = base[b] * proc.getTaste().weight ("lab." + juce::String (i), b, proc.params.taste, rng);
            total += w[b];
        }
        float x = rng.nextFloat() * total;
        int bin = 3;
        for (int b = 0; b < 4; ++b) { x -= w[b]; if (x <= 0) { bin = b; break; } }
        proc.params.lab[i] = bin == 0 ? 0.0f : lo[bin] + (hi[bin] - lo[bin]) * rng.nextFloat();
    }
    syncControlsFromParams();
    paramsEdited();
}

void BeatFlipEditor::likeCurrent()
{
    const auto id = proc.getCurrentEntryId();
    if (id.isNotEmpty()) proc.toggleFavourite (id);
}

void BeatFlipEditor::zeroLab()
{
    proc.params.lab = bf::Lab();
    syncControlsFromParams();
    paramsEdited();
}

void BeatFlipEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // first beat without a kit: show where kits come from
    if (auto r = proc.getRender(); r != nullptr && r->noKit && ! shownNoKitHelp && ! kitEditor.isVisible())
    {
        shownNoKitHelp = true;
        showKits (true);
    }
    if (seenKitsVersion != proc.getKitsVersion())
    {
        rebuildKitBox();
        syncControlsFromParams();
    }
    if (proc.getParamsVersion() != seenParamsVersion)
    {
        seenParamsVersion = proc.getParamsVersion();
        syncControlsFromParams();
        loopBtn.setToggleState (proc.getLoop(), juce::dontSendNotification);
        syncBtn.setToggleState (proc.getSyncToHost(), juce::dontSendNotification);
        drumSlider.setValue (proc.getDrumLevelDb(), juce::sendNotificationSync);
        outSlider.setValue (proc.getOutputGainDb(), juce::sendNotificationSync);
    }
    refreshFromProcessor();
}

void BeatFlipEditor::refreshFromProcessor()
{
    const auto busy = proc.getBusy();
    auto a = proc.getAnalysis();
    auto r = proc.getRender();
    const bool idle = busy == BeatFlipProcessor::Busy::idle;

    waveform.setSource (a);
    waveform.setRender (r, proc.getPreviewStem());
    overview.setSource (a);
    overview.setRender (r, proc.getPreviewStem());
    waveform.setBusyText (idle ? juce::String() : proc.getStatus());

    fileLabel.setText (a != nullptr ? a->file.getFileName() : juce::String ("--"), juce::dontSendNotification);
    fileLabel.setColour (juce::Label::textColourId, a != nullptr ? theme::text : theme::dim);

    generateBtn.setEnabled (a != nullptr && idle);
    mutateBtn.setEnabled (a != nullptr && idle);
    rerollDrumsBtn.setEnabled (r != nullptr && idle);
    rerollChopsBtn.setEnabled (r != nullptr && idle);
    loadBtn.setEnabled (busy != BeatFlipProcessor::Busy::loading);
    exportBtn.setEnabled (r != nullptr);

    if (proc.getError().isNotEmpty())
    {
        statusLabel.setColour (juce::Label::textColourId, theme::accent2);
        statusLabel.setText ("! " + proc.getError(), juce::dontSendNotification);
    }
    else if (! idle)
    {
        statusLabel.setColour (juce::Label::textColourId, theme::accent);
        statusLabel.setText ("> " + proc.getStatus(), juce::dontSendNotification);
    }
    else
    {
        statusLabel.setColour (juce::Label::textColourId, theme::dim);
        statusLabel.setText (r != nullptr ? "> DRAG ANY STEM INTO FL STUDIO   //   SPACE PLAY   ENTER GENERATE   M MUTATE   D DRUMS   C CHOPS   L LIKE   N NOPE"
                                          : (a != nullptr ? "> SAMPLE READY. PRESS GENERATE." : "> LOAD A SAMPLE TO START."),
                             juce::dontSendNotification);
    }

    for (auto& s : stemButtons) s->repaint();
    lcd.repaint();
    stemsBadge.repaint();
    tastePanel.refresh();
    const auto* entry = proc.getCurrentEntry();
    likeBtn.filled = entry != nullptr && entry->favourite;
    likeBtn.setEnabled (r != nullptr);
    nopeBtn.setEnabled (r != nullptr && idle);
    likeBtn.repaint();

    if (proc.getStemState() == BeatFlipProcessor::StemState::failed && proc.getStemMessage().isNotEmpty() && idle && proc.getError().isEmpty())
    {
        statusLabel.setColour (juce::Label::textColourId, theme::accent2);
        statusLabel.setText ("! " + proc.getStemMessage(), juce::dontSendNotification);
    }
}

void BeatFlipEditor::timerCallback()
{
    const double pos = proc.getPlayPosition();
    waveform.setPlayhead (pos);
    overview.setPlayhead (pos);
    const bool playing = proc.isPlaying();
    playBtn.setIcon (playing ? IconButton::Icon::stop : IconButton::Icon::play);
    if (playing != wasPlaying) { wasPlaying = playing; lcd.repaint(); }
    {
        using S = BeatFlipProcessor::StemState;
        const auto st = proc.getStemState();
        if (st == S::separating || st == S::downloading) stemsBadge.repaint();
    }

    if (rerenderAt != 0 && juce::Time::getMillisecondCounter() >= rerenderAt
        && proc.getBusy() == BeatFlipProcessor::Busy::idle
        && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        rerenderAt = 0;
        proc.rerender();
    }

   #if BEATFLIP_DEV_HOOKS
    const auto snap = juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_SNAPSHOT", {});
    const bool stemsSettled = proc.getStemState() != BeatFlipProcessor::StemState::loadingCache
                           && proc.getStemState() != BeatFlipProcessor::StemState::separating;
    if (snap.isNotEmpty() && devTicks >= 0 && proc.getBusy() == BeatFlipProcessor::Busy::idle && stemsSettled)
    {
        if (proc.getAnalysis() != nullptr && proc.getRender() == nullptr && devTicks == 0)
        {
            const auto lab = juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_LAB", "0").getFloatValue();
            for (int i = 0; i < bf::Lab::numParams; ++i) proc.params.lab[i] = (i % 2 == 0) ? lab : lab * 0.5f;
            if (juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_MODE", {}) == "chops") proc.params.mode = bf::Mode::chops;
            if (juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_KITS", {}).isNotEmpty() && ! proc.getUserKitInfos().empty())
            {
                const auto wanted = juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_KITS", {});
                proc.params.kit = proc.getUserKitInfos().front().id;
                for (auto& k : proc.getUserKitInfos()) if (k.name == wanted) proc.params.kit = k.id;
                proc.setEditedKit (proc.params.kit);
                showKits (true);
            }
            syncControlsFromParams();
            proc.generateNew();
            proc.setPreviewStem ((bf::Stem) juce::SystemStats::getEnvironmentVariable ("BEATFLIP_DEV_STEM", "0").getIntValue());
            devTicks = 1;
        }
        else if (proc.getRender() != nullptr && ++devTicks > 25)
        {
            std::cerr << "editor size " << getWidth() << "x" << getHeight() << " saved scale " << proc.getUiScale() << "\n";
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
                              statusLabel.setText (ok ? "> EXPORTED TO " + dir.getFullPathName() : "! EXPORT FAILED: " + dir.getFullPathName(),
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
    const bool idle = proc.getBusy() == BeatFlipProcessor::Busy::idle;
    if (key == juce::KeyPress::spaceKey) { proc.togglePlay(); return true; }
    if (key == juce::KeyPress::returnKey && idle && proc.getAnalysis() != nullptr) { proc.generateNew(); return true; }
    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (c == 'l' && proc.getRender() != nullptr) { likeCurrent(); return true; }
    if (c == 'k') { showKits (! kitEditor.isVisible()); return true; }
    if (idle && proc.getRender() != nullptr)
    {
        if (c == 'm') { proc.mutate(); return true; }
        if (c == 'd') { proc.rerollDrums(); return true; }
        if (c == 'c') { proc.rerollChops(); return true; }
        if (c == 'n') { proc.nope(); return true; }
    }
    return false;
}

bool BeatFlipEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && (isAudioFile (files[0]) || juce::File (files[0]).isDirectory());
}

void BeatFlipEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    repaint();
    if (files.isEmpty()) return;
    const juce::File f (files[0]);
    if (f.isDirectory())
    {
        // a folder of one-shots: import it as a drum kit
        proc.importKitFolder (f);
        showKits (true);
    }
    else if (isAudioFile (files[0]))
        proc.loadSample (f);
}

void BeatFlipEditor::rebuildKitBox()
{
    kitBox.clear (juce::dontSendNotification);
    const auto& kits = proc.getUserKitInfos();
    kitBox.addItem (kits.empty() ? "NO KIT - ADD ONE" : "RND (my kits)", 1);
    for (auto& k : kits)
        kitBox.addItem (k.name.toUpperCase(), k.id + 1);
    kitBox.addSeparator();
    kitBox.addItem ("+ ADD MY KIT (folder) ...", addKitItem);
    kitBox.addItem ("Manage kits ...", manageKitsItem);
    seenKitsVersion = proc.getKitsVersion();
}

void BeatFlipEditor::addMyKit()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a folder with your one-shots (kicks, snares, hats ...)",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (fc.getResult().isDirectory())
                              {
                                  proc.importKitFolder (fc.getResult());
                                  showKits (true);
                              }
                          });
}

void BeatFlipEditor::setProMode (bool pro)
{
    proMode = pro;
    proBtn.setToggleState (pro, juce::dontSendNotification);
    proc.setProMode (pro);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &loopLabel, &loopBox, &varLabel, &varBox, &secLabel, &secBox,
                                    &grooveLabel, &grooveBox, &outputLabel, &stereoBtn, &monoBtn, &sourceLabel, &sourceBox,
                                    &diceBtn, &zeroBtn, &tastePanel, &syncBtn, &liveBtn })
        c->setVisible (pro);
    for (auto& k : labKnobs) k->setVisible (pro);
    resized();
    repaint();
}

void BeatFlipEditor::showKits (bool show)
{
    kitEditor.setVisible (show);
    kitsBtn.setToggleState (show, juce::dontSendNotification);
    if (show) { kitEditor.refresh(); kitEditor.toFront (false); }
    else proc.stopAudition();
    repaint();
}

//==============================================================================
void BeatFlipEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg);
    g.addTransform (juce::AffineTransform::scale (uiScale));
    theme::drawModule (g, engineModule, "01 // ENGINE", theme::accent);
    if (! kitEditor.isVisible() && proMode)
        theme::drawModule (g, labModule, "02 // LAB - EXPERIMENTAL", theme::accent2);
    theme::drawModule (g, outputModule, "03 // OUTPUT", theme::dim);

    if (dropHover)
    {
        g.setColour (theme::accent.withAlpha (0.10f));
        g.fillRect (juce::Rectangle<int> (editorW, editorH));
        g.setColour (theme::accent);
        g.drawRect (juce::Rectangle<int> (editorW, editorH), 3);
    }
}

void BeatFlipEditor::resized()
{
    // lay everything out at the design size, then scale every child to the window
    uiScale = (float) getWidth() / (float) editorW;
    layout();
    for (auto* c : getChildren())
        if (dynamic_cast<juce::ResizableCornerComponent*> (c) == nullptr)
            c->setTransform (juce::AffineTransform::scale (uiScale));
    proc.setUiScale (uiScale);
}

void BeatFlipEditor::layout()
{
    const int pad = 14;
    const int rightW = 290;
    auto all = juce::Rectangle<int> (editorW, editorH).reduced (pad);
    auto right = all.removeFromRight (rightW);
    all.removeFromRight (pad);
    auto left = all;

    // header
    auto header = left.removeFromTop (60);
    logo.setBounds (header.removeFromLeft (210));
    header.removeFromLeft (10);
    auto modes = header.removeFromLeft (150).withSizeKeepingCentre (150, 34);
    modeBeat.setBounds (modes.removeFromLeft (75));
    modeChops.setBounds (modes);
    header.removeFromLeft (12);
    auto rate = header.removeFromRight (40);
    likeBtn.setBounds (rate.removeFromTop (28));
    nopeBtn.setBounds (rate.removeFromBottom (28));
    header.removeFromRight (8);
    lcd.setBounds (header);

    auto rheader = right.removeFromTop (60).withSizeKeepingCentre (rightW, 34);
    const int hb = (rightW - 2 * 6) / 3;
    settingsBtn.setBounds (rheader.removeFromLeft (hb));
    rheader.removeFromLeft (6);
    kitsBtn.setBounds (rheader.removeFromLeft (hb));
    rheader.removeFromLeft (6);
    libraryBtn.setBounds (rheader);
    right.removeFromTop (12);
    if (proMode)
    {
        tastePanel.setBounds (right.removeFromBottom (160));
        right.removeFromBottom (6);
    }
    historyPanel.setBounds (right);

    left.removeFromTop (12);

    // transport
    auto tr = left.removeFromTop (34);
    for (auto* b : { &toStart, &prevBtn })
    {
        b->setBounds (tr.removeFromLeft (38));
        tr.removeFromLeft (5);
    }
    playBtn.setBounds (tr.removeFromLeft (58));
    tr.removeFromLeft (5);
    for (auto* b : { &nextBtn, &toEnd })
    {
        b->setBounds (tr.removeFromLeft (38));
        tr.removeFromLeft (5);
    }
    tr.removeFromLeft (8);
    for (auto* b : { &loopBtn, &syncBtn, &liveBtn, &proBtn })
    {
        if (! b->isVisible()) continue;
        b->setBounds (tr.removeFromLeft (60));
        tr.removeFromLeft (5);
    }
    outValue.setBounds (tr.removeFromRight (62));
    outSlider.setBounds (tr.removeFromRight (110));
    outLabel.setBounds (tr.removeFromRight (40));
    tr.removeFromRight (10);
    drumValue.setBounds (tr.removeFromRight (62));
    drumSlider.setBounds (tr.removeFromRight (110));
    drumLabel.setBounds (tr.removeFromRight (56));

    left.removeFromTop (16);

    // engine module
    engineModule = left.removeFromTop (122);
    auto em = engineModule.reduced (12, 12);
    auto row1 = em.removeFromTop (36);
    loadBtn.setBounds (row1.removeFromLeft (70));
    row1.removeFromLeft (10);
    rerollChopsBtn.setBounds (row1.removeFromRight (104));
    row1.removeFromRight (6);
    rerollDrumsBtn.setBounds (row1.removeFromRight (104));
    row1.removeFromRight (6);
    mutateBtn.setBounds (row1.removeFromRight (96));
    row1.removeFromRight (6);
    generateBtn.setBounds (row1.removeFromRight (150));
    row1.removeFromRight (10);
    stemsBadge.setBounds (row1.removeFromRight (150));
    row1.removeFromRight (10);
    fileLabel.setBounds (row1);
    em.removeFromTop (6);

    auto labels = em.removeFromTop (18);
    auto ctrls = em.removeFromTop (32);
    auto group = [&] (juce::Label& l, int w)
    {
        l.setBounds (labels.removeFromLeft (w));
        labels.removeFromLeft (9);
        auto c = ctrls.removeFromLeft (w);
        ctrls.removeFromLeft (9);
        return c;
    };

    auto drums = group (drumsLabel, proMode ? 228 : 380);
    drumsKit.setBounds (drums.removeFromLeft (42));
    drumsBreak.setBounds (drums.removeFromLeft (46));
    drumsOff.setBounds (drums.removeFromLeft (42));
    drums.removeFromLeft (5);
    kitBox.setBounds (drums);
    bpmBox.setBounds (group (bpmLabel, proMode ? 74 : 110));
    if (proMode)
    {
        loopBox.setBounds (group (loopLabel, 84));
        varBox.setBounds (group (varLabel, 74));
        secBox.setBounds (group (secLabel, 74));
        grooveBox.setBounds (group (grooveLabel, 100));
        sourceBox.setBounds (group (sourceLabel, 104));
    }
    lengthBox.setBounds (group (lengthLabel, proMode ? 58 : 90));
    auto placePitch = [this] (juce::Rectangle<int> labelRow, juce::Rectangle<int> sliderRow, juce::Rectangle<int> buttonRow)
    {
        pitchLabel.setBounds (labelRow.removeFromLeft (60));
        pitchValue.setBounds (labelRow);
        pitchSlider.setBounds (sliderRow);
        pitchTape.setBounds (buttonRow.removeFromLeft (buttonRow.getWidth() / 2));
        pitchKey.setBounds (buttonRow);
    };
    if (! proMode)
    {
        // simple mode: PITCH sits in the engine row
        auto lr = labels.withWidth (ctrls.getWidth());
        auto cr = ctrls;
        auto buttons = cr.removeFromRight (104);
        cr.removeFromRight (8);
        placePitch (lr.withWidth (cr.getWidth()), cr, buttons);
    }
    if (proMode)
    {
        auto out = group (outputLabel, ctrls.getWidth());
        stereoBtn.setBounds (out.removeFromLeft (out.getWidth() / 2));
        monoBtn.setBounds (out);
    }

    left.removeFromTop (16);

    // lab module (PRO only)
    labModule = proMode ? left.removeFromTop (112) : left.withHeight (0);
    auto lm = labModule.reduced (10, 8);
    if (proMode)
    {
        // PRO: PITCH at the left of the LAB module
        auto pa = lm.removeFromLeft (230).withTrimmedTop (6);
        auto lr = pa.removeFromTop (18);
        pa.removeFromTop (4);
        auto sr = pa.removeFromTop (30);
        pa.removeFromTop (6);
        placePitch (lr, sr, pa.removeFromTop (30));
        lm.removeFromLeft (14);
    }
    auto labButtons = lm.removeFromRight (80);
    diceBtn.setBounds (labButtons.removeFromTop (lm.getHeight() / 2).reduced (0, 6));
    zeroBtn.setBounds (labButtons.reduced (0, 6));
    lm.removeFromRight (8);
    const int kw = lm.getWidth() / (int) labKnobs.size();
    for (auto& k : labKnobs)
        k->setBounds (lm.removeFromLeft (kw));

    if (proMode) left.removeFromTop (16);

    // output module (bottom)
    statusLabel.setBounds (left.removeFromBottom (20));
    left.removeFromBottom (6);
    outputModule = left.removeFromBottom (62);
    auto om = outputModule.reduced (10, 10);
    exportBtn.setBounds (om.removeFromRight (84));
    om.removeFromRight (8);
    const int sw = (om.getWidth() - 5 * 6) / 6;
    for (auto& s : stemButtons)
    {
        s->setBounds (om.removeFromLeft (sw));
        om.removeFromLeft (6);
    }
    left.removeFromBottom (12);

    overview.setBounds (left.removeFromBottom (26));
    left.removeFromBottom (6);
    waveform.setBounds (left);

    // the kit editor covers LAB + waveform while it is open
    kitEditor.setBounds (labModule.getUnion (overview.getBounds()).withTop ((proMode ? labModule.getY() : waveform.getY()) - 8));
}
