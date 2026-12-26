#include "Keyboard.h"

namespace stsample
{

Keyboard::Keyboard (Services& s) : services (s), proc (s.getProcessor())
{
    lowest = juce::jlimit (0, 48, (int) proc.uiState.getProperty ("keyboardLowest", 12));
    for (int p = 0; p < kNumPads; ++p) seenHits[(size_t) p] = proc.getEngine().getHitCount (p);
    setTooltip ("Click a key to play it, drag a pad here to map it, drop samples on a key to load them");
}

Keyboard::~Keyboard() = default;

bool Keyboard::isBlack (int note) noexcept
{
    const int k = note % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}

juce::Rectangle<float> Keyboard::keysArea() const
{
    return getLocalBounds().toFloat().reduced ((float) arrowWidth + 4.0f, 0.0f).withTrimmedTop (0.8f).translated (0.4f, 0.0f);
}

juce::Rectangle<float> Keyboard::keyBounds (int note) const
{
    const auto a = keysArea();
    const float ww = a.getWidth() / (float) (octaves * 7);
    static const int whiteIndex[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    const int rel = note - lowest;
    const int oct = rel / 12, k = rel % 12;
    const float x = a.getX() + ((float) (oct * 7 + whiteIndex[k])) * ww;
    if (! isBlack (note)) return { x, a.getY(), ww, a.getHeight() };
    const float bw = ww * 0.6f;
    return { x + ww - bw * 0.5f, a.getY(), bw, a.getHeight() * 0.594f };
}

int Keyboard::keyAt (juce::Point<float> p) const
{
    if (! keysArea().contains (p)) return -1;
    for (int n = lowest; n < juce::jmin (128, lowest + octaves * 12); ++n)
        if (isBlack (n) && keyBounds (n).contains (p)) return n;
    for (int n = lowest; n < juce::jmin (128, lowest + octaves * 12); ++n)
        if (! isBlack (n) && keyBounds (n).contains (p)) return n;
    return -1;
}

int Keyboard::arrowAt (juce::Point<float> p) const
{
    if (p.x < (float) arrowWidth + 2.0f) return -1;
    if (p.x > (float) getWidth() - (float) arrowWidth - 2.0f) return 1;
    return 0;
}

void Keyboard::shift (int delta)
{
    const int next = juce::jlimit (0, 48, lowest + delta * 12);
    if (next == lowest) return;
    lowest = next;
    proc.uiState.setProperty ("keyboardLowest", lowest, nullptr);
    repaint();
}

void Keyboard::showNote (int note)
{
    while (note < lowest && lowest > 0) shift (-1);
    while (note >= lowest + octaves * 12 && lowest + octaves * 12 < 128) shift (1);
}

void Keyboard::repaintKey (int note)
{
    if (note >= lowest && note < juce::jmin (128, lowest + octaves * 12))
        services.repaintMoved (*this, keyBounds (note).expanded (1.0f).getSmallestIntegerContainer());
}

void Keyboard::tick (double dt)
{
    bool changed = false;
    for (int p = 0; p < kNumPads; ++p)
    {
        const auto h = proc.getEngine().getHitCount (p);
        if (h != seenHits[(size_t) p])
        {
            seenHits[(size_t) p] = h;
            flash[(size_t) proc.getPadNote (p)] = 1.0f;
        }
    }
    for (int n = 0; n < 128; ++n)
    {
        const bool d = proc.getEngine().isNoteDown (n) || n == playingKey;
        if (d != down[(size_t) n]) { down[(size_t) n] = d; repaintKey (n); }
        auto& f = flash[(size_t) n];
        if (f <= 0.0f) continue;
        f = juce::jmax (0.0f, f - (float) dt * 4.0f);
        if (! d) repaintKey (n);        // a key that is held has one light, whatever its flash does
    }
    juce::int64 sig = services.getSelectedPad();
    for (int p = 0; p < kNumPads; ++p) sig = sig * 257 + proc.getPadNote (p) * 2 + (proc.getKit().isPadEmpty (p) ? 1 : 0);
    if (sig != mapSignature) { mapSignature = sig; changed = true; }
    if (changed) repaint();
}

Keyboard::Keys Keyboard::readKeys (bool black) const
{
    Keys now;
    now.pads.fill (-1);
    for (int p = kNumPads - 1; p >= 0; --p)
    {
        now.pads[(size_t) proc.getPadNote (p)] = p;
        now.loaded[(size_t) p] = ! proc.getKit().isPadEmpty (p);
    }
    for (int n = 0; n < 128; ++n)
    {
        const auto i = (size_t) n;
        if (isBlack (n) != black) continue;
        now.down[i] = down[i];
        now.fading[i] = ! down[i] && flash[i] > 0.0f;
    }
    now.lowest = lowest;
    now.selectedNote = proc.getPadNote (services.getSelectedPad());
    now.hoverKey = hoverKey;
    now.dropKey = dropKey;
    now.hoverArrow = hoverArrow;
    now.middleC = notes::middleCOctave();
    return now;
}

void Keyboard::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const int end = juce::jmin (128, lowest + octaves * 12);
    for (bool black : { false, true })
    {
        const auto keys = readKeys (black);
        (black ? blackPicture : whitePicture).draw (g, *this, getLocalBounds(), keys, [&] (juce::Graphics& p)
        {
            if (! black) paintArrows (p);
            for (int n = lowest; n < end; ++n)
                if (isBlack (n) == black && ! keys.fading[(size_t) n]) paintKey (p, n, keys);
        });
        for (int n = lowest; n < end; ++n)
            if (keys.fading[(size_t) n]) paintKey (g, n, keys);
    }
    const auto area = keysArea();
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRect (area.getX(), area.getY() - 0.8f, area.getWidth(), 1.0f);

    // hovered key: its note and pad
    const int info = dropKey >= 0 ? dropKey : hoverKey;
    if (info >= 0)
    {
        const int p = proc.findPadForNote (info);
        auto txt = notes::name (info);
        if (p >= 0) txt << "  " << proc.getKit().getPadName (p);
        const auto font = st::fonts::semibold (11.6f);
        const float w = st::fonts::stringWidth (font, txt) + 16.0f;
        const auto box = juce::Rectangle<float> (w, 19.0f).withCentre ({ juce::jlimit (area.getX() + w * 0.5f, area.getRight() - w * 0.5f, keyBounds (info).getCentreX()),
                                                                         area.getY() + 11.5f });
        st::paint::liftedTab (g, box, 6.4f, false);
        style::drawText (g, txt, box.getCentreX(), box.getCentreY() + 3.9f, font, t.text, style::Anchor::centre);
    }
}

void Keyboard::paintArrows (juce::Graphics& g) const
{
    const auto& t = st::Theme::get();
    for (int side : { -1, 1 })
    {
        const bool can = side < 0 ? lowest > 0 : lowest + octaves * 12 < 128;
        const juce::Point<float> c (side < 0 ? 8.0f : (float) getWidth() - 8.0f, keysArea().getCentreY());
        st::icons::draw (g, side < 0 ? st::icons::Icon::chevronLeft : st::icons::Icon::chevronRight,
                         juce::Rectangle<float> (13.0f, 13.0f).withCentre (c),
                         ! can ? t.textDim.withAlpha (0.25f) : (hoverArrow == side ? t.text : t.textDim), 1.6f);
    }
}

void Keyboard::paintKey (juce::Graphics& g, int n, const Keys& keys) const
{
    const auto k = keyBounds (n);
    if (! g.clipRegionIntersects (k.expanded (1.0f).getSmallestIntegerContainer())) return;

    const auto& t = st::Theme::get();
    const auto white = juce::Colours::white;
    // a key: square at the top, soft at the bottom
    auto keyPath = [] (juce::Rectangle<float> r, float c)
    {
        juce::Path p;
        p.startNewSubPath (r.getTopLeft());
        p.lineTo (r.getTopRight());
        p.lineTo (r.getRight(), r.getBottom() - c);  p.quadraticTo (r.getBottomRight(), { r.getRight() - c, r.getBottom() });
        p.lineTo (r.getX() + c, r.getBottom());      p.quadraticTo (r.getBottomLeft(), { r.getX(), r.getBottom() - c });
        p.closeSubPath();
        return p;
    };
    const juce::Colour whiteKey (0xff222126), blackKey (0xff121115), blackBase (0xff141317), gap (0xff0c0b0e);

    const bool black = isBlack (n);
    const int p = keys.pads[(size_t) n];
    const bool mapped = p >= 0, sel = n == keys.selectedNote;
    const auto path = keyPath (black ? k : k.reduced (0.6f, 0.0f), black ? 3.2f : 4.0f);

    auto fill = black ? blackKey : whiteKey;
    if (sel) fill = t.accent;
    else if (mapped)
    {
        const bool loaded = keys.loaded[(size_t) p];
        fill = black ? (loaded ? style::tinted (t.accent, 0.42f) : blackBase.interpolatedWith (t.accent, 0.18f))
                     : style::tinted (t.accent, loaded ? 0.32f : 0.16f);
    }
    if (n == hoverKey || n == dropKey) fill = fill.interpolatedWith (white, sel ? 0.25f : 0.1f);
    if (const float lit = down[(size_t) n] ? 0.75f : 0.65f * flash[(size_t) n]; lit > 0.0f)
        fill = sel ? fill.interpolatedWith (white, 0.75f * lit) : fill.interpolatedWith (t.accent, lit);

    g.setColour (fill);
    g.fillPath (path);
    if (black)            { g.setColour (gap); g.strokePath (path, juce::PathStrokeType (0.96f)); }
    else if (! mapped)    { g.setColour (white.withAlpha (0.07f)); g.strokePath (path, juce::PathStrokeType (0.8f)); }
    if (n == dropKey)     { g.setColour (t.accent); g.strokePath (path, juce::PathStrokeType (1.4f)); }

    if (! black && n % 12 == 0)
        style::drawText (g, notes::name (n), k.getCentreX(), keysArea().getY() + 44.8f, st::fonts::semibold (10.2f),
                         fill.getPerceivedBrightness() > 0.55f ? style::tinted (t.accent, 0.0f) : mapped ? t.text : t.textFaint,
                         style::Anchor::centre);
}

void Keyboard::mouseMove (const juce::MouseEvent& e)
{
    const int k = keyAt (e.position), a = arrowAt (e.position);
    if (k != hoverKey || a != hoverArrow) { hoverKey = k; hoverArrow = a; repaint(); }
}

void Keyboard::mouseExit (const juce::MouseEvent&)
{
    hoverKey = -1;
    hoverArrow = 0;
    repaint();
}

void Keyboard::startNote (int note, float y)
{
    stopNote();
    if (note < 0) return;
    const auto a = keysArea();
    const float rel = juce::jlimit (0.0f, 1.0f, (y - a.getY()) / juce::jmax (1.0f, (isBlack (note) ? a.getHeight() * 0.6f : a.getHeight())));
    proc.auditionNote (note, 0.35f + 0.65f * rel, true);
    playingKey = note;
    const int p = proc.findPadForNote (note);
    if (p >= 0) services.selectPad (p);
}

void Keyboard::stopNote()
{
    if (playingKey >= 0) proc.auditionNote (playingKey, 0.0f, false);
    playingKey = -1;
}

void Keyboard::mouseDown (const juce::MouseEvent& e)
{
    if (const int a = arrowAt (e.position); a != 0) { shift (a); return; }
    const int k = keyAt (e.position);
    if (k < 0) return;

    const int sel = services.getSelectedPad();
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem ("Map " + proc.getKit().getPadName (sel) + " to " + notes::name (k), proc.getPadNote (sel) != k,
                   false, [this, sel, k] { proc.setPadNote (sel, k); });
        bool header = false;
        for (int p = 0; p < kNumPads; ++p)
            if (proc.getPadNote (p) == k && p != sel)
            {
                if (! header) { m.addSeparator(); header = true; }
                m.addItem ("Select " + proc.getKit().getPadName (p), [this, p] { services.selectPad (p); });
            }
        st::showMenu (m, this, nullptr, true);
        return;
    }

