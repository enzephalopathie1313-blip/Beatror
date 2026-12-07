#include "KitEditor.h"

using namespace bf;

namespace
{
    const juce::Colour voiceColours[] = { juce::Colour (0xffc6f135), juce::Colour (0xffff3e8a), juce::Colour (0xff4fd3ff),
                                          juce::Colour (0xff7fe0c0), juce::Colour (0xffffb340) };

    juce::Array<juce::File> toFiles (const juce::StringArray& paths)
    {
        juce::Array<juce::File> out;
        for (auto& p : paths) out.add (juce::File (p));
        return out;
    }
}

//==============================================================================
KitEditor::VoiceRow::VoiceRow (KitEditor& o, int v) : owner (o), voice (v)
{
    for (auto* b : { &playBtn, &addBtn, &clearBtn }) addAndMakeVisible (*b);
    playBtn.setTooltip ("Play (every click plays the next variation)");
    addBtn.setTooltip ("Add one-shots to this voice (several = round robin)");
    clearBtn.setTooltip ("Remove all sounds of this voice");
    playBtn.onClick = [this] { owner.proc.auditionKitVoice (owner.proc.getEditedKit(), voice); };
    addBtn.onClick = [this] { owner.addFilesTo (voice); };
    clearBtn.onClick = [this] { owner.proc.clearKitVoice (owner.proc.getEditedKit(), voice); };
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void KitEditor::VoiceRow::resized()
{
    auto r = getLocalBounds().reduced (6, 7);
    clearBtn.setBounds (r.removeFromRight (58));
    r.removeFromRight (5);
    addBtn.setBounds (r.removeFromRight (50));
    r.removeFromRight (5);
    playBtn.setBounds (r.removeFromRight (50));
}

void KitEditor::VoiceRow::paint (juce::Graphics& g)
{
    const auto kit = owner.proc.getUserKit (owner.proc.getEditedKit());
    const auto colour = voiceColours[voice];
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool hover = owner.hoverVoice == voice;
    g.setColour (hover ? colour.withAlpha (0.16f) : theme::panel2);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (hover ? colour : theme::outline);
    g.drawRoundedRectangle (r, 4.0f, hover ? 2.0f : 1.0f);

    auto area = getLocalBounds().reduced (10, 6);
    area.removeFromRight (58 + 5 + 50 + 5 + 50 + 10);
    auto label = area.removeFromLeft (118);
    g.setColour (colour);
    g.fillRect (label.getX(), label.getY() + 4, 3, label.getHeight() - 8);
    g.setFont (theme::mono (12.0f, true));
    g.setColour (theme::text);
    g.drawText (userkits::voiceLabel (voice), label.withTrimmedLeft (10).removeFromTop (label.getHeight() / 2 + 2),
                juce::Justification::bottomLeft);
    const int n = kit != nullptr ? (int) kit->sounds[(size_t) voice].size() : 0;
    g.setFont (theme::mono (10.0f));
    g.setColour (theme::dim);
    g.drawText (n == 0 ? juce::String ("empty (silent)") : juce::String (n) + (n == 1 ? " sound" : " sounds  RR"),
                label.withTrimmedLeft (10).withTrimmedTop (label.getHeight() / 2 + 2), juce::Justification::topLeft);

    // the variations as small waveforms
    area.removeFromLeft (6);
    if (n == 0)
    {
        g.setColour (theme::dim.withAlpha (0.6f));
        g.setFont (theme::mono (10.5f));
        g.drawText ("drop one-shots here", area, juce::Justification::centredLeft);
        return;
    }
    const int shown = std::min (n, 8);
    const int gap = 4;
    const int w = std::min (110, (area.getWidth() - gap * (shown - 1)) / shown);
    for (int i = 0; i < shown; ++i)
    {
        auto cell = area.removeFromLeft (w).reduced (0, 2);
        area.removeFromLeft (gap);
        g.setColour (theme::lcd);
        g.fillRoundedRectangle (cell.toFloat(), 3.0f);
        const auto& b = kit->sounds[(size_t) voice][(size_t) i];
        const int len = b.getNumSamples();
        if (len <= 0) continue;
        const float mid = (float) cell.getCentreY(), half = (float) cell.getHeight() * 0.45f;
        // show the first second at most, so short and long sounds stay comparable
        const int span = std::min (len, (int) kit->sampleRate);
        juce::Path p;
        for (int x = 0; x < cell.getWidth(); ++x)
        {
            const int s0 = span * x / cell.getWidth(), s1 = std::max (s0 + 1, span * (x + 1) / cell.getWidth());
            float pk = 0;
            for (int s = s0; s < s1 && s < len; ++s) pk = std::max (pk, std::abs (b.getSample (0, s)));
            const float y = juce::jmin (half, pk * half * 1.1f);
            p.addRectangle ((float) (cell.getX() + x), mid - y, 1.0f, std::max (1.0f, 2.0f * y));
        }
        g.setColour (colour.withAlpha (0.85f));
        g.fillPath (p);
    }
    if (n > shown)
    {
        g.setColour (theme::dim);
        g.setFont (theme::mono (10.0f));
        g.drawText ("+" + juce::String (n - shown), area, juce::Justification::centredLeft);
    }
}

void KitEditor::VoiceRow::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasDraggedSinceMouseDown())
        owner.proc.auditionKitVoice (owner.proc.getEditedKit(), voice);
}

