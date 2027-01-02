#pragma once
#include "WaveDisplay.h"
#include "XYPad.h"
#include "LayerPanel.h"

namespace stsample
{

/** The selected pad's note: a lifted tab showing the note name. Click for a note menu (by octave, with the pads already
    mapped), wheel or drag vertically to move by semitones. Cmd-click or Alt-click resets, right-click opens the
    parameter's menu. */
class NotePill : public juce::Component, public juce::SettableTooltipClient
{
public:
    NotePill (StSampleProcessor&, int pad);
    ~NotePill() override { letGo(); }
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    StSampleProcessor& proc;
    const int pad;
    juce::RangedAudioParameter& param;
    bool dragging = false;
    st::ValueDrag drag;
    st::WheelTurn wheelTurn;
    void setNote (int note);
    void reset() { proc.setPadNote (pad, kFirstDefaultNote + pad); repaint(); }
    void letGo();
};

/** How the layers play, trigger mode and choke group: the shell's menu with the text set as in the note tab. */
class TabMenu : public st::Dropdown
{
public:
    using st::Dropdown::Dropdown;
    void paint (juce::Graphics&) override;
};

/** The pad's round controls: the shell's dial (st::Knob::Look::dial with the value on its face), drawn with ST Sample's
    own ring. setRing (param) makes the ring a second control with 41 plain ticks, one white mark at the value and L / R
    below (Level, with Pan on its rim); without it there is only the face (Velocity). */
class PadDial : public st::Knob
{
public:
    PadDial (juce::RangedAudioParameter&, juce::UndoManager*, const juce::String& label, float faceRadius);
    void setRing (juce::RangedAudioParameter&, const juce::String& label);
    void paint (juce::Graphics&) override;

private:
    const juce::String caption;
    juce::String ringCaption;
    juce::RangedAudioParameter* ring = nullptr;
};

/** Everything about the selected pad: header (name, note, learn, blend or round robin, trigger mode, choke group, mute / solo / listen), the
    waveform lanes, the blend pad, the pad's Level (Pan on its rim) and Velocity, and the four layer panels. The editor
    rebuilds it when the selection changes and cross-fades. */
class PadView : public juce::Component, private juce::ChangeListener
{
public:
    PadView (Services&, int pad);
    ~PadView() override;

    /** Where the editor puts it (the fixed glass of the layer panels is drawn by the window, see LayerPanel). */
    static constexpr int originX = 242, originY = 48, width = 788, height = 514;

    int getPad() const noexcept { return pad; }
    void tick (double dt);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    WaveDisplay& getWave() noexcept { return wave; }
    XYPad& getXY() noexcept { return xy; }
    LayerPanel& getLayerPanel (int l) noexcept { return *layers[(size_t) l]; }

private:
    Services& services;
    StSampleProcessor& proc;
    const int pad;

    NotePill note;
    st::PillButton learn { "Learn" };
    std::unique_ptr<TabMenu> layerPlay, mode, choke;
    std::unique_ptr<st::ToggleChip> mute, solo;
    ListenButton play { "Play this pad" };
    WaveDisplay wave;
    XYPad xy;
    std::unique_ptr<PadDial> level, velocity;
    std::array<std::unique_ptr<LayerPanel>, kNumLayers> layers;
    juce::Rectangle<int> nameArea, gmArea;
    juce::Font nameFont { st::fonts::semibold (19.85f) };
    juce::String shownName;
    int shownNote = -1;
    bool learning = false;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
};

} // namespace stsample
