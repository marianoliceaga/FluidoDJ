#include "ui/WaveformViews.h"

#include "ui/BatiLookAndFeel.h"

namespace bati
{

namespace
{
    constexpr float dimLevel       = 0.5f;  // brightness of the peak layer behind the loudness layer
    constexpr float loudnessScale  = 1.7f;  // the loudness layer, relative to the measured RMS
    constexpr double nudgePerPixel = 0.0004; // 200 px of drag = 8 % speed change
    constexpr double maxNudge      = 0.08;

    /** Peak, loudness and colour of the bins covering [startBin, endBin).

        The colour mixes the three frequency bands: lows red/orange, mids green, highs
        blue; a kick with hats comes out yellow-white, a bassline alone red.
    */
    WaveformOverview::Column columnFor (const LoadedTrack& track, int startBin, int endBin, juce::Colour fallback)
    {
        startBin = juce::jmax (0, startBin);
        endBin   = juce::jmin (track.getNumBins(), juce::jmax (endBin, startBin + 1));

        const auto hasBands = track.low.size() == track.peak.size();
        int maxPeak = 0, maxRms = 0;
        juce::int64 sumLow = 0, sumMid = 0, sumHigh = 0;

        // The height comes from the loudest bin; the colour from the average content,
        // so a column covering many bins (the whole-track view) keeps a clear colour.
        for (int b = startBin; b < endBin; ++b)
        {
            const auto i = (size_t) b;
            maxPeak = juce::jmax (maxPeak, (int) track.peak[i]);
            maxRms  = juce::jmax (maxRms, (int) track.rms[i]);

            if (hasBands)
            {
                sumLow  += track.low[i];
                sumMid  += track.mid[i];
                sumHigh += track.high[i];
            }
        }

        const auto peak = (float) maxPeak / 255.0f;
        WaveformOverview::Column column { peak, juce::jmin (peak, (float) maxRms / 255.0f * loudnessScale), fallback };

        // Kicks are short: averaged over a long column (the whole-track view) the lows
        // would fade next to the continuous mids and highs, so they are weighted up.
        const auto lowBoost = 1.0f + 0.5f * juce::jlimit (0.0f, 1.0f, (float) (endBin - startBin - 1) / 32.0f);
        const auto lowLevel = (float) sumLow * lowBoost, midLevel = (float) sumMid, highLevel = (float) sumHigh;
        const auto strongest = juce::jmax (lowLevel, midLevel, highLevel);

        if (hasBands && strongest > 0.0f)
        {
            // Squaring makes the dominant band stand out.
            const auto norm = [strongest] (float v) { const auto x = v / strongest; return x * x; };
            const auto l = norm (lowLevel), m = norm (midLevel), h = norm (highLevel);

            column.colour = juce::Colour::fromFloatRGBA (juce::jmin (1.0f, l * 1.00f + m * 0.10f + h * 0.12f),
                                                         juce::jmin (1.0f, l * 0.24f + m * 0.90f + h * 0.52f),
                                                         juce::jmin (1.0f, l * 0.10f + m * 0.26f + h * 1.00f), 1.0f);
        }

        return column;
    }

    juce::Colour dimmed (juce::Colour c)
    {
        return juce::Colour::fromFloatRGBA (c.getFloatRed() * dimLevel, c.getFloatGreen() * dimLevel, c.getFloatBlue() * dimLevel, 1.0f);
    }

    void drawMarker (juce::Graphics& g, float x, float height, juce::Colour colour)
    {
        g.setColour (colour);
        g.fillRect (x - 0.5f, 0.0f, 1.0f, height);

        juce::Path triangle;
        triangle.addTriangle (x - 5.0f, 0.0f, x + 5.0f, 0.0f, x, 6.0f);
        g.fillPath (triangle);
    }

    void drawPlayhead (juce::Graphics& g, float x, float height)
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRect (x - 2.0f, 0.0f, 4.0f, height);
        g.setColour (juce::Colours::white);
        g.fillRect (x - 1.0f, 0.0f, 2.0f, height);
    }

    //== Phrases and vocals ======================================================
    constexpr float overviewStripHeight = 7.0f, overviewVocalsHeight = 4.0f, vocalsHeight = 5.0f;

