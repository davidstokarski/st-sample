#include "LayerPanel.h"

namespace stsample
{

SampleSelector::SampleSelector (Services& s, int p, int l) : services (s), pad (p), layer (l)
{
    setTooltip ("Sample: click for the menu (open, same folder, built-in sounds), arrows or wheel step through the folder");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

juce::Rectangle<float> SampleSelector::leftArrow() const
{
    return getLocalBounds().toFloat().removeFromLeft (22.0f);
}

juce::Rectangle<float> SampleSelector::rightArrow() const
{
    return getLocalBounds().toFloat().withTrimmedRight (18.0f).removeFromRight (14.0f);
}

void SampleSelector::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool over = isMouseOver();
    const auto& l = services.getProcessor().getKit().getLayer (pad, layer);
    const bool empty = l.source.isEmpty();
    const auto colour = layerColour (layer);
    const float w = (float) getWidth(), mid = (float) getHeight() * 0.5f, baseline = mid + 4.2f;
    st::paint::liftedTab (g, r, 6.4f, over);

    auto arrow = [&] (juce::Rectangle<float> a, st::icons::Icon icon, float x)
    {
        st::icons::draw (g, icon, juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ x, mid }),
                         a.contains (getMouseXYRelative().toFloat()) ? t.text : t.textDim, 1.6f);
    };
    if (over && ! empty) arrow (leftArrow(), st::icons::Icon::chevronLeft, 14.0f);
    else style::drawText (g, layerLetter (layer), 10.6f, baseline, st::fonts::bold (13.1f), empty ? colour.withAlpha (0.5f) : colour);

    constexpr float textX = 24.2f;
    if (empty)
    {
        style::drawText (g, "Load sample", textX, baseline, st::fonts::semibold (12.9f), over ? t.text : t.textDim, style::Anchor::left, w - textX - 16.0f);
        st::icons::draw (g, st::icons::Icon::plus, juce::Rectangle<float> (11.0f, 11.0f).withCentre ({ w - 11.5f, mid }), over ? t.text : t.textDim, 1.6f);
        return;
    }

    if (over) arrow (rightArrow(), st::icons::Icon::chevronRight, w - 24.5f);
    st::paint::menuArrow (g, { w - 13.0f, mid + 0.1f }, over ? t.text : t.textDim, 7.2f);
    style::drawText (g, l.name, textX, baseline, st::fonts::semibold (12.9f), l.status == Kit::Status::missing ? t.danger : t.text,
                     style::Anchor::left, w - textX - (over ? 29.0f : 19.0f));
}

void SampleSelector::mouseDown (const juce::MouseEvent& e)
{
    const auto& l = services.getProcessor().getKit().getLayer (pad, layer);
    if (l.source.isNotEmpty() && ! e.mods.isPopupMenu())
    {
        if (leftArrow().contains (e.position)) { services.stepSample (pad, layer, -1); return; }
        if (rightArrow().contains (e.position)) { services.stepSample (pad, layer, 1); return; }
    }
    if (l.source.isEmpty() && ! e.mods.isPopupMenu()) services.browseSamples (pad, layer);
    else services.showSampleMenu (pad, layer, *this);
}

void SampleSelector::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (services.getProcessor().getKit().getLayer (pad, layer).source.isEmpty()) return;
    wheelAccum += w.deltaY;
    if (std::abs (wheelAccum) >= 0.12f)
    {
        services.stepSample (pad, layer, wheelAccum > 0.0f ? -1 : 1);
        wheelAccum = 0.0f;
    }
}

//==============================================================================
void PhaseChip::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const bool over = isMouseOver() && isEnabled(), on = isOn();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    st::paint::liftedTab (g, r, 6.4f, over, on ? tint : juce::Colour());
    style::drawPhase (g, r.getCentre(), on ? tint.interpolatedWith (juce::Colours::white, 0.2f) : over ? t.text : t.silkInkQuiet);
}

LayerKnob::LayerKnob (juce::RangedAudioParameter& p, juce::UndoManager* um, const juce::String& text, juce::Colour c, bool isBipolar)
    : st::Knob (p, um, text), ink (c), centred (isBipolar)
{
    setLook (Look::glass);
    setSize (Size::small);
    setColour (c);
    setBipolar (isBipolar);
}

