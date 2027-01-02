#include "PadView.h"
#include "StillComponent.h"

namespace stsample
{

NotePill::NotePill (StSampleProcessor& p, int padIndex) : proc (p), pad (padIndex), param (p.padParam (padIndex, "note"))
{
    setTooltip (juce::String ("MIDI note that plays this pad: click for the list, drag or scroll to change, ") + st::platform::kCmdKey + "-click to reset");
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void NotePill::setNote (int n)
{
    n = juce::jlimit (0, 127, n);
    if (n != proc.getPadNote (pad))
        param.setValueNotifyingHost (param.convertTo0to1 ((float) n));
}

void NotePill::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const bool hot = isMouseOver() || dragging;
    const float mid = (float) getHeight() * 0.5f, w = (float) getWidth();
    st::paint::liftedTab (g, getLocalBounds().toFloat().reduced (0.5f), 6.4f, hot);
    style::drawText (g, notes::name (proc.getPadNote (pad)), w * 0.5f - 6.4f, mid + 4.2f, st::fonts::semibold (13.35f), t.text, style::Anchor::centre);
    st::paint::menuArrow (g, { w - 15.4f, mid + 0.1f }, hot ? t.text : t.textDim, 7.2f);
}

void NotePill::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    if (! dragging && std::abs (e.getDistanceFromDragStartY()) > 3)
    {
        dragging = true;
        st::WheelTurn::endAny();
        proc.undoManager.beginNewTransaction();
        param.beginChangeGesture();
        drag.begin (*this, e, param.getValue(), st::feel::pixelsFor (param));
    }
    if (dragging)
    {
        setNote (juce::roundToInt (param.convertFrom0to1 (drag.move (e))));
        repaint();
    }
}

void NotePill::letGo()
{
    if (! std::exchange (dragging, false)) return;
    param.endChangeGesture();
    st::gesture::nameStep (param, &proc.undoManager);
    repaint();
}

void NotePill::mouseUp (const juce::MouseEvent& e)
{
    if (dragging) { letGo(); drag.end (e); return; }
    if (! getLocalBounds().contains (e.getPosition())) return;
    if (e.mods.isPopupMenu()) { st::showParameterMenu (*this, param, [this] { reset(); }); return; }
    if (e.mods.isCommandDown() || e.mods.isAltDown()) { reset(); return; }

    // note menu: one submenu per octave, mapped notes show their pad
    juce::PopupMenu m;
    const int current = proc.getPadNote (pad);
    for (int oct = 0; oct < 11; ++oct)
    {
        juce::PopupMenu sub;
        bool hasCurrent = false;
        for (int n = oct * 12; n < juce::jmin (128, oct * 12 + 12); ++n)
        {
            juce::String label = notes::name (n);
            const int other = proc.findPadForNote (n);
            if (other >= 0 && other != pad) label << "    " << proc.getKit().getPadName (other);
            else if (auto gm = gmDrumName (n); gm.isNotEmpty()) label << "    (" << gm << ")";
            sub.addItem (n + 1, label, true, n == current);
            hasCurrent |= n == current;
        }
        m.addSubMenu (notes::name (oct * 12) + " - " + notes::name (juce::jmin (127, oct * 12 + 11)), sub, true, nullptr, hasCurrent);
    }
    st::showMenu (m, this, [safe = juce::Component::SafePointer<NotePill> (this)] (int r)
    {
        if (safe != nullptr && r > 0) { safe->proc.setPadNote (safe->pad, r - 1); safe->repaint(); }
    });
}

void NotePill::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! dragging && wheelTurn.turn (param, &proc.undoManager, e, w)) repaint();
}

//==============================================================================
void TabMenu::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const bool hot = isMouseOver() && isEnabled();
    const float mid = (float) getHeight() * 0.5f, w = (float) getWidth();
    st::paint::liftedTab (g, getLocalBounds().toFloat().reduced (0.5f), 6.4f, hot);
    style::drawText (g, getParameter().getCurrentValueAsText(), 12.2f, mid + 4.1f, st::fonts::semibold (13.05f), t.text, style::Anchor::left, w - 36.0f);
    st::paint::menuArrow (g, { w - 15.4f, mid + 0.1f }, hot ? t.text : t.textDim, 7.2f);
}

