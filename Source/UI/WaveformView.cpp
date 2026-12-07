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
    g.fillRoundedRectangle (bounds.toFloat(), 12.0f);

    auto area = bounds.reduced (2, 2);
    const auto* buf = currentBuffer();

    if (buf == nullptr)
    {
        if (busyText.isNotEmpty())
        {
            g.setColour (theme::dim);
            g.setFont (theme::font (15.0f));
            g.drawText (busyText, area, juce::Justification::centred);
            return;
        }
        // empty: one dashed drop zone and one sentence
        auto zone = area.reduced (18).toFloat();
        juce::Path p;
        p.addRoundedRectangle (zone, 10.0f);
        const float dash[] = { 5.0f, 5.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (p, p, dash, 2);
        g.setColour (theme::outline.brighter (0.25f));
        g.fillPath (p);
        g.setColour (theme::text);
        g.setFont (theme::font (17.0f));
        g.drawText ("Drop a sample", area.withTrimmedBottom (area.getHeight() / 2), juce::Justification::centredBottom);
        g.setColour (theme::dim);
        g.setFont (theme::font (13.5f));
        g.drawText ("or a folder of one-shots to make it your drum kit",
                    area.withTrimmedTop (area.getHeight() / 2 + 6).withHeight (22), juce::Justification::centredTop);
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
            drawColumns (g, peaks, area.reduced (0, 30), x0, x1, c.withAlpha (0.6f));
        }
        // every chop hit: a small tick under the waveform, so the cutting is visible
        if (render->params.mode == bf::Mode::chops && render->uses.size() < 4000)
        {
            g.setColour (theme::text.withAlpha (0.35f));
            for (auto& u : render->uses)
                g.fillRect ((float) (area.getX() + xOf (u.outStart)), (float) area.getBottom() - 12.0f, 1.0f, 6.0f);
        }
        for (auto& sec : render->sections)
        {
            const int x0 = xOf (sec.startBar * spBar);
            if (sec.startBar > 0)
            {
                g.setColour (theme::bg.withAlpha (0.8f));
                g.fillRect (area.getX() + x0, area.getY(), 1, area.getHeight());
            }
            g.setColour (theme::sectionColour (sec.letter));
            g.setFont (theme::font (12.0f, true));
            g.drawText (juce::String::charToString ((juce::juce_wchar) sec.letter), area.getX() + x0 + 10, area.getY() + 8, 20, 14,
                        juce::Justification::centredLeft);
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
            drawColumns (g, peaks, area.reduced (0, 30), x0, x1, c.withAlpha (0.6f));
            g.setColour (theme::bg);
            g.fillRect (area.getX() + x0, area.getY(), 1, area.getHeight());
            if (x1 - x0 > 18)
            {
                g.setColour (theme::dim);
                g.setFont (theme::font (11.5f));
                g.drawText (juce::String ((int) i + 1), area.getX() + x0 + 6, area.getY() + 8, 30, 14, juce::Justification::left);
            }
        }
    }
    else
    {
        drawColumns (g, peaks, area.reduced (0, 30), 0, w, theme::lcdText.withAlpha (0.6f));
    }

    // stem label
    const juce::String label = render == nullptr ? juce::String ("Sample") : bf::stemLabel (stem);
    g.setColour (theme::dim);
    g.setFont (theme::font (12.0f));
    g.drawText (label, area.withTrimmedRight (12).withTrimmedTop (8).withHeight (14), juce::Justification::centredRight);


    if (busyText.isNotEmpty())
    {
        g.setColour (theme::lcd.withAlpha (0.75f));
        g.fillRect (area);
        g.setColour (theme::text);
        g.setFont (theme::font (15.0f));
        g.drawText (busyText, area, juce::Justification::centred);
    }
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
