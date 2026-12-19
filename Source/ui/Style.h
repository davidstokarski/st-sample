#pragma once
#include "../Params.h"

/** ST Sample's part of the ST family look (st-shell docs/DESIGN.md, "Silk style"; same graphite as ST EQ / ST Sat):
    smoked glass, softly lifted tabs, open knob outlines, sentence case. A warm white accent marks what belongs to the
    pad (selection, Level / Velocity, keys); the four layer colours are the only hues and are used only for things of
    that layer. Red is kept for missing files. */
namespace stsample::style
{
    /** Sets the shared ST tokens. Called once from the processor constructor. */
    void applyTheme();

    /** Where the window's fixed parts are, in design units (1040 x 690). */
    namespace layout
    {
        constexpr float headerBottom = 43.2f;      // edge of the header strip
        constexpr float panelWidth = 184.8f, panelHeight = 180.8f, panelTop = 374.4f, panelRadius = 14.4f;
        /** The glass of layer panel 0..3. */
        inline juce::Rectangle<float> layerPanel (int l)
        {
            constexpr float x[kNumLayers] = { 248.0f, 445.6f, 644.0f, 841.6f };
            return { x[l], panelTop, panelWidth, panelHeight };
        }
    }

    /** Everything that never changes: graphite gradient, header strip, the divider next to the pad list and the glass
        of the four layer panels. The editor renders it once per pixel scale. */
    void paintBackdrop (juce::Graphics&, juce::Rectangle<float> window);

    /** Footer strip: flat and dark with a faint line along its top. */
    void paintFooter (juce::Graphics&, juce::Rectangle<float> area);

    /** Smoked glass: soft shadow, dark translucent fill, an edge lit from above. */
    void paintGlassPanel (juce::Graphics&, juce::Rectangle<float> box);

    /** Recessed display well (wave lanes): dark fill and a faint hairline. */
    void paintWell (juce::Graphics&, juce::Rectangle<float> box, float radius, juce::Colour tint = {});

    /** Rectangle with the soft corners of the glass panels. */
    juce::Path softRect (juce::Rectangle<float>, float radius);

    /** Ink of things that are there but empty (empty pads and layers). */
    juce::Colour emptyInk();
    /** `c` mixed into the dark of the panels: `amount` 0 = panel, 1 = c. */
    juce::Colour tinted (juce::Colour c, float amount);

    enum class Anchor { left, centre, right };
    /** One line of text placed by its baseline, cut with an ellipsis when wider than maxWidth (0 = no limit). */
    void drawText (juce::Graphics&, const juce::String&, float x, float baseline, const juce::Font&, juce::Colour,
                   Anchor = Anchor::left, float maxWidth = 0.0f);

    /** Glyphs of the small tabs: headphones (listen) and a struck-through circle (phase invert). */
    void drawHeadphones (juce::Graphics&, juce::Point<float> centre, juce::Colour, float scale = 1.0f);
    void drawPhase (juce::Graphics&, juce::Point<float> centre, juce::Colour);
}