    juce::String phraseName (PhraseKind kind)
    {
        switch (kind)
        {
            case PhraseKind::intro:     return TRANS ("Intro");
            case PhraseKind::groove:    return TRANS ("Groove");
            case PhraseKind::build:     return TRANS ("Build-up");
            case PhraseKind::drop:      return TRANS ("Drop");
            case PhraseKind::breakdown: return TRANS ("Break");
            case PhraseKind::outro:     return TRANS ("Outro");
        }
        return {};
    }

    /** The strip of phrases across `area`, which shows the track from `leftTime`. With
        names when there is room; the name of a phrase that starts off the left edge stays
        in view. */
    void drawPhrases (juce::Graphics& g, juce::Rectangle<float> area, const PhraseMap& map, double leftTime,
                      double secondsPerPixel, double trackSeconds, bool names)
    {
        const auto& phrases = map.getPhrases();
        g.setFont (juce::FontOptions (juce::jmin (11.5f, area.getHeight() - 2.0f), juce::Font::bold));

        for (size_t i = 0; i < phrases.size(); ++i)
        {
            const auto end = i + 1 < phrases.size() ? phrases[i + 1].start : trackSeconds;
            const auto x1 = area.getX() + (float) ((phrases[i].start - leftTime) / secondsPerPixel);
            const auto x2 = area.getX() + (float) ((end - leftTime) / secondsPerPixel);
            if (x2 <= area.getX() || x1 >= area.getRight())
                continue;

            const auto colour = Palette::phrase (phrases[i].kind);
            const auto left = juce::jmax (area.getX(), x1), right = juce::jmin (area.getRight(), x2);
            const juce::Rectangle<float> box (left, area.getY(), juce::jmax (1.0f, right - left - 1.0f), area.getHeight());
            g.setColour (colour);
            g.fillRect (box);

            if (names)
            {
                g.setColour (colour.getPerceivedBrightness() > 0.68f ? Palette::background : juce::Colours::white);
                g.drawText (phraseName (phrases[i].kind), box.withTrimmedLeft (6.0f), juce::Justification::centredLeft, false);
            }
        }
    }

    void drawVocals (juce::Graphics& g, juce::Rectangle<float> area, const VocalMap& map, double leftTime, double secondsPerPixel)
    {
        g.setColour (Palette::vocals);
        for (const auto& s : map.getStretches())
        {
            const auto x1 = juce::jmax (area.getX(), area.getX() + (float) ((s.start - leftTime) / secondsPerPixel));
            const auto x2 = juce::jmin (area.getRight(), area.getX() + (float) ((s.end - leftTime) / secondsPerPixel));
            if (x2 > x1)
                g.fillRect (x1, area.getY(), juce::jmax (1.0f, x2 - x1), area.getHeight());
        }
    }

    /** Menu to correct the phrase at a time of the track. */
    void showPhraseMenu (juce::Component& owner, Deck& deck, double seconds)
    {
        const auto map = deck.getPhrases();
        const auto index = map.indexAt (seconds);
        if (index < 0)
            return;

        enum { moveStart = 100, removeIt };
        const auto kind = map.getPhrases()[(size_t) index].kind;
        // Where the playhead is now, not when the menu is answered: the track may be playing.
        const auto here = deck.nearestBeat (deck.getPositionSeconds());

        juce::PopupMenu menu;
        menu.addSectionHeader (TRANS ("Phrase"));
        for (int k = 0; k < numPhraseKinds; ++k)
        {
            juce::PopupMenu::Item item (phraseName ((PhraseKind) k));
            item.itemID = 1 + k;
            item.isTicked = (int) kind == k;
            item.colour = Palette::phrase ((PhraseKind) k).brighter (0.2f);
            menu.addItem (item);
        }
        menu.addSeparator();
        menu.addItem (moveStart, TRANS ("Start this phrase at the playhead"), map.canMoveStart (index, here));
        menu.addItem (removeIt, TRANS ("Delete this phrase"));

        juce::Component::SafePointer<juce::Component> safe (&owner);
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, &deck, map, index, here, kind, track = deck.getTrack()] (int result)
        {
            // Another track, or phrases that changed meanwhile: the answer is about the old ones.
            if (result == 0 || safe == nullptr || deck.getTrack() != track || deck.getPhrases() != map)
                return;

            if (result == moveStart)
                deck.editPhrases (map.withStart (index, here));
            else if (result == removeIt)
                deck.editPhrases (map.without (index));
            else if (result - 1 != (int) kind)
                deck.editPhrases (map.withKind (index, (PhraseKind) (result - 1)));
        });
    }
}

