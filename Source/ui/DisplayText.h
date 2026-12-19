#pragma once
#include "Common.h"

/** Small helpers the two displays of a pad (wave lanes, blend pad) share. */
namespace stsample::display
{

/** Text with its baseline at `at.y`, starting (left) or ending (right) at `at.x`; longer than `width` = cut with "...". */
inline void text (juce::Graphics& g, const juce::String& s, juce::Point<float> at, float width, const juce::Font& font, juce::Colour c,
                  juce::Justification side = juce::Justification::left)
{
    const float h = font.getHeight() + 4.0f;
    const bool right = side.testFlags (juce::Justification::right);
    const juce::Rectangle<float> box (right ? at.x - width : at.x, at.y - (font.getAscent() - font.getHeight() * 0.5f) - h * 0.5f, width, h);
    if (! g.getClipBounds().toFloat().intersects (box)) return;
    g.setFont (font);
    g.setColour (c);
    g.drawText (s, box, (right ? juce::Justification::right : juce::Justification::left) | juce::Justification::verticallyCentred, true);
}

/** How strongly a layer shows: in full from a 10 % share of the blend, easing to half where the blend doesn't use it. */
inline float presence (float weight)
{
    const float x = juce::jlimit (0.0f, 1.0f, weight * weight * 10.0f);
    return 0.5f + 0.5f * x * x * (3.0f - 2.0f * x);
}

} // namespace stsample::display
