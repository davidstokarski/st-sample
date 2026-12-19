#pragma once
#include "Common.h"

namespace stsample
{

/** Sample menu: a lifted tab with the layer's letter in its colour and the sample's name; ‹ › on hover (‹ takes the
    letter's place) step through its folder, click for the menu. An empty layer offers "Load sample". */
class SampleSelector : public juce::Component, public juce::SettableTooltipClient
{
public:
    SampleSelector (Services&, int pad, int layer);

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    Services& services;
    const int pad, layer;
    float wheelAccum = 0.0f;
    juce::Rectangle<float> leftArrow() const, rightArrow() const;
};

/** Phase invert tab: a struck-through circle, lit in the layer's colour while the layer is inverted. */
class PhaseChip : public st::ToggleChip
{
public:
    using st::ToggleChip::ToggleChip;
    void setTint (juce::Colour c) { tint = c; repaint(); }
    void paint (juce::Graphics&) override;

private:
    juce::Colour tint;
};

/** Layer knob. A bipolar one shows a short dash while it rests at its centre. */
class LayerKnob : public st::Knob
{
public:
    LayerKnob (juce::RangedAudioParameter&, juce::UndoManager*, const juce::String& label, juce::Colour, bool isBipolar = false);
    void paint (juce::Graphics&) override;

private:
    const juce::Colour ink;
    const bool centred;
};

/** One layer of the selected pad: sample menu, phase invert and listen on one row, then Gain / Pitch / Length in the
    layer's colour and a line about the sample. An empty layer dims its controls and offers "Load sample". Drop a file
    on it to load it. The smoked glass behind it is part of the window's backdrop (style::paintBackdrop): it is the same
    for every pad and stays still while the pads cross-fade. */
class LayerPanel : public juce::Component, public juce::FileDragAndDropTarget, private juce::ChangeListener
{
public:
    LayerPanel (Services&, int pad, int layer);
    ~LayerPanel() override;

    /** Puts the component over its glass (parent = the pad view, at `origin` in the window). */
    void place (juce::Point<int> origin);

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropping = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropping = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    Services& services;
    StSampleProcessor& proc;
    const int pad, layer;
    std::unique_ptr<PhaseChip> invert;
    ListenButton listen { "Listen: play this layer on its own" };
    SampleSelector selector;
    std::unique_ptr<LayerKnob> gain, pitch, length;
    juce::Rectangle<float> box;   // the glass, in local coordinates
    bool dropping = false;

    void refresh();
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
};

} // namespace stsample
