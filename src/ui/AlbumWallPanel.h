#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "app/Settings.h"
#include "autodj/AlbumWallController.h"
#include "autodj/AlbumWallForm.h"
#include "i18n/Localisation.h"

namespace bati
{

/** AlbumWall's tab in the library area: the session form (styles, tempo, length or
    segments, curve, sources, advanced options), the chart of the target curve with every
    planned track and where the session is, and the plan with its actions (Fijar, Otra,
    Quitar, Recuperar, BPM and key by hand). Ported from AlbumWall-DJ's web panel
    (SessionForm, SegmentEditor, PlanChart, PlanList, Notices). */
class AlbumWallPanel : public juce::Component,
                       private juce::ChangeListener,
                       private juce::Timer
{
public:
    AlbumWallPanel (AlbumWallController&, Settings&, Localisation&);
    ~AlbumWallPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** "Play with AlbumWall" on a playlist or playlist folder: the form's source becomes that
        playlist alone, and AlbumWall starts with it (or, when it is already mixing, moves to
        it after the track playing). */
    void playPlaylist (juce::int64 id);

private:
    class Form;
    class Chart;
    class PlanModel;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void retranslate();
    void refresh();
    void formChanged();
    void generate();
    void applyChanges();
    void editBpm (int row);
    void showRowMenu (int row);

    AlbumWallController& controller;
    Settings& settings;
    Localisation& localisation;

    autodj::FormState formState;
    std::unique_ptr<Form> form;
    juce::Viewport formView;
    std::unique_ptr<Chart> chart;
    std::unique_ptr<PlanModel> planModel;
    juce::TableListBox planTable;
    juce::Label summary, notices, emptyMessage;
    juce::TextButton restoreButton;
    std::unique_ptr<juce::AlertWindow> bpmEditor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AlbumWallPanel)
};

} // namespace bati
