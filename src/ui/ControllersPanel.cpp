#include "ui/ControllersPanel.h"

#include "ui/BatiLookAndFeel.h"

namespace bati
{

//== ControllersPanel ============================================================
ControllersPanel::ControllersPanel (MidiController& m)
    : midi (m)
{
    title.setText (TRANS ("Connected MIDI controllers"), juce::dontSendNotification);
    title.setFont (juce::FontOptions (15.0f, juce::Font::bold));

    empty.setText (TRANS ("No MIDI controller is connected. Connect one by USB: it is found within a few seconds."),
                   juce::dontSendNotification);
    empty.setColour (juce::Label::textColourId, Palette::textDim);

    supportedTitle.setText (TRANS ("Controllers with a built-in mapping"), juce::dontSendNotification);
    supportedTitle.setFont (juce::FontOptions (15.0f, juce::Font::bold));

    juce::StringArray names;
    for (const auto& p : ControllerPresets::getBuiltIn())
        names.add (p.name + (p.verified ? juce::String() : " *"));

    supported.setText (names.joinIntoString (", ") + juce::newLine
                           + TRANS ("* Made from the published MIDI messages and not yet tried on the controller. "
                                    "If a control does something else, fix it with MIDI LEARN."),
                       juce::dontSendNotification);
    supported.setJustificationType (juce::Justification::topLeft);
    supported.setColour (juce::Label::textColourId, Palette::textDim);

    albumWallHelp.setText (TRANS ("AlbumWall Take Over / Back from the controller: SHIFT + LOAD "
                                  "(ASSIST./PREP. on the Inpulse 200 MK3, SMART FADER on the DDJ-FLX2). "
                                  "The DDJ-200, Starlight and Party Mix II have no free button for it: use the app's buttons or keys. "
                                  "Jog wheels nudge the tempo; SAMPLER pads play the sounds of the Sampler tab."),
                           juce::dontSendNotification);
    albumWallHelp.setJustificationType (juce::Justification::topLeft);
    albumWallHelp.setColour (juce::Label::textColourId, Palette::textDim);

    for (auto* c : std::initializer_list<juce::Component*> { &title, &empty, &supportedTitle, &supported, &albumWallHelp })
        addAndMakeVisible (c);

    rebuild();
    startTimerHz (2);
}

ControllersPanel::~ControllersPanel()
{
    stopTimer();
}

juce::String ControllersPanel::signature() const
{
    juce::String s;
    for (const auto& c : midi.getControllers())
        s << c.device << (c.enabled ? "1" : "0") << c.userMappings << ";";
    return s;
}

void ControllersPanel::timerCallback()
{
    if (signature() != lastSignature)
        rebuild();
}

void ControllersPanel::rebuild()
{
    lastSignature = signature();
    rows.clear();

    for (const auto& c : midi.getControllers())
    {
        auto* row = rows.add (new Row());
        const auto device = c.device;

        row->name.setText (device, juce::dontSendNotification);
        row->name.setFont (juce::FontOptions (14.0f, juce::Font::bold));

        juce::String status;
        if (c.preset != nullptr)
            status = TRANS ("Built-in mapping:") + " " + c.preset->name;
        else
            status = TRANS ("No built-in mapping: assign its controls with MIDI LEARN");

        if (c.userMappings > 0)
            status << "  -  " << TRANS ("controls learned:") << " " << c.userMappings;

        row->status.setText (status, juce::dontSendNotification);
        row->status.setColour (juce::Label::textColourId, Palette::textDim);

        row->useBuiltIn.setButtonText (TRANS ("Use the built-in mapping"));
        row->useBuiltIn.setToggleState (c.enabled, juce::dontSendNotification);
        row->useBuiltIn.setEnabled (c.preset != nullptr);
        row->useBuiltIn.onClick = [this, device, row] { midi.setPresetEnabled (device, row->useBuiltIn.getToggleState()); };

        row->reset.setButtonText (c.preset != nullptr ? TRANS ("Back to the built-in mapping") : TRANS ("Forget learned controls"));
        row->reset.setTooltip (TRANS ("Removes what was learned with MIDI LEARN on this controller"));
        row->reset.setEnabled (c.userMappings > 0);
        row->reset.onClick = [this, device] { midi.resetUserMappings (device); };

        for (auto* child : std::initializer_list<juce::Component*> { &row->name, &row->status, &row->useBuiltIn, &row->reset })
            row->addAndMakeVisible (child);

        addAndMakeVisible (row);
    }

    empty.setVisible (rows.isEmpty());
    resized();
}

void ControllersPanel::Row::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (22);
    reset.setBounds (top.removeFromRight (230).reduced (0, 1));
    useBuiltIn.setBounds (top.removeFromRight (220));
    name.setBounds (top);
    status.setBounds (area.removeFromTop (20));
}

void ControllersPanel::resized()
{
    auto area = getLocalBounds().reduced (16);

    title.setBounds (area.removeFromTop (24));
    area.removeFromTop (6);

    if (rows.isEmpty())
        empty.setBounds (area.removeFromTop (40));

    for (auto* row : rows)
    {
        row->setBounds (area.removeFromTop (44));
        area.removeFromTop (8);
    }

    area.removeFromTop (12);
    supportedTitle.setBounds (area.removeFromTop (24));
    supported.setBounds (area.removeFromTop (78));
    area.removeFromTop (8);
    albumWallHelp.setBounds (area.removeFromTop (96));
}

