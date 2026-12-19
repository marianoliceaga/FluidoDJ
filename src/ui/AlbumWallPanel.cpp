#include "ui/AlbumWallPanel.h"

#include "autodj/Music.h"
#include "genre/StyleCatalog.h"
#include "library/Library.h"
#include "ui/BatiLookAndFeel.h"

namespace bati
{

using namespace autodj;

namespace
{
    constexpr int formWidth = 330;
    constexpr int rowHeight = 26;
    constexpr int gap = 6;
    constexpr int labelWidth = 92;

    juce::String dot() { return juce::String::fromUTF8 (" \xc2\xb7 "); }

    void styleLabel (juce::Label& l, bool dim = true, float size = 13.0f)
    {
        l.setFont (juce::FontOptions (size));
        l.setColour (juce::Label::textColourId, dim ? Palette::textDim : Palette::text);
    }

    void styleEditor (juce::TextEditor& e)
    {
        e.setFont (juce::FontOptions (14.0f));
        e.setSelectAllWhenFocused (true);
        e.setIndents (6, 4);
    }

    juce::String providerName (const juce::String& id)
    {
        if (id == "audius")  return "Audius";
        if (id == "archive") return "Internet Archive";
        return TRANS ("Library");
    }
}

//==============================================================================
/** The form: one control per field, laid out top to bottom; its height follows the length
    mode and the number of segments. */
class AlbumWallPanel::Form : public juce::Component,
                             private juce::ChangeListener
{
public:
    std::function<void()> onChange, onGenerate, onApply;

    Form (FormState& s, Playlists& p) : state (s), playlists (p)
    {
        playlists.addChangeListener (this);
        choosePlaylists.onClick = [this] { showPlaylistMenu(); };
        addAndMakeVisible (choosePlaylists);

        for (auto* e : { &styles, &bpmMin, &bpmMax, &minutes, &crossfade, &tolerance, &trim, &seed })
        {
            styleEditor (*e);
            e->onTextChange = [this] { store(); };
            addAndMakeVisible (e);
        }

        for (auto* l : { &stylesLabel, &bpmLabel, &lengthLabel, &shapeLabel, &sourcesLabel, &crossfadeLabel,
                         &toleranceLabel, &trimLabel, &seedLabel, &advancedLabel, &dashLabel, &minutesUnit })
        {
            styleLabel (*l);
            addAndMakeVisible (l);
        }
        styleLabel (errors, false, 12.0f);
        errors.setColour (juce::Label::textColourId, Palette::record.brighter (0.3f));
        errors.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (errors);
        styleLabel (advancedLabel, false, 12.0f);
        advancedLabel.setColour (juce::Label::textColourId, Palette::albumWall);

        addStyle.onChange = [this]
        {
            const auto chosen = addStyle.getText();
            addStyle.setSelectedId (0, juce::dontSendNotification);
            if (chosen.isEmpty())
                return;
            auto list = styles.getText().trim();
            styles.setText (list.isEmpty() ? chosen : list + ", " + chosen);
        };
        addAndMakeVisible (addStyle);

        lengthMode.onChange = [this] { store(); rebuildSegments(); };
        shape.onChange = [this] { store(); };
        addAndMakeVisible (lengthMode);
        addAndMakeVisible (shape);

        for (auto* t : { &infinite, &library, &audius, &archive, &halfDouble })
        {
            t->onClick = [this] { store(); };
            addAndMakeVisible (t);
        }

        playlist.onClick = [this]
        {
            // Playlist only replaces the other sources; leaving it brings the library back.
            if (playlist.getToggleState())
                for (auto* t : { &library, &audius, &archive })
                    t->setToggleState (false, juce::dontSendNotification);
            else if (! audius.getToggleState() && ! archive.getToggleState())
                library.setToggleState (true, juce::dontSendNotification);

            store();
            if (playlist.getToggleState() && state.sources.playlists.empty())
                showPlaylistMenu();
        };
        addAndMakeVisible (playlist);

        addSegment.onClick = [this]
        {
            auto last = state.segments.empty() ? FormSegment { "10", "124", {} } : state.segments.back();
            state.segments.push_back (last);
            rebuildSegments();
            store();
        };
        addAndMakeVisible (addSegment);

        generateButton.setColour (juce::TextButton::buttonColourId, Palette::albumWall.darker (0.35f));
        generateButton.onClick = [this] { if (onGenerate) onGenerate(); };
        applyButton.onClick = [this] { if (onApply) onApply(); };
        addAndMakeVisible (generateButton);
        addAndMakeVisible (applyButton);

        retranslate();
        load();
    }

    void retranslate()
    {
        stylesLabel.setText (TRANS ("Styles"), juce::dontSendNotification);
        styles.setTextToShowWhenEmpty (TRANS ("any style"), Palette::textDim);
        styles.setTooltip (TRANS ("Styles separated by commas, like house, techno"));
        bpmLabel.setText ("BPM", juce::dontSendNotification);
        dashLabel.setText (juce::String::fromUTF8 ("\xe2\x80\x93"), juce::dontSendNotification);
        lengthLabel.setText (TRANS ("Length"), juce::dontSendNotification);
        minutesUnit.setText ("min", juce::dontSendNotification);
        shapeLabel.setText (TRANS ("Curve"), juce::dontSendNotification);
        sourcesLabel.setText (TRANS ("Sources"), juce::dontSendNotification);
        advancedLabel.setText (TRANS ("ADVANCED"), juce::dontSendNotification);
        crossfadeLabel.setText (TRANS ("Crossfade (s)"), juce::dontSendNotification);
        toleranceLabel.setText (TRANS ("Tolerance (%)"), juce::dontSendNotification);
        trimLabel.setText (TRANS ("Max trim (s)"), juce::dontSendNotification);
        seedLabel.setText (TRANS ("Seed"), juce::dontSendNotification);
        seed.setTextToShowWhenEmpty (TRANS ("new each time"), Palette::textDim);
        seed.setTooltip (TRANS ("The same seed and form give the same session"));
        trim.setTooltip (TRANS ("Most a track's end may be cut to land a segment on time (0 never cuts)"));
        tolerance.setTooltip (TRANS ("How far from the curve a track's tempo may be"));
        halfDouble.setButtonText (TRANS ("Half and double tempo"));
        halfDouble.setTooltip (TRANS ("A track at half or double the tempo counts as on the curve"));
        infinite.setButtonText (TRANS ("Endless"));
        library.setButtonText (TRANS ("Library"));
        audius.setButtonText ("Audius");
        archive.setButtonText ("Internet Archive");
        playlist.setButtonText (TRANS ("Playlist"));
        playlist.setTooltip (TRANS ("Only the tracks of the chosen playlists, in AlbumWall's order; Collection tracks follow when they run out"));
        updatePlaylistButton();
        addSegment.setButtonText (TRANS ("Add segment"));
        generateButton.setButtonText (TRANS ("Generate session"));

        const auto mode = lengthMode.getSelectedId();
        lengthMode.clear (juce::dontSendNotification);
        lengthMode.addItem (TRANS ("Total"), 1);
        lengthMode.addItem (TRANS ("By segments"), 2);
        lengthMode.setSelectedId (mode > 0 ? mode : 1, juce::dontSendNotification);

        const auto s = shape.getSelectedId();
        shape.clear (juce::dontSendNotification);
        shape.addItem (TRANS ("Rising"), 1);
        shape.addItem (TRANS ("Steady"), 2);
        shape.addItem (TRANS ("Falling"), 3);
        shape.addItem (TRANS ("In waves"), 4);
        shape.setSelectedId (s > 0 ? s : 1, juce::dontSendNotification);

        addStyle.clear (juce::dontSendNotification);
        addStyle.setTextWhenNothingSelected (TRANS ("Add a style"));
        int id = 1;
        for (const auto& group : styles::suggestions())
        {
            addStyle.addSectionHeading (group.family);
            for (const auto& st : group.styles)
                addStyle.addItem (st, id++);
        }

        for (auto& row : segmentRows)
        {
            row->styles.setTextToShowWhenEmpty (TRANS ("session's styles"), Palette::textDim);
            row->bpm.setTooltip (TRANS ("124, a ramp 124>128 or a range 120-124"));
            row->minutes.setTooltip (TRANS ("Minutes"));
        }
    }

    void setPlaying (bool playing, bool hasSession, bool searching)
    {
        applyButton.setButtonText (playing ? TRANS ("Apply from the current track") : TRANS ("Apply changes"));
        applyButton.setEnabled (hasSession && ! searching);
        generateButton.setEnabled (! searching);
    }

    void setErrors (const juce::StringArray& lines)
    {
        errors.setText (lines.joinIntoString ("\n"), juce::dontSendNotification);
        resized();
    }

    /** The height the form needs for its width. */
    int getIdealHeight() const
    {
        auto rows = 9; // styles x2, BPM, length, curve, sources x2, advanced heading, buttons
        rows += state.sources.playlist ? 1 : 0; // the playlists' button
        rows += state.bySegments ? (int) state.segments.size() + 1 : 1;
        rows += 4; // advanced fields
        const auto errorLines = errors.getText().isEmpty() ? 0 : juce::StringArray::fromLines (errors.getText()).size();
        return rows * (rowHeight + gap) + errorLines * 16 + 24;
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (4, 6);
        const auto row = [&area] { auto r = area.removeFromTop (rowHeight); area.removeFromTop (gap); return r; };
        const auto labelled = [&] (juce::Label& label)
        {
            auto r = row();
            label.setBounds (r.removeFromLeft (labelWidth));
            return r;
        };

        styles.setBounds (labelled (stylesLabel));
        {
            auto r = row();
            addStyle.setBounds (r.withTrimmedLeft (labelWidth));
        }
        {
            auto r = labelled (bpmLabel);
            const auto w = (r.getWidth() - 20) / 2;
            bpmMin.setBounds (r.removeFromLeft (w));
            dashLabel.setBounds (r.removeFromLeft (20));
            bpmMax.setBounds (r);
        }
        lengthMode.setBounds (labelled (lengthLabel));

        const auto segments = state.bySegments;
        for (auto* c : std::initializer_list<juce::Component*> { &minutes, &minutesUnit, &infinite })
            c->setVisible (! segments);
        addSegment.setVisible (segments);

        if (! segments)
        {
            auto r = row().withTrimmedLeft (labelWidth);
            minutes.setBounds (r.removeFromLeft (60));
            minutesUnit.setBounds (r.removeFromLeft (36));
            infinite.setBounds (r);
        }
        else
        {
            for (auto& seg : segmentRows)
            {
                auto r = row();
                seg->remove.setBounds (r.removeFromRight (rowHeight));
                r.removeFromRight (4);
                seg->minutes.setBounds (r.removeFromLeft (44));
                r.removeFromLeft (4);
                seg->bpm.setBounds (r.removeFromLeft (84));
                r.removeFromLeft (4);
                seg->styles.setBounds (r);
            }
            addSegment.setBounds (row().removeFromLeft (140));
        }

        shape.setBounds (labelled (shapeLabel));
        {
            auto r = labelled (sourcesLabel);
            library.setBounds (r.removeFromLeft (r.getWidth() / 2));
            audius.setBounds (r);
            auto r2 = row().withTrimmedLeft (labelWidth);
            archive.setBounds (r2.removeFromLeft (r2.getWidth() * 3 / 5));
            playlist.setBounds (r2);
            choosePlaylists.setVisible (state.sources.playlist);
            if (state.sources.playlist)
                choosePlaylists.setBounds (row().withTrimmedLeft (labelWidth));
        }

        advancedLabel.setBounds (row().withTrimmedTop (8));
        {
            auto r = labelled (crossfadeLabel);
            crossfade.setBounds (r.removeFromLeft (60));
            r.removeFromLeft (12);
            halfDouble.setBounds (r);
        }
        tolerance.setBounds (labelled (toleranceLabel).removeFromLeft (60));
        trim.setBounds (labelled (trimLabel).removeFromLeft (60));
        seed.setBounds (labelled (seedLabel).removeFromLeft (120));

        {
            auto r = row();
            generateButton.setBounds (r.removeFromLeft (r.getWidth() / 2 - 3));
            r.removeFromLeft (6);
            applyButton.setBounds (r);
        }

        errors.setBounds (area);
    }

    /** The controls from the state. */
    void load()
    {
        loading = true;
        styles.setText (state.styles, false);
        bpmMin.setText (state.bpmMin, false);
        bpmMax.setText (state.bpmMax, false);
        lengthMode.setSelectedId (state.bySegments ? 2 : 1, juce::dontSendNotification);
        minutes.setText (state.minutes, false);
        infinite.setToggleState (state.infinite, juce::dontSendNotification);
        shape.setSelectedId ((int) state.shape + 1, juce::dontSendNotification);
        library.setToggleState (state.sources.library, juce::dontSendNotification);
        audius.setToggleState (state.sources.audius, juce::dontSendNotification);
        archive.setToggleState (state.sources.archive, juce::dontSendNotification);
        playlist.setToggleState (state.sources.playlist, juce::dontSendNotification);
        updateEnabled();
        updatePlaylistButton();
        crossfade.setText (state.crossfade, false);
        tolerance.setText (state.tolerance, false);
        trim.setText (state.trim, false);
        seed.setText (state.seed, false);
        halfDouble.setToggleState (state.halfDouble, juce::dontSendNotification);
        loading = false;
        rebuildSegments();
    }

    ~Form() override { playlists.removeChangeListener (this); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { updatePlaylistButton(); }

    /** Playlist only turns the other sources and the styles off: the playlist decides. */
    void updateEnabled()
    {
        const auto on = state.sources.playlist;
        for (auto* c : std::initializer_list<juce::Component*> { &library, &audius, &archive, &styles, &addStyle })
            c->setEnabled (! on);
        for (auto& row : segmentRows)
            row->styles.setEnabled (! on);
        if (getParentComponent() != nullptr)
            resized();
    }

    /** The chosen playlists' names, or the invitation to choose. */
    void updatePlaylistButton()
    {
        juce::StringArray names;
        for (const auto id : state.sources.playlists)
            if (const auto node = playlists.getNode (id))
                names.add (node->name);

        choosePlaylists.setButtonText (names.isEmpty() ? TRANS ("Choose playlists...") : names.joinIntoString (", "));
        choosePlaylists.setTooltip (TRANS ("Tick one or more playlists or playlist folders"));
    }

    void togglePlaylist (juce::int64 id)
    {
        auto& chosen = state.sources.playlists;
        if (auto it = std::find (chosen.begin(), chosen.end(), id); it != chosen.end())
            chosen.erase (it);
        else
            chosen.push_back (id);

        // Ids of deleted playlists go away with the next choice.
        chosen.erase (std::remove_if (chosen.begin(), chosen.end(), [this] (juce::int64 n) { return ! playlists.getNode (n); }),
                      chosen.end());
        store();
    }

    /** The playlists tree as ticks; a folder's first item takes every playlist in it. Stays
        open (shows again) after each tick so that several can be chosen. */
    void showPlaylistMenu()
    {
        const auto& chosen = state.sources.playlists;
        const auto ticked = [&chosen] (juce::int64 id) { return std::find (chosen.begin(), chosen.end(), id) != chosen.end(); };
        std::vector<juce::int64> ids;

        std::function<void (juce::PopupMenu&, juce::int64)> fill = [&] (juce::PopupMenu& menu, juce::int64 parent)
        {
            for (const auto& n : playlists.getChildren (parent))
            {
                ids.push_back (n.id);
                const auto itemId = (int) ids.size();

                if (n.folder)
                {
                    juce::PopupMenu sub;
                    sub.addItem (itemId, TRANS ("The whole folder"), true, ticked (n.id));
                    sub.addSeparator();
                    fill (sub, n.id);
                    menu.addSubMenu (n.name, sub, true, nullptr, ticked (n.id));
                }
                else
                {
                    menu.addItem (itemId, n.name + "  (" + juce::String (playlists.getNumTracks (n.id)) + ")", true, ticked (n.id));
                }
            }
        };

        juce::PopupMenu menu;
        fill (menu, 0);
        if (ids.empty())
            menu.addItem (-1, TRANS ("No playlists yet: make one in the Playlists tree"), false);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&choosePlaylists),
                            [safe = juce::Component::SafePointer<Form> (this), ids] (int result)
        {
            if (safe == nullptr || result <= 0 || result > (int) ids.size())
                return;

            safe->togglePlaylist (ids[(size_t) result - 1]);
            safe->showPlaylistMenu();
        });
    }

