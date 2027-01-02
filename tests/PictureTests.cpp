// While drums play, only lights, playheads and fading keys are drawn anew, everything else is kept as pictures. Here: a kept
// picture is never out of date, and whatever changes is repainted.
//   StSamplePluginTests --pictures
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <st_shell/testing/st_test_app.h>
#include <st_shell/testing/st_gestures.h>
#include <st_shell/testing/st_pictures.h>

using namespace stsample;

namespace
{
struct Difference
{
    int most = 0, count = 0;
    juce::Point<int> where;
    void add (const Difference& d) { count += d.count; if (d.most > most) { most = d.most; where = d.where; } }
    juce::String text() const { return " (" + juce::String (count) + " values differ, at most by " + juce::String (most) + " at " + where.toString() + ")"; }
};

/** How many values are further apart than rounding makes them, outside of `except`. */
Difference compare (const juce::Image& x, const juce::Image& y, const juce::RectangleList<int>& except = {})
{
    const juce::Image::BitmapData a (x, juce::Image::BitmapData::readOnly), b (y, juce::Image::BitmapData::readOnly);
    Difference d;
    for (int row = 0; row < a.height; ++row)
    {
        const auto *p = a.getLinePointer (row), *q = b.getLinePointer (row);
        for (int i = 0; i < a.width * a.pixelStride; ++i)
        {
            const int diff = std::abs ((int) p[i] - (int) q[i]);
            if (diff <= 2 || except.containsPoint (i / a.pixelStride, row)) continue;
            ++d.count;
            if (diff > d.most) { d.most = diff; d.where = { i / a.pixelStride, row }; }
        }
    }
    return d;
}

/** Notes what a window is asked to repaint. */
struct Asked : juce::CachedComponentImage
{
    explicit Asked (juce::Component& c) : owner (c) {}
    void paint (juce::Graphics& g) override                      { owner.paintEntireComponent (g, false); }
    bool invalidateAll() override                                { area = owner.getLocalBounds(); return true; }
    bool invalidate (const juce::Rectangle<int>& r) override     { area.add (r); return true; }
    void releaseResources() override {}
    juce::Component& owner;
    juce::RectangleList<int> area;
};

/** The window as a screen shows it: only what asks for it is painted again, over what was there before. */
struct ShownWindow : juce::CachedComponentImage
{
    explicit ShownWindow (juce::Component& c) : owner (c) {}
    void paint (juce::Graphics&) override {}
    bool invalidateAll() override                                { changed = owner.getLocalBounds(); return true; }
    bool invalidate (const juce::Rectangle<int>& r) override     { changed.add (r.getIntersection (owner.getLocalBounds())); return true; }
    void releaseResources() override {}

    void update()
    {
        const int w = juce::roundToInt ((float) owner.getWidth() * scale), h = juce::roundToInt ((float) owner.getHeight() * scale);
        if (image.getWidth() != w || image.getHeight() != h) { image = juce::Image (juce::Image::ARGB, w, h, true); changed = owner.getLocalBounds(); }
        const auto area = changed;
        changed.clear();                            // (what is asked for while painting comes with the next one)
        if (area.isEmpty()) return;
        juce::RectangleList<int> pixels;            // whole ones, as windows do it
        for (const auto& r : area) pixels.add ((r.toFloat() * scale).getSmallestIntegerContainer());
        juce::Graphics g (image);
        g.reduceClipRegion (pixels);
        g.addTransform (juce::AffineTransform::scale (scale));
        owner.paintEntireComponent (g, true);
    }

    /** All of it again, without the pictures kept so far (painting at another scale throws them away). */
    juce::Image anew()
    {
        juce::Image other (juce::Image::ARGB, owner.getWidth(), owner.getHeight(), true);
        { juce::Graphics g (other); owner.paintEntireComponent (g, true); }
        changed = owner.getLocalBounds();
        update();
        return image.createCopy();
    }

