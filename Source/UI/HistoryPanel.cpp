#include "HistoryPanel.h"
#include <map>

HistoryPanel::HistoryPanel (BeatFlipProcessor& p) : proc (p)
{
    for (auto* b : { &historyTab, &favTab })
    {
        addAndMakeVisible (*b);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (101);
        b->onClick = [this] { rebuild(); };
    }
    historyTab.setConnectedEdges (juce::Button::ConnectedOnRight);
    favTab.setConnectedEdges (juce::Button::ConnectedOnLeft);
    historyTab.setToggleState (true, juce::dontSendNotification);

    addAndMakeVisible (search);
    search.setTextToShowWhenEmpty ("Search", theme::dim);
    search.setFont (theme::mono (14.0f));
    search.setIndents (8, 6);
    search.onTextChange = [this] { rebuild(); };

    addAndMakeVisible (list);
    list.setModel (this);
    list.setRowHeight (30);
    list.setOutlineThickness (0);

    proc.history.addChangeListener (this);
    proc.addChangeListener (this);
    rebuild();
}

HistoryPanel::~HistoryPanel()
{
    proc.history.removeChangeListener (this);
    proc.removeChangeListener (this);
}

void HistoryPanel::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto tabs = r.removeFromTop (34);
    historyTab.setBounds (tabs.removeFromLeft (tabs.getWidth() / 2));
    favTab.setBounds (tabs);
    r.removeFromTop (8);
    search.setBounds (r.removeFromTop (32));
    r.removeFromTop (8);
    list.setBounds (r.reduced (2, 6));
}

void HistoryPanel::paint (juce::Graphics& g)
{
    // a drawer over the stage: a soft shadow, then the panel
    juce::DropShadow (juce::Colours::black.withAlpha (0.5f), 24, {}).drawForRectangle (g, getLocalBounds().reduced (8));
    theme::drawModule (g, getLocalBounds(), {}, theme::dim);
    auto ri = getLocalBounds().reduced (12).withTrimmedTop (82);
    auto r = ri.toFloat();

    if (rows.empty())
    {
        g.setColour (theme::dim);
        g.setFont (theme::mono (14.0f));
        g.drawFittedText (favTab.getToggleState() ? "Nothing liked yet.\nPress the heart to keep a beat."
                                                  : "Your beats appear here.",
                          r.reduced (16).toNearestInt(), juce::Justification::centredTop, 3);
    }
}

void HistoryPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &proc)
    {
        // expand the group of the current sample once
        if (auto a = proc.getAnalysis())
        {
            const auto path = a->file.getFullPathName();
            if (path != lastAutoExpanded)
            {
                lastAutoExpanded = path;
                expanded.insert (path);
                rebuild();
                return;
            }
        }
        list.repaint();
        return;
    }
    rebuild();
}

void HistoryPanel::refresh() { rebuild(); }

void HistoryPanel::rebuild()
{
    rows.clear();
    const auto& entries = proc.history.getEntries();
    const bool favOnly = favTab.getToggleState();
    const auto query = search.getText().trim();

    std::vector<juce::String> order;
    std::map<juce::String, std::vector<int>> groups;
    std::map<juce::String, juce::String> names;
    for (int i = 0; i < (int) entries.size(); ++i)
    {
        const auto& e = entries[(size_t) i];
        if (favOnly && ! e.favourite) continue;
        if (query.isNotEmpty() && ! e.sampleName.containsIgnoreCase (query)) continue;
        if (groups.find (e.samplePath) == groups.end()) order.push_back (e.samplePath);
        groups[e.samplePath].push_back (i);
        names[e.samplePath] = e.sampleName;
    }

    for (auto& path : order)
    {
        Row h;
        h.header = true;
        h.group = path;
        h.title = names[path];
        h.count = (int) groups[path].size();
        rows.push_back (h);
        if (expanded.count (path) || query.isNotEmpty())
            for (int idx : groups[path])
            {
                Row r;
                r.group = path;
                r.entry = idx;
                rows.push_back (r);
            }
    }
    list.updateContent();
    list.repaint();
    repaint();
}