//== WaveformZoom ================================================================
void WaveformZoom::setSecondsVisible (double seconds)
{
    seconds = juce::jlimit (minSeconds, maxSeconds, seconds);

    if (! juce::approximatelyEqual (seconds, secondsVisible))
    {
        secondsVisible = seconds;
        sendChangeMessage();
    }
}

//== WaveformOverview ============================================================
WaveformOverview::WaveformOverview (Deck& d, const Settings& s, juce::Colour accentColour)
    : deck (d), settings (s), accent (accentColour)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    deck.addChangeListener (this);
    startTimerHz (30);
}

WaveformOverview::~WaveformOverview()
{
    deck.removeChangeListener (this);
}

void WaveformOverview::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (deck.getTrack() != imageTrack)
        buildColumns();

    repaint();
}

void WaveformOverview::resized()
{
    buildColumns();
}

void WaveformOverview::buildColumns()
{
    imageTrack = deck.getTrack();
    columns.clear();
    const auto w = getWidth();

    if (w <= 0 || imageTrack == nullptr || imageTrack->getNumBins() == 0)
        return;

    const auto binsPerPixel = (double) imageTrack->getNumBins() / w;
    columns.reserve ((size_t) w);

    for (int x = 0; x < w; ++x)
        columns.push_back (columnFor (*imageTrack, (int) (x * binsPerPixel), (int) ((x + 1) * binsPerPixel), accent));
}

void WaveformOverview::timerCallback()
{
    const auto length = deck.getLengthSeconds();
    const auto x = length > 0.0 ? (float) (deck.getDisplayPositionSeconds() / length * getWidth()) : 0.0f;

    if (std::abs (x - lastPlayheadX) >= 0.5f)
    {
        lastPlayheadX = x;
        repaint();
    }
}

void WaveformOverview::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (Palette::well);
    g.fillRoundedRectangle (bounds, 5.0f);

    const auto length = deck.getLengthSeconds();

    if (deck.getTrack() == nullptr || length <= 0.0)
    {
        g.setColour (Palette::outline);
        g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.0f);
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (13.5f));
        g.drawFittedText (emptyText, getLocalBounds().reduced (8, 2), juce::Justification::centred, 2);
        return;
    }

    const auto height = (float) getHeight();
    const auto& info = deck.getTrack()->info;
    const auto showPhrases = settings.getShowPhrases() && ! info.phrases.isEmpty();
    const auto showVocals = settings.getShowVocals() && ! info.vocals.getStretches().empty();
    const auto top = showVocals ? overviewVocalsHeight : 0.0f;
    const auto centreY = (top + height - (showPhrases ? overviewStripHeight : 0.0f)) * 0.5f;
    const auto halfHeight = centreY - top - 2.0f;
    const auto playheadX = (float) (deck.getDisplayPositionSeconds() / length * getWidth());

    // The part already played is drawn darker.
    for (size_t i = 0; i < columns.size(); ++i)
    {
        const auto& c = columns[i];
        const auto x = (float) i;
        const auto played = x < playheadX;
        const auto bright = played ? c.colour.withMultipliedBrightness (0.45f) : c.colour;

        g.setColour (played ? dimmed (bright) : dimmed (c.colour));
        g.fillRect (x, centreY - c.peak * halfHeight, 1.0f, juce::jmax (1.0f, c.peak * halfHeight * 2.0f));
        g.setColour (bright);
        g.fillRect (x, centreY - c.rms * halfHeight, 1.0f, c.rms * halfHeight * 2.0f);
    }

    const auto secondsPerPixel = length / juce::jmax (1, getWidth());
    if (showPhrases)
        drawPhrases (g, bounds.withTop (height - overviewStripHeight), info.phrases, 0.0, secondsPerPixel, length, false);
    if (showVocals)
        drawVocals (g, bounds.withHeight (overviewVocalsHeight), info.vocals, 0.0, secondsPerPixel);

    drawMarker (g, (float) (deck.getCuePointSeconds() / length * getWidth()), height, Palette::cue);

    // Loop and hotcues.
    if (deck.isLooping())
    {
        const auto x1 = (float) (deck.getLoopInSeconds() / length * getWidth());
        const auto x2 = (float) (deck.getLoopOutSeconds() / length * getWidth());
        g.setColour (Palette::accent.withAlpha (0.4f));
        g.fillRect (x1, 0.0f, juce::jmax (2.0f, x2 - x1), height);
    }

    const auto cues = deck.getHotcues();
    for (int i = 0; i < Deck::numHotcues; ++i)
        if (cues[(size_t) i] >= 0.0)
            drawMarker (g, (float) (cues[(size_t) i] / length * getWidth()), height, Palette::hotcue (i));

    drawPlayhead (g, playheadX, height);
}