    struct SegmentRow
    {
        juce::TextEditor minutes, bpm, styles;
        juce::TextButton remove { "x" };
    };

    /** The state from the controls. */
    void store()
    {
        if (loading)
            return;

        state.styles = styles.getText();
        state.bpmMin = bpmMin.getText();
        state.bpmMax = bpmMax.getText();
        state.bySegments = lengthMode.getSelectedId() == 2;
        state.minutes = minutes.getText();
        state.infinite = infinite.getToggleState();
        state.shape = (CurveShape) juce::jlimit (0, 3, shape.getSelectedId() - 1);
        state.sources.library = library.getToggleState();
        state.sources.audius = audius.getToggleState();
        state.sources.archive = archive.getToggleState();
        state.sources.playlist = playlist.getToggleState();
        updateEnabled();
        updatePlaylistButton();
        state.crossfade = crossfade.getText();
        state.tolerance = tolerance.getText();
        state.trim = trim.getText();
        state.seed = seed.getText();
        state.halfDouble = halfDouble.getToggleState();
        minutes.setEnabled (! state.infinite);

        for (size_t i = 0; i < segmentRows.size() && i < state.segments.size(); ++i)
            state.segments[i] = { segmentRows[i]->minutes.getText(), segmentRows[i]->bpm.getText(), segmentRows[i]->styles.getText() };

        if (onChange)
            onChange();
    }