void HistoryPanel::paintListBoxItem (int rowIndex, juce::Graphics& g, int w, int h, bool)
{
    if (rowIndex < 0 || rowIndex >= (int) rows.size()) return;
    const auto& row = rows[(size_t) rowIndex];
    const auto& entries = proc.history.getEntries();

    if (row.header)
    {
        g.setColour (theme::panel2);
        g.fillRect (0, 1, w, h - 2);
        const bool open = expanded.count (row.group) > 0;
        juce::Path tri;
        if (open) tri.addTriangle (10, 12, 18, 12, 14, 18);
        else      tri.addTriangle (11, 10, 11, 20, 17, 15);
        g.setColour (theme::dim);
        g.fillPath (tri);
        g.setColour (theme::text);
        g.setFont (theme::mono (13.5f, true));
        g.drawText (row.title, 26, 0, w - 64, h, juce::Justification::centredLeft, true);
        g.setColour (theme::dim);
        g.setFont (theme::mono (12.5f));
        g.drawText (juce::String (row.count), w - 36, 0, 28, h, juce::Justification::centredRight);
        return;
    }

    if (row.entry < 0 || row.entry >= (int) entries.size()) return;
    const auto& e = entries[(size_t) row.entry];
    const bool current = e.id == proc.getCurrentEntryId();

    if (current)
    {
        g.setColour (theme::accent.withAlpha (0.12f));
        g.fillRect (0, 0, w, h);
        g.setColour (theme::accent);
        g.fillRect (0, 0, 3, h);
    }

    // star
    {
        juce::Path star;
        star.addStar ({ 16.0f, (float) h * 0.5f }, 5, 3.0f, 7.0f);
        if (e.favourite) { g.setColour (theme::accent2); g.fillPath (star); }
        else { g.setColour (theme::dim.withAlpha (0.6f)); g.strokePath (star, juce::PathStrokeType (1.0f)); }
    }

    // play triangle
    juce::Path tri;
    tri.addTriangle (34, (float) h * 0.5f - 5, 34, (float) h * 0.5f + 5, 42, (float) h * 0.5f);
    g.setColour (current ? theme::accent : theme::dim);
    g.fillPath (tri);

    g.setColour (theme::text);
    g.setFont (theme::mono (13.0f, current));
    g.drawText ("#" + juce::String (e.number) + "  " + e.timeText(), 50, 0, 110, h, juce::Justification::centredLeft);
    g.setColour (theme::dim);
    g.setFont (theme::mono (12.5f));
    g.drawText (e.describe(), 150, 0, w - 156, h, juce::Justification::centredRight);
}

void HistoryPanel::listBoxItemClicked (int rowIndex, const juce::MouseEvent& ev)
{
    if (rowIndex < 0 || rowIndex >= (int) rows.size()) return;
    const auto row = rows[(size_t) rowIndex];

    if (row.header)
    {
        if (expanded.count (row.group)) expanded.erase (row.group);
        else expanded.insert (row.group);
        rebuild();
        return;
    }

    const auto& entries = proc.history.getEntries();
    if (row.entry < 0 || row.entry >= (int) entries.size()) return;
    const auto entry = entries[(size_t) row.entry];

    if (ev.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (1, entry.favourite ? "Remove from favourites" : "Add to favourites");
        m.addItem (2, "Delete from history");
        m.showMenuAsync (juce::PopupMenu::Options(), [this, id = entry.id] (int r)
        {
            if (r == 1) proc.toggleFavourite (id);
            if (r == 2) proc.deleteEntry (id);
        });
        return;
    }

    if (ev.x < 28)
        proc.toggleFavourite (entry.id);
    else
        proc.recall (entry);
}
