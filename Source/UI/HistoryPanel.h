#pragma once

#include "Theme.h"
#include "PluginProcessor.h"
#include <set>

/** History / Favorites list: generations grouped by sample. Click to recall, star to favourite. */
class HistoryPanel : public juce::Component,
                     private juce::ListBoxModel,
                     private juce::ChangeListener
{
public:
    explicit HistoryPanel (BeatFlipProcessor&);
    ~HistoryPanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    void refresh();

private:
    struct Row
    {
        bool header = false;
        juce::String group, title;
        int count = 0;
        int entry = -1;     // index into history entries
    };

    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void rebuild();

    BeatFlipProcessor& proc;
    juce::TextButton historyTab { "History" }, favTab { "Favorites" };
    juce::TextEditor search;
    juce::ListBox list;
    std::vector<Row> rows;
    std::set<juce::String> expanded;
    juce::String lastAutoExpanded;
};
