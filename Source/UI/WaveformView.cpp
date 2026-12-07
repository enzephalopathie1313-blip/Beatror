#include "WaveformView.h"

void Peaks::compute (const juce::AudioBuffer<float>& b, int numColumns, const void* newKey)
{
    if (key == newKey && width == numColumns) return;
    key = newKey;
    width = numColumns;
    lo.assign ((size_t) std::max (0, numColumns), 0.0f);
    hi.assign ((size_t) std::max (0, numColumns), 0.0f);
    const int len = b.getNumSamples();
    if (numColumns <= 0 || len <= 0) return;

    const int chans = std::min (2, b.getNumChannels());
    for (int x = 0; x < numColumns; ++x)
    {
        const int s0 = (int) ((juce::int64) x * len / numColumns);
        const int s1 = std::max (s0 + 1, (int) ((juce::int64) (x + 1) * len / numColumns));
        float mn = 0, mx = 0;
        const int stride = std::max (1, (s1 - s0) / 512);
        for (int s = s0; s < s1 && s < len; s += stride)
        {
            float v = 0;
            for (int ch = 0; ch < chans; ++ch) v += b.getSample (ch, s);
            v /= (float) chans;
            mn = std::min (mn, v);
            mx = std::max (mx, v);
        }
        lo[(size_t) x] = mn;
        hi[(size_t) x] = mx;
    }
}

static void drawPill (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, juce::Colour textCol, const juce::String& t)
{
    g.setColour (fill);
    g.fillRect (r);
    g.setColour (textCol);
    g.setFont (theme::mono (11.0f, true));
    g.drawText (t, r, juce::Justification::centred);
}

static void drawColumns (juce::Graphics& g, const Peaks& p, juce::Rectangle<int> area, int x0, int x1, juce::Colour c)
{
    const float mid = (float) area.getCentreY();
    const float scale = (float) area.getHeight() * 0.48f;
    g.setColour (c);
    for (int x = std::max (0, x0); x < std::min (x1, (int) p.hi.size()); ++x)
    {
        const float top = mid - p.hi[(size_t) x] * scale, bot = mid - p.lo[(size_t) x] * scale;
        g.fillRect ((float) (area.getX() + x), top, 1.0f, std::max (1.0f, bot - top));
    }
}

//==============================================================================
WaveformView::WaveformView()
{
    setBufferedToImage (true);
    playheadLine.setInterceptsMouseClicks (false, false);
    playheadLine.setBufferedToImage (true);
    addChildComponent (playheadLine);
}

void WaveformView::placePlayhead()
{
    const auto* buf = currentBuffer();
    const bool show = render != nullptr && buf != nullptr && buf->getNumSamples() > 0 && busyText.isEmpty();
    playheadLine.setVisible (show);
    if (! show) return;
    const auto area = getLocalBounds().reduced (2, 2);
    const int x = area.getX() + (int) std::lround (playhead / buf->getNumSamples() * area.getWidth());
    playheadLine.setBounds (x - 6, area.getY(), 7, area.getHeight());
}

void WaveformView::setSource (std::shared_ptr<const bf::Analysis> a) { if (a == analysis) return; analysis = a; repaint(); placePlayhead(); }

void WaveformView::setRender (std::shared_ptr<const bf::Render> r, bf::Stem s)
{
    if (r == render && stem == (s == bf::Stem::chopsMidi ? bf::Stem::chops : (s == bf::Stem::drumsMidi ? bf::Stem::drums : s))) return;
    render = r;
    stem = s == bf::Stem::chopsMidi ? bf::Stem::chops : (s == bf::Stem::drumsMidi ? bf::Stem::drums : s);
    repaint();
    placePlayhead();
}

void WaveformView::setPlayhead (double pos)
{
    if (std::abs (pos - playhead) < 1.0) return;
    playhead = pos;
    placePlayhead();
}

void WaveformView::setBusyText (const juce::String& t)
{
    if (t == busyText) return;
    busyText = t;
    repaint();
    placePlayhead();
}

const juce::AudioBuffer<float>* WaveformView::currentBuffer() const
{
    if (render != nullptr)
        return stem == bf::Stem::noDrums ? &render->noDrums
             : stem == bf::Stem::drums   ? &render->drums
             : stem == bf::Stem::chops   ? &render->chops
                                         : &render->beat;
    if (analysis != nullptr)
        return &analysis->audio;
    return nullptr;
}