    void rebuildSegments()
    {
        segmentRows.clear();

        if (state.bySegments)
        {
            for (size_t i = 0; i < state.segments.size(); ++i)
            {
                auto row = std::make_unique<SegmentRow>();
                for (auto* e : { &row->minutes, &row->bpm, &row->styles })
                {
                    styleEditor (*e);
                    e->onTextChange = [this] { store(); };
                    addAndMakeVisible (e);
                }
                row->minutes.setText (state.segments[i].minutes, false);
                row->bpm.setText (state.segments[i].bpm, false);
                row->styles.setText (state.segments[i].styles, false);
                row->styles.setEnabled (! state.sources.playlist);
                row->remove.onClick = [this, i]
                {
                    if (i < state.segments.size() && state.segments.size() > 1)
                    {
                        state.segments.erase (state.segments.begin() + (std::ptrdiff_t) i);
                        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Form> (this)]
                        {
                            if (safe != nullptr)
                            {
                                safe->rebuildSegments();
                                safe->store();
                            }
                        });
                    }
                };
                addAndMakeVisible (row->remove);
                segmentRows.push_back (std::move (row));
            }
        }

        retranslate();
        if (auto* parent = getParentComponent())
            parent->resized();
        resized();
    }

    FormState& state;
    Playlists& playlists;
    bool loading = false;

    juce::TextEditor styles, bpmMin, bpmMax, minutes, crossfade, tolerance, trim, seed;
    juce::Label stylesLabel, bpmLabel, lengthLabel, shapeLabel, sourcesLabel, crossfadeLabel, toleranceLabel, trimLabel,
                seedLabel, advancedLabel, dashLabel, minutesUnit, errors;
    juce::ComboBox addStyle, lengthMode, shape;
    juce::ToggleButton infinite, library, audius, archive, playlist, halfDouble;
    juce::TextButton addSegment, generateButton, applyButton, choosePlaylists;
    std::vector<std::unique_ptr<SegmentRow>> segmentRows;

};

