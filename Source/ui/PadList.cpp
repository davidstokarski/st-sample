#include "PadList.h"

namespace stsample
{

PadList::PadList (Services& s) : services (s), proc (s.getProcessor())
{
    for (int p = 0; p < kNumPads; ++p) seenHits[(size_t) p] = proc.getEngine().getHitCount (p);
    proc.getKit().addChangeListener (this);
    setTooltip (juce::String ("Pads: click to select, ") + st::platform::kAltKey + "-click to play, double-click to rename, drag onto the keyboard to map, "
                "drop samples to load them");
}

PadList::~PadList()
{
    proc.getKit().removeChangeListener (this);
}

juce::Rectangle<int> PadList::rowBounds (int pad) const
{
    return { 0, titleHeight + pad * rowHeight, getWidth(), rowHeight };
}

int PadList::rowAt (juce::Point<int> p) const
{
    if (p.y < titleHeight || p.x < 0 || p.x >= getWidth()) return -1;
    const int r = (p.y - titleHeight) / rowHeight;
    return juce::isPositiveAndBelow (r, kNumPads) ? r : -1;
}

void PadList::setSelected (int pad)
{
    if (pad == selected) return;
    repaint (rowBounds (selected));
    selected = pad;
    repaint (rowBounds (selected));
}

void PadList::tick (double dt)
{
    // notes, mute and solo can change from automation / undo: repaint when they do
    juce::int64 sig = 0;
    for (int p = 0; p < kNumPads; ++p)
        sig = sig * 131 + proc.getPadNote (p) * 4 + (proc.getPadValue (p, "mute") >= 0.5f ? 1 : 0) + (proc.getPadValue (p, "solo") >= 0.5f ? 2 : 0);
    if (sig != paramSignature) { paramSignature = sig; repaint(); }

    // hit lights flash on every trigger (MIDI or audition) and fade
    for (int p = 0; p < kNumPads; ++p)
    {
        const auto h = proc.getEngine().getHitCount (p);
        auto& f = flash[(size_t) p];
        if (h != seenHits[(size_t) p])
        {
            seenHits[(size_t) p] = h;
            f = juce::jlimit (0.35f, 1.0f, 0.35f + 0.65f * proc.getEngine().getLastVelocity (p));
            repaint (rowBounds (p));
        }
        else if (f > 0.0f)
        {
            f = juce::jmax (0.0f, f - (float) dt * 3.2f);
            repaint (rowBounds (p).removeFromLeft (26));
        }
    }
}

void PadList::paint (juce::Graphics& g)
{
    using style::Anchor;
    const auto& t = st::Theme::get();
    const auto white = juce::Colours::white;
    auto& kit = proc.getKit();

    style::drawText (g, "Pads", 14.4f, 19.6f, st::fonts::semibold (13.1f), t.silkInk);

    bool anySolo = false;
    for (int p = 0; p < kNumPads; ++p) anySolo |= proc.getPadValue (p, "solo") >= 0.5f;

    for (int p = 0; p < kNumPads; ++p)
    {
        if (! g.clipRegionIntersects (rowBounds (p))) continue;
        const bool sel = p == selected, empty = kit.isPadEmpty (p), drop = p == dropRow;
        const bool muted = proc.getPadValue (p, "mute") >= 0.5f, soloed = proc.getPadValue (p, "solo") >= 0.5f;
        const bool silent = muted || (anySolo && ! soloed);
        const float top = (float) rowBounds (p).getY(), mid = top + 14.8f;

        // the selected row is a softly lifted pill; hovered rows and drop targets get the same shape
        const auto pill = juce::Rectangle<float> (5.6f, top + 1.2f, 214.4f, 27.2f);
        if (sel)
        {
            g.setColour (style::tinted (t.accent, 0.14f));
            g.fillRoundedRectangle (pill, 8.0f);
        }
        else if (drop || p == hovered)
        {
            g.setColour (white.withAlpha (drop ? 0.08f : 0.04f));
            g.fillRoundedRectangle (pill, 8.0f);
        }
        if (sel || drop)
        {
            g.setColour (t.accent.withAlpha (drop ? 0.85f : 0.32f));
            g.drawRoundedRectangle (pill, 8.0f, drop ? 1.2f : 0.8f);
        }

        // hit light: lit on the selected row, flashes on every trigger
        const float f = flash[(size_t) p];
        auto dot = [&] (float radius) { g.fillEllipse (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre ({ 16.0f, mid })); };
        const float halo = juce::jmax (sel ? 0.2f : 0.0f, 0.35f * f);
        if (halo > 0.0f)
        {
            g.setColour (t.accent.withAlpha (halo));
            dot (4.8f + 2.0f * f);
        }
        const juce::Colour rest (0xff4b4952);
        g.setColour (sel ? t.accent.interpolatedWith (t.silkMark, f) : rest.interpolatedWith (t.silkMark, f));
        dot (2.24f + 0.5f * f);

        style::drawText (g, notes::name (proc.getPadNote (p)), 28.0f, mid + 3.7f, st::fonts::semibold (12.4f),
                         sel ? t.silkInk : empty ? style::emptyInk() : t.silkInkQuiet.withMultipliedAlpha (silent ? 0.6f : 1.0f));

        // which layers hold a sample
        for (int l = 0; l < kNumLayers; ++l)
        {
            const bool loaded = kit.getLayer (p, l).source.isNotEmpty();
            g.setColour (loaded ? layerColour (l).withAlpha (silent ? 0.35f : 1.0f) : white.withAlpha (0.1f));
            g.fillRoundedRectangle (176.8f + 8.8f * (float) l, mid - 1.28f, 6.4f, 2.56f, 1.28f);
        }

        float right = 170.0f;
        if (muted || soloed)
        {
            style::drawText (g, soloed ? "S" : "M", right - 4.0f, mid + 3.8f, st::fonts::bold (11.4f), soloed ? t.accent : t.textDim, Anchor::centre);
            right -= 14.0f;
        }
        style::drawText (g, empty ? juce::String ("Empty") : kit.getPadName (p), 61.6f, mid + 3.84f,
                         empty ? st::fonts::medium (13.55f) : st::fonts::semibold (13.55f),
                         empty ? style::emptyInk() : silent ? t.textDim.withAlpha (0.6f) : sel ? t.text : t.silkInk, Anchor::left, right - 61.6f);
    }
}

void PadList::mouseMove (const juce::MouseEvent& e)
{
    const int r = rowAt (e.getPosition());
    if (r == hovered) return;
    if (hovered >= 0) repaint (rowBounds (hovered));
    hovered = r;
    if (hovered >= 0) repaint (rowBounds (hovered));
}

void PadList::mouseExit (const juce::MouseEvent&)
{
    if (hovered >= 0) repaint (rowBounds (hovered));
    hovered = -1;
}

void PadList::mouseDown (const juce::MouseEvent& e)
{
    dragStarted = false;
    const int r = rowAt (e.getPosition());
    if (r < 0) return;
    if (e.mods.isPopupMenu())
    {
        services.selectPad (r);
        services.showPadMenu (r, *this);
        return;
    }
    services.selectPad (r);
    if (e.mods.isAltDown() || e.getNumberOfClicks() == 1 && e.mods.isCommandDown())
        proc.auditionPad (r);
}

void PadList::mouseDrag (const juce::MouseEvent& e)
{
    const int r = rowAt (e.getMouseDownPosition());
    if (r < 0 || dragStarted || e.getDistanceFromDragStart() < 6 || e.mods.isPopupMenu()) return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        dragStarted = true;
        juce::Image img (juce::Image::ARGB, 120, 26, true);
        {
            juce::Graphics g (img);
            const auto& t = st::Theme::get();
            const juce::Rectangle<float> pill (0.5f, 0.5f, 119.0f, 25.0f);
            g.setColour (style::tinted (t.accent, 0.14f).withAlpha (0.94f));
            g.fillRoundedRectangle (pill, 8.0f);
            g.setColour (t.accent.withAlpha (0.5f));
            g.drawRoundedRectangle (pill, 8.0f, 1.0f);
            style::drawText (g, proc.getKit().getPadName (r), 10.0f, 17.0f, st::fonts::semibold (13.0f), t.text, style::Anchor::left, 100.0f);
        }
        container->startDragging (padDragDescription (r), this, juce::ScaledImage (img), true);
    }
}

void PadList::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int r = rowAt (e.getPosition());
    if (r >= 0 && ! e.mods.isAltDown()) services.renamePad (r);
}

bool PadList::isInterestedInFileDrag (const juce::StringArray& files) { return hasAudioFiles (files); }

void PadList::fileDragMove (const juce::StringArray&, int x, int y)
{
    const int r = rowAt ({ x, y });
    if (r != dropRow) { dropRow = r; repaint(); }
}

void PadList::fileDragExit (const juce::StringArray&)
{
    dropRow = -1;
    repaint();
}

void PadList::filesDropped (const juce::StringArray& files, int x, int y)
{
    dropRow = -1;
    const int r = rowAt ({ x, y });
    repaint();
    if (r < 0) return;
    services.selectPad (r);
    // several files dropped on a pad fill it from layer A; one file goes into the first free layer
    services.dropFiles (r, files.size() > 1 ? 0 : -1, files);
}

} // namespace stsample