void WaveformView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    g.setColour (theme::lcd);
    g.fillRoundedRectangle (bounds.toFloat(), 4.0f);
    g.setColour (juce::Colours::white.withAlpha (0.03f));
    for (int y = bounds.getY() + 10; y < bounds.getBottom(); y += 20) g.fillRect (bounds.getX(), y, bounds.getWidth(), 1);
    for (int x = bounds.getX() + 10; x < bounds.getRight(); x += 20) g.fillRect (x, bounds.getY(), 1, bounds.getHeight());

    auto area = bounds.reduced (2, 2);
    const auto* buf = currentBuffer();

    if (buf == nullptr)
    {
        g.setColour (theme::dim);
        g.setFont (theme::mono (15.0f));
        if (busyText.isNotEmpty())
            g.drawText (busyText, area, juce::Justification::centred);
        else
        {
            g.drawText ("1.  DROP A SAMPLE HERE  (or press LOAD)", area.withTrimmedBottom (area.getHeight() / 2 - 4), juce::Justification::centredBottom);
            g.drawText ("2.  PRESS GENERATE  (Enter)", area.withTrimmedTop (area.getHeight() / 2 - 10).withHeight (24), juce::Justification::centred);
            g.setFont (theme::mono (12.0f));
            g.drawText ("Your own drums: drop a FOLDER of one-shots here, or KIT -> + ADD MY KIT",
                        area.withTrimmedTop (area.getHeight() / 2 + 26).withHeight (20), juce::Justification::centred);
        }
        g.setColour (theme::outline);
        g.drawRoundedRectangle (bounds.toFloat().reduced (0.5f), 4.0f, 1.0f);
        return;
    }

    const int w = area.getWidth();
    peaks.compute (*buf, w, buf);
    const double len = buf->getNumSamples();
    auto xOf = [&] (double s) { return (int) std::round (s / len * w); };

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);

    if (render != nullptr && stem != bf::Stem::chops)
    {
        const double spBar = render->samplesPerBar();
        for (auto& sec : render->sections)
        {
            const int x0 = xOf (sec.startBar * spBar), x1 = xOf ((sec.startBar + sec.numBars) * spBar);
            const auto c = theme::sectionColour (sec.letter);
            g.setColour (c.withAlpha (0.06f));
            g.fillRect (area.getX() + x0, area.getY(), x1 - x0, area.getHeight());
            drawColumns (g, peaks, area.reduced (0, 22).withTrimmedBottom (-12), x0, x1, c);
        }
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        for (int b = 1; b < render->numBars; ++b)
            g.fillRect ((float) (area.getX() + xOf (b * spBar)), (float) area.getY() + 26, 1.0f, (float) area.getHeight() - 26);
        for (auto& sec : render->sections)
        {
            const int x0 = xOf (sec.startBar * spBar);
            if (sec.startBar > 0)
            {
                g.setColour (theme::bg.withAlpha (0.9f));
                g.fillRect (area.getX() + x0 - 1, area.getY(), 2, area.getHeight());
            }
            drawPill (g, { (float) (area.getX() + x0 + 6), (float) area.getY() + 6, 78.0f, 16.0f },
                      theme::sectionColour (sec.letter), theme::bg,
                      juce::String::charToString ((juce::juce_wchar) sec.letter) + " / BAR " + juce::String (sec.startBar + 1));
        }
    }
    else if (render != nullptr)
    {
        // chops file: alternate shades, numbered
        const auto& offs = render->chopFileOffsets;
        for (size_t i = 0; i < offs.size(); ++i)
        {
            const int x0 = xOf (offs[i]);
            const int x1 = i + 1 < offs.size() ? xOf (offs[i + 1]) : w;
            const auto c = (i % 2 == 0) ? theme::accent : theme::accent.withMultipliedSaturation (0.4f);
            g.setColour (c.withAlpha (i % 2 == 0 ? 0.06f : 0.02f));
            g.fillRect (area.getX() + x0, area.getY(), x1 - x0, area.getHeight());
            drawColumns (g, peaks, area.reduced (0, 22).withTrimmedBottom (-12), x0, x1, c);
            g.setColour (theme::bg);
            g.fillRect (area.getX() + x0, area.getY(), 1, area.getHeight());
            if (x1 - x0 > 18)
            {
                g.setColour (theme::dim);
                g.setFont (theme::mono (10.5f, true));
                g.drawText (juce::String ((int) i + 1), area.getX() + x0 + 4, area.getY() + 6, 30, 14, juce::Justification::left);
            }
        }
    }
    else
    {
        drawColumns (g, peaks, area.reduced (0, 22).withTrimmedBottom (-12), 0, w, theme::lcdText.withAlpha (0.75f));
        if (analysis != nullptr)
        {
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            for (int b = 0; b < analysis->numBars(); ++b)
            {
                const int x = xOf (analysis->beats[(size_t) analysis->barBeat[(size_t) b]]);
                g.fillRect ((float) (area.getX() + x), (float) area.getY() + 26, 1.0f, (float) area.getHeight() - 26);
            }
        }
    }

    // stem label
    juce::String label = render == nullptr ? "SAMPLE" : bf::stemLabel (stem).toUpperCase();
    if (render == nullptr && analysis != nullptr)
        label << " / " << juce::String (analysis->bpm, 1) << " BPM";
    const float lw = (float) juce::GlyphArrangement::getStringWidthInt (theme::mono (11.0f, true), label) + 16.0f;
    drawPill (g, { (float) area.getRight() - lw - 6, (float) area.getY() + 6, lw, 16.0f }, theme::text, theme::bg, label);


    if (busyText.isNotEmpty())
    {
        g.setColour (theme::bg.withAlpha (0.65f));
        g.fillRect (area);
        g.setColour (theme::accent);
        g.setFont (theme::mono (16.0f, true));
        g.drawText (busyText, area, juce::Justification::centred);
    }

    g.setColour (theme::outline);
    g.drawRoundedRectangle (bounds.toFloat().reduced (0.5f), 4.0f, 1.0f);
}

