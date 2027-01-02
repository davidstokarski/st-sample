#include "XYPad.h"
#include "DisplayText.h"

namespace stsample
{

namespace
{
    constexpr float puckReach = 14.0f;                        // where a right-click means the puck, not the corner behind it
    constexpr float puckInset = 11.0f;                        // the puck's travel stops short of the edges
    constexpr float panelRadius = 14.4f, textMargin = 14.4f;
    constexpr float contourStep = 18.4f;
    constexpr int contours = 8;
    constexpr float cornerTextHeight = 62.0f;
}

XYPad::XYPad (Services& s, int p)
    : services (s), proc (s.getProcessor()), pad (p),
      px (proc.padParam (p, "x")), py (proc.padParam (p, "y"))
{
    proc.getKit().addChangeListener (this);
    setRoundRobin (proc.isRoundRobin (pad));
    readShown();
}

void XYPad::setRoundRobin (bool on)
{
    roundRobin = on;
    if (on) letGo();
    for (auto& light : turnLight) light.snap (0.0f);
    setTooltip (on ? "Round robin: every hit plays the next layer. Click a corner to hear it, drop a sample on it to load it, right-click for its menu"
                   : "XY blend: drag to mix the four layers (Shift = fine, double-click centres). Drop a sample on a corner to load it, or right-click there for its menu");
}

XYPad::~XYPad()
{
    letGo();
    proc.getKit().removeChangeListener (this);
}

juce::Rectangle<float> XYPad::field() const
{
    return getLocalBounds().toFloat().reduced (1.0f);
}

juce::Rectangle<float> XYPad::panel() const
{
    return getLocalBounds().toFloat().reduced (2.4f);
}

juce::Point<float> XYPad::puckAt (float x, float y) const
{
    const auto a = getLocalBounds().toFloat().reduced (puckInset);
    return { a.getX() + x * a.getWidth(), a.getY() + y * a.getHeight() };
}

void XYPad::readShown()
{
    const unsigned mask = proc.getEngine().getLoadedMask (pad);
    shownX = proc.getPadValue (pad, "x");
    shownY = proc.getPadValue (pad, "y");
    shownWeights = roundRobin ? std::array<float, kNumLayers> {} : blendWeights (shownX, shownY, mask);
    for (int l = 0; l < kNumLayers; ++l)
        shownPresence[(size_t) l] = ((mask >> l) & 1u) == 0 ? 0.0f
                                  : roundRobin ? 0.6f + 0.4f * turnLight[(size_t) l].current : display::presence (shownWeights[(size_t) l]);
}

int XYPad::cellAt (juce::Point<float> p) const
{
    const auto f = field();
    if (! f.contains (p)) return -1;
    const int cx = p.x >= f.getCentreX() ? 1 : 0, cy = p.y >= f.getCentreY() ? 1 : 0;
    return cy * 2 + cx;
}

juce::Point<float> XYPad::valueAt (juce::Point<float> p) const
{
    const auto f = field().reduced (10.0f);
    return { juce::jlimit (0.0f, 1.0f, (p.x - f.getX()) / f.getWidth()), juce::jlimit (0.0f, 1.0f, (p.y - f.getY()) / f.getHeight()) };
}

void XYPad::setValue (juce::Point<float> v)
{
    px.setValueNotifyingHost (px.convertTo0to1 (juce::jlimit (0.0f, 1.0f, v.x)));
    py.setValueNotifyingHost (py.convertTo0to1 (juce::jlimit (0.0f, 1.0f, v.y)));
}

void XYPad::tick (double dt)
{
    if (const bool rr = proc.isRoundRobin (pad); rr != roundRobin)
    {
        setRoundRobin (rr);
        repaint();
    }
    if (roundRobin)
        for (int l = 0; l < kNumLayers; ++l)
        {
            auto& light = turnLight[(size_t) l];
            light.setTarget (proc.getEngine().getPlayhead (pad, l) >= 0.0f ? 1.0f : 0.0f);
            light.tick (dt, light.target > light.current ? 40.0f : 9.0f);
        }

    const float x = shownX, y = shownY;
    const auto presence = shownPresence;
    readShown();
    if (! roundRobin && (! juce::exactlyEqual (x, shownX) || ! juce::exactlyEqual (y, shownY)))
    {
        repaintPuck (x, y);
        repaintPuck (shownX, shownY);
        if (showsShares()) repaintCorners();
    }
    if (presence != shownPresence) services.repaintMoved (*this, getLocalBounds());
}

void XYPad::repaintPuck (float x, float y)
{
    const auto c = puckAt (x, y);
    const auto p = panel();
    services.repaintMoved (*this, juce::Rectangle<float> (40.0f, 40.0f).withCentre (c).getSmallestIntegerContainer());
    services.repaintMoved (*this, juce::Rectangle<float> (p.getX(), c.y - 1.0f, p.getWidth(), 2.0f).getSmallestIntegerContainer());
    services.repaintMoved (*this, juce::Rectangle<float> (c.x - 1.0f, p.getY(), 2.0f, p.getHeight()).getSmallestIntegerContainer());
}

void XYPad::repaintCorners()
{
    auto p = panel().getSmallestIntegerContainer();
    services.repaintMoved (*this, p.removeFromTop ((int) (textMargin + cornerTextHeight)));
    services.repaintMoved (*this, p.removeFromBottom ((int) (textMargin + cornerTextHeight)));
}

void XYPad::renderGlow (float scale)
{
    const auto p = panel();
    juce::Path shape;
    shape.addRoundedRectangle (p, panelRadius);
    const auto make = [&] (juce::Image& img, auto&& paint)
    {
        img = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) getWidth() * scale)),
                           juce::jmax (1, juce::roundToInt ((float) getHeight() * scale)), true);
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale (scale));
        paint (g);
    };

    glowScale = scale;
    make (ground, [&] (juce::Graphics& g)
    {
        g.setColour (st::Theme::get().bg0);
        g.fillPath (shape);
    });
    make (edge, [&] (juce::Graphics& g)
    {
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (p.reduced (0.4f), panelRadius, 0.8f);
    });
    // every corner's light and contour lines at full strength
    for (int l = 0; l < kNumLayers; ++l)
        make (cornerGlow[(size_t) l], [&] (juce::Graphics& g)
        {
            g.reduceClipRegion (shape);
            const auto c = layerColour (l);
            const juce::Point<float> corner (l % 2 == 0 ? p.getX() : p.getRight(), l / 2 == 0 ? p.getY() : p.getBottom());
            juce::ColourGradient pool (c.withAlpha (0.4f), corner, c.withAlpha (0.0f), corner.translated (p.getWidth() * 0.95f, 0.0f), true);
            pool.addColour (0.45, c.withAlpha (0.16f));
            g.setGradientFill (pool);
            g.fillRect (p);
            for (int k = 1; k <= contours; ++k)
            {
                const float r = contourStep * (float) k;
                g.setColour (c.withAlpha (0.62f - 0.06f * (float) k));
                g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (corner), 0.8f);
            }
        });
}

