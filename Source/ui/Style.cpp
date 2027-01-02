#include "Style.h"

namespace stsample::style
{

namespace
{
    const juce::Colour panelDark { 0xff1c1b20 };
}

void applyTheme()
{
    // The same graphite as ST EQ / ST Sat; warm white accent so the four layer colours are the only hues.
    auto& t = st::Theme::get();
    t.style = st::Theme::Style::silk;
    t.bg0 = juce::Colour (0xff111013);
    t.bg1 = juce::Colour (0xff18171b);
    t.bg2 = juce::Colour (0xff1f1e23);
    t.bg3 = juce::Colour (0xff29282e);
    t.bg4 = juce::Colour (0xff36353c);
    t.stroke = juce::Colour (0xff36353b);
    t.strokeSoft = juce::Colour (0xff201f24);
    t.displayTop = juce::Colour (0xff27252c);
    t.displayGlow = juce::Colour (0xff3b3a43);
    t.glassPanel = juce::Colour (0xa8292830);
    t.text = juce::Colour (0xffeeedf1);
    t.textDim = juce::Colour (0xffa3a1aa);
    t.textFaint = juce::Colour (0xff8f8d97);
    t.accent = juce::Colour (0xffe6dccd);
    t.accent2 = juce::Colour (0xffe6dccd);
    t.spectrum = juce::Colour (0xffd9d7e0);
    t.curve = juce::Colour (0xfff5f1ec);
}

juce::Colour emptyInk() { return juce::Colour (0xff77757f); }

juce::Colour tinted (juce::Colour c, float amount) { return panelDark.interpolatedWith (c, amount); }

juce::Path softRect (juce::Rectangle<float> r, float c)
{
    const float x = r.getX(), y = r.getY(), x1 = r.getRight(), y1 = r.getBottom();
    juce::Path p;
    p.startNewSubPath (x + c, y);
    p.lineTo (x1 - c, y);   p.quadraticTo (x1, y, x1, y + c);
    p.lineTo (x1, y1 - c);  p.quadraticTo (x1, y1, x1 - c, y1);
    p.lineTo (x + c, y1);   p.quadraticTo (x, y1, x, y1 - c);
    p.lineTo (x, y + c);    p.quadraticTo (x, y, x + c, y);
    p.closeSubPath();
    return p;
}

/** Smoked glass: soft shadow, dark translucent fill, an edge lit from above. */
static void paintGlassPanel (juce::Graphics& g, juce::Rectangle<float> box)
{
    const auto outline = softRect (box, layout::panelRadius);
    juce::DropShadow (juce::Colours::black.withAlpha (0.24f), 19, { 0, 6 }).drawForPath (g, outline);
    g.setColour (juce::Colour (0xff0c0b0e).withAlpha (0.45f));
    g.fillPath (outline);
    g.setColour (juce::Colour (0xff151418).withAlpha (0.75f));
    g.fillPath (outline);

    juce::ColourGradient smoke (juce::Colour (0xff3a3840).withAlpha (0.42f), 0.0f, box.getY(),
                                juce::Colour (0xff131216).withAlpha (0.74f), 0.0f, box.getBottom(), false);
    smoke.addColour (0.45, juce::Colour (0xff1d1c21).withAlpha (0.62f));
    g.setGradientFill (smoke);
    g.fillPath (outline);

    juce::ColourGradient edge (juce::Colours::white.withAlpha (0.26f), 0.0f, box.getY(), juce::Colours::white.withAlpha (0.12f), 0.0f, box.getBottom(), false);
    edge.addColour (0.3, juce::Colours::white.withAlpha (0.11f));
    g.setGradientFill (edge);
    g.strokePath (outline, juce::PathStrokeType (0.88f));
}

void paintBackdrop (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto white = juce::Colours::white;
    constexpr float top = layout::headerBottom, bottom = 649.6f;
    juce::ColourGradient base (juce::Colour (0xff26242b), 0.0f, top, juce::Colour (0xff0f0e11), 0.0f, bottom, false);
    base.addColour (0.42, juce::Colour (0xff18171b));
    base.addColour (0.75, juce::Colour (0xff111013));
    g.setGradientFill (base);
    g.fillRect (r);

    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1b1a1e), 0.0f, 0.0f, juce::Colour (0xff161518), 0.0f, top, false));
    g.fillRect (r.withHeight (top));
    g.setColour (white.withAlpha (0.06f));
    g.fillRect (r.getX(), top, r.getWidth(), 0.8f);

    st::paint::fadedLine (g, { 239.2f, 64.0f }, { 239.2f, 552.0f }, white.withAlpha (0.05f), 0.8f, 0.06f);

    for (int l = 0; l < kNumLayers; ++l)
        paintGlassPanel (g, layout::layerPanel (l));
}

void paintFooter (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour (juce::Colour (0xff161518));
    g.fillRect (r);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (r.withHeight (0.8f));
}

void drawText (juce::Graphics& g, const juce::String& text, float x, float baseline, const juce::Font& font, juce::Colour c,
               Anchor anchor, float maxWidth)
{
    if (text.isEmpty()) return;
    juce::GlyphArrangement line;
    if (maxWidth > 0.0f) line.addCurtailedLineOfText (font, text, 0.0f, 0.0f, maxWidth, true);
    else                 line.addLineOfText (font, text, 0.0f, 0.0f);
    if (anchor != Anchor::left)
        x -= line.getBoundingBox (0, -1, true).getWidth() * (anchor == Anchor::centre ? 0.5f : 1.0f);
    g.setColour (c);
    line.draw (g, juce::AffineTransform::translation (x, baseline));
}

void drawHeadphones (juce::Graphics& g, juce::Point<float> c, juce::Colour col, float scale)
{
    const float u = 0.8f * scale;
    const auto place = juce::AffineTransform::scale (u).translated (c.x, c.y);
    juce::Path band, cups;
    band.startNewSubPath (-6.5f, 2.0f);
    band.lineTo (-6.5f, 0.0f);
    band.addCentredArc (0.0f, 0.0f, 6.5f, 6.5f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
    band.lineTo (6.5f, 2.0f);
    cups.addRoundedRectangle (-7.5f, 0.5f, 4.0f, 6.0f, 1.8f);
    cups.addRoundedRectangle (3.5f, 0.5f, 4.0f, 6.0f, 1.8f);
    g.setColour (col);
    g.strokePath (band, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
    g.fillPath (cups, place);
}

void drawCycle (juce::Graphics& g, juce::Point<float> c, juce::Colour col, float radius)
{
    constexpr float pi = juce::MathConstants<float>::pi;
    juce::Path p;
    for (const float turn : { 0.0f, pi })
    {
        const float end = turn + 0.8f * pi;
        p.addCentredArc (c.x, c.y, radius, radius, 0.0f, turn + 0.14f * pi, end, true);
        // its head, along the circle
        juce::Path head;
        head.startNewSubPath (-0.5f * radius, -0.5f * radius);
        head.lineTo (0.0f, 0.0f);
        head.lineTo (0.5f * radius, -0.5f * radius);
        p.addPath (head, juce::AffineTransform::rotation (end - 0.5f * pi).translated (c.getPointOnCircumference (radius, end)));
    }
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawPhase (juce::Graphics& g, juce::Point<float> c, juce::Colour col)
{
    juce::Path p;
    p.addEllipse (juce::Rectangle<float> (7.36f, 7.36f).withCentre (c));
    p.startNewSubPath (c.translated (-4.4f, 4.4f));
    p.lineTo (c.translated (4.4f, -4.4f));
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace stsample::style