//==============================================================================
/** The target curve (its band and ideal line), every planned track as a dot at its start
    and tempo, the segment boundaries and where the session is. Clicking a dot plays from
    that track. */
class AlbumWallPanel::Chart : public juce::Component
{
public:
    explicit Chart (AlbumWallController& c) : controller (c) {}

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour (Palette::well);
        g.fillRoundedRectangle (bounds, 4.0f);

        const auto& session = controller.getSession();
        const auto& plan = session.getPlan();
        if (! controller.hasSession())
        {
            g.setColour (Palette::textDim);
            g.setFont (juce::FontOptions (13.0f));
            g.drawText (TRANS ("The session's curve and tracks show here."), bounds, juce::Justification::centred);
            return;
        }

        const auto curve = session.getCurve();
        const auto length = juce::jmax (1.0, plan.durationSec, curve.durationSec);
        const auto plot = bounds.reduced (34.0f, 10.0f).withTrimmedLeft (0.0f);

        // Tempo range shown: everything the curve and the tracks use, plus a margin.
        double lo = 1e9, hi = 0.0;
        constexpr int samples = 120;
        std::vector<TargetPoint> points;
        for (int i = 0; i <= samples; ++i)
        {
            const auto p = curve.at (length * i / samples);
            points.push_back (p);
            lo = std::min (lo, p.min);
            hi = std::max (hi, p.max);
        }
        for (const auto& e : plan.entries)
        {
            lo = std::min (lo, e.effectiveBpm);
            hi = std::max (hi, e.effectiveBpm);
        }
        lo = std::floor (lo - 2.0);
        hi = std::ceil (hi + 2.0);

        const auto x = [&] (double t) { return plot.getX() + (float) (t / length) * plot.getWidth(); };
        const auto y = [&] (double bpm) { return plot.getBottom() - (float) ((bpm - lo) / (hi - lo)) * plot.getHeight(); };

        // Axis labels.
        g.setFont (juce::FontOptions (11.0f));
        g.setColour (Palette::textDim);
        for (const auto v : { lo, (lo + hi) / 2.0, hi })
            g.drawText (juce::String (juce::roundToInt (v)), juce::Rectangle<float> (2.0f, y (v) - 7.0f, 30.0f, 14.0f),
                        juce::Justification::centredRight);

        // Segment boundaries.
        g.setColour (Palette::outline);
        for (size_t i = 0; i + 1 < curve.boundariesSec.size(); ++i)
            g.drawVerticalLine (juce::roundToInt (x (curve.boundariesSec[i])), plot.getY(), plot.getBottom());