    // MIDI learn by clicking a key
    if (const int lp = proc.getLearnPad(); lp >= 0)
    {
        proc.setPadNote (lp, k);
        proc.setLearnPad (-1);
        proc.auditionNote (k, 0.8f, true);
        proc.auditionNote (k, 0.0f, false);
        return;
    }
    startNote (k, e.position.y);
}

void Keyboard::mouseDrag (const juce::MouseEvent& e)
{
    if (playingKey < 0) return;
    const int k = keyAt (e.position);
    if (k >= 0 && k != playingKey) startNote (k, e.position.y);
}

void Keyboard::mouseUp (const juce::MouseEvent&)
{
    stopNote();
}

//==============================================================================
bool Keyboard::isInterestedInDragSource (const SourceDetails& d) { return padFromDragDescription (d.description) >= 0; }

void Keyboard::itemDragMove (const SourceDetails& d)
{
    const int k = keyAt (d.localPosition.toFloat());
    if (k != dropKey) { dropKey = k; repaint(); }
}

void Keyboard::itemDragExit (const SourceDetails&)
{
    dropKey = -1;
    repaint();
}

void Keyboard::itemDropped (const SourceDetails& d)
{
    const int k = keyAt (d.localPosition.toFloat());
    const int p = padFromDragDescription (d.description);
    dropKey = -1;
    repaint();
    if (k >= 0 && p >= 0)
    {
        proc.setPadNote (p, k);
        services.selectPad (p);
    }
}

bool Keyboard::isInterestedInFileDrag (const juce::StringArray& files) { return hasAudioFiles (files); }

void Keyboard::fileDragMove (const juce::StringArray&, int x, int y)
{
    const int k = keyAt ({ (float) x, (float) y });
    if (k != dropKey) { dropKey = k; repaint(); }
}

void Keyboard::fileDragExit (const juce::StringArray&)
{
    dropKey = -1;
    repaint();
}

void Keyboard::filesDropped (const juce::StringArray& files, int x, int y)
{
    const int k = keyAt ({ (float) x, (float) y });
    dropKey = -1;
    repaint();
    if (k < 0) return;

    // the pad on this key, or the first empty pad (mapped here)
    int p = proc.findPadForNote (k);
    if (p < 0)
    {
        for (int i = 0; i < kNumPads && p < 0; ++i)
            if (proc.getKit().isPadEmpty (i)) p = i;
        if (p < 0) return;
        proc.setPadNote (p, k);
    }
    services.selectPad (p);
    services.dropFiles (p, files.size() > 1 ? 0 : -1, files);
}

} // namespace stsample