void ControllersPanel::paint (juce::Graphics& g)
{
    g.setColour (Palette::text.withAlpha (0.08f));
    for (auto* row : rows)
        g.fillRect (row->getBounds().withTop (row->getBottom() + 3).withHeight (1));
}

//== SamplerPanel ================================================================
SamplerPanel::SamplerPanel (AudioEngine& e, Settings& s)
    : engine (e), settings (s)
{
    help.setText (TRANS ("The SAMPLER pads of the controller (and the Sampler keys) play these sounds over the mix. "
                         "Each one has a built-in sound until you choose an audio file (up to 30 seconds)."),
                  juce::dontSendNotification);
    help.setJustificationType (juce::Justification::topLeft);
    help.setColour (juce::Label::textColourId, Palette::textDim);
    addAndMakeVisible (help);

    volumeLabel.setText (TRANS ("Sampler level") + ":", juce::dontSendNotification);
    volumeLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (volumeLabel);

    volume.setSliderStyle (juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volume.setRange (0.0, 1.0);
    volume.setValue (engine.getSampler().volume.load(), juce::dontSendNotification);
    volume.onValueChange = [this]
    {
        engine.getSampler().volume = (float) volume.getValue();
        settings.setSamplerVolume ((float) volume.getValue());
    };
    addAndMakeVisible (volume);

    for (int i = 0; i < Sampler::numSlots; ++i)
    {
        auto& slot = slots[(size_t) i];
        slot.number.setText (juce::String (i + 1), juce::dontSendNotification);
        slot.number.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        slot.number.setJustificationType (juce::Justification::centred);

        slot.play.setButtonText (TRANS ("Play"));
        slot.play.onClick = [this, i] { engine.getSampler().trigger (i); };
        slot.choose.setButtonText (TRANS ("Choose file..."));
        slot.choose.onClick = [this, i] { chooseFile (i); };
        slot.builtIn.setButtonText (TRANS ("Built-in sound"));
        slot.builtIn.onClick = [this, i] { setBuiltIn (i); };

        for (auto* c : std::initializer_list<juce::Component*> { &slot.number, &slot.name, &slot.play, &slot.choose, &slot.builtIn })
            addAndMakeVisible (c);
    }

    refresh();
    startTimerHz (10);
}

SamplerPanel::~SamplerPanel()
{
    stopTimer();
}

void SamplerPanel::refresh()
{
    for (int i = 0; i < Sampler::numSlots; ++i)
    {
        auto& slot = slots[(size_t) i];
        const auto sound = engine.getSampler().getSound (i);
        const auto isFile = sound != nullptr && sound->file != juce::File();

        slot.name.setText (sound == nullptr ? TRANS ("(empty)")
                                            : isFile ? sound->name : TRANS (Sampler::getBuiltInName (i)) + " (" + TRANS ("built-in") + ")",
                           juce::dontSendNotification);
        slot.name.setTooltip (isFile ? sound->file.getFullPathName() : juce::String());
        slot.builtIn.setEnabled (isFile);
    }
}

void SamplerPanel::timerCallback()
{
    for (int i = 0; i < Sampler::numSlots; ++i)
        slots[(size_t) i].number.setColour (juce::Label::textColourId,
                                            engine.getSampler().isPlaying (i) ? Palette::accent : Palette::text);
}

void SamplerPanel::chooseFile (int slot)
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Sound for sampler pad") + " " + juce::String (slot + 1),
                                                   settings.getSamplerFile (slot).getParentDirectory(),
                                                   AudioEngine::getSupportedWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, slot] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (file == juce::File())
                                  return;

                              if (auto sound = Sampler::load (engine.getFormatManager(), file))
                              {
                                  engine.getSampler().setSound (slot, sound);
                                  settings.setSamplerFile (slot, file);
                                  refresh();
                              }
                              else
                              {
                                  juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TRANS ("Sampler"),
                                                                          TRANS ("This file could not be read:") + " " + file.getFileName());
                              }
                          });
}

void SamplerPanel::setBuiltIn (int slot)
{
    engine.getSampler().setSound (slot, Sampler::makeBuiltIn (slot));
    settings.setSamplerFile (slot, {});
    refresh();
}

void SamplerPanel::resized()
{
    auto area = getLocalBounds().reduced (16);
    help.setBounds (area.removeFromTop (44));
    area.removeFromTop (6);

    {
        auto row = area.removeFromTop (28);
        volumeLabel.setBounds (row.removeFromLeft (140));
        volume.setBounds (row.removeFromLeft (260).reduced (8, 0));
    }

    area.removeFromTop (12);

    for (auto& slot : slots)
    {
        auto row = area.removeFromTop (28);
        slot.number.setBounds (row.removeFromLeft (32));
        slot.builtIn.setBounds (row.removeFromRight (130).reduced (2, 1));
        slot.choose.setBounds (row.removeFromRight (130).reduced (2, 1));
        slot.play.setBounds (row.removeFromRight (80).reduced (2, 1));
        slot.name.setBounds (row.reduced (6, 0));
        area.removeFromTop (6);
    }
}

} // namespace bati