        // Band and ideal line.
        juce::Path band, ideal;
        for (int i = 0; i <= samples; ++i)
        {
            const auto px = x (length * i / samples);
            if (i == 0) band.startNewSubPath (px, y (points[(size_t) i].max));
            else        band.lineTo (px, y (points[(size_t) i].max));
            if (i == 0) ideal.startNewSubPath (px, y (points[(size_t) i].ideal));
            else        ideal.lineTo (px, y (points[(size_t) i].ideal));
        }
        for (int i = samples; i >= 0; --i)
            band.lineTo (x (length * i / samples), y (points[(size_t) i].min));
        band.closeSubPath();

        g.setColour (Palette::albumWall.withAlpha (0.16f));
        g.fillPath (band);
        g.setColour (Palette::albumWall.withAlpha (0.7f));
        g.strokePath (ideal, juce::PathStrokeType (1.5f));

        // Tracks: a dot each, pinned ones ringed, the playing one bigger.
        const auto& state = controller.getState();
        const auto running = controller.isRunning();
        dots.clear();

        for (size_t i = 0; i < plan.entries.size(); ++i)
        {
            const auto& e = plan.entries[i];
            const auto centre = juce::Point<float> (x (e.startSec), y (e.effectiveBpm));
            dots.push_back (centre);
            const auto playing = running && (int) i == state.index;
            const auto radius = playing ? 5.0f : 3.5f;
            const auto off = std::abs (e.deviationPct) > 0.0001 && std::abs (e.deviationPct) > 3.0;

            g.setColour (playing ? Palette::text : (off ? Palette::deckB : Palette::accent));
            g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));

            if (e.pinned)
            {
                g.setColour (Palette::cue);
                g.drawEllipse (juce::Rectangle<float> (radius * 2.0f + 5.0f, radius * 2.0f + 5.0f).withCentre (centre), 1.2f);
            }
        }

        // Where the session is.
        if (running)
        {
            g.setColour (Palette::text.withAlpha (0.8f));
            const auto px = x (juce::jlimit (0.0, length, state.sessionSec));
            g.drawLine (px, plot.getY(), px, plot.getBottom(), 1.2f);
        }

        g.setColour (Palette::textDim);
        g.drawText (formatClock (length) + (plan.infinite ? juce::String::fromUTF8 (" \xe2\x86\x92") : juce::String()),
                    plot.withTrimmedBottom (-10.0f).removeFromBottom (12.0f), juce::Justification::bottomRight);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        int best = -1;
        float bestDistance = 10.0f;
        for (size_t i = 0; i < dots.size(); ++i)
            if (const auto d = dots[i].getDistanceFrom (e.position); d < bestDistance)
            {
                best = (int) i;
                bestDistance = d;
            }

        if (best >= 0)
            controller.playFrom (best);
    }

private:
    AlbumWallController& controller;
    std::vector<juce::Point<float>> dots;
};

//==============================================================================
class AlbumWallPanel::PlanModel : public juce::TableListBoxModel
{
public:
    enum Column { colIndex = 1, colTrack, colStart, colBpm, colKey, colTarget, colDeviation, colSegment, colTransition, colActions };

    PlanModel (AlbumWallPanel& p) : panel (p) {}

    int getNumRows() override { return (int) entries().size(); }

    void paintRowBackground (juce::Graphics& g, int row, int, int, bool selected) override
    {
        auto colour = row % 2 == 0 ? Palette::background : Palette::background.brighter (0.03f);
        const auto& state = panel.controller.getState();
        if (panel.controller.isRunning() && row == state.index)
            colour = Palette::albumWall.withAlpha (0.22f);
        g.fillAll (selected ? Palette::deckA.withAlpha (0.35f) : colour);
    }

    void paintCell (juce::Graphics& g, int row, int column, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (row, getNumRows()))
            return;

        const auto& e = entries()[(size_t) row];
        const auto& t = e.getTrack();
        const auto started = row <= panel.controller.keepIndex();
        const auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (4.0f, 0.0f);
        g.setFont (juce::FontOptions (14.0f));
        g.setColour (started ? Palette::textDim : Palette::text);

