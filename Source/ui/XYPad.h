#pragma once
#include "Common.h"

namespace stsample
{

/** XY blend between the pad's four layers (A top-left, B top-right, C bottom-left, D bottom-right). Every loaded layer
    glows from its corner with contour lines around it, quieter where the blend barely uses it; empty corners stay dark.
    Drag the puck (click jumps, Shift = fine; double-click, Cmd-click or Alt-click centres), drop a sample on a corner to
    load that layer. Right-click on the puck opens the blend's menu, elsewhere the sample menu of that corner. Moving the
    puck repaints only the puck and its cross-hair.

    In round robin there is nothing to blend: no puck, a corner lights up while its layer plays, and a click plays it. */
class XYPad : public juce::Component, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient,
              private juce::ChangeListener
{
public:
    XYPad (Services&, int pad);
    ~XYPad() override;

    void tick (double dt);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

private:
    Services& services;
    StSampleProcessor& proc;
    const int pad;
    juce::RangedAudioParameter &px, &py;
    bool dragging = false, hovering = false;
    int dropCell = -1;
    juce::Point<float> dragStart;               // where the puck stood when it was taken hold of
    st::PointerTrail trail;
    void centre();
    juce::PopupMenu blendMenu();
    void grab();
    void letGo();

    /** The field without puck and text, at the display's resolution: its ground, what each corner adds at full strength, its edge.
        They only change with the size, so the blend can move without a new picture in every frame. */
    juce::Image ground, edge;
    std::array<juce::Image, kNumLayers> cornerGlow;
    float glowScale = 0.0f;

    /** The blend that is shown. Only tick() moves it, and has both places painted: the parameters can change at any time, also
        between a frame and its painting. */
    float shownX = 0.5f, shownY = 0.5f;
    std::array<float, kNumLayers> shownWeights {}, shownPresence {};    // each layer's share, how strongly it shows (0 = empty corner)

    /** All the pad shows: while the puck moves it is painted directly, at rest it is one picture. */
    struct Shown
    {
        std::array<float, 2 + 2 * kNumLayers> numbers {};       // the puck, each layer's share and presence
        int kitVersion = 0, dropCell = -1;
        bool shares = false, dragging = false, roundRobin = false;
        bool operator== (const Shown&) const = default;
    };
    bool roundRobin = false;                                            // (also only tick() changes it)
    std::array<st::Animated, kNumLayers> turnLight;                     // round robin: 1 = this layer plays
    st::StillPicture<Shown> picture;
    int kitVersion = 0;

    void paintPad (juce::Graphics&);
    juce::Rectangle<float> field() const;       // reacts to the mouse
    juce::Rectangle<float> panel() const;       // drawn
    juce::Point<float> puckAt (float x, float y) const;
    void readShown();
    void setRoundRobin (bool);
    void paintPuck (juce::Graphics&);
    void paintTurns (juce::Graphics&);
    bool showsShares() const noexcept { return (dragging || hovering) && ! roundRobin; }
    void repaintPuck (float x, float y);
    void repaintCorners();
    void renderGlow (float scale);
    void paintCorner (juce::Graphics&, int layer, float presence, float weight);
    int cellAt (juce::Point<float>) const;
    juce::Point<float> valueAt (juce::Point<float>) const;
    void setValue (juce::Point<float>);
    void changeListenerCallback (juce::ChangeBroadcaster*) override { ++kitVersion; repaint(); }
};

} // namespace stsample
