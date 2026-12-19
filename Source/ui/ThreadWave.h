#pragma once
#include "../dsp/Sample.h"

namespace stsample
{

/** One sample drawn as woven threads: its outline (a calm line over the peaks, worked out from the peak data) at
    several heights, mirrored around the centre line, a soft fill and the real waveform faintly inside. Outside the
    played region the plain waveform shows on its own.

    The outline is worked out once per sample and width, and both pictures are kept as images at the display's
    resolution, so drawing a strip of it every frame costs next to nothing. Message thread only. */
class ThreadWave
{
public:
    /** The sample to draw (null = nothing) in a wave area of this size (design px). Does work only when something changed. */
    void set (const SampleData*, juce::Rectangle<float> area, juce::Colour);

    /** Draws x0..x1 of the area (same coordinates as `area`): the threads, or the plain waveform.
        `phase` = where the component's top left falls between two device pixels (see `pixelPhase`), so the images
        land exactly on pixels. */
    enum class Part { threads, plain };
    void draw (juce::Graphics&, Part, float x0, float x1, float opacity, juce::Point<float> phase);

    /** The outline for `columns` evenly spaced points, 0..1 of the sample's peak. The attack stays where it is (nothing
        shows before it), lobes of a low tone are joined, noise becomes a calm line, silence stays at zero. */
    static std::vector<float> outline (const SampleData&, int columns);

    /** Position of a component's top left between two device pixels (0..1 each way) when painting at `scale`. */
    static juce::Point<float> pixelPhase (const juce::Component&, float scale);

private:
    struct Key
    {
        const SampleData* data = nullptr;
        int frames = 0;
        float peak = 0.0f;
        juce::Rectangle<float> area;
        juce::Colour colour;
        bool operator== (const Key& o) const noexcept
        {
            return data == o.data && frames == o.frames && juce::exactlyEqual (peak, o.peak) && area == o.area && colour == o.colour;
        }
    };
    Key key;
    std::vector<float> env, wave, inner;   // outline (1 point / px), waveform magnitude and the one inside the threads (2 points / px)
    float scale = 0.0f;
    juce::Point<float> shownPhase;
    juce::Point<int> margin;        // device px from the images' corner to the area's
    std::array<juce::Image, 2> images;

    void render (Part);
    juce::Path shape (const std::vector<float>&, float height) const;
    juce::Path thread (float height) const;
    float xOf (size_t i, size_t count) const;
};

} // namespace stsample
