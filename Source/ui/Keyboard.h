#pragma once
#include "Common.h"

namespace stsample
{

/** The MIDI map as a piano: seven octaves (‹ › shift them), keys with a pad tinted warm white (fainter when the
    pad is empty), the selected pad's key full, keys flash when played (MIDI in or audition).
    Click plays the key (lower on the key = louder) and selects its pad; while learning, click maps the pad. Drag a pad
    from the list onto a key to map it; drop samples on a key to load them into its pad (or into a free pad mapped
    to that key). Right-click a key: map the selected pad there. */
class Keyboard : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget,
                 public juce::SettableTooltipClient
{
public:
    explicit Keyboard (Services&);
    ~Keyboard() override;

    void tick (double dt);
    void showNote (int note);   // scrolls so the note is visible
    int getLowestNote() const noexcept { return lowest; }

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    static constexpr int octaves = 7, arrowWidth = 18;

private:
    Services& services;
    StSampleProcessor& proc;
    int lowest = 12;   // C of the leftmost octave
    int hoverKey = -1, playingKey = -1, dropKey = -1, hoverArrow = 0;
    std::array<float, 128> flash {};
    std::array<juce::uint32, kNumPads> seenHits {};
    std::array<bool, 128> down {};
    juce::int64 mapSignature = 0;

    /** All the keys show, apart from those that are fading. */
    struct Keys
    {
        std::array<int, 128> pads {};               // the pad on each key, or -1
        std::array<bool, 128> down {}, fading {};
        std::array<bool, kNumPads> loaded {};
        int lowest = 0, selectedNote = 0, hoverKey = 0, dropKey = 0, hoverArrow = 0, middleC = 0;
        bool operator== (const Keys&) const = default;
    };
    // Only fading keys are drawn in every frame. The black keys lie over the white ones, so there are two pictures.
    st::StillPicture<Keys> whitePicture, blackPicture;

    Keys readKeys (bool black) const;
    void paintKey (juce::Graphics&, int note, const Keys&) const;
    void paintArrows (juce::Graphics&) const;
    juce::Rectangle<float> keysArea() const;
    juce::Rectangle<float> keyBounds (int note) const;
    static bool isBlack (int note) noexcept;
    int keyAt (juce::Point<float>) const;
    int arrowAt (juce::Point<float>) const;
    void repaintKey (int note);
    void shift (int octavesDelta);
    void startNote (int note, float y);
    void stopNote();
};

} // namespace stsample