void XYPad::paintCorner (juce::Graphics& g, int l, float presence, float weight)
{
    const auto& t = st::Theme::get();
    const auto& layer = proc.getKit().getLayer (pad, l);
    const auto p = panel();
    const bool loaded = presence > 0.0f, right = l % 2 == 1, bottom = l / 2 == 1;
    const auto side = right ? juce::Justification::right : juce::Justification::left;
    const float x = right ? p.getRight() - textMargin : p.getX() + textMargin, width = p.getWidth() * 0.5f - textMargin - 6.0f;

    // letter, name and (while the pointer is here) the layer's share, inwards from the edge at the top
    const float letterY = bottom ? p.getBottom() - 30.4f : p.getY() + 25.6f;
    const float nameY = bottom ? p.getBottom() - 14.4f : p.getY() + 41.6f;
    const float shareY = bottom ? p.getBottom() - 51.2f : p.getY() + 56.8f;
    display::text (g, layerLetter (l), { x, letterY }, 30.0f, st::fonts::semibold (21.3f),
                   loaded ? layerColour (l).withAlpha (presence) : t.textFaint.withAlpha (0.5f), side);
    display::text (g, layer.source.isEmpty() ? juce::String ("Empty") : layer.name, { x, nameY }, width, st::fonts::medium (12.1f),
                   loaded ? t.silkInk.withAlpha (presence) : t.textFaint.withAlpha (0.6f), side);
    if (loaded && showsShares())
        display::text (g, juce::String (juce::roundToInt (weight * weight * 100.0f)) + "%", { x, shareY }, width, st::fonts::semibold (12.1f),
                       t.text.withAlpha (0.5f + 0.5f * presence), side);
}