void WaveformOverview::seekTo (float x)
{
    if (deck.getTrack() != nullptr && getWidth() > 0)
        deck.seekToSeconds (juce::jlimit (0.0f, 1.0f, x / (float) getWidth()) * deck.getLengthSeconds());
}

void WaveformOverview::mouseDown (const juce::MouseEvent& e)
{
    // A little taller than it looks, to be easier to hit.
    menuShown = e.mods.isPopupMenu() && settings.getShowPhrases() && ! deck.getPhrases().isEmpty()
             && e.position.y >= (float) getHeight() - 2.0f * overviewStripHeight;

    if (menuShown)
        showPhraseMenu (*this, deck, e.position.x / (float) juce::jmax (1, getWidth()) * deck.getLengthSeconds());
    else
        seekTo (e.position.x);
}

void WaveformOverview::mouseDrag (const juce::MouseEvent& e)
{
    if (! menuShown)
        seekTo (e.position.x);
}

//== ScrollingWaveform ===========================================================
ScrollingWaveform::ScrollingWaveform (Deck& d, WaveformZoom& z, const Settings& s, juce::Colour accentColour, juce::String name)
    : deck (d), zoom (z), settings (s), accent (accentColour), deckName (std::move (name))
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    zoom.addChangeListener (this);
    deck.addChangeListener (this);
}

ScrollingWaveform::~ScrollingWaveform()
{
    zoom.removeChangeListener (this);
    deck.removeChangeListener (this);
}

void ScrollingWaveform::changeListenerCallback (juce::ChangeBroadcaster*)
{
    repaint();
}

void ScrollingWaveform::setEmptyText (const juce::String& text)
{
    emptyText = text;
    repaint();
}

void ScrollingWaveform::setFocused (bool shouldBeFocused)
{
    if (focused != shouldBeFocused)
    {
        focused = shouldBeFocused;
        repaint();
    }
}

double ScrollingWaveform::secondsPerPixel() const
{
    return zoom.getSecondsVisible() / juce::jmax (1, getWidth());
}

float ScrollingWaveform::phraseStripHeight() const
{
    if (! settings.getShowPhrases() || deck.getTrack() == nullptr || deck.getTrack()->info.phrases.isEmpty())
        return 0.0f;
    return juce::jlimit (6.0f, 15.0f, (float) getHeight() * 0.18f);
}

