#pragma once
#include "Style.h"
#include "../PluginProcessor.h"

namespace stsample
{

/** What the editor offers its parts (selection, sample browsing, menus), so components don't depend on the editor. */
struct Services
{
    virtual ~Services() = default;
    virtual StSampleProcessor& getProcessor() = 0;
    virtual int getSelectedPad() const = 0;
    virtual void selectPad (int pad) = 0;
    /** File chooser for a layer (layer -1: several files into the pad, from its first free layer). */
    virtual void browseSamples (int pad, int layer) = 0;
    /** Native sample menu for a layer: load, files in the same folder, built-in sounds, clear. */
    virtual void showSampleMenu (int pad, int layer, juce::Component& target) = 0;
    /** Previous / next file in the sample's folder (or built-in sound), auditioned. */
    virtual void stepSample (int pad, int layer, int delta) = 0;
    /** Dropped files: into a layer (and the following ones), or layer -1 = the pad's first free layer. */
    virtual void dropFiles (int pad, int layer, const juce::StringArray& files) = 0;
    virtual void showPadMenu (int pad, juce::Component& target) = 0;
    virtual void renamePad (int pad) = 0;
    /** Repaints what moves with the sound (`area` of `part`), together with everything else that moves in this frame. */
    virtual void repaintMoved (juce::Component& part, juce::Rectangle<int> area) = 0;
};

/** True when a drag carries at least one audio file. */
inline bool hasAudioFiles (const juce::StringArray& files)
{
    for (auto& f : files)
        if (sources::isAudioFile (juce::File (f))) return true;
    return false;
}

/** Drag description for a pad dragged from the pad list ("stpad:<index>"). */
inline juce::String padDragDescription (int pad) { return "stpad:" + juce::String (pad); }
inline int padFromDragDescription (const juce::var& d)
{
    const auto s = d.toString();
    return s.startsWith ("stpad:") ? s.fromFirstOccurrenceOf (":", false, false).getIntValue() : -1;
}

//==============================================================================
/** Softly lifted tab with the headphones glyph: plays the pad or one layer. */
class ListenButton : public juce::Button
{
public:
    explicit ListenButton (const juce::String& tooltip) : juce::Button ("Listen")
    {
        setTooltip (tooltip);
    }

    /** Size of the glyph (1 = pad header). */
    void setGlyphScale (float s) { glyphScale = s; repaint(); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto& t = st::Theme::get();
        const bool hot = (over || down) && isEnabled();
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        st::paint::liftedTab (g, r, 6.4f, hot, down ? t.accent : juce::Colour());
        style::drawHeadphones (g, r.getCentre().translated (0.0f, -0.8f), hot ? t.text : t.silkInkQuiet, glyphScale);
    }

private:
    float glyphScale = 1.0f;
};

} // namespace stsample