//==============================================================================
KitEditor::KitEditor (BeatFlipProcessor& p) : proc (p)
{
    addAndMakeVisible (list);
    list.setModel (this);
    list.setRowHeight (30);
    list.setColour (juce::ListBox::backgroundColourId, theme::lcd);
    list.setColour (juce::ListBox::outlineColourId, theme::outline);
    list.setOutlineThickness (1);

    for (auto* b : { &newBtn, &importBtn, &sampleBtn, &deleteBtn, &folderBtn, &rescanBtn, &useBtn, &closeBtn })
        addAndMakeVisible (*b);
    newBtn.setTooltip ("New empty kit");
    importBtn.setTooltip ("Import a folder of one-shots as a kit (sorted into voices by name and sound)");
    sampleBtn.setTooltip ("Save the drums cut from the current sample (AI stems) as a kit of your own");
    deleteBtn.setTooltip ("Move the kit to the trash");
    folderBtn.setTooltip ("Open the kit folder in Explorer / Finder");
    rescanBtn.setTooltip ("Reload the kits after editing their folders by hand");
    useBtn.setTooltip ("Make this the kit of the beat (KIT box)");
    newBtn.onClick = [this] { newKit(); };
    importBtn.onClick = [this] { importFolder(); };
    sampleBtn.onClick = [this] { proc.saveSampleKitAsKit(); };
    deleteBtn.onClick = [this] { deleteKit(); };
    rescanBtn.onClick = [this] { proc.rescanKits(); };
    folderBtn.onClick = [this]
    {
        auto* info = proc.getUserKitInfo (proc.getEditedKit());
        auto f = info != nullptr ? info->folder : userkits::root();
        f.createDirectory();
        f.startAsProcess();
    };
    useBtn.onClick = [this] { if (onUseKit) onUseKit (proc.getEditedKit()); };
    closeBtn.onClick = [this] { if (onClose) onClose(); };

    for (int v = 0; v < userkits::numVoices; ++v)
    {
        rows.push_back (std::make_unique<VoiceRow> (*this, v));
        addAndMakeVisible (*rows.back());
    }
    proc.addChangeListener (this);
    refresh();
}

KitEditor::~KitEditor()
{
    proc.removeChangeListener (this);
}

void KitEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void KitEditor::refresh()
{
    if (seenVersion != proc.getKitsVersion())
    {
        seenVersion = proc.getKitsVersion();
        list.updateContent();
    }
    const auto& kits = proc.getUserKitInfos();
    for (int i = 0; i < (int) kits.size(); ++i)
        if (kits[(size_t) i].id == proc.getEditedKit() && ! list.isRowSelected (i))
            list.selectRow (i, false, true);

    const bool hasKit = proc.getUserKitInfo (proc.getEditedKit()) != nullptr;
    for (auto& r : rows)
    {
        r->setEnabled (hasKit);
        r->setVisible (hasKit);
    }
    deleteBtn.setEnabled (hasKit);
    useBtn.setEnabled (hasKit);
    sampleBtn.setEnabled (proc.canSaveSampleKit());
    useBtn.setToggleState (hasKit && proc.params.kit == proc.getEditedKit(), juce::dontSendNotification);
    list.repaint();
    repaint();
}

//==============================================================================
int KitEditor::getNumRows()
{
    return (int) proc.getUserKitInfos().size();
}

