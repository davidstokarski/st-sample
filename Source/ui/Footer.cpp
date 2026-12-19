#include "Footer.h"

namespace stsample
{

namespace { constexpr float midiX = 275.2f, playingX = 384.0f, baseline = 24.8f; }

FooterBar::FooterBar (StSampleProcessor& p)
    : proc (p),
      voices (p.param (ids::polyphony), &p.undoManager),
      output (p.param (ids::outputGain), &p.undoManager, "Out")
{
    voices.setFlatStyle (true);
    voices.setCaption ("Voices");
    voices.setTooltip ("Polyphony: how many hits can ring at once (the oldest fades out to make room)");
    output.setFlatStyle (true);
    output.setTooltip ("Output level (drag)");

    noteNames.setDropdownArrow (true);
    noteNames.onClick = [this]
    {
        juce::PopupMenu m;
        for (int o : { 3, 4, 5 })
            m.addItem (o, "Middle C = C" + juce::String (o) + (o == 3 ? "  (Logic, Ableton, Cubase)" : o == 4 ? "  (Bitwig, Reaper)" : "  (FL Studio)"),
                       true, notes::middleCOctave() == o);
        st::showMenu (m, &noteNames, [safe = juce::Component::SafePointer<FooterBar> (this)] (int r)
        {
            if (safe == nullptr || r == 0) return;
            notes::middleCOctave() = r;
            safe->proc.uiState.setProperty ("middleC", r, nullptr);
            safe->refreshNoteNames();
            if (safe->onNoteNamesChanged) safe->onNoteNamesChanged();
        });
    };
    refreshNoteNames();

    for (juce::Component* c : { (juce::Component*) &noteNames, (juce::Component*) &voices, (juce::Component*) &output })
        addAndMakeVisible (c);
    startTimerHz (15);
}

void FooterBar::refreshNoteNames()
{
    noteNames.setButtonText ("C" + juce::String (notes::middleCOctave()));
    noteNames.setDimmedText ("Middle C  ");
}

void FooterBar::timerCallback()
{
    const auto c = proc.getMidiCounter();
    const int v = proc.getEngine().getNumActiveVoices();
    if (c != shownCounter || v != shownVoices)
    {
        shownCounter = c;
        shownVoices = v;
        repaint (midiArea);
    }
}

void FooterBar::paint (juce::Graphics& g)
{
    const auto& t = st::Theme::get();
    style::paintFooter (g, getLocalBounds().toFloat());
    for (float x : { 142.4f, 252.8f, 918.4f })
        st::paint::fadedLine (g, { x, 11.0f }, { x, 30.0f }, juce::Colours::white.withAlpha (0.08f), 0.8f, 0.12f);

    auto pair = [&] (float x, const juce::String& label, const juce::String& value)
    {
        const auto font = st::fonts::medium (14.0f);
        style::drawText (g, label, x, baseline, font, t.textFaint);
        style::drawText (g, value, x + st::fonts::stringWidth (font, label) + 5.6f, baseline, st::fonts::semibold (14.0f), t.text);
    };
    const int n = proc.getLastNote();
    pair (midiX, "MIDI", n < 0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94"))
                               : notes::name (n) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + juce::String (proc.getLastVelocity()));
    pair (playingX, "Playing", juce::String (juce::jmax (0, shownVoices)));
}

void FooterBar::resized()
{
    const int h = getHeight();
    noteNames.setBounds (27, 0, 109, h);
    voices.setBounds (152, 0, 98, h);
    midiArea = { 270, 0, 250, h };
    output.setBounds (924, 0, 94, h);
}

} // namespace stsample
