#pragma once
#include "Common.h"

namespace stsample
{

/** Keeps a component with its children as a picture as long as none of them repaints (`st::StillPicture` for a whole component).
    A window is painted as one box around everything that moves: between the pad lights on the left, the playheads and the keys
    at the bottom lie controls that stand still, and they would be painted again in every frame.

        panel.setCachedComponentImage (new StillComponent (panel)); */
class StillComponent : public juce::CachedComponentImage
{
public:
    explicit StillComponent (juce::Component& c) : owner (c) {}

    void paint (juce::Graphics& g) override
    {
        if (owner.getAlpha() < 1.0f) { owner.paintEntireComponent (g, false); return; }
        picture.draw (g, owner, owner.getLocalBounds(), version, [this] (juce::Graphics& p) { owner.paintEntireComponent (p, true); });
    }

    bool invalidateAll() override                               { ++version; return true; }
    bool invalidate (const juce::Rectangle<int>&) override      { ++version; return true; }
    void releaseResources() override                            { picture.clear(); }

private:
    juce::Component& owner;
    st::StillPicture<int> picture;
    int version = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StillComponent)
};

} // namespace stsample