void ScrollingWaveform::paint (juce::Graphics& g)
{
    const auto w = getWidth();
    const auto h = (float) getHeight();
    const auto centreX = w * 0.5f;
    const auto strip = phraseStripHeight();
    const auto soundHeight = h - strip; // the phrases go under the waveform, not over it
    const auto centreY = soundHeight * 0.5f;
    const auto bounds = getLocalBounds().toFloat();

    g.setColour (Palette::well);
    g.fillRoundedRectangle (bounds, 5.0f);

    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (0.0f, centreY - 0.5f, (float) w, 1.0f);

    const auto track = deck.getTrack();

    if (track != nullptr && track->getNumBins() > 0 && w > 0 && getHeight() > 0)
    {
        const auto spp = secondsPerPixel();
        const auto binsPerSecond = track->getBinsPerSecond();
        const auto position = deck.getDisplayPositionSeconds();
        const auto leftTime = position - centreX * spp;

        // The waveform is drawn one column per screen pixel (not per logical pixel), so
        // it stays sharp whatever the interface scale is.
        const auto scale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto pixelWidth  = juce::roundToInt ((float) w * scale) + 2;
        const auto pixelHeight = juce::jmax (1, juce::roundToInt (soundHeight * scale));
        const auto sppPixel = spp / scale;

        if (image.getWidth() != pixelWidth || image.getHeight() != pixelHeight)
            image = juce::Image (juce::Image::ARGB, pixelWidth, pixelHeight, true);

        columnBright.resize ((size_t) pixelWidth);
        columnDim.resize ((size_t) pixelWidth);
        columnPeak.resize ((size_t) pixelWidth);
        columnRms.resize ((size_t) pixelWidth);

        // Columns are aligned to a fixed time grid so the waveform doesn't shimmer
        // while it scrolls; only the drawing offset moves.
        const auto firstColumn = std::floor (leftTime / sppPixel);
        const auto offset = (float) ((firstColumn * sppPixel - leftTime) / sppPixel);
        const auto halfHeight = (float) pixelHeight * 0.5f - 3.0f * scale;
        const auto toNative = [] (juce::Colour c) { return (juce::uint32) c.getPixelARGB().getNativeARGB(); };

        for (int k = 0; k < pixelWidth; ++k)
        {
            const auto t0 = (firstColumn + k) * sppPixel;
            const auto startBin = (int) std::floor (t0 * binsPerSecond);
            const auto endBin   = (int) std::floor ((t0 + sppPixel) * binsPerSecond);
            const auto i = (size_t) k;

            if (endBin < 0 || startBin >= track->getNumBins())
            {
                columnPeak[i] = columnRms[i] = -1.0f;
                continue;
            }

            const auto column = columnFor (*track, startBin, endBin, accent);
            columnPeak[i]   = juce::jmax (0.5f, column.peak * halfHeight);
            columnRms[i]    = column.rms * halfHeight;
            columnBright[i] = toNative (column.colour);
            columnDim[i]    = toNative (dimmed (column.colour));
        }

        {
            juce::Image::BitmapData data (image, juce::Image::BitmapData::writeOnly);
            const auto middle = (float) pixelHeight * 0.5f;

            for (int y = 0; y < pixelHeight; ++y)
            {
                auto* line = (juce::uint32*) data.getLinePointer (y);
                const auto distance = std::abs ((float) y + 0.5f - middle);

                for (int k = 0; k < pixelWidth; ++k)
                {
                    const auto i = (size_t) k;
                    line[k] = distance <= columnRms[i]  ? columnBright[i]
                            : distance <= columnPeak[i] ? columnDim[i]
                                                        : 0u;
                }
            }
        }

        g.setOpacity (1.0f); // images are drawn with the opacity of the current colour
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        g.drawImageTransformed (image, juce::AffineTransform::translation (offset, 0.0f).scaled (1.0f / scale));

        if (strip > 0.0f)
            drawPhrases (g, bounds.withTop (soundHeight), track->info.phrases, leftTime, spp, track->getLengthSeconds(), strip >= 12.0f);
        if (settings.getShowVocals())
            drawVocals (g, bounds.withHeight (vocalsHeight), track->info.vocals, leftTime, spp);

        drawMarker (g, (float) ((deck.getCuePointSeconds() - leftTime) / spp), soundHeight, Palette::cue);

        // Beat grid: thin lines on every beat, stronger on beat 1 of each bar; brighter
        // in GRID mode, where it is edited.
        if (deck.hasBeatGrid())
        {
            const auto editing = deck.isGridEditing();
            const auto grid = deck.getGrid();
            const auto rightTime = leftTime + w * spp;

            for (auto k = (juce::int64) std::ceil (grid.beatAt (leftTime)); grid.timeOfBeat ((double) k) < rightTime; ++k)
            {
                const auto x = (float) ((grid.timeOfBeat ((double) k) - leftTime) / spp);
                const auto bar = grid.beatInBar (k) == 0;
                g.setColour (juce::Colours::white.withAlpha (editing ? (bar ? 0.75f : 0.32f) : (bar ? 0.42f : 0.14f)));
                g.fillRect (x - 0.5f, 0.0f, bar && editing ? 2.0f : 1.0f, soundHeight);
            }

            // The markers of a tempo that varies, while the grid is edited.
            if (editing && grid.isVariable())
            {
                g.setColour (Palette::accent);
                for (const auto& marker : grid.getMarkers())
                {
                    if (marker.seconds < leftTime - 10.0 * spp || marker.seconds > rightTime + 10.0 * spp)
                        continue;

                    const auto x = (float) ((marker.seconds - leftTime) / spp);
                    juce::Path flag;
                    flag.addTriangle (x - 7.0f, 0.0f, x + 7.0f, 0.0f, x, 10.0f);
                    g.fillPath (flag);
                    g.fillRect (x - 1.0f, 0.0f, 2.0f, h);
                }
            }
        }

        // Loop region and hotcues.
        if (deck.isLooping())
        {
            const auto x1 = (float) ((deck.getLoopInSeconds() - leftTime) / spp);
            const auto x2 = (float) ((deck.getLoopOutSeconds() - leftTime) / spp);
            g.setColour (Palette::accent.withAlpha (0.2f));
            g.fillRect (x1, 0.0f, x2 - x1, h);
            g.setColour (Palette::accent);
            g.fillRect (x1 - 1.0f, 0.0f, 2.0f, h);
            g.fillRect (x2 - 1.0f, 0.0f, 2.0f, h);
        }

        const auto cues = deck.getHotcues();
        for (int i = 0; i < Deck::numHotcues; ++i)
        {
            if (cues[(size_t) i] < 0.0)
                continue;

            const auto x = (float) ((cues[(size_t) i] - leftTime) / spp);
            if (x < -20.0f || x > (float) w + 20.0f)
                continue;

            drawMarker (g, x, soundHeight, Palette::hotcue (i));
            const juce::Rectangle<float> flag (x, soundHeight - 15.0f, 14.0f, 15.0f);
            g.setColour (Palette::hotcue (i));
            g.fillRoundedRectangle (flag, 2.0f);
            g.setColour (Palette::background);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (juce::String (i + 1), flag, juce::Justification::centred);
        }
    }
    else if (emptyText.isNotEmpty())
    {
        g.setColour (Palette::textDim);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (emptyText, getLocalBounds().withTrimmedLeft (44), juce::Justification::centredLeft);
    }

    drawPlayhead (g, centreX, h);

    // Deck letter on a badge in the deck's colour.
    const juce::Rectangle<float> badge (8.0f, 6.0f, 22.0f, 22.0f);
    g.setColour (accent);
    g.fillRoundedRectangle (badge, 5.0f);
    g.setColour (Palette::background);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText (deckName, badge, juce::Justification::centred);

    // Keyboard focus: a bar in the deck colour on the left edge and an outline.
    if (focused)
    {
        g.setColour (accent);
        g.fillRoundedRectangle (0.0f, 0.0f, 4.0f, h, 2.0f);
        g.setColour (accent.withAlpha (0.7f));
        g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.2f);
    }
}