void XYPad::paint (juce::Graphics& g)
{
    Shown now;
    now.numbers[0] = shownX;
    now.numbers[1] = shownY;
    for (size_t l = 0; l < kNumLayers; ++l)
    {
        now.numbers[2 + l] = shownWeights[l];
        now.numbers[2 + kNumLayers + l] = shownPresence[l];
    }
    now.kitVersion = kitVersion;
    now.dropCell = dropCell;
    now.shares = showsShares();
    now.dragging = dragging;
    now.roundRobin = roundRobin;
    picture.draw (g, *this, getLocalBounds(), now, [this] (juce::Graphics& p) { paintPad (p); });
}

void XYPad::paintPad (juce::Graphics& g)
{
    const auto p = panel();

    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (ground.isNull() || ! juce::exactlyEqual (scale, glowScale) || ground.getWidth() != juce::roundToInt ((float) getWidth() * scale)) renderGlow (scale);
    const auto lay = [&] (const juce::Image& img, float opacity)
    {
        g.setOpacity (opacity);
        g.drawImage (img, getLocalBounds().toFloat());
    };
    lay (ground, 1.0f);
    for (int l = 0; l < kNumLayers; ++l)
        if (const float presence = shownPresence[(size_t) l]; presence > 0.0f) lay (cornerGlow[(size_t) l], presence);
    lay (edge, 1.0f);

    if (dropCell >= 0)
    {
        // the quarter a dropped sample would load into lights up
        const auto quarter = p.withSize (p.getWidth() * 0.5f, p.getHeight() * 0.5f)
                              .translated ((float) (dropCell % 2) * p.getWidth() * 0.5f, (float) (dropCell / 2) * p.getHeight() * 0.5f).reduced (4.0f);
        g.setColour (layerColour (dropCell).withAlpha (0.14f));
        g.fillRoundedRectangle (quarter, panelRadius - 4.0f);
        g.setColour (layerColour (dropCell).withAlpha (0.85f));
        g.drawRoundedRectangle (quarter.reduced (0.75f), panelRadius - 4.0f, 1.5f);
    }

    for (int l = 0; l < kNumLayers; ++l) paintCorner (g, l, shownPresence[(size_t) l], shownWeights[(size_t) l]);

    if (roundRobin) paintTurns (g);
    else paintPuck (g);
}

/** Round robin: four fields side by side and, in the middle, that they take turns. */
void XYPad::paintTurns (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto p = panel();
    const auto c = p.getCentre();
    const auto line = juce::Colours::white.withAlpha (0.16f);
    constexpr float gap = 17.0f;                // around the sign in the middle
    for (const float side : { -1.0f, 1.0f })
    {
        st::paint::fadedLine (g, { c.x + side * gap, c.y }, { c.x + side * (p.getWidth() * 0.5f - 8.0f), c.y }, line, 0.8f, 0.03f);
        st::paint::fadedLine (g, { c.x, c.y + side * gap }, { c.x, c.y + side * (p.getHeight() * 0.5f - 8.0f) }, line, 0.8f, 0.03f);
    }
    style::drawCycle (g, c, t.silkInk, 7.2f);
}

/** Cross-hair and puck. */
void XYPad::paintPuck (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto p = panel();
    const auto c = puckAt (shownX, shownY);
    const auto line = juce::Colours::white.withAlpha (dragging ? 0.32f : 0.2f);
    st::paint::fadedLine (g, { p.getX() + 8.0f, c.y }, { p.getRight() - 8.0f, c.y }, line, 0.8f, 0.03f);
    st::paint::fadedLine (g, { c.x, p.getY() + 8.0f }, { c.x, p.getBottom() - 8.0f }, line, 0.8f, 0.03f);

    const auto disc = [&] (float r) { return juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c); };
    {
        // halo and shadow stay inside the panel when the puck is at its edge
        juce::Graphics::ScopedSaveState state (g);
        juce::Path shape;
        shape.addRoundedRectangle (p, panelRadius);
        g.reduceClipRegion (shape);
        g.setColour (juce::Colours::white.withAlpha (showsShares() ? 0.16f : 0.1f));
        g.fillEllipse (disc (13.6f));
        juce::ColourGradient shadow (juce::Colours::black.withAlpha (0.4f), c.translated (0.0f, 2.4f), juce::Colours::transparentBlack, c.translated (14.0f, 2.4f), true);
        shadow.addColour (0.5, juce::Colours::black.withAlpha (0.3f));
        g.setGradientFill (shadow);
        g.fillEllipse (disc (14.0f).translated (0.0f, 2.4f));
    }
    g.setColour (t.silkFace);
    g.fillEllipse (disc (7.2f));
    g.setColour (t.silkMark);
    g.drawEllipse (disc (7.2f), 1.76f);
    g.fillEllipse (disc (1.92f));
}