        switch (column)
        {
            case colIndex:
                g.drawText (juce::String (row + 1) + (e.pinned ? juce::String::fromUTF8 (" \xe2\x80\xa2") : juce::String()),
                            area, juce::Justification::centredLeft);
                break;

            case colTrack:
            {
                auto text = t.title;
                if (! t.artists.isEmpty())
                    text = t.artists.joinIntoString (", ") + juce::String::fromUTF8 (" \xe2\x80\x93 ") + text;
                g.drawText (text, area.withTrimmedRight (90.0f), juce::Justification::centredLeft, true);
                g.setColour (Palette::textDim);
                g.setFont (juce::FontOptions (12.0f));
                auto tag = providerName (t.provider);
                if (e.cueOutSec > 0.0 && e.cueOutSec < t.durationSec - 1.0)
                    tag << dot() << TRANS ("trimmed");
                g.drawText (tag, area.withTrimmedLeft (area.getWidth() - 88.0f), juce::Justification::centredRight, true);
                break;
            }

            case colStart:
                g.drawText (formatClock (e.startSec), area, juce::Justification::centredLeft);
                break;

            case colBpm:
            {
                if (! t.bpm)
                {
                    g.setColour (Palette::deckB);
                    g.drawText ("?", area, juce::Justification::centredLeft);
                    break;
                }
                // The tempo it plays at; a track heard at double or half its own shows that too.
                auto text = juce::String (e.effectiveBpm, 1);
                if (! juce::exactlyEqual (e.tempoFactor, 1.0))
                    text << " (" << juce::String (t.bpm->bpm, 1) << ")";
                g.drawText (text, area, juce::Justification::centredLeft);
                if (juce::exactlyEqual (e.tempoFactor, 1.0) || area.getWidth() > 150.0f)
                {
                    g.setColour (Palette::textDim);
                    g.setFont (juce::FontOptions (11.0f));
                    g.drawText (t.bpm->source == "manual" ? TRANS ("by hand") : t.bpm->source, area, juce::Justification::centredRight);
                }
                break;
            }

            case colKey:
                if (t.bpm && t.bpm->key.isValid())
                    g.drawText (t.bpm->key.toString (panel.settings.getKeyNotation()), area, juce::Justification::centredLeft);
                break;

            case colTarget:
                g.drawText (juce::String (e.targetBpm, 1), area, juce::Justification::centredLeft);
                break;

            case colDeviation:
                g.setColour (std::abs (e.deviationPct) > panel.controller.getSession().getSpec().bpmTolerancePct
                                 ? Palette::deckB : (started ? Palette::textDim : Palette::text));
                g.drawText ((e.deviationPct >= 0.0 ? "+" : "") + juce::String (e.deviationPct, 1), area, juce::Justification::centredLeft);
                break;

            case colSegment:
                g.drawText (juce::String (e.segmentIndex + 1), area, juce::Justification::centredLeft);
                break;

            case colTransition:
            {
                const auto& state = panel.controller.getState();
                std::optional<TransitionKind> kind;
                if (panel.controller.isRunning())
                {
                    if (row == state.index)          kind = state.transition;
                    else if (row == state.index + 1) kind = state.nextTransition;
                }
                if (kind)
                    g.drawText (transitionName (*kind), area, juce::Justification::centredLeft, true);
                break;
            }

            default:
                break;
        }
    }

    juce::Component* refreshComponentForCell (int row, int column, bool, juce::Component* existing) override
    {
        if (column != colActions)
        {
            delete existing;
            return nullptr;
        }

        auto* actions = dynamic_cast<Actions*> (existing);
        if (actions == nullptr)
        {
            delete existing;
            actions = new Actions (panel);
        }

        actions->setRow (row);
        return actions;
    }

    void cellClicked (int row, int column, const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            panel.showRowMenu (row);
        else if (column == colBpm || column == colKey)
            panel.editBpm (row);
    }

    void cellDoubleClicked (int row, int column, const juce::MouseEvent&) override
    {
        if (column != colBpm && column != colKey)
            panel.controller.playFrom (row);
    }

    juce::String getCellTooltip (int, int column) override
    {
        if (column == colBpm || column == colKey)
            return TRANS ("Click to set the BPM and key by hand");
        return TRANS ("Double-click to play from this track");
    }

private:
    /** Fijar / Otra / Quitar for one row (not for tracks that have started). */
    class Actions : public juce::Component
    {
    public:
        explicit Actions (AlbumWallPanel& p) : panel (p)
        {
            pin.onClick = [this] { panel.controller.togglePin (row); };
            swap.onClick = [this] { panel.controller.swap (row); };
            remove.onClick = [this] { panel.controller.remove (row); };
            for (auto* b : { &pin, &swap, &remove })
                addAndMakeVisible (b);
        }

        void setRow (int r)
        {
            row = r;
            const auto& entries = panel.controller.getSession().getPlan().entries;
            const auto open = row > panel.controller.keepIndex();
            const auto pinned = juce::isPositiveAndBelow (row, (int) entries.size()) && entries[(size_t) row].pinned;
            pin.setButtonText (pinned ? TRANS ("Unpin") : TRANS ("Pin"));
            pin.setToggleState (pinned, juce::dontSendNotification);
            swap.setButtonText (TRANS ("Other"));
            remove.setButtonText (TRANS ("Remove"));
            pin.setTooltip (TRANS ("A pinned track stays when the rest is planned again"));
            swap.setTooltip (TRANS ("A similar track in its place"));
            remove.setTooltip (TRANS ("The track does not come back in this session"));
            for (auto* b : { &pin, &swap, &remove })
                b->setEnabled (open);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (2, 3);
            const auto w = (r.getWidth() - 8) / 3;
            pin.setBounds (r.removeFromLeft (w));
            r.removeFromLeft (4);
            swap.setBounds (r.removeFromLeft (w));
            r.removeFromLeft (4);
            remove.setBounds (r);
        }

    private:
        AlbumWallPanel& panel;
        int row = 0;
        juce::TextButton pin, swap, remove;
    };

    const std::vector<PlanEntry>& entries() const { return panel.controller.getSession().getPlan().entries; }

    AlbumWallPanel& panel;
};