void ScrollingWaveform::mouseDown (const juce::MouseEvent& e)
{
    if (onClicked != nullptr)
        onClicked();

    if (deck.getTrack() == nullptr)
        return;

    if (const auto strip = phraseStripHeight(); e.mods.isPopupMenu() && strip > 0.0f && e.position.y >= (float) getHeight() - strip)
    {
        showPhraseMenu (*this, deck, deck.getDisplayPositionSeconds() + (e.position.x - getWidth() * 0.5) * secondsPerPixel());
        return;
    }

    if (deck.isPlaying())
    {
        dragMode = DragMode::nudge;
    }
    else
    {
        dragMode = DragMode::scratch;
        dragStartSeconds = deck.getPositionSeconds();
        deck.startScratch();
    }
}

void ScrollingWaveform::mouseDrag (const juce::MouseEvent& e)
{
    const auto dx = (double) e.getDistanceFromDragStartX();

    // Dragging the waveform to the left moves the track forward.
    if (dragMode == DragMode::nudge)
        deck.setNudge (juce::jlimit (-maxNudge, maxNudge, -dx * nudgePerPixel));
    else if (dragMode == DragMode::scratch)
        deck.setScratchTarget (dragStartSeconds - dx * secondsPerPixel());
}

void ScrollingWaveform::mouseUp (const juce::MouseEvent&)
{
    if (dragMode == DragMode::nudge)
        deck.setNudge (0.0);
    else if (dragMode == DragMode::scratch)
        deck.endScratch();

    dragMode = DragMode::none;
}