void XYPad::mouseMove (const juce::MouseEvent&)
{
    if (! hovering) { hovering = true; repaint(); }
}

void XYPad::mouseExit (const juce::MouseEvent&)
{
    hovering = false;
    repaint();
}

void XYPad::grab()
{
    letGo();
    st::WheelTurn::endAny();
    proc.undoManager.beginNewTransaction ("Pad " + juce::String (pad + 1) + " Blend");
    px.beginChangeGesture();
    py.beginChangeGesture();
    dragging = true;
}

void XYPad::letGo()
{
    if (! std::exchange (dragging, false)) return;
    px.endChangeGesture();
    py.endChangeGesture();
    proc.undoManager.takeValues();
    repaint();
}

void XYPad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (! roundRobin && puckAt (shownX, shownY).getDistanceFrom (e.position) <= puckReach) { st::showMenu (blendMenu(), this, {}, true); return; }
        const int cell = cellAt (e.position);
        if (cell >= 0) services.showSampleMenu (pad, cell, *this);
        return;
    }
    if (roundRobin)
    {
        // as on the lanes: a click plays the layer, or looks for a sample
        const int cell = cellAt (e.position);
        if (cell < 0) return;
        if (proc.getKit().getLayer (pad, cell).source.isEmpty()) services.browseSamples (pad, cell);
        else proc.auditionPad (pad, 0.85f, cell);
        return;
    }
    if (e.mods.isCommandDown() || e.mods.isAltDown()) { centre(); return; }
    grab();

    // with Shift the puck moves from where it is, otherwise it jumps to the click
    dragStart = e.mods.isShiftDown() ? puckAt (proc.getPadValue (pad, "x"), proc.getPadValue (pad, "y")) : e.position;
    trail.begin (e);
    if (! e.mods.isShiftDown()) setValue (valueAt (dragStart));
    repaint();
}

void XYPad::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging) setValue (valueAt (dragStart + trail.move (e)));
}

void XYPad::mouseUp (const juce::MouseEvent&) { letGo(); }

void XYPad::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! roundRobin && ! e.mods.isAnyModifierKeyDown() && ! e.mods.isPopupMenu()) centre();
}

void XYPad::centre()
{
    grab();
    setValue ({ 0.5f, 0.5f });
    letGo();
}

/** The puck's own: it sets two parameters, so the host's items come for both. */
juce::PopupMenu XYPad::blendMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Pad " + juce::String (pad + 1) + " Blend");
    m.addItem ("Reset to default", [this] { centre(); });
    if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
        if (auto* context = editor->getHostContext())
            for (auto* p : { &px, &py })
                if (auto host = context->getContextMenuForParameter (p))
                    if (auto items = host->getEquivalentPopupMenu(); items.getNumItems() > 0) m.addSubMenu (p == &px ? "Blend X" : "Blend Y", items);
    return m;
}

bool XYPad::isInterestedInFileDrag (const juce::StringArray& files) { return hasAudioFiles (files); }

void XYPad::fileDragMove (const juce::StringArray&, int x, int y)
{
    const int c = cellAt ({ (float) x, (float) y });
    if (c != dropCell) { dropCell = c; repaint(); }
}

void XYPad::fileDragExit (const juce::StringArray&)
{
    dropCell = -1;
    repaint();
}

void XYPad::filesDropped (const juce::StringArray& files, int x, int y)
{
    const int c = cellAt ({ (float) x, (float) y });
    dropCell = -1;
    repaint();
    if (c >= 0) services.dropFiles (pad, c, files);
}

} // namespace stsample
