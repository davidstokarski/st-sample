#include "WaveDisplay.h"
#include "DisplayText.h"

namespace stsample
{

namespace
{
    constexpr float laneGap = 7.2f, laneRadius = 10.4f, handleGrab = 6.0f;
    constexpr float waveCentre = 37.6f, waveHalf = 18.1f;      // from the lane's top
    constexpr float handleTop = 16.0f, lineBottom = 55.2f;     // handles and playheads
    constexpr float playheadWidth = 1.44f;
}

WaveDisplay::WaveDisplay (Services& s, int p) : services (s), proc (s.getProcessor()), pad (p)
{
    proc.getKit().addChangeListener (this);
    playheads.fill (-1.0f);
    shown = readShown();
}

WaveDisplay::~WaveDisplay()
{
    letGo();
    proc.getKit().removeChangeListener (this);
}

juce::Rectangle<float> WaveDisplay::laneBounds (int layer) const
{
    const auto r = getLocalBounds().toFloat().reduced (0.4f, 0.8f);
    const float h = (r.getHeight() - laneGap * (kNumLayers - 1)) / (float) kNumLayers;
    return { r.getX(), r.getY() + (float) layer * (h + laneGap), r.getWidth(), h };
}

juce::Rectangle<float> WaveDisplay::waveArea (int layer) const
{
    const auto lane = laneBounds (layer);
    return { lane.getX() + 9.6f, lane.getY() + waveCentre - waveHalf, lane.getWidth() - 20.0f, waveHalf * 2.0f };
}

float WaveDisplay::xForPosition (int layer, float pos01) const
{
    const auto a = waveArea (layer);
    return a.getX() + juce::jlimit (0.0f, 1.0f, pos01) * a.getWidth();
}

float WaveDisplay::positionForX (int layer, float x) const
{
    const auto a = waveArea (layer);
    return juce::jlimit (0.0f, 1.0f, (x - a.getX()) / juce::jmax (1.0f, a.getWidth()));
}

float WaveDisplay::startOf (int layer) { return proc.getLayerValue (pad, layer, "start") * 0.01f; }

float WaveDisplay::endOf (int layer)
{
    const float s = startOf (layer);
    return s + (1.0f - s) * proc.getLayerValue (pad, layer, "length") * 0.01f;
}

int WaveDisplay::laneAt (juce::Point<float> p) const
{
    for (int l = 0; l < kNumLayers; ++l)
        if (laneBounds (l).expanded (0.0f, laneGap * 0.5f).contains (p)) return l;
    return -1;
}

WaveDisplay::Hover WaveDisplay::hitTestHandles (juce::Point<float> p) const
{
    auto* self = const_cast<WaveDisplay*> (this);
    const int l = laneAt (p);
    if (l < 0 || proc.getKit().getLayer (pad, l).data == nullptr) return { l, Handle::none };
    const float xs = xForPosition (l, self->startOf (l)), xe = xForPosition (l, self->endOf (l));
    const float ds = std::abs (p.x - xs), de = std::abs (p.x - xe);
    if (de <= handleGrab && de <= ds) return { l, Handle::end };
    if (ds <= handleGrab) return { l, Handle::start };
    return { l, Handle::none };
}

std::array<WaveDisplay::Shown, kNumLayers> WaveDisplay::readShown()
{
    std::array<Shown, kNumLayers> now;
    const auto weights = blendWeights (proc.getPadValue (pad, "x"), proc.getPadValue (pad, "y"), proc.getEngine().getLoadedMask (pad));
    for (int l = 0; l < kNumLayers; ++l) now[(size_t) l] = { startOf (l), endOf (l), display::presence (weights[(size_t) l]) };
    return now;
}

void WaveDisplay::repaintLane (int layer)
{
    if (layer >= 0) repaint (laneBounds (layer).expanded (1.0f).getSmallestIntegerContainer());
}

void WaveDisplay::changeListenerCallback (juce::ChangeBroadcaster*)
{
    for (int l = 0; l < kNumLayers; ++l)
        if (proc.getKit().getLayer (pad, l).data == nullptr) waves[(size_t) l].set (nullptr, {}, {});
    ++kitVersion;
    repaint();
}

void WaveDisplay::tick (double dt)
{
    if (turnedFor > 0.0 && (turnedFor -= dt) <= 0.0) { repaintLane (turned.lane); setHover (isMouseOver() ? hitTestHandles (getMouseXYRelative().toFloat()) : Hover {}); }
    const auto now = readShown();
    for (int l = 0; l < kNumLayers; ++l)
        if (! (now[(size_t) l] == shown[(size_t) l])) services.repaintMoved (*this, laneBounds (l).expanded (1.0f).getSmallestIntegerContainer());
    shown = now;

    for (int l = 0; l < kNumLayers; ++l)
    {
        const float ph = proc.getEngine().getPlayhead (pad, l);
        auto& was = playheads[(size_t) l];
        if (std::abs (ph - was) <= 1.0e-4f) continue;
        const auto lane = laneBounds (l);
        for (float p : { was, ph })
            if (p >= 0.0f)
                services.repaintMoved (*this, juce::Rectangle<float> (xForPosition (l, p) - 1.5f, lane.getY() + 18.0f, 3.0f, lineBottom - 17.0f).getSmallestIntegerContainer());
        was = ph;
    }
}

void WaveDisplay::paint (juce::Graphics& g)
{
    Lanes now { shown, {}, kitVersion, dropLane, hover, drag };
    for (int l = 0; l < kNumLayers; ++l) now.data[(size_t) l] = proc.getKit().getLayer (pad, l).data.get();
    lanesPicture.draw (g, *this, getLocalBounds(), now, [&] (juce::Graphics& p) { paintLanes (p, now); });

    g.setColour (st::Theme::get().silkMark);
    for (int l = 0; l < kNumLayers; ++l)
        if (const float ph = playheads[(size_t) l]; ph >= 0.0f && now.data[(size_t) l] != nullptr)
            g.fillRoundedRectangle (xForPosition (l, ph) - playheadWidth * 0.5f, laneBounds (l).getY() + 18.5f, playheadWidth, lineBottom - 17.8f, playheadWidth * 0.5f);

    if (const auto moved = drag.handle != Handle::none ? drag : turnedFor > 0.0 ? turned : Hover {}; moved.lane >= 0 && now.data[(size_t) moved.lane] != nullptr) paintReadout (g, moved);
}

void WaveDisplay::paintLanes (juce::Graphics& g, const Lanes& now)
{
    const auto each = [this] (juce::Graphics& p, void (WaveDisplay::*paintPart) (juce::Graphics&, int))
    {
        const auto clip = p.getClipBounds().toFloat();
        for (int l = 0; l < kNumLayers; ++l)
            if (clip.intersects (laneBounds (l).expanded (1.0f))) (this->*paintPart) (p, l);
    };
    auto still = now;
    for (auto& s : still.shown) s.presence = 0.0f;
    behindPicture.draw (g, *this, getLocalBounds(), still, [&] (juce::Graphics& p) { each (p, &WaveDisplay::paintLane); });
    each (g, &WaveDisplay::paintWave);
    frontPicture.draw (g, *this, getLocalBounds(), still, [&] (juce::Graphics& p) { each (p, &WaveDisplay::paintHandles); });
}

/** A lane without its wave. */
void WaveDisplay::paintLane (juce::Graphics& g, int l)
{
    const auto& t = st::Theme::get();
    const auto& layer = proc.getKit().getLayer (pad, l);
    const auto lane = laneBounds (l);
    const auto colour = layerColour (l);
    const bool empty = layer.source.isEmpty(), missing = layer.status == Kit::Status::missing, hovered = hover.lane == l;
    const auto edge = juce::Colours::white;

    // panel
    g.setColour (t.silkWell.withAlpha (empty ? 0.3f : 0.5f));
    g.fillRoundedRectangle (lane, laneRadius);
    if (dropLane == l)
    {
        g.setColour (colour.withAlpha (0.12f));
        g.fillRoundedRectangle (lane, laneRadius);
        g.setColour (colour.withAlpha (0.85f));
        g.drawRoundedRectangle (lane.reduced (0.35f), laneRadius, 1.5f);
    }
    else if (empty && layer.data == nullptr)
    {
        // free lane: the same panel, only dashed
        juce::Path outline, dashed;
        outline.addRoundedRectangle (lane, laneRadius);
        const float dash[] = { 4.0f, 4.0f };
        juce::PathStrokeType (0.8f).createDashedStroke (dashed, outline, dash, 2);
        g.setColour (edge.withAlpha (hovered ? 0.22f : 0.12f));
        g.fillPath (dashed);
    }
    else
    {
        g.setColour (edge.withAlpha (0.075f));
        g.drawRoundedRectangle (lane, laneRadius, 0.8f);
    }

    // letter + name, length on the right
    const float baseline = lane.getY() + 14.0f;
    float nameWidth = lane.getWidth() - 34.4f;
    display::text (g, layerLetter (l), { lane.getX() + 9.6f, baseline }, 14.0f, st::fonts::bold (12.4f), colour.withAlpha (empty ? 0.45f : 1.0f));
    if (layer.data != nullptr)
    {
        const auto& s = shown[(size_t) l];
        const auto length = st::params::formatMs ((float) (layer.data->getLengthSeconds() * (s.end - s.start) * 1000.0));
        display::text (g, length, { lane.getRight() - 10.4f, baseline }, 64.0f, st::fonts::medium (11.8f), t.textFaint, juce::Justification::right);
        nameWidth -= 64.0f;
    }
    if (! empty)
    {
        juce::String name = layer.name;
        if (missing) name << "  (" << layer.error << ")";
        else if (layer.status == Kit::Status::loading && layer.data == nullptr) name << "  (loading)";
        display::text (g, name, { lane.getX() + 24.0f, baseline }, nameWidth, st::fonts::medium (12.4f), missing ? t.danger.withAlpha (0.9f) : t.silkInk);
    }

    if (empty && layer.data == nullptr)
    {
        g.setFont (st::fonts::medium (12.0f));
        g.setColour (hovered ? t.textDim : t.textFaint.withAlpha (0.8f));
        g.drawText ("Drop a sample or click to browse", lane, juce::Justification::centred, false);
    }
}

/** Threads where the layer plays, the plain waveform around it. */
void WaveDisplay::paintWave (juce::Graphics& g, int l)
{
    const auto* data = proc.getKit().getLayer (pad, l).data.get();
    if (data == nullptr) return;
    const auto& s = shown[(size_t) l];
    const auto area = waveArea (l);
    const float xs = xForPosition (l, s.start), xe = xForPosition (l, s.end);
    auto& wave = waves[(size_t) l];
    wave.set (data, area, layerColour (l));
    const auto phase = ThreadWave::pixelPhase (*this, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (s.start > 0.0f) wave.draw (g, ThreadWave::Part::plain, area.getX() - 1.0f, xs, s.presence, phase);
    if (s.end < 1.0f) wave.draw (g, ThreadWave::Part::plain, xe, area.getRight() + 1.0f, s.presence, phase);
    wave.draw (g, ThreadWave::Part::threads, s.start > 0.0f ? xs : area.getX() - 1.0f, s.end < 1.0f ? xe : area.getRight() + 1.0f, s.presence, phase);
}

/** What lies over a wave: the end fades over the cut (as long as the engine's fade), the handles. */
void WaveDisplay::paintHandles (juce::Graphics& g, int l)
{
    const auto* data = proc.getKit().getLayer (pad, l).data.get();
    if (data == nullptr) return;
    const auto& t = st::Theme::get();
    const auto& d = *data;
    const auto& s = shown[(size_t) l];
    const auto area = waveArea (l);
    const float xs = xForPosition (l, s.start), xe = xForPosition (l, s.end);
    if (s.end < 0.9995f)
    {
        const double region = (double) (s.end - s.start) * d.numFrames;
        const double shortest = 0.002 * d.sampleRate, longest = 0.06 * d.sampleRate;
        const float fx = xe - (float) (juce::jlimit (shortest, longest, region * 0.2) / (double) d.numFrames) * area.getWidth();
        g.setGradientFill (juce::ColourGradient (t.silkWell.withAlpha (0.0f), fx, 0.0f, t.silkWell.withAlpha (0.5f), xe, 0.0f, false));
        g.fillRect (juce::Rectangle<float> (fx, area.getY() - 1.0f, xe - fx, area.getHeight() + 2.0f));
    }

    paintHandle (g, l, Handle::start, xs);
    paintHandle (g, l, Handle::end, xe);
}

void WaveDisplay::paintHandle (juce::Graphics& g, int l, Handle which, float x)
{
    const auto& s = shown[(size_t) l];
    const bool hot = (hover.lane == l && hover.handle == which) || (drag.lane == l && drag.handle == which);
    const bool atEdge = which == Handle::start ? s.start <= 0.0001f : s.end >= 0.9999f;
    if (atEdge && ! hot && hover.lane != l) return;   // an untrimmed end shows its handle under the pointer only

    const auto c = st::Theme::get().silkMark.withMultipliedAlpha (atEdge && ! hot ? 0.6f : 1.0f);
    const float y = laneBounds (l).getY(), top = y + handleTop, w = hot ? 1.5f : 1.04f, grip = hot ? 4.6f : 4.0f;
    g.setColour (c.withMultipliedAlpha (hot ? 1.0f : 0.75f));
    g.fillRect (juce::Rectangle<float> (x - w * 0.5f, top + 4.8f, w, lineBottom - handleTop - 4.8f));
    juce::Path tent;
    tent.addTriangle (x - grip, top, x + grip, top, x, top + grip * 1.4f);
    g.setColour (c);
    g.fillPath (tent);
}

/** Where a handle's value stands: on its line, inside the lane. */
juce::Rectangle<float> WaveDisplay::readoutBounds (Hover h, float w) const
{
    const auto area = waveArea (h.lane);
    const auto& s = shown[(size_t) h.lane];
    return juce::Rectangle<float> (w, 20.0f).withCentre ({ juce::jlimit (area.getX() + w * 0.5f, area.getRight() - w * 0.5f, xForPosition (h.lane, h.handle == Handle::start ? s.start : s.end)), area.getCentreY() });
}

void WaveDisplay::paintReadout (juce::Graphics& g, Hover h)
{
    const auto& t = st::Theme::get();
    const auto& s = shown[(size_t) h.lane];
    const bool start = h.handle == Handle::start;
    const double ms = proc.getKit().getLayer (pad, h.lane).data->getLengthSeconds() * 1000.0 * (start ? s.start : s.end);
    const auto txt = (start ? "Start " : "End ") + st::params::formatMs ((float) ms);
    const auto font = st::fonts::medium (11.8f);
    const auto box = readoutBounds (h, st::fonts::stringWidth (font, txt) + 16.0f);
    g.setColour (t.silkFaceTop.withAlpha (0.94f));
    g.fillRoundedRectangle (box, 7.0f);
    g.setColour (juce::Colours::white.withAlpha (0.13f));
    g.drawRoundedRectangle (box, 7.0f, 0.8f);
    g.setFont (font);
    g.setColour (t.text);
    g.drawText (txt, box, juce::Justification::centred, false);
}

void WaveDisplay::setHover (Hover h)
{
    if (h.lane == hover.lane && h.handle == hover.handle) return;
    repaintLane (hover.lane);
    hover = h;
    repaintLane (hover.lane);
    setMouseCursor (h.handle != Handle::none ? juce::MouseCursor::LeftRightResizeCursor
                    : (h.lane >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor));
}

void WaveDisplay::mouseMove (const juce::MouseEvent& e)
{
    if (turnedFor > 0.0 && ! wheelStays (e)) { turnedFor = 0.0; repaintLane (turned.lane); }
    setHover (turnedFor > 0.0 ? turned : hitTestHandles (e.position));
}
void WaveDisplay::mouseExit (const juce::MouseEvent&) { setHover ({}); }

//==============================================================================
/** An undo step, and for the host a gesture on each parameter that moves: with the start the length does, so that the end stays. */
void WaveDisplay::beginGesture (Hover h)
{
    paramOf (h).beginChangeGesture();
    if (h.handle == Handle::start) paramOf ({ h.lane, Handle::end }).beginChangeGesture();
}

void WaveDisplay::endGesture (Hover h)
{
    if (h.handle == Handle::start) paramOf ({ h.lane, Handle::end }).endChangeGesture();
    paramOf (h).endChangeGesture();
    st::gesture::nameStep (paramOf (h), &proc.undoManager);
}

/** Where a handle can go: not past the other one. */
float WaveDisplay::limited (Hover h, float pos)
{
    return h.handle == Handle::start ? juce::jlimit (0.0f, juce::jmax (0.0f, otherEnd - 0.01f), pos) : juce::jlimit (juce::jmin (1.0f, startOf (h.lane) + 0.005f), 1.0f, pos);
}

void WaveDisplay::moveTo (Hover h, float pos)
{
    auto& length = paramOf ({ h.lane, Handle::end });
    const bool first = h.handle == Handle::start;
    if (first) { auto& start = paramOf (h); start.setValueNotifyingHost (start.convertTo0to1 (pos * 100.0f)); }
    const float s = startOf (h.lane);                // the length is relative to what follows the start
    length.setValueNotifyingHost (length.convertTo0to1 (juce::jlimit (1.0f, 100.0f, ((first ? otherEnd : pos) - s) / juce::jmax (1.0e-4f, 1.0f - s) * 100.0f)));
    repaintLane (h.lane);
}

void WaveDisplay::letGo()
{
    const auto was = std::exchange (drag, {});
    if (was.handle == Handle::none) return;
    endGesture (was);
    repaintLane (was.lane);
}

/** To a place at once, as a step of its own. */
void WaveDisplay::setTo (Hover h, float pos)
{
    st::WheelTurn::endAny();
    proc.undoManager.beginNewTransaction();
    otherEnd = endOf (h.lane);
    beginGesture (h);
    moveTo (h, limited (h, pos));
    endGesture (h);
}

void WaveDisplay::typeValue (Hover h)
{
    const float ms = (float) proc.getKit().getLayer (pad, h.lane).data->getLengthSeconds() * 1000.0f;
    entry.open (*this, readoutBounds (h, 72.0f).toNearestInt(), st::params::formatMs (ms * (h.handle == Handle::start ? startOf (h.lane) : endOf (h.lane))), [this, h, ms] (const juce::String& text)
    {
        // a time in the sample, or a share of it
        const juce::AudioParameterFloat time ({ "time", 1 }, {}, { 0.0f, ms }, 0.0f, st::params::msAttributes());
        if (const auto pos = text.containsChar ('%') ? st::params::readValue (paramOf ({ h.lane, Handle::start }), text) : st::params::readValue (time, text)) setTo (h, *pos);
    }).setIndents (4, 0);          // (the text in the middle)
}

juce::String WaveDisplay::getTooltip()
{
    if (hover.handle == Handle::none) return {};
    return (hover.handle == Handle::start ? "Start: drag or scroll it, double-click to type it (ms or %), " : "End: drag or scroll it, double-click to type it (ms or %), ")
         + juce::String (st::platform::kCmdKey) + (hover.handle == Handle::start ? "-click for the start of the sample" : "-click for the end of the sample");
}

void WaveDisplay::mouseDown (const juce::MouseEvent& e)
{
    const auto h = hitTestHandles (e.position);
    letGo();
    st::ValueEntry::closeAny();
    turnedFor = 0.0;
    if (h.lane < 0) return;

    if (e.mods.isPopupMenu())
    {
        if (h.handle != Handle::none) { st::showParameterMenu (*this, paramOf (h), [this, h] { reset (h); }); return; }
        services.showSampleMenu (pad, h.lane, *this);
        return;
    }
    const auto& layer = proc.getKit().getLayer (pad, h.lane);
    if (layer.source.isEmpty()) { services.browseSamples (pad, h.lane); return; }

    if (h.handle != Handle::none)
    {
        if (e.mods.isCommandDown() || e.mods.isAltDown())
        {
            if (e.getNumberOfClicks() == 1) reset (h);      // (the second of two would meet the other one, where they stand close)
            return;
        }
        drag = h;
        otherEnd = endOf (h.lane);
        dragStart = xForPosition (h.lane, h.handle == Handle::start ? startOf (h.lane) : endOf (h.lane));
        trail.begin (e);
        st::WheelTurn::endAny();
        proc.undoManager.beginNewTransaction();
        beginGesture (h);
        return;
    }
    proc.auditionPad (pad, 0.85f, h.lane);
}

void WaveDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (drag.handle != Handle::none) moveTo (drag, limited (drag, positionForX (drag.lane, dragStart + trail.move (e).x)));
}

void WaveDisplay::mouseUp (const juce::MouseEvent&) { letGo(); }

void WaveDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isAnyModifierKeyDown() || e.mods.isPopupMenu()) return;
    if (const auto h = hitTestHandles (e.position); h.handle != Handle::none) typeValue (h);
}