void ScrollingWaveform::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (wheel.deltaY > 0.0f)
        zoom.zoomIn();
    else if (wheel.deltaY < 0.0f)
        zoom.zoomOut();
}

//== WaveformArea ================================================================
WaveformArea::WaveformArea (Deck& deckA, Deck& deckB, WaveformZoom& z, Settings& s)
    : zoom (z),
      settings (s),
      waveA (deckA, z, s, Palette::deckA, "A"),
      waveB (deckB, z, s, Palette::deckB, "B")
{
    zoomInButton.setIcon (Icons::zoomIn());
    zoomOutButton.setIcon (Icons::zoomOut());
    zoomInButton.onClick  = [this] { zoom.zoomIn(); };
    zoomOutButton.onClick = [this] { zoom.zoomOut(); };

    zoomLabel.setJustificationType (juce::Justification::centred);
    zoomLabel.setFont (juce::FontOptions (12.0f));
    zoomLabel.setColour (juce::Label::textColourId, Palette::textDim);

    for (auto* c : std::initializer_list<juce::Component*> { &waveA, &waveB, &zoomInButton, &zoomOutButton, &zoomLabel })
        addAndMakeVisible (c);

    waveA.onClicked = [this] { if (onDeckClicked != nullptr) onDeckClicked (0); };
    waveB.onClicked = [this] { if (onDeckClicked != nullptr) onDeckClicked (1); };

    zoom.addChangeListener (this);
    settings.addChangeListener (this);
    retranslate();
}

void WaveformArea::setFocusedDeck (int deck)
{
    waveA.setFocused (deck == 0);
    waveB.setFocused (deck == 1);
}

WaveformArea::~WaveformArea()
{
    settings.removeChangeListener (this);
    zoom.removeChangeListener (this);
}

void WaveformArea::changeListenerCallback (juce::ChangeBroadcaster*)
{
    waveA.repaint(); // phrases or vocals turned on or off
    waveB.repaint();
    zoomLabel.setText (juce::String (zoom.getSecondsVisible(), 1) + " s", juce::dontSendNotification);
}

void WaveformArea::retranslate()
{
    zoomInButton.setTooltip (TRANS ("Zoom in") + " (Ctrl +)");
    zoomOutButton.setTooltip (TRANS ("Zoom out") + " (Ctrl -)");
    zoomLabel.setTooltip (TRANS ("Seconds of music visible in the waveforms"));
    waveA.setEmptyText (TRANS ("No track loaded"));
    waveB.setEmptyText (TRANS ("No track loaded"));
    changeListenerCallback (nullptr);
}

void WaveformArea::paint (juce::Graphics& g)
{
    paintCard (g, getLocalBounds().toFloat());
}

void WaveformArea::resized()
{
    auto area = getLocalBounds().reduced (6);

    auto controls = area.removeFromRight (36);
    area.removeFromRight (6);

    // Zoom buttons stacked and centred; the label only when there is room.
    const auto buttonHeight = juce::jlimit (22, 30, (controls.getHeight() - 22) / 2);
    const auto showLabel = controls.getHeight() >= buttonHeight * 2 + 4 + 18;
    auto stack = controls.withSizeKeepingCentre (controls.getWidth(), buttonHeight * 2 + 4 + (showLabel ? 18 : 0));
    zoomInButton.setBounds (stack.removeFromTop (buttonHeight));
    stack.removeFromTop (4);
    zoomOutButton.setBounds (stack.removeFromTop (buttonHeight));
    zoomLabel.setVisible (showLabel);
    zoomLabel.setBounds (stack);

    const auto half = (area.getHeight() - 4) / 2;
    waveA.setBounds (area.removeFromTop (half));
    area.removeFromTop (4);
    waveB.setBounds (area);
}

} // namespace bati