void LayerKnob::paint (juce::Graphics& g)
{
    st::Knob::paint (g);
    constexpr float halfDash = 4.0f * juce::MathConstants<float>::pi / 180.0f;
    const float angle = 2.45f * (2.0f * getNormalised() - 1.0f);
    if (! centred || std::abs (angle) >= halfDash) return;

    // where the shell draws its value arc
    const auto dial = getDialBounds();
    const float R = dial.getWidth() * 0.5f, face = 0.96f * (R - juce::jmax (2.0f, R * 0.07f) - 1.5f), unit = face / 34.0f;
    const float r = face - 6.0f * juce::jmax (0.62f, unit);
    juce::Path dash;
    dash.addCentredArc (dial.getCentreX(), dial.getCentreY(), r, r, 0.0f, juce::jmin (-halfDash, angle), juce::jmax (halfDash, angle), true);
    g.setColour (isEnabled() ? ink : st::Theme::get().textFaint);
    g.strokePath (dash, juce::PathStrokeType (juce::jmax (1.8f, 3.0f * unit), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
LayerPanel::LayerPanel (Services& s, int p, int l)
    : services (s), proc (s.getProcessor()), pad (p), layer (l), selector (s, p, l)
{
    auto* um = &proc.undoManager;
    const auto colour = layerColour (layer);

    invert = std::make_unique<PhaseChip> (proc.layerParam (pad, layer, "invert"), um, juce::String());
    invert->setTint (colour);
    invert->setTooltip ("Phase invert this layer (fix cancellation between layers)");
    addAndMakeVisible (*invert);

    listen.setGlyphScale (0.9f);
    listen.onClick = [this] { proc.auditionPad (pad, 0.85f, layer); };
    addAndMakeVisible (listen);
    addAndMakeVisible (selector);

    gain = std::make_unique<LayerKnob> (proc.layerParam (pad, layer, "gain"), um, "Gain", colour);
    gain->setTooltip ("Level of this layer");
    pitch = std::make_unique<LayerKnob> (proc.layerParam (pad, layer, "pitch"), um, "Pitch", colour, true);
    pitch->setTooltip ("Pitch of this layer in semitones (plays the sample faster or slower)");
    length = std::make_unique<LayerKnob> (proc.layerParam (pad, layer, "length"), um, "Length", colour);
    length->setTooltip ("How much of the sample plays after its start (fades out at the cut); also the end handle on the waveform");
    length->valueToText = [this] (float pct)
    {
        const auto& d = proc.getKit().getLayer (pad, layer).data;
        if (d == nullptr) return juce::String (juce::roundToInt (pct)) + "%";
        const float start = proc.getLayerValue (pad, layer, "start") * 0.01f;
        return st::params::formatMs ((float) (d->getLengthSeconds() * 1000.0 * (1.0f - start) * pct * 0.01f));
    };
    for (auto* k : { gain.get(), pitch.get(), length.get() }) addAndMakeVisible (*k);

    proc.getKit().addChangeListener (this);
    refresh();
}

LayerPanel::~LayerPanel()
{
    proc.getKit().removeChangeListener (this);
}

void LayerPanel::refresh()
{
    const bool loaded = proc.getKit().getLayer (pad, layer).source.isNotEmpty();
    for (auto* c : { (juce::Component*) gain.get(), (juce::Component*) pitch.get(), (juce::Component*) length.get(),
                     (juce::Component*) invert.get(), (juce::Component*) &listen })
    {
        c->setAlpha (loaded ? 1.0f : 0.35f);
        c->setEnabled (loaded);
    }
    selector.repaint();
    repaint();
}

void LayerPanel::place (juce::Point<int> origin)
{
    const auto glass = style::layout::layerPanel (layer) - origin.toFloat();
    const auto area = glass.expanded (1.0f).getSmallestIntegerContainer();
    box = glass - area.getPosition().toFloat();
    setBounds (area);
}

void LayerPanel::resized()
{
    auto at = [this] (float x, float y, int w, int h)
    {
        return juce::Rectangle<int> (juce::roundToInt (box.getX() + x), juce::roundToInt (box.getY() + y), w, h);
    };
    // a tab draws its edge 1 px inside its bounds
    selector.setBounds (at (8.6f, 9.4f, 110, 26));
    invert->setBounds (at (123.0f, 9.4f, 26, 26));
    listen.setBounds (at (150.2f, 9.4f, 26, 26));

    int k = -1;
    for (auto* knob : { gain.get(), pitch.get(), length.get() })
        knob->setBounds (at (box.getWidth() * 0.5f + 56.0f * (float) k++ - 27.0f, 84.8f - 29.0f, 54, 73));
}

void LayerPanel::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    const auto& l = proc.getKit().getLayer (pad, layer);
    if (dropping)
    {
        const auto colour = layerColour (layer);
        const auto outline = style::softRect (box, style::layout::panelRadius);
        g.setColour (colour.withAlpha (0.06f));
        g.fillPath (outline);
        g.setColour (colour.withAlpha (0.85f));
        g.strokePath (outline, juce::PathStrokeType (1.4f));
    }

    // about the sample
    const bool missing = l.status == Kit::Status::missing;
    juce::String text;
    if (l.data != nullptr)
    {
        const auto& d = *l.data;
        const juce::String dot (juce::CharPointer_UTF8 (" \xc2\xb7 "));
        text << st::params::formatMs ((float) (d.getLengthSeconds() * 1000.0)) << dot
             << juce::String (d.sampleRate / 1000.0, d.sampleRate == std::round (d.sampleRate / 1000.0) * 1000.0 ? 0 : 1) << " kHz" << dot
             << (d.getNumChannels() > 1 ? "Stereo" : "Mono");
    }
    else if (missing) text = l.error;
    else if (l.status == Kit::Status::loading) text = "Loading";
    else text = "Drop a sample here";
    style::drawText (g, text, box.getCentreX(), box.getY() + 156.8f, st::fonts::medium (11.6f),
                     missing ? t.danger.withAlpha (0.85f) : t.textFaint, style::Anchor::centre, box.getWidth() - 20.0f);
}

bool LayerPanel::isInterestedInFileDrag (const juce::StringArray& files) { return hasAudioFiles (files); }

void LayerPanel::filesDropped (const juce::StringArray& files, int, int)
{
    dropping = false;
    repaint();
    services.dropFiles (pad, layer, files);
}

} // namespace stsample