/** The mouse rests where the wheel began to turn a handle, which moves away from under it. */
bool WaveDisplay::wheelStays (const juce::MouseEvent& e) { return turnedFor > 0.0 && wheel.goesOn (e); }

void WaveDisplay::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float steps = st::feel::wheelSteps (e, w);
    if (drag.handle != Handle::none || juce::exactlyEqual (steps, 0.0f)) return;
    if (! wheelStays (e))
    {
        repaintLane (turned.lane);
        turnedFor = 0.0;
        turned = hitTestHandles (e.position);
        if (turned.handle == Handle::none) return;
        (void) wheel.goesOn (e);                // this is its place
    }
    turnedFor = 0.001 * st::WheelTurn::pauseMs;
    setHover (turned);
    st::ValueEntry::closeAny();
    const bool first = wheel.begins (&paramOf (turned));
    if (first) proc.undoManager.beginNewTransaction();
    if (const float now = turned.handle == Handle::start ? startOf (turned.lane) : endOf (turned.lane); first || std::abs (now - turnedTo) > 0.001f)     // or something else has moved it
    {
        turnedTo = now;
        otherEnd = endOf (turned.lane);
    }
    const float to = limited (turned, turnedTo + steps * st::feel::wheelStep);
    if (juce::exactlyEqual (to, turnedTo)) return;
    turnedTo = to;
    beginGesture (turned);
    moveTo (turned, to);
    endGesture (turned);
}

bool WaveDisplay::isInterestedInFileDrag (const juce::StringArray& files) { return hasAudioFiles (files); }

void WaveDisplay::fileDragMove (const juce::StringArray&, int x, int y)
{
    const int l = laneAt ({ (float) x, (float) y });
    if (l != dropLane) { dropLane = l; repaint(); }
}

void WaveDisplay::fileDragExit (const juce::StringArray&)
{
    dropLane = -1;
    repaint();
}

void WaveDisplay::filesDropped (const juce::StringArray& files, int x, int y)
{
    const int l = laneAt ({ (float) x, (float) y });
    dropLane = -1;
    repaint();
    if (l >= 0) services.dropFiles (pad, l, files);
}

} // namespace stsample