void KitEditor::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    const auto& kits = proc.getUserKitInfos();
    if (! juce::isPositiveAndBelow (row, (int) kits.size())) return;
    const auto& k = kits[(size_t) row];
    if (selected)
    {
        g.setColour (theme::accent.withAlpha (0.14f));
        g.fillRect (0, 0, w, h);
        g.setColour (theme::accent);
        g.fillRect (0, 0, 3, h);
    }
    g.setFont (theme::mono (12.0f, selected));
    g.setColour (selected ? theme::accent : theme::text);
    g.drawText (k.name.toUpperCase(), 10, 0, w - 60, h, juce::Justification::centredLeft, true);

    // tiny voice map: one dot per voice that has sounds
    for (int v = 0; v < userkits::numVoices; ++v)
    {
        g.setColour (k.counts[(size_t) v] > 0 ? voiceColours[v] : theme::outline);
        g.fillEllipse ((float) (w - 52 + v * 9), (float) h * 0.5f - 3.0f, 6.0f, 6.0f);
    }
    if (proc.params.kit == k.id)
    {
        g.setColour (theme::accent);
        g.setFont (theme::mono (9.0f, true));
        g.drawText ("IN USE", w - 110, 0, 54, h, juce::Justification::centredRight);
    }
}

void KitEditor::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    const auto& kits = proc.getUserKitInfos();
    if (juce::isPositiveAndBelow (row, (int) kits.size()))
        proc.setEditedKit (kits[(size_t) row].id);
}

//==============================================================================
void KitEditor::newKit()
{
    auto* w = new juce::AlertWindow ("New kit", "Name of the kit:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", userkits::uniqueName ("My kit"));
    w->addButton ("Create", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<KitEditor> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
    {
        const auto name = w->getTextEditorContents ("name");
        if (result == 1 && safe != nullptr)
            safe->proc.createKit (name);
    }), true);
}

void KitEditor::importFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a folder with one-shots",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (fc.getResult().isDirectory())
                                  proc.importKitFolder (fc.getResult());
                          });
}

void KitEditor::addFilesTo (int voice)
{
    chooser = std::make_unique<juce::FileChooser> ("Add one-shots to " + userkits::voiceLabel (voice),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, voice] (const juce::FileChooser& fc)
                          {
                              if (fc.getResults().size() > 0)
                                  proc.addKitSounds (proc.getEditedKit(), voice, fc.getResults());
                          });
}

void KitEditor::deleteKit()
{
    auto* info = proc.getUserKitInfo (proc.getEditedKit());
    if (info == nullptr) return;
    const int id = info->id;
    juce::Component::SafePointer<KitEditor> safe (this);
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Delete kit",
                                        "Move the kit '" + info->name + "' and its sounds to the trash?",
                                        "Delete", "Cancel", this,
                                        juce::ModalCallbackFunction::create ([safe, id] (int result)
                                        {
                                            if (result == 1 && safe != nullptr) safe->proc.deleteKit (id);
                                        }));
}

//==============================================================================
int KitEditor::voiceAt (juce::Point<int> p) const
{
    for (int v = 0; v < (int) rows.size(); ++v)
        if (rows[(size_t) v]->isVisible() && rows[(size_t) v]->getBounds().contains (p)) return v;
    return -1;
}

bool KitEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
    {
        const juce::File file (f);
        if (file.isDirectory() || userkits::isAudioFile (file)) return true;
    }
    return false;
}

void KitEditor::fileDragMove (const juce::StringArray&, int x, int y)
{
    const int v = voiceAt ({ x, y });
    if (v != hoverVoice) { hoverVoice = v; repaint(); for (auto& r : rows) r->repaint(); }
}

void KitEditor::filesDropped (const juce::StringArray& paths, int x, int y)
{
    dropHover = false;
    const int voice = voiceAt ({ x, y });
    hoverVoice = -1;
    repaint();
    for (auto& r : rows) r->repaint();

    auto files = toFiles (paths);
    const bool hasKit = proc.getUserKitInfo (proc.getEditedKit()) != nullptr;

    // a single folder dropped outside the rows (or with no kit yet) becomes a new kit
    if (files.size() == 1 && files[0].isDirectory() && (voice < 0 || ! hasKit))
    {
        proc.importKitFolder (files[0]);
        return;
    }
    if (! hasKit)
    {
        // loose files without a kit: make one for them
        proc.createKit ("My kit");
        juce::Component::SafePointer<KitEditor> safe (this);
        const int version = proc.getKitsVersion();
        // wait for the new kit, then add the files
        auto attempt = std::make_shared<std::function<void (int)>>();
        *attempt = [safe, files, version, attempt] (int tries)
        {
            if (safe == nullptr || tries > 100) return;
            if (safe->proc.getKitsVersion() != version && safe->proc.getUserKitInfo (safe->proc.getEditedKit()) != nullptr)
                safe->proc.addKitSounds (safe->proc.getEditedKit(), -1, files);
            else
                juce::Timer::callAfterDelay (50, [attempt, tries] { (*attempt) (tries + 1); });
        };
        (*attempt) (0);
        return;
    }
    proc.addKitSounds (proc.getEditedKit(), voice, files);
}