void WaveformView::seekFrom (const juce::MouseEvent& e)
{
    const auto* buf = currentBuffer();
    if (render == nullptr || buf == nullptr || onSeek == nullptr) return;
    const double frac = juce::jlimit (0.0, 1.0, (e.position.x - 2.0) / (getWidth() - 4.0));
    onSeek (frac * buf->getNumSamples());
}

void WaveformView::mouseDown (const juce::MouseEvent& e) { seekFrom (e); }
void WaveformView::mouseDrag (const juce::MouseEvent& e) { seekFrom (e); }

//==============================================================================
void OverviewView::setSource (std::shared_ptr<const bf::Analysis> a) { if (a == analysis) return; analysis = a; repaint(); }

void OverviewView::setRender (std::shared_ptr<const bf::Render> r, bf::Stem s)
{
    render = r;
    stem = s;
    chopLetters.clear();
    if (r != nullptr)
    {
        chopLetters.assign (r->chopList.size(), 0);
        for (auto& u : r->uses)
        {
            const int bar = (int) (u.outStart / r->samplesPerBar());
            for (auto& sec : r->sections)
                if (bar >= sec.startBar && bar < sec.startBar + sec.numBars && chopLetters[(size_t) u.chop] == 0)
                    chopLetters[(size_t) u.chop] = sec.letter;
        }
    }
    lastActive = -2;
    repaint();
}

int OverviewView::activeChop() const
{
    if (render == nullptr) return -1;
    if (stem == bf::Stem::chops)
    {
        for (size_t i = render->chopFileOffsets.size(); i-- > 0;)
            if (playhead >= render->chopFileOffsets[i]) return (int) i;
        return -1;
    }
    for (auto& u : render->uses)
        if (playhead >= u.outStart && playhead < u.outStart + u.outLength) return u.chop;
    return -1;
}

void OverviewView::setPlayhead (double pos)
{
    playhead = pos;
    const int a = activeChop();
    if (a != lastActive) { lastActive = a; repaint(); }
}

void OverviewView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    g.setColour (theme::lcd);
    g.fillRoundedRectangle (bounds.toFloat(), 3.0f);
    if (analysis == nullptr) return;

    auto area = bounds.reduced (2, 2);
    const int w = area.getWidth();
    peaks.compute (analysis->audio, w, analysis.get());
    const double len = analysis->audio.getNumSamples();

    drawColumns (g, peaks, area, 0, w, theme::dim.withAlpha (0.45f));

    if (render != nullptr)
    {
        for (size_t i = 0; i < render->chopList.size(); ++i)
        {
            const auto& c = render->chopList[i];
            const int x0 = (int) (c.srcStart / len * w), x1 = std::max (x0 + 1, (int) ((c.srcStart + c.srcLength) / len * w));
            const auto col = theme::sectionColour (chopLetters.empty() ? 'A' : (chopLetters[i] ? chopLetters[i] : 'A'));
            const bool active = (int) i == lastActive;
            g.setColour (col.withAlpha (active ? 0.45f : 0.18f));
            g.fillRect (area.getX() + x0, area.getY(), x1 - x0, area.getHeight());
            drawColumns (g, peaks, area, x0, x1, active ? col.brighter (0.3f) : col);
        }
    }
}