//==============================================================================
namespace
{
    constexpr float dialFace = 0.6f, dialWell = 0.8133f;                              // of the dial's radius (st::Knob, ticks)
    constexpr float dialTravel = 140.0f * juce::MathConstants<float>::pi / 180.0f;
}

PadDial::PadDial (juce::RangedAudioParameter& p, juce::UndoManager* um, const juce::String& text, float faceRadius)
    : st::Knob (p, um, text), caption (text)
{
    setLook (Look::dial);
    setRimStyle (RimStyle::ticks);
    setSize (Size::medium);
    setCentreReadout (true);
    setDialSize (2.0f * faceRadius / dialFace);
}

void PadDial::setRing (juce::RangedAudioParameter& p, const juce::String& text)
{
    ring = &p;
    ringCaption = text;
    setRimParameter (&p, text);
}

void PadDial::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto dial = getDialBounds();
    const auto c = dial.getCentre();
    const float R = dial.getWidth() * 0.5f, face = R * dialFace;
    auto circle = [c] (float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c); };

    if (ring != nullptr)
    {
        const bool hot = isEnabled() && isRimActive();
        g.setColour (t.silkWell.withAlpha (0.8f));
        g.fillEllipse (circle (R * dialWell));
        g.setColour (juce::Colours::white.withAlpha (hot ? 0.18f : 0.1f));
        g.drawEllipse (circle (R * dialWell), 0.8f);

        auto radial = [c] (juce::Path& p, float r0, float r1, float angle)
        {
            p.startNewSubPath (c.getPointOnCircumference (r0, angle));
            p.lineTo (c.getPointOnCircumference (r1, angle));
        };
        const float r0 = face + 2.6f;
        juce::Path ticks, mark;
        for (int i = 0; i <= 40; ++i)
            radial (ticks, r0, r0 + (i == 20 ? 6.4f : i % 5 == 0 ? 5.2f : 3.2f), dialTravel * ((float) i / 20.0f - 1.0f));
        g.setColour (hot ? t.silkTick.brighter (0.3f) : t.silkTick);
        g.strokePath (ticks, juce::PathStrokeType (1.36f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        radial (mark, r0, r0 + 7.2f, dialTravel * (2.0f * ring->getValue() - 1.0f));
        g.setColour (t.silkMark);
        g.strokePath (mark, juce::PathStrokeType (2.08f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        for (int side : { -1, 1 })
            style::drawText (g, side < 0 ? "L" : "R", c.x + 30.4f * (float) side, c.y + 41.6f, st::fonts::semibold (11.15f), hot ? t.text : t.textDim, style::Anchor::centre);
    }

    // face, value arc and number come from the shell; its caption only for the two-part one
    juce::Path shell;
    shell.addEllipse (circle (face));
    shell.addPieSegment (circle (face + 0.8f), -2.47f, 2.47f, 0.0f);
    if (ring != nullptr) shell.addRectangle (getLocalBounds().toFloat().removeFromBottom (19.0f));
    else style::drawText (g, caption, c.x, c.y + 48.8f, st::fonts::caption (11.8f), isEnabled() ? t.silkInk : t.textFaint, style::Anchor::centre);
    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (shell);
        st::Knob::paint (g);
    }

    // "L 40" belongs on one line: the shell takes what follows the space for a unit. Its face again, with our text.
    if (const auto value = ring != nullptr && isRimActive() ? ring->getCurrentValueAsText() : juce::String(); value.containsChar (' '))
    {
        g.setGradientFill (juce::ColourGradient (t.silkFaceTop, c.x, c.y - face, t.silkFace, c.x, c.y + face, false));
        g.fillEllipse (circle (face * 0.76f));
        style::drawText (g, value, c.x, c.y + 4.8f, st::fonts::semibold (16.5f), t.text, style::Anchor::centre);
        style::drawText (g, ringCaption, c.x, c.y + 16.2f, st::fonts::medium (10.2f), t.silkInk, style::Anchor::centre);
    }
}

//==============================================================================
PadView::PadView (Services& s, int p)
    : services (s), proc (s.getProcessor()), pad (p), note (proc, p), wave (s, p), xy (s, p)
{
    auto* um = &proc.undoManager;
    const auto& t = st::Theme::get();

    addAndMakeVisible (note);
    learn.setClickingTogglesState (false);
    learn.setOnColour (t.accent);
    learn.setTooltip ("MIDI learn: play a key on your controller to map this pad to it");
    learn.onClick = [this]
    {
        proc.setLearnPad (proc.getLearnPad() == pad ? -1 : pad);
        tick (0.0);
    };
    addAndMakeVisible (learn);

    layerPlay = std::make_unique<TabMenu> (proc.padParam (pad, "rr"), um);
    layerPlay->setTooltip ("Blend plays the layers together, mixed on the XY pad; Round robin plays one per hit, A to D in turn");
    addAndMakeVisible (*layerPlay);
    mode = std::make_unique<TabMenu> (proc.padParam (pad, "mode"), um);
    mode->setTooltip ("One-shot plays the whole sample; Gate stops it (with a short fade) when the key is released");
    choke = std::make_unique<TabMenu> (proc.padParam (pad, "choke"), um);
    choke->buildMenu = [] (int current)
    {
        juce::PopupMenu m;
        m.addItem (1, "No choke group", true, current == 0);
        m.addSeparator();
        for (int i = 1; i <= 8; ++i) m.addItem (i + 1, "Choke group " + juce::String (i), true, current == i);
        return m;
    };
    choke->setTooltip ("Choke group: a hit stops every pad in the same group (open / closed hi-hat)");
    addAndMakeVisible (*mode);
    addAndMakeVisible (*choke);

    mute = std::make_unique<st::ToggleChip> (proc.padParam (pad, "mute"), um, "M", t.textDim);
    solo = std::make_unique<st::ToggleChip> (proc.padParam (pad, "solo"), um, "S", t.accent);
    mute->setTooltip ("Mute this pad");
    solo->setTooltip ("Solo this pad");
    addAndMakeVisible (*mute);
    addAndMakeVisible (*solo);
    play.onClick = [this] { proc.auditionPad (pad, 0.85f); };
    addAndMakeVisible (play);

    addAndMakeVisible (wave);
    addAndMakeVisible (xy);

    level = std::make_unique<PadDial> (proc.padParam (pad, "level"), um, "Level", 31.4f);
    level->setColour (t.accent);
    level->setRing (proc.padParam (pad, "pan"), "Pan");
    level->setCaptionOverlap (6.7f);
    level->setTooltip ("Pad level; drag the rim for pan");
    velocity = std::make_unique<PadDial> (proc.padParam (pad, "vel"), um, "Velocity", 32.0f);
    velocity->setColour (t.accent);
    velocity->setCaptionOverlap (18.4f);
    velocity->setTooltip ("Velocity floor: how loud the softest hit plays (100% ignores velocity)");
    velocity->valueToText = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
    addAndMakeVisible (*level);
    addAndMakeVisible (*velocity);

    for (int l = 0; l < kNumLayers; ++l)
    {
        layers[(size_t) l] = std::make_unique<LayerPanel> (s, pad, l);
        addAndMakeVisible (*layers[(size_t) l]);
    }

    // they stand still between the lights, the playheads and the keys that move
    level->setCachedComponentImage (new StillComponent (*level));
    velocity->setCachedComponentImage (new StillComponent (*velocity));
    for (auto& l : layers) l->setCachedComponentImage (new StillComponent (*l));

    proc.getKit().addChangeListener (this);
    shownName = proc.getKit().getPadName (pad);
}

PadView::~PadView()
{
    proc.getKit().removeChangeListener (this);
    if (proc.getLearnPad() == pad) proc.setLearnPad (-1);
}

void PadView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    tick (0.0);
}

void PadView::tick (double dt)
{
    wave.tick (dt);
    xy.tick (dt);

    const bool l = proc.getLearnPad() == pad;
    if (l != learning)
    {
        learning = l;
        learn.setToggleState (l, juce::dontSendNotification);
        learn.setButtonText (l ? "Play a key" : "Learn");
        resized();
    }
    const auto n = proc.getKit().getPadName (pad);
    const int noteNow = proc.getPadNote (pad);
    if (n != shownName || noteNow != shownNote)
    {
        shownName = n;
        shownNote = noteNow;
        resized();
        repaint();
        note.repaint();
    }
}

void PadView::resized()
{
    // positions in the window, see style::layout
    auto at = [] (float x, float y, int w, int h) { return juce::Rectangle<int> (juce::roundToInt (x) - originX, juce::roundToInt (y) - originY, w, h); };
    // a tab draws its edge 1 px inside its bounds
    auto tab = [&at] (float x, float w) { return at (x - 1.0f, 52.6f, juce::roundToInt (w) + 2, 26); };

    // a long name ends before the tabs on the right
    constexpr float layerPlayX = 578.4f;
    const float learnW = learning ? 80.0f : 51.2f, room = layerPlayX - 10.0f - learnW - 62.4f - 12.0f - 246.4f;
    const float nameW = juce::jlimit (48.0f, room, st::fonts::stringWidth (nameFont, shownName));
    nameArea = at (246.4f, 51.0f, (int) std::ceil (nameW), 28);
    const float noteX = 246.4f + nameW + 12.0f;
    note.setBounds (tab (noteX, 56.0f));
    learn.setBounds (tab (noteX + 62.4f, learnW));

    layerPlay->setBounds (tab (layerPlayX, 112.8f));
    mode->setBounds (tab (699.2f, 97.6f));
    choke->setBounds (tab (804.8f, 107.2f));
    mute->setBounds (tab (921.6f, 27.2f));
    solo->setBounds (tab (955.2f, 27.2f));
    play.setBounds (tab (990.4f, 35.2f));
    gmArea = learn.getBounds().withLeft (learn.getRight() + 12).withRight (layerPlay->getX() - 10);

    // both draw inside their bounds: lanes 246.4..660 x 96.8..355.2, blend pad 247.2 square from 674.4, 102.4
    wave.setBounds (at (246.0f, 96.0f, 414, 260));
    xy.setBounds (at (672.0f, 100.0f, 252, 252));
    level->setBounds (at (925.0f, 94.0f, 105, 119));
    velocity->setBounds (at (924.0f, 220.0f, 107, 109));

    for (auto& l : layers) l->place ({ originX, originY });
}

void PadView::paint (juce::Graphics& g)
{
    if (! g.clipRegionIntersects (nameArea.getUnion (gmArea).expanded (2, 0))) return;
    const auto& t = st::Theme::get();
    style::drawText (g, shownName, 246.4f - (float) originX, 72.0f - (float) originY, nameFont, t.text, style::Anchor::left, (float) nameArea.getWidth() + 1.0f);

    // what the note is in General MIDI, as a hint
    const auto gm = gmDrumName (proc.getPadNote (pad));
    if (gm.isNotEmpty() && gm != shownName && gmArea.getWidth() > 40)
        style::drawText (g, "GM " + gm, (float) gmArea.getX(), 69.6f - (float) originY, st::fonts::medium (12.4f), t.textFaint,
                         style::Anchor::left, (float) gmArea.getWidth());
}

void PadView::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && nameArea.contains (e.getPosition()))
        services.showPadMenu (pad, *this);
}

void PadView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (nameArea.contains (e.getPosition())) services.renamePad (pad);
}

} // namespace stsample