//==============================================================================
void KitEditor::paint (juce::Graphics& g)
{
    theme::drawModule (g, getLocalBounds().withTrimmedTop (8), "07 // MY KITS", theme::accent);

    // title of the selected kit
    auto* info = proc.getUserKitInfo (proc.getEditedKit());
    g.setFont (theme::mono (15.0f, true));
    g.setColour (theme::text);
    g.drawText (info != nullptr ? info->name.toUpperCase() : juce::String ("NO KIT SELECTED"), titleArea, juce::Justification::centredLeft, true);

    if (info == nullptr)
    {
        auto r = kitArea.withTrimmedTop (titleArea.getHeight() + 8).reduced (10);
        g.setColour (theme::outline);
        const float dash[] = { 6.0f, 4.0f };
        juce::Path p;
        p.addRoundedRectangle (r.toFloat(), 6.0f);
        juce::PathStrokeType (1.5f).createDashedStroke (p, p, dash, 2);
        g.fillPath (p);
        g.setColour (theme::dim);
        g.setFont (theme::mono (12.0f));
        g.drawFittedText ("Drop a folder of one-shots here: it becomes a kit.\n"
                          "Files are sorted into KICK / SNARE / HAT / OPEN HAT / RIM\n"
                          "by their names (kick, bd, snare, clap, hh, oh, rim, perc ...)\n"
                          "and, when the name says nothing, by their sound.\n\n"
                          "Or press NEW and drop files on each row.",
                          r.reduced (20), juce::Justification::centred, 8);
    }

    // status line
    auto msg = proc.getKitMessage();
    if (msg.isEmpty())
        msg = "Kits live in " + userkits::root().getFullPathName() + "  -  several sounds in a voice play in turn (round robin).";
    g.setFont (theme::mono (10.5f));
    g.setColour (proc.isKitTaskRunning() ? theme::accent : theme::dim);
    g.drawText (msg, messageArea, juce::Justification::centredLeft, true);

    if (dropHover)
    {
        g.setColour (theme::accent.withAlpha (0.07f));
        g.fillRect (getLocalBounds());
        g.setColour (theme::accent);
        g.drawRect (getLocalBounds(), 2);
    }
}

void KitEditor::resized()
{
    auto r = getLocalBounds().withTrimmedTop (8).reduced (12);
    r.removeFromTop (8);    // module caption
    messageArea = r.removeFromBottom (18);
    r.removeFromBottom (6);

    listArea = r.removeFromLeft (240);
    auto lb = listArea;
    auto buttons = lb.removeFromBottom (64);
    auto b1 = buttons.removeFromTop (30);
    buttons.removeFromTop (4);
    newBtn.setBounds (b1.removeFromLeft (64));
    b1.removeFromLeft (4);
    importBtn.setBounds (b1);
    auto b2 = buttons;
    sampleBtn.setBounds (b2.removeFromLeft (148));
    b2.removeFromLeft (4);
    rescanBtn.setBounds (b2);
    lb.removeFromBottom (6);
    list.setBounds (lb);

    r.removeFromLeft (12);
    kitArea = r;
    auto top = r.removeFromTop (30);
    closeBtn.setBounds (top.removeFromRight (64));
    top.removeFromRight (6);
    folderBtn.setBounds (top.removeFromRight (96));
    top.removeFromRight (6);
    deleteBtn.setBounds (top.removeFromRight (64));
    top.removeFromRight (6);
    useBtn.setBounds (top.removeFromRight (110));
    top.removeFromRight (8);
    titleArea = top;
    r.removeFromTop (8);

    const int rowH = std::min (52, (r.getHeight() - 4 * 5) / 5);
    for (auto& row : rows)
    {
        row->setBounds (r.removeFromTop (rowH));
        r.removeFromTop (5);
    }
}
