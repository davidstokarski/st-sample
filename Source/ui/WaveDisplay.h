#pragma once
#include "Common.h"
#include "ThreadWave.h"

namespace stsample
{

/** The selected pad's four layers as stacked lanes (A-D, in their colours), each drawn as woven threads (`ThreadWave`);
    a layer the blend barely uses is quieter. Outside start..end the plain waveform shows faintly. White handles at the
    start and the end are dragged sideways; the end fades over the cut. Live playheads. Click plays the layer alone, an
    empty lane opens the file chooser, right-click opens the sample menu, dropping a file loads it into that lane.

    The lanes are kept as a picture; a moving playhead repaints only its own strip. */
class WaveDisplay : public juce::Component, public juce::FileDragAndDropTarget, private juce::ChangeListener
{
public:
    WaveDisplay (Services&, int pad);
    ~WaveDisplay() override;

    void tick (double dt);

    void paint (juce::Graphics&) override;
    void resized() override { repaint(); }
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

    juce::Rectangle<float> laneBounds (int layer) const;

private:
    Services& services;
    StSampleProcessor& proc;
    const int pad;

    enum class Handle { none, start, end };
    struct Hover { int lane = -1; Handle handle = Handle::none; bool operator== (const Hover&) const = default; };
    Hover hover, drag;
    float dragStart = 0.0f;                     // where the handle stood when it was taken hold of
    st::PointerTrail trail;
    int dropLane = -1;
    std::array<float, kNumLayers> playheads {};

    /** What a lane shows of the parameters (they can change from automation, undo or the knobs below, also between a frame and
        its painting: only tick() reads them, and has the lane painted). */
    struct Shown
    {
        float start = 0.0f, end = 1.0f, presence = 1.0f;
        bool operator== (const Shown& o) const noexcept
        {
            return juce::exactlyEqual (start, o.start) && juce::exactlyEqual (end, o.end) && juce::exactlyEqual (presence, o.presence);
        }
    };
    std::array<Shown, kNumLayers> shown;
    std::array<ThreadWave, kNumLayers> waves;

    /** All the lanes show, apart from the playheads and the readout of a dragged handle. */
    struct Lanes
    {
        std::array<Shown, kNumLayers> shown;
        std::array<const SampleData*, kNumLayers> data {};
        int kitVersion = 0, dropLane = -1;      // (names, errors and what else the kit knows)
        Hover hover, drag;
        bool operator== (const Lanes&) const = default;
    };
    st::StillPicture<Lanes> lanesPicture;
    // While the blend moves, only how strong the waves are changes: what lies behind and in front of them stands still.
    st::StillPicture<Lanes> behindPicture, frontPicture;
    int kitVersion = 0;

    juce::Rectangle<float> waveArea (int layer) const;
    float xForPosition (int layer, float pos01) const;
    float positionForX (int layer, float x) const;
    float startOf (int layer);
    float endOf (int layer);
    Hover hitTestHandles (juce::Point<float>) const;
    int laneAt (juce::Point<float>) const;
    std::array<Shown, kNumLayers> readShown();
    void repaintLane (int layer);
    void setHover (Hover);
    void paintLanes (juce::Graphics&, const Lanes&);
    void paintLane (juce::Graphics&, int layer);
    void paintWave (juce::Graphics&, int layer);
    void paintHandles (juce::Graphics&, int layer);
    void paintHandle (juce::Graphics&, int layer, Handle, float x);
    void paintReadout (juce::Graphics&, int layer, float x);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
};

} // namespace stsample