//==============================================================================
AlbumWallPanel::AlbumWallPanel (AlbumWallController& c, Settings& s, Localisation& l)
    : controller (c), settings (s), localisation (l)
{
    formState = FormState::fromJson (settings.getAlbumWallForm());

    form = std::make_unique<Form> (formState, controller.getLibrary().getPlaylists());
    form->onChange = [this] { formChanged(); };
    form->onGenerate = [this] { generate(); };
    form->onApply = [this] { applyChanges(); };
    formView.setViewedComponent (form.get(), false);
    formView.setScrollBarsShown (true, false);
    addAndMakeVisible (formView);

    chart = std::make_unique<Chart> (controller);
    addAndMakeVisible (*chart);

    planModel = std::make_unique<PlanModel> (*this);
    planTable.setModel (planModel.get());
    planTable.setRowHeight (28);
    planTable.setColour (juce::ListBox::backgroundColourId, Palette::background);
    auto& header = planTable.getHeader();
    using C = PlanModel::Column;
    const auto columnFlags = juce::TableHeaderComponent::visible | juce::TableHeaderComponent::resizable;
    header.addColumn ("#", C::colIndex, 40, 30, 60, columnFlags);
    header.addColumn ({}, C::colTrack, 340, 160, 900, columnFlags);
    header.addColumn ({}, C::colStart, 64, 50, 90, columnFlags);
    header.addColumn ("BPM", C::colBpm, 110, 70, 170, columnFlags);
    header.addColumn ({}, C::colKey, 52, 40, 80, columnFlags);
    header.addColumn ({}, C::colTarget, 64, 50, 90, columnFlags);
    header.addColumn (juce::String::fromUTF8 ("\xce\x94 %"), C::colDeviation, 56, 40, 80, columnFlags);
    header.addColumn ({}, C::colSegment, 48, 40, 80, columnFlags);
    header.addColumn ({}, C::colTransition, 90, 60, 160, columnFlags);
    header.addColumn ({}, C::colActions, 190, 170, 240, columnFlags);
    header.setStretchToFitActive (true);
    addAndMakeVisible (planTable);

    for (auto* label : { &summary, &notices, &emptyMessage })
    {
        styleLabel (*label);
        addAndMakeVisible (label);
    }
    notices.setJustificationType (juce::Justification::topLeft);
    notices.setFont (juce::FontOptions (12.0f));
    emptyMessage.setJustificationType (juce::Justification::centred);

    restoreButton.onClick = [this] { controller.restoreRemoved(); };
    addAndMakeVisible (restoreButton);

    controller.addChangeListener (this);
    localisation.addChangeListener (this);
    retranslate();
    formChanged();
    startTimerHz (4);
}

AlbumWallPanel::~AlbumWallPanel()
{
    controller.removeChangeListener (this);
    localisation.removeChangeListener (this);
}

void AlbumWallPanel::paint (juce::Graphics& g)
{
    g.setColour (Palette::outline);
    g.fillRect ((float) formWidth + 9.0f, 4.0f, 1.0f, (float) getHeight() - 8.0f);
}

void AlbumWallPanel::resized()
{
    auto area = getLocalBounds();
    auto left = area.removeFromLeft (formWidth + 4);
    formView.setBounds (left);
    form->setSize (formWidth - formView.getScrollBarThickness() + 4, juce::jmax (left.getHeight(), form->getIdealHeight()));
    area.removeFromLeft (14);

    auto top = area.removeFromTop (26);
    restoreButton.setBounds (top.removeFromRight (190).reduced (0, 1));
    summary.setBounds (top);

    area.removeFromTop (4);
    chart->setBounds (area.removeFromTop (juce::jlimit (70, 140, area.getHeight() / 3)));
    area.removeFromTop (4);

    const auto noticeLines = juce::jmin (4, juce::StringArray::fromLines (notices.getText()).size());
    notices.setVisible (notices.getText().isNotEmpty());
    if (notices.isVisible())
        notices.setBounds (area.removeFromTop (noticeLines * 15 + 4));

    planTable.setBounds (area);
    emptyMessage.setBounds (area.withTrimmedTop (planTable.getHeaderHeight()));
}

void AlbumWallPanel::retranslate()
{
    auto& header = planTable.getHeader();
    using C = PlanModel::Column;
    header.setColumnName (C::colTrack, TRANS ("Track"));
    header.setColumnName (C::colStart, TRANS ("Start"));
    header.setColumnName (C::colKey, TRANS ("Key"));
    header.setColumnName (C::colTarget, TRANS ("Target"));
    header.setColumnName (C::colSegment, TRANS ("Segment"));
    header.setColumnName (C::colTransition, TRANS ("Transition"));
    header.setColumnName (C::colActions, {});
    restoreButton.setButtonText (TRANS ("Bring back removed tracks"));
    emptyMessage.setText (TRANS ("Fill in the form and press Generate session."), juce::dontSendNotification);
    form->retranslate();
    refresh();
}

void AlbumWallPanel::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &localisation)
        retranslate();
    else
        refresh();
}

void AlbumWallPanel::timerCallback()
{
    // The playhead and the playing row follow the audio.
    if (controller.isPlaying())
    {
        chart->repaint();
        planTable.repaint();
    }
}

void AlbumWallPanel::refresh()
{
    const auto& session = controller.getSession();
    const auto& plan = session.getPlan();
    const auto has = controller.hasSession();

    juce::String text;
    if (has)
    {
        int pinned = 0;
        for (const auto& e : plan.entries)
            pinned += e.pinned ? 1 : 0;

        text << TRANS ("{n} tracks").replace ("{n}", juce::String ((int) plan.entries.size()));
        if (pinned > 0)
            text << dot() << TRANS ("{n} pinned").replace ("{n}", juce::String (pinned));
        if (! session.getRemoved().isEmpty())
            text << dot() << TRANS ("{n} removed").replace ("{n}", juce::String (session.getRemoved().size()));
        text << dot() << TRANS ("seed {n}").replace ("{n}", juce::String ((juce::int64) plan.seed));
    }
    summary.setText (text, juce::dontSendNotification);
    restoreButton.setVisible (has && ! session.getRemoved().isEmpty());

    // Notices: the search, the analyses, the sources, the planner's warnings, the error.
    juce::StringArray lines;
    if (controller.isSearching())
        lines.add (TRANS ("Looking for tracks..."));
    if (const auto n = controller.getAnalysesPending(); n > 0)
        lines.add (TRANS ("Analysing {n} tracks without BPM; they join the session as they finish.").replace ("{n}", juce::String (n)));
    if (controller.getLastError().isNotEmpty())
        lines.add (controller.getLastError());
    if (has)
        for (const auto& w : plan.warnings)
            lines.addIfNotAlreadyThere (w.message);
    for (const auto& note : controller.getSourceNotes())
        lines.add (note);

    bool audius = false, archive = false;
    for (const auto& e : plan.entries)
    {
        audius = audius || e.getTrack().provider == "audius";
        archive = archive || e.getTrack().provider == "archive";
    }
    if (audius)
        lines.add (TRANS ("Music from Audius under the Audius Open Music License. (C) each artist."));
    if (archive)
        lines.add (TRANS ("Music from the Internet Archive under Creative Commons licences (BY, BY-SA, CC0). (C) each artist."));

    notices.setText (lines.joinIntoString ("\n"), juce::dontSendNotification);
    emptyMessage.setVisible (! has && ! controller.isSearching());

    form->setPlaying (controller.isRunning(), has, controller.isSearching());
    planTable.updateContent();
    planTable.repaint();
    chart->repaint();
    resized();
}