    juce::Component& owner;
    static constexpr float scale = 2.0f;
    juce::Image image;
    juce::RectangleList<int> changed;
};

/** The mouse and the host change values whenever they like, also between a frame and its painting: nothing of a place that was
    never announced may stay behind. */
int runMovingTests()
{
    int failures = 0;
    StSampleProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 800);
    p.prepareToPlay (48000.0, 800);
    auto& kit = p.getKit();
    kit.waitUntilLoaded();
    p.uiState.setProperty ("selectedPad", 2, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto& e = dynamic_cast<StSampleEditor&> (*ed);
    e.useExternalClock();
    e.repaintSeparately (true);                     // (one area around all that moves hides what is missing)
    e.setSize (StSampleEditor::designWidth, StSampleEditor::designHeight);
    e.setVisible (true);
    auto* window = new ShownWindow (e);
    e.setCachedComponentImage (window);

    auto rest = [&]
    {
        for (int i = 0; i < 60; ++i) e.advanceFrame (1.0 / 60.0);
        st::pumpMessages (0.05);                    // controls tell of a change by message
        for (int i = 0; i < 3; ++i) { e.advanceFrame (1.0 / 60.0); window->update(); }
    };
    auto same = [&] (const juce::String& what)
    {
        rest();
        const auto kept = window->image.createCopy(), anew = window->anew();
        const auto diff = compare (kept, anew);
        if (diff.count > 0) st::testing::saveDifference (kept, anew, diff.where, what);
        const bool ok = st::testing::onlyRounding (diff.count, kept, anew);
        std::cout << (ok ? "  ok   " : "  FAIL ") << "nothing stays behind: " << what << (ok ? juce::String() : diff.text()) << "\n";
        if (! ok) ++failures;
    };
    /** Each value is another one: what the frame sees, what is there when it is painted, and what the next frame sees. */
    auto move = [&] (const std::function<void (float)>& set)
    {
        for (const float v : { 0.1f, 0.35f, 0.6f, 0.9f, 0.7f, 0.45f, 0.2f, 0.8f, 0.55f })
        {
            set (v);
            e.advanceFrame (1.0 / 60.0);
            set (v < 0.5f ? v + 0.14f : v - 0.14f);
            window->update();
        }
    };

    const auto blend = [&] (int pad) { return [&p, pad] (float v) { p.setPlain (p.padParam (pad, "x"), v); p.setPlain (p.padParam (pad, "y"), 1.0f - 0.8f * v); }; };
    const auto drag = [&] (float v)
    {
        auto& xy = e.getPadView()->getXY();
        xy.mouseDrag (st::testing::mouseEvent (xy, { v * (float) xy.getWidth(), (0.1f + 0.7f * v) * (float) xy.getHeight() }));
    };
    const auto hold = [&] (const juce::String& what)
    {
        auto& xy = e.getPadView()->getXY();
        const auto at = st::testing::mouseEvent (xy, xy.getLocalBounds().toFloat().getCentre());
        xy.mouseMove (at);
        xy.mouseDown (at);
        move (drag);                          same ("dragging the blend, " + what);
        xy.mouseUp (at);
        xy.mouseExit (at);                    same ("letting it go, " + what);
    };

    rest();
    move (blend (2));                         same ("the blend of several layers");
    hold ("several layers");
    p.setPlain (p.padParam (2, "rr"), 1.0f);
    juce::AudioBuffer<float> sound (2, 800);
    move ([&] (float v)
    {
        juce::MidiBuffer midi;
        if (v > 0.5f) midi.addEvent (juce::MidiMessage::noteOn (1, 38, (juce::uint8) 110), 0);
        p.processBlock (sound, midi);
        blend (2) (v);
    });
    same ("round robin");
    move ([&] (float v) { p.setPlain (p.padParam (2, "rr"), v > 0.5f ? 1.0f : 0.0f); blend (2) (v); });
    p.setPlain (p.padParam (2, "rr"), 0.0f);  same ("round robin on and off");
    for (int l = 1; l < kNumLayers; ++l) kit.clearLayer (2, l);
    kit.waitUntilLoaded();
    rest();
    move (blend (2));                         same ("the blend of one layer");
    hold ("one layer");
    kit.clearPad (3);
    e.selectPad (3);
    rest();
    move (blend (3));                         same ("the blend of an empty pad");
    hold ("an empty pad");
    e.selectPad (0);
    rest();
    move ([&] (float v) { p.setPlain (p.layerParam (0, 0, "start"), 60.0f * v); p.setPlain (p.layerParam (0, 1, "length"), 100.0f * v); });
    same ("start and length");
    move ([&] (float v) { if (v > 0.4f) e.selectPad (v > 0.6f ? 4 : 5); blend (4) (v); blend (5) (v); });
    same ("the blend while another pad is selected");
    return failures;
}
}

int runPictureTests()
{
    int failures = 0;
    auto check = [&failures] (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
        if (! ok) ++failures;
    };
    std::cout << "Kept pictures\n";

    const int middleC = notes::middleCOctave();
    StSampleProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 800);
    p.prepareToPlay (48000.0, 800);
    auto& kit = p.getKit();
    kit.waitUntilLoaded();
    p.uiState.setProperty ("selectedPad", 0, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto& e = dynamic_cast<StSampleEditor&> (*ed);
    e.useExternalClock();
    e.setSize (StSampleEditor::designWidth, StSampleEditor::designHeight);
    e.setVisible (true);
    auto* asked = new Asked (e);
    e.setCachedComponentImage (asked);

    auto paint = [&e] (float scale)
    {
        juce::Image im (juce::Image::ARGB, (int) std::ceil (scale * (float) e.getWidth()), (int) std::ceil (scale * (float) e.getHeight()), true);
        juce::Graphics g (im);
        g.addTransform (juce::AffineTransform::scale (scale));
        e.paintEntireComponent (g, true);
        return im;
    };

    Difference playing, resting, missed;
    juce::String worstPlaying, worstResting, worstMissed;
    // the window as it is against the same drawn anew: painting it at another scale in between throws every kept picture away
    auto look = [&] (Difference& sum, juce::String& worst, const juce::String& what)
    {
        for (const float scale : { 2.0f, 1.5f })
        {
            for (int i = 0; i < 3; ++i) paint (scale);       // (a picture is made when something has stood still)
            const auto now = paint (scale);
            paint (1.0f);
            const auto anew = paint (scale);
            const auto diff = compare (now, anew);
            if (diff.count > 0) st::testing::saveDifference (now, anew, diff.where, what);
            if (st::testing::onlyRounding (diff.count, now, anew)) continue;
            if (diff.most > sum.most) worst = what + " at " + juce::String (scale, 1) + "x";
            sum.add (diff);
        }
    };
    juce::AudioBuffer<float> sound (2, 800);
    auto frame = [&] (std::initializer_list<int> on, std::initializer_list<int> off = {})
    {
        juce::MidiBuffer midi;
        for (int n : off) midi.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        for (int n : on) midi.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 110), 0);
        p.processBlock (sound, midi);
        e.advanceFrame (1.0 / 60.0);
    };
    /** Some frames of drums: what a frame doesn't ask to repaint must look as before. */
    auto drums = [&] (int frames, const juce::String& what)
    {
        paint (2.0f);
        auto before = paint (2.0f);
        for (int i = 0; i < frames; ++i)
        {
            asked->area.clear();
            if (i % 12 == 0)     frame ({ 36, 42, 39 });
            else if (i % 12 == 3) frame ({ 38 }, { 36, 42, 39 });
            else if (i % 12 == 5) frame ({}, { 38 });
            else                 frame ({});
            juce::RectangleList<int> pixels;
            for (auto r : asked->area) pixels.add (r * 2);
            const auto now = paint (2.0f);
            const auto diff = compare (before, now, pixels);
            if (diff.count > 0) st::testing::saveDifference (before, now, diff.where, what + " not repainted");
            const bool rounding = st::testing::onlyRounding (diff.count, before, now, pixels);
            before = now;
            if (rounding) continue;
            if (diff.most > missed.most) worstMissed = what;
            missed.add (diff);
        }
    };
    auto step = [&] (const juce::String& what, const std::function<void()>& change, bool play = true)
    {
        for (int i = 0; i < 3; ++i) paint (2.0f);                   // pictures of how it was: these must not survive
        change();
        kit.waitUntilLoaded();
        st::pumpMessages (0.05);                                    // controls and kit tell of a change by message
        for (int i = 0; i < 60; ++i) e.advanceFrame (1.0 / 60.0);   // (a new pad fades in)
        if (play)
        {
            drums (21, what);                                       // (ends while keys fade and nothing else changes)
            st::pumpMessages (0.1);                                 // the footer reads notes and voices with a clock of its own
            look (playing, worstPlaying, what);
        }
        for (int i = 0; i < 200; ++i) frame ({}, { 36, 38, 39, 42 });
        st::pumpMessages (0.1);
        look (resting, worstResting, what);
    };
    auto pointer = [] (juce::Component& c, float x, float y) { c.mouseMove (st::testing::mouseEvent (c, { x, y })); };
    auto leave = [] (juce::Component& c) { c.mouseExit (st::testing::mouseEvent (c, { -1.0f, -1.0f })); };
    auto set = [&p] (juce::RangedAudioParameter& prm, float plain) { p.setPlain (prm, plain); };
    auto preset = [&p] (const char* name)
    {
        for (int i = 0; i < (int) p.presets.getPresets().size(); ++i)
            if (p.presets.getPresets()[(size_t) i].name == name) p.presets.loadPreset (i);
    };

    step ("a new window", [] {});
    step ("another pad", [&] { e.selectPad (2); });
    step ("its level and pan", [&] { set (p.padParam (2, "level"), -9.0f); set (p.padParam (2, "pan"), 40.0f); });
    step ("its velocity", [&] { set (p.padParam (2, "vel"), 71.0f); });
    step ("a layer's knobs", [&] { set (p.layerParam (2, 0, "gain"), -7.0f); set (p.layerParam (2, 1, "pitch"), 5.0f); set (p.layerParam (2, 1, "invert"), 1.0f); });
    step ("start and length", [&] { set (p.layerParam (2, 0, "start"), 12.0f); set (p.layerParam (2, 2, "length"), 45.0f); });
    step ("the blend", [&] { set (p.padParam (2, "x"), 0.8f); set (p.padParam (2, "y"), 0.7f); });
    step ("mute and solo", [&] { set (p.padParam (6, "mute"), 1.0f); set (p.padParam (2, "solo"), 1.0f); });
    step ("trigger mode and choke group", [&] { set (p.padParam (2, "mode"), 1.0f); set (p.padParam (2, "choke"), 3.0f); });
    step ("round robin", [&] { set (p.padParam (2, "rr"), 1.0f); });
    step ("the pointer over its corners", [&] { pointer (e.getPadView()->getXY(), 90.0f, 60.0f); });
    step ("the blend again", [&] { leave (e.getPadView()->getXY()); set (p.padParam (2, "rr"), 0.0f); });
    step ("another note", [&] { p.setPadNote (2, 53); });
    step ("and back", [&] { p.setPadNote (2, 38); set (p.padParam (2, "solo"), 0.0f); });
    step ("a new name", [&] { kit.setPadName (2, "Backbeat"); });
    step ("an empty layer", [&] { kit.clearLayer (2, 1); });
    step ("another sound", [&] { kit.setLayerSource (2, 1, sources::factory ("Clap")); });
    step ("a missing file", [&] { kit.setLayerSource (2, 3, "/nowhere/Missing Snare.wav"); });
    step ("an empty pad", [&] { kit.clearPad (3); });
    step ("the pointer over a pad", [&] { pointer (e.getPadList(), 60.0f, (float) PadList::titleHeight + 4.5f * (float) PadList::rowHeight); });
    step ("over a key", [&] { leave (e.getPadList()); pointer (e.getKeyboard(), 300.0f, 45.0f); });
    step ("over a lane's end", [&]
    {
        leave (e.getKeyboard());
        auto& wave = e.getPadView()->getWave();
        pointer (wave, wave.laneBounds (0).getRight() - 11.0f, wave.laneBounds (0).getCentreY());
    });
    step ("over the blend pad", [&] { leave (e.getPadView()->getWave()); pointer (e.getPadView()->getXY(), 90.0f, 60.0f); });
    step ("learning a note", [&] { leave (e.getPadView()->getXY()); p.setLearnPad (2); }, false);     // (a note would be learned)
    step ("other note names", [&] { p.setLearnPad (-1); notes::middleCOctave() = middleC == 4 ? 5 : 4; e.getPadList().repaint(); e.getKeyboard().repaint(); });
    step ("a smaller window", [&] { e.setSize (StSampleEditor::designWidth * 3 / 4, StSampleEditor::designHeight * 3 / 4); });
    step ("full size again", [&] { e.setSize (StSampleEditor::designWidth, StSampleEditor::designHeight); });
    step ("another kit", [&] { preset ("Layer Lab"); });
    step ("no kit", [&] { preset ("Init"); });
    step ("the first kit", [&] { preset ("ST Kit"); e.selectPad (0); });
    step ("undo", [&] { set (p.padParam (0, "level"), -20.0f); p.undoManager.undo(); });

    check (playing.count == 0, "while drums play, kept and new pictures are the same" + playing.text() + (playing.count > 0 ? ", " + worstPlaying : ""));
    check (resting.count == 0, "at rest too" + resting.text() + (resting.count > 0 ? ", " + worstResting : ""));
    check (missed.count == 0, "whatever changes in a frame is repainted" + missed.text() + (missed.count > 0 ? ", " + worstMissed : ""));

    // nothing sounds, nothing moves: no repaint at all
    asked->area.clear();
    for (int i = 0; i < 30; ++i) frame ({});
    check (asked->area.isEmpty(), "in silence nothing is repainted");

    ed.reset();
    failures += runMovingTests();
    notes::middleCOctave() = middleC;
    return failures;
}