void AlbumWallPanel::formChanged()
{
    settings.setAlbumWallForm (formState.toJson());

    const auto result = toSpec (formState);
    auto lines = result.errors;
    lines.addArray (result.warnings);
    form->setErrors (lines);

    if (result.spec)
    {
        auto spec = *result.spec;
        if (formState.seed.trim().isEmpty())
            spec.seed = 0; // a fresh one when Play uses it
        controller.setFormValues (spec, formState.sources);
    }

    resized();
}

void AlbumWallPanel::generate()
{
    const auto result = toSpec (formState);
    if (! result.spec)
    {
        form->setErrors (result.errors);
        return;
    }

    controller.generate (*result.spec, formState.sources, false);
    refresh();
}

void AlbumWallPanel::playPlaylist (juce::int64 id)
{
    formState.sources.playlist = true;
    formState.sources.library = formState.sources.audius = formState.sources.archive = false;
    formState.sources.playlists = { id };
    form->load();
    formChanged();

    const auto result = toSpec (formState);
    if (! result.spec)
        return;

    // Already mixing: the playlist takes over after the track playing; otherwise it starts.
    if (controller.isRunning() || controller.isTakenOver())
    {
        auto spec = *result.spec;
        if (formState.seed.trim().isEmpty() && controller.hasSession())
            spec.seed = controller.getSession().getSpec().seed;
        controller.apply (spec, formState.sources);
    }
    else
    {
        controller.generate (*result.spec, formState.sources, true);
    }

    refresh();
}

void AlbumWallPanel::applyChanges()
{
    const auto result = toSpec (formState);
    if (! result.spec)
    {
        form->setErrors (result.errors);
        return;
    }

    auto spec = *result.spec;
    if (formState.seed.trim().isEmpty() && controller.hasSession())
        spec.seed = controller.getSession().getSpec().seed; // keep the session's own

    controller.apply (spec, formState.sources);
    refresh();
}

void AlbumWallPanel::editBpm (int row)
{
    const auto& entries = controller.getSession().getPlan().entries;
    if (! juce::isPositiveAndBelow (row, (int) entries.size()))
        return;

    const auto& track = entries[(size_t) row].getTrack();
    const auto id = track.id;

    bpmEditor = std::make_unique<juce::AlertWindow> (TRANS ("BPM and key by hand"), track.title, juce::MessageBoxIconType::NoIcon, this);
    bpmEditor->addTextEditor ("bpm", track.bpm ? juce::String (track.bpm->bpm, 1) : juce::String(), "BPM");
    bpmEditor->addTextEditor ("key", track.bpm && track.bpm->key.isValid() ? track.bpm->key.toString (settings.getKeyNotation()) : juce::String(),
                              TRANS ("Key (8A, Am...)"));
    bpmEditor->addButton (TRANS ("Save"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    bpmEditor->addButton (TRANS ("Clear"), 2);
    bpmEditor->addButton (TRANS ("Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    bpmEditor->enterModalState (true, juce::ModalCallbackFunction::create ([this, id] (int result)
    {
        if (bpmEditor == nullptr)
            return;

        const auto bpm = bpmEditor->getTextEditorContents ("bpm").replaceCharacter (',', '.').getDoubleValue();
        const auto key = MusicalKey::parse (bpmEditor->getTextEditorContents ("key"));

        if (result == 1 && bpm > 0.0 && bpm < 400.0)
            controller.setOverride (id, bpm, key);
        else if (result == 2)
            controller.setOverride (id, 0.0, {});

        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AlbumWallPanel> (this)]
        {
            if (safe != nullptr)
                safe->bpmEditor.reset();
        });
    }), false);
}

void AlbumWallPanel::showRowMenu (int row)
{
    const auto open = row > controller.keepIndex();
    juce::PopupMenu menu;
    menu.addItem (1, TRANS ("Play from here"));
    menu.addItem (2, TRANS ("Pin / unpin"), open);
    menu.addItem (3, TRANS ("Other track here"), open);
    menu.addItem (4, TRANS ("Remove"), open);
    menu.addItem (5, TRANS ("BPM and key by hand"));

    menu.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<AlbumWallPanel> (this), row] (int result)
    {
        if (safe == nullptr)
            return;
        auto& c = safe->controller;
        switch (result)
        {
            case 1: c.playFrom (row); break;
            case 2: c.togglePin (row); break;
            case 3: c.swap (row); break;
            case 4: c.remove (row); break;
            case 5: safe->editBpm (row); break;
            default: break;
        }
    });
}

} // namespace bati
