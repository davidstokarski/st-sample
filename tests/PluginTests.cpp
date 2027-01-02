// Whole-plugin tests (engine, sample loading, kit state, undo, stress) and editor snapshots.
//   StSamplePluginTests                    run the tests
//   StSamplePluginTests --state-compat     only the sessions of released versions (StateCompat.cpp)
//   StSamplePluginTests --pictures         only the window's kept pictures (PictureTests.cpp)
//   StSamplePluginTests --load             processor time while it plays (options: st_load.h)
//   StSamplePluginTests --snapshot <dir>   render the editor to PNGs
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <st_shell/testing/st_test_app.h>
#include <st_shell/testing/st_gestures.h>
#include <st_shell/testing/st_window.h>
#include <st_shell/testing/st_load.h>
#include <set>

using namespace stsample;

int runStateCompat();   // StateCompat.cpp: the number of failures
int runPictureTests();  // PictureTests.cpp: the number of failures

namespace
{
int failures = 0;
void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (! ok) ++failures;
}

/** A sample with known content: value(i) = f(i). */
SamplePtr makeSample (int frames, double rate, std::function<float (int)> f, int channels = 1, const juce::String& name = "test")
{
    juce::AudioBuffer<float> b (channels, frames);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < frames; ++i)
            b.setSample (c, i, f (i) * (c == 0 ? 1.0f : 0.5f));
    return SampleData::create (b, frames, rate, "test:" + name, name);
}

EngineSettings flatSettings()
{
    EngineSettings s;
    for (int p = 0; p < kNumPads; ++p)
    {
        auto& ps = s.pads[(size_t) p];
        ps.note = 36 + p;
        ps.velFloor = 1.0f;   // velocity ignored
    }
    return s;
}

std::vector<float> renderEngine (Engine& e, int total, int channel = 0, std::function<void (int)> atSample = {})
{
    std::vector<float> l ((size_t) total, 0.0f), r ((size_t) total, 0.0f);
    for (int i = 0; i < total; i += 32)
    {
        if (atSample) atSample (i);
        const int n = juce::jmin (32, total - i);
        e.render (l.data() + i, r.data() + i, n);
    }
    return channel == 0 ? l : r;
}

float peakOf (const std::vector<float>& v, int from = 0, int to = -1)
{
    float p = 0.0f;
    for (int i = from; i < (to < 0 ? (int) v.size() : to); ++i) p = juce::jmax (p, std::abs (v[(size_t) i]));
    return p;
}

int lastNonZero (const std::vector<float>& v)
{
    for (int i = (int) v.size() - 1; i >= 0; --i)
        if (std::abs (v[(size_t) i]) > 1.0e-7f) return i;
    return -1;
}

void engineTests()
{
    std::cout << "Engine\n";
    constexpr double sr = 48000.0;

    {
        Engine e;
        e.prepare (sr);
        e.setSettings (flatSettings());
        e.noteOn (36, 1.0f);
        check (peakOf (renderEngine (e, 4800)) == 0.0f, "no samples: silence");
    }

    // ---- unity playback is sample exact (no pitch, same rate)
    {
        Engine e;
        e.prepare (sr);
        e.setSettings (flatSettings());
        auto s = makeSample (4000, sr, [] (int i) { return 0.6f * std::sin ((float) i * 0.05f) * std::exp (-(float) i / 2000.0f); });
        e.setSample (0, 0, s);
        e.noteOn (36, 1.0f);
        const auto out = renderEngine (e, 6000);
        float err = 0.0f;
        for (int i = 0; i < 4000; ++i) err = juce::jmax (err, std::abs (out[(size_t) i] - s->channel (0)[i]));
        check (err < 1.0e-6f, "unity playback equals the sample (max err " + juce::String (err, 8) + ")");
        check (peakOf (out, 4001) == 0.0f, "stops at the end of the sample");
        const auto right = renderEngine (e, 10);
        juce::ignoreUnused (right);
        check (e.getNumActiveVoices() == 0, "voice freed after the sample ends");
    }

    // ---- pitch and sample-rate conversion change the duration
    {
        auto s = makeSample (4800, sr, [] (int) { return 0.5f; });
        for (auto [pitch, rate, expect] : { std::tuple { 12.0f, sr, 2400 }, std::tuple { -12.0f, sr, 9600 }, std::tuple { 0.0f, 44100.0, 5224 } })
        {
            Engine e;
            e.prepare (sr);
            auto st = flatSettings();
            st.pads[0].layers[0].pitch = pitch;
            e.setSettings (st);
            e.setSample (0, 0, rate == sr ? s : makeSample (4800, rate, [] (int) { return 0.5f; }));
            e.noteOn (36, 1.0f);
            const int len = lastNonZero (renderEngine (e, 12000)) + 1;
            check (std::abs (len - expect) <= 2, "pitch " + juce::String (pitch) + " st @ " + juce::String (rate) + " Hz: "
                   + juce::String (len) + " samples (expected " + juce::String (expect) + ")");
        }
    }

    // ---- XY blend: equal power, empty corners ignored
    {
        auto a = makeSample (2000, sr, [] (int) { return 0.5f; }, 1, "a");
        auto b = makeSample (2000, sr, [] (int) { return 0.25f; }, 1, "b");
        auto run = [&] (float x, float y, bool withB)
        {
            Engine e;
            e.prepare (sr);
            auto st = flatSettings();
            st.pads[0].x = x;
            st.pads[0].y = y;
            e.setSettings (st);
            e.setSample (0, 0, a);
            if (withB) e.setSample (0, 1, b);
            e.noteOn (36, 1.0f);
            return renderEngine (e, 1000)[500];
        };
        check (std::abs (run (0.5f, 0.5f, false) - 0.5f) < 1.0e-5f, "one layer at the centre plays at full level");
        check (std::abs (run (0.0f, 0.0f, true) - 0.5f) < 1.0e-5f, "corner A plays only A");
        check (std::abs (run (1.0f, 0.0f, true) - 0.25f) < 1.0e-5f, "corner B plays only B");
        const float mid = run (0.5f, 0.5f, true);
        check (std::abs (mid - (0.5f + 0.25f) * std::sqrt (0.5f)) < 1.0e-4f, "two layers at the centre: equal power (" + juce::String (mid, 5) + ")");
        check (std::abs (run (0.5f, 1.0f, false)) < 1.0e-5f, "moving to the empty bottom edge fades A out");
        const auto w = blendWeights (0.5f, 0.5f, 0xfu);
        float power = 0.0f;
        for (float v : w) power += v * v;
        check (std::abs (power - 1.0f) < 1.0e-5f, "four layers at the centre: power sums to 1");
    }

    // ---- gain, invert, pan, velocity floor, mute
    {
        auto s = makeSample (2000, sr, [] (int) { return 0.5f; });
        auto run = [&] (std::function<void (EngineSettings&)> edit, float velocity = 1.0f, int channel = 0)
        {
            Engine e;
            e.prepare (sr);
            auto st = flatSettings();
            edit (st);
            e.setSettings (st);
            e.setSample (0, 0, s);
            e.noteOn (36, velocity);
            return renderEngine (e, 1000, channel)[500];
        };
        check (std::abs (run ([] (auto& s) { s.pads[0].layers[0].gainDb = -6.0206f; }) - 0.25f) < 1.0e-4f, "layer gain -6 dB halves");
        check (std::abs (run ([] (auto& s) { s.pads[0].levelDb = 6.0206f; }) - 1.0f) < 1.0e-4f, "pad level +6 dB doubles");
        check (run ([] (auto& s) { s.pads[0].layers[0].invert = true; }) < -0.49f, "phase invert");
        check (std::abs (run ([] (auto& s) { s.pads[0].pan = 1.0f; }, 1.0f, 0)) < 1.0e-6f && run ([] (auto& s) { s.pads[0].pan = 1.0f; }, 1.0f, 1) > 0.49f, "pan hard right");
        const float v = run ([] (auto& s) { s.pads[0].velFloor = 0.0f; }, 0.5f);
        check (std::abs (v - 0.5f * std::pow (0.5f, 1.5f)) < 1.0e-4f, "velocity floor 0: velocity scales the level");
        check (std::abs (run ([] (auto& s) { s.pads[0].velFloor = 0.25f; }, 0.0f) - 0.125f) < 1.0e-4f, "velocity floor sets the softest level");
        check (std::abs (run ([] (auto& s) { s.pads[0].audible = false; })) < 1.0e-6f, "muted pad is silent");
        check (std::abs (run ([] (auto& s) { s.outputDb = -6.0206f; }) - 0.25f) < 1.0e-4f, "output gain");
    }

    // ---- start / length with fades at the cuts
    {
        auto s = makeSample (10000, sr, [] (int) { return 0.5f; });
        Engine e;
        e.prepare (sr);
        auto st = flatSettings();
        st.pads[0].layers[0].start = 0.5f;
        st.pads[0].layers[0].length = 0.4f;
        e.setSettings (st);
        e.setSample (0, 0, s);
        e.noteOn (36, 1.0f);
        const auto out = renderEngine (e, 12000);
        const int len = lastNonZero (out) + 1;
        check (std::abs (len - 2000) <= 2, "start 50% + length 40% plays 2000 samples (" + juce::String (len) + ")");
        check (std::abs (out[0]) < 0.01f && std::abs (out[1000] - 0.5f) < 1.0e-4f, "fade in at the start cut, full level inside");
        check (out[(size_t) len - 2] < 0.05f, "fade out at the end cut");
    }

    // ---- choke group
    {
        auto lng = makeSample (48000, sr, [] (int) { return 0.5f; });
        Engine e;
        e.prepare (sr);
        auto st = flatSettings();
        st.pads[0].choke = st.pads[1].choke = 1;
        e.setSettings (st);
        e.setSample (0, 0, lng);
        e.noteOn (36, 1.0f);
        const auto out = renderEngine (e, 4800, 0, [&] (int i) { if (i == 960) e.noteOn (37, 1.0f); });
        check (std::abs (out[900] - 0.5f) < 1.0e-4f && std::abs (out[960 + 800]) < 1.0e-6f, "choke: a hit in the group fades the other pad within 17 ms");
        check (e.getNumActiveVoices() == 0, "choked voice freed");
    }

    // ---- gate mode
    {
        auto lng = makeSample (48000, sr, [] (int) { return 0.5f; });
        Engine e;
        e.prepare (sr);
        auto st = flatSettings();
        st.pads[0].gate = true;
        e.setSettings (st);
        e.setSample (0, 0, lng);
        e.noteOn (36, 1.0f);
        const auto out = renderEngine (e, 9600, 0, [&] (int i) { if (i == 960) e.noteOff (36); });
        check (std::abs (out[900] - 0.5f) < 1.0e-4f && std::abs (out[960 + 2400]) < 1.0e-6f, "gate: note off fades out (45 ms)");

        Engine o;
        o.prepare (sr);
        o.setSettings (flatSettings());
        o.setSample (0, 0, lng);
        o.noteOn (36, 1.0f);
        const auto one = renderEngine (o, 9600, 0, [&] (int i) { if (i == 960) o.noteOff (36); });
        check (std::abs (one[5000] - 0.5f) < 1.0e-4f, "one-shot ignores note off");
    }

    // ---- polyphony
    {
        auto lng = makeSample (96000, sr, [] (int) { return 0.1f; });
        Engine e;
        e.prepare (sr);
        auto st = flatSettings();
        st.polyphony = 8;
        e.setSettings (st);
        e.setSample (0, 0, lng);
        for (int i = 0; i < 30; ++i) { e.noteOn (36, 1.0f); renderEngine (e, 64); }
        renderEngine (e, 960);
        check (e.getNumActiveVoices() <= 8, "polyphony 8: " + juce::String (e.getNumActiveVoices()) + " voices after 30 hits");
    }

    // ---- round robin: one layer per hit, in turn, past the empty ones
    {
        // every layer holds another level, so that the sound tells which ones play
        const float levels[] = { 0.1f, 0.2f, 0.4f, 0.8f };
        Engine e;
        e.prepare (sr);
        auto st = flatSettings();
        st.pads[0].roundRobin = true;
        st.pads[0].x = st.pads[0].y = 0.0f;         // the blend would only let A through
        st.pads[1].note = 36;                       // another pad on the same key takes turns of its own
        st.pads[1].audible = false;
        st.pads[1].roundRobin = true;
        e.setSettings (st);
        auto load = [&] (int l, bool on) { e.setSample (0, l, on ? makeSample (200, sr, [v = levels[l]] (int) { return v; }) : nullptr); };
        auto hit = [&]
        {
            e.noteOn (36, 1.0f);
            const float v = renderEngine (e, 400)[100];
            for (int l = 0; l < kNumLayers; ++l) if (std::abs (v - levels[l]) < 1.0e-5f) return layerLetter (l);
            return juce::String ("?");
        };
        auto hits = [&] (int n) { juce::String s; for (int i = 0; i < n; ++i) s << hit(); return s; };
        auto expect = [] (const juce::String& got, const juce::String& want, const juce::String& what) { check (got == want, "round robin: " + what + " (" + got + ")"); };

        e.noteOn (36, 1.0f);
        check (peakOf (renderEngine (e, 400)) == 0.0f, "round robin: a pad without samples is silent");
        for (int l = 0; l < kNumLayers; ++l) load (l, true);
        expect (hits (6), "ABCDAB", "each hit plays the next layer alone, in full");
        load (2, false);
        expect (hits (4), "DABD", "an empty layer is left out");
        load (2, true);
        expect (hits (3), "ABC", "a new one joins in");
        e.triggerPad (0, 1.0f, 1u << 1, true);
        check (std::abs (renderEngine (e, 400)[100] - levels[1]) < 1.0e-5f, "round robin: listening to a layer plays that one");
        expect (hits (1), "D", "and takes no turn");
        hit();
        e.restartRoundRobin();
        expect (hits (2), "AB", "restarts with the first layer");
        e.setSample (0, 2, makeSample (0, sr, [] (int) { return 0.0f; }));
        expect (hits (2), "DA", "an empty file is left out, too");
        load (2, true);

        // what rings goes on ringing, and a layer's gain still counts
        st.pads[0].layers[1].gainDb = 6.0206f;
        e.setSettings (st);
        e.noteOn (36, 1.0f);                        // B
        renderEngine (e, 32);
        e.noteOn (36, 1.0f);                        // C over it
        check (std::abs (renderEngine (e, 64)[50] - 0.8f) < 1.0e-4f, "round robin: hits overlap, each at its layer's gain");
        renderEngine (e, 400);
        st.pads[0].layers[1].gainDb = 0.0f;
        st.pads[0].roundRobin = false;
        e.setSettings (st);
        expect (hits (2), "AA", "switched off, the blend is back");
    }

    // ---- replacing a sample while it plays keeps the old one alive until the voice ends
    {
        auto a = makeSample (4800, sr, [] (int) { return 0.5f; });
        std::weak_ptr<const SampleData> weak = a;
        Engine e;
        e.prepare (sr);
        e.setSettings (flatSettings());
        e.setSample (0, 0, std::move (a));
        e.noteOn (36, 1.0f);
        renderEngine (e, 1000);
        auto old = e.setSample (0, 0, makeSample (100, sr, [] (int) { return 0.1f; }));
        check (old.use_count() == 2, "playing voice still holds the replaced sample");
        const auto out = renderEngine (e, 1000);
        check (std::abs (out[500] - 0.5f) < 1.0e-4f, "voice keeps playing the replaced sample");
        renderEngine (e, 4800);
        check (old.use_count() == 1, "voice released it when done (only the caller holds it)");
        old.reset();
        check (weak.expired(), "freed by the message thread side");
    }
}

//==============================================================================
void setParam (StSampleProcessor& p, const juce::String& id, float plain)
{
    auto& prm = p.param (id);
    prm.setValueNotifyingHost (prm.convertTo0to1 (plain));
}

juce::File writeTestWav (const juce::String& name, double rate, int frames, float freq, int channels = 1)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("st-sample-tests");
    dir.createDirectory();
    auto f = dir.getChildFile (name + ".wav");
    f.deleteFile();
    juce::AudioBuffer<float> b (channels, frames);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < frames; ++i)
            b.setSample (c, i, (c == 0 ? 0.7f : 0.5f) * std::sin (juce::MathConstants<float>::twoPi * freq * (float) i / (float) rate) * std::exp (-(float) i / (float) frames * 4.0f));
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (f);
    auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24));
    if (writer != nullptr) writer->writeFromAudioSampleBuffer (b, 0, frames);
    return f;
}

float renderMidi (StSampleProcessor& p, int blocks, int blockSize, bool& finite, juce::Random& rng, float density = 0.2f)
{
    juce::AudioBuffer<float> buf (2, blockSize);
    float peak = 0.0f;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (rng.nextFloat() < density)
        {
            const int note = 36 + rng.nextInt (16);
            midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) (20 + rng.nextInt (107))), rng.nextInt (blockSize));
            midi.addEvent (juce::MidiMessage::noteOff (1, note), blockSize - 1);
        }
        p.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
            {
                const float v = buf.getSample (c, i);
                if (! std::isfinite (v)) finite = false;
                peak = juce::jmax (peak, std::abs (v));
            }
    }
    return peak;
}

/** Lets every ringing voice end (all sound off, then a few blocks). */
void silence (StSampleProcessor& p)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::allSoundOff (1), 0);
    p.processBlock (buf, midi);
    for (int i = 0; i < 4; ++i) { juce::MidiBuffer none; p.processBlock (buf, none); }
}

float hitPeak (StSampleProcessor& p, int note, int blocks = 40)
{
    silence (p);
    juce::AudioBuffer<float> buf (2, 512);
    float peak = 0.0f;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 127), 0);
        p.processBlock (buf, midi);
        const float m = buf.getMagnitude (0, 512);   // every channel
        peak = juce::jmax (peak, m);
    }
    return peak;
}

void processorTests()
{
    std::cout << "Processor\n";
    StSampleProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    auto& kit = p.getKit();

    check (kit.waitUntilLoaded(), "ST Kit loads");
    check (p.presets.getCurrentName() == "ST Kit", "new instance starts with the ST Kit");
    check (kit.getNumLoadedLayers (0) == 3 && kit.getLayer (0, 0).status == Kit::Status::ready, "kick has three ready layers");
    check (kit.getPadName (2) == "Snare" && p.getPadNote (2) == 38, "snare on D1 (38)");
    check (factory::names().size() >= 18, "built-in sounds: " + juce::String (factory::names().size()));
    {
        bool allOk = true;
        for (auto& n : factory::names())
        {
            juce::String err;
            auto s = loadSample (sources::factory (n), err);
            allOk &= s != nullptr && s->peak > 0.5f && s->peak < 0.95f && s->numFrames > 1000;
        }
        check (allOk, "every built-in sound renders, normalised to -1 dBFS");
    }

    for (int pad : { 0, 2, 6, 15 })
        check (hitPeak (p, p.getPadNote (pad)) > 0.05f, "MIDI " + notes::name (p.getPadNote (pad)) + " plays " + kit.getPadName (pad));
    check (hitPeak (p, 100) == 0.0f, "unmapped note is silent");

    // ---- note names
    check (notes::name (60) == "C3" && notes::name (36) == "C1" && notes::name (39) == "D#1", "note names (middle C = C3)");
    check (notes::parse ("d#2") == 51 && notes::parse ("Eb1") == 39 && notes::parse ("C-2") == 0 && notes::parse ("x") == -1, "note parsing");
    check (p.param (ids::pad (0, "note")).getText (p.param (ids::pad (0, "note")).getValue(), 8) == "C1", "note parameter shows the note name");

    // ---- loading files, missing files, undo
    {
        const auto wav = writeTestWav ("tone 220", 44100.0, 22050, 220.0f, 2);
        p.undoManager.clearUndoHistory();
        kit.setLayerSource (5, 3, wav.getFullPathName());
        kit.waitUntilLoaded();
        const auto& l = kit.getLayer (5, 3);
        check (l.status == Kit::Status::ready && l.name == "tone 220" && l.data->getNumChannels() == 2
               && std::abs (l.data->sampleRate - 44100.0) < 0.1 && l.data->numFrames == 22050, "WAV file loads (stereo, 44.1 kHz)");
        check (p.getEngine().getLoadedMask (5) == 0x9u, "engine has layers A + D on pad 6");

        p.undoManager.undo();
        kit.waitUntilLoaded();
        check (kit.getLayer (5, 3).source.isEmpty() && p.getEngine().getLoadedMask (5) == 0x1u, "undo removes the loaded sample");
        p.undoManager.redo();
        kit.waitUntilLoaded();
        check (kit.getLayer (5, 3).status == Kit::Status::ready, "redo loads it again");

        kit.setLayerSource (5, 2, "/nowhere/missing kick.wav");
        kit.waitUntilLoaded();
        check (kit.getLayer (5, 2).status == Kit::Status::missing && kit.getLayer (5, 2).name == "missing kick", "missing file keeps its slot and name");
        check (kit.getLayer (5, 2).source == "/nowhere/missing kick.wav", "missing file's path stays in the state");

        const auto files = sources::siblings (wav);
        check (files.contains (wav), "folder browsing finds the file");

        // same source in two layers shares one decoded sample
        kit.setLayerSource (7, 0, wav.getFullPathName());
        kit.waitUntilLoaded();
        check (kit.getLayer (7, 0).data == kit.getLayer (5, 3).data, "identical files are decoded once");
    }

    // ---- learn, audition
    {
        silence (p);
        p.setLearnPad (4);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100), 10);
        p.processBlock (buf, midi);
        check (p.takeLearnedNote() == 72 && buf.getMagnitude (0, 512) == 0.0f, "learn captures the note without playing");
        p.setLearnPad (-1);
        for (int i = 0; i < 100; ++i) { juce::MidiBuffer none; p.processBlock (buf, none); }
        p.auditionPad (2);
        juce::MidiBuffer none;
        p.processBlock (buf, none);
        check (buf.getMagnitude (0, 512) > 0.05f, "audition from the UI plays the pad");
        check (p.getLastNote() == 72, "last MIDI note reported");
    }

    // ---- state round trip (params + kit) and presets
    {
        setParam (p, ids::layer (2, 1, "pitch"), -3.5f);
        setParam (p, ids::pad (2, "x"), 0.8f);
        kit.setPadName (2, "Big Snare");
        juce::MemoryBlock state;
        p.getStateInformation (state);

        StSampleProcessor q;
        q.setPlayConfigDetails (0, 2, 48000.0, 512);
        q.prepareToPlay (48000.0, 512);
        q.setStateInformation (state.getData(), (int) state.getSize());
        q.getKit().waitUntilLoaded();
        bool same = true;
        for (int pd = 0; pd < kNumPads; ++pd)
            for (int l = 0; l < kNumLayers; ++l)
                same &= q.getKit().getLayer (pd, l).source == kit.getLayer (pd, l).source;
        check (same, "state round trip: every layer's source");
        check (std::abs (q.getLayerValue (2, 1, "pitch") + 3.5f) < 1.0e-4f && std::abs (q.getPadValue (2, "x") - 0.8f) < 1.0e-4f, "state round trip: parameters");
        check (q.getKit().getPadName (2) == "Big Snare", "state round trip: pad name");

        q.presets.loadPreset (0);
        q.getKit().waitUntilLoaded();
        bool empty = true;
        for (int pd = 0; pd < kNumPads; ++pd) empty &= q.getKit().isPadEmpty (pd);
        const float initPeak = hitPeak (q, 36);
        check (empty && initPeak == 0.0f, "Init preset is an empty kit (empty " + juce::String ((int) empty) + ", peak " + juce::String (initPeak) + ")");

        const int layerLab = [&] { for (int i = 0; i < (int) q.presets.getPresets().size(); ++i) if (q.presets.getPresets()[(size_t) i].name == "Layer Lab") return i; return -1; }();
        q.presets.loadPreset (layerLab);
        q.getKit().waitUntilLoaded();
        check (q.getKit().getNumLoadedLayers (0) == 4 && q.getKit().getNumLoadedLayers (2) == 4, "Layer Lab: four layers on kick and snare");

        // A/B keeps kits apart
        q.ab.copyActiveToOther();
        q.getKit().clearPad (0);
        q.getKit().waitUntilLoaded();
        q.ab.toggle();
        q.getKit().waitUntilLoaded();
        check (q.getKit().getNumLoadedLayers (0) == 4, "A/B: the other slot keeps its own kit");
    }

    // ---- round robin in the plug-in: off at first, saved, copied, and from the top when the host starts
    {
        struct Head : juce::AudioPlayHead
        {
            bool playing = false;
            juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setIsPlaying (playing); return i; }
        };
        Head head;
        StSampleProcessor q;
        q.setPlayConfigDetails (0, 2, 48000.0, 512);
        q.prepareToPlay (48000.0, 512);
        q.setPlayHead (&head);
        q.getKit().waitUntilLoaded();
        bool off = true;
        for (int pd = 0; pd < kNumPads; ++pd) off &= ! q.isRoundRobin (pd);
        check (off, "round robin is off in a new instance");
        q.setPlain (q.padParam (0, "rr"), 1.0f);

        /** The layers a hit plays. */
        auto hit = [&]
        {
            silence (q);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 0);
            q.processBlock (buf, midi);
            juce::String s;
            for (int l = 0; l < kNumLayers; ++l) if (q.getEngine().getPlayhead (0, l) >= 0.0f) s << layerLetter (l);
            return s;
        };
        auto hits = [&] (int n) { juce::String s; for (int i = 0; i < n; ++i) s << hit() << " "; return s.trimEnd(); };
        auto got = hits (4);
        check (got == "A B C A", "round robin: the kick's three layers take turns (" + got + ")");
        head.playing = true;
        got = hits (2);
        check (got == "A B", "round robin: starts over with the host (" + got + ")");
        got = hits (2);
        check (got == "C A", "and goes on while it plays (" + got + ")");
        head.playing = false;
        got = hits (1);
        check (got == "B", "stopping changes nothing (" + got + ")");

        juce::MemoryBlock state;
        q.getStateInformation (state);
        StSampleProcessor r;
        r.setStateInformation (state.getData(), (int) state.getSize());
        check (r.isRoundRobin (0) && ! r.isRoundRobin (1), "round robin is saved with the session");
        r.getKit().pastePad (4, r.getKit().copyPad (0));
        check (r.isRoundRobin (4), "and copied with the pad");
        r.presets.loadPreset (1);
        check (! r.isRoundRobin (0), "a factory kit switches it off");
        q.setPlayHead (nullptr);
    }

    // ---- copy / paste pad
    {
        const auto copy = kit.copyPad (0);
        kit.pastePad (9, copy);
        kit.waitUntilLoaded();
        check (kit.getNumLoadedLayers (9) == 3 && std::abs (p.getPadValue (9, "x") - p.getPadValue (0, "x")) < 1.0e-5f, "paste pad copies layers and settings");
        check (p.getPadNote (9) != p.getPadNote (0), "paste keeps the target's note");
        p.undoManager.undo();
        kit.waitUntilLoaded();
        check (kit.getLayer (9, 0).name == "Tom Mid", "undo paste restores the pad");
    }

    // ---- stress: block sizes, dense MIDI, bounded, no NaN
    {
        p.presets.loadPreset (1);
        kit.waitUntilLoaded();
        juce::Random rng (7);
        bool finite = true;
        float peak = 0.0f;
        for (int bs : { 1, 7, 63, 64, 65, 333, 2048 })
            peak = juce::jmax (peak, renderMidi (p, juce::jmax (4, 48000 / bs / 4), bs, finite, rng, juce::jmin (0.6f, (float) bs / 600.0f)));
        check (finite && peak < 8.0f, "odd block sizes + dense MIDI: finite, bounded (peak " + juce::String (peak, 2) + ")");

        // every parameter at random values
        for (auto* prm : p.getParameters()) prm->setValueNotifyingHost (rng.nextFloat());
        setParam (p, ids::outputGain, 0.0f);
        peak = renderMidi (p, 400, 256, finite, rng, 0.8f);
        check (finite && peak < 16.0f, "random parameters: finite, bounded (peak " + juce::String (peak, 2) + ")");
        p.presets.loadPreset (1);
        kit.waitUntilLoaded();

        // pitch texts: whole semitones read as whole numbers, and typing the text back gives the same pitch
        {
            auto& pitch = p.layerParam (0, 0, "pitch");
            bool ok = true;
            for (int st = -24; st <= 24; ++st)
            {
                const auto text = pitch.getText (pitch.convertTo0to1 ((float) st), 64);
                ok &= text == (st > 0 ? "+" : "") + juce::String (st) + " st";
                ok &= std::abs (pitch.convertFrom0to1 (pitch.getValueForText (text)) - (float) st) < 0.006f;
            }
            check (ok, "pitch texts are clean at every semitone");
            // also in the texts that only this plug-in reads
            auto typed = [&] (const juce::String& id, const char* text) { auto& prm = p.param (id); return prm.convertFrom0to1 (prm.getValueForText (text)); };
            check (std::abs (typed (ids::layer (0, 0, "pitch"), "-3,5 st") + 3.5f) < 0.01f
                   && std::abs (typed (ids::pad (0, "x"), "12,5%") - 0.125f) < 0.001f
                   && std::abs (typed (ids::pad (0, "pan"), "L 30,0") + 30.0f) < 0.01f
                   && std::abs (typed (ids::pad (0, "pan"), "R 30") - 30.0f) < 0.01f, "typed values take a decimal comma");
        }

        // mono output
        p.setPlayConfigDetails (0, 1, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> mono (1, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 127), 0);
        p.processBlock (mono, midi);
        check (mono.getMagnitude (0, 512) > 0.05f, "mono output plays");
        p.setPlayConfigDetails (0, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);

        juce::AudioProcessor::BusesLayout layout;
        layout.outputBuses.add (juce::AudioChannelSet::stereo());
        check (p.checkBusesLayoutSupported (layout), "stereo out, no input: supported");

        // CPU: 10 s at 48 kHz with a busy pattern (16th notes on every pad)
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        juce::AudioBuffer<float> buf (2, 256);
        for (int b = 0; b < 48000 * 10 / 256; ++b)
        {
            juce::MidiBuffer m;
            if (b % 23 == 0)
                for (int pd = 0; pd < 6; ++pd) m.addEvent (juce::MidiMessage::noteOn (1, p.getPadNote (pd * 2), (juce::uint8) 110), pd * 7);
            p.processBlock (buf, m);
        }
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::cout << "  info CPU: 10 s of busy drums rendered in " << juce::String (ms, 1) << " ms ("
                  << juce::String (100.0 * ms / 10000.0, 2) << "% of real time)\n";
    }

    // ---- double-click types, Cmd-click resets, on every control that holds a number
    {
        std::unique_ptr<juce::AudioProcessorEditor> gestureEditor (p.createEditor());
        gestureEditor->setSize (StSampleEditor::designWidth, StSampleEditor::designHeight);
        const int tried = st::testing::checkGestures (*gestureEditor, [] (bool ok, const juce::String& what) { if (! ok) check (false, what); });
        check (tried > 8, "gestures: " + juce::String (tried) + " knobs and values type on double-click and reset on Cmd-click");
    }
}

/** Every drag and every turn of the wheel at the family's pace (st_shell, ui/Gestures.h). */
void feelTests()
{
    std::cout << "Feel\n";
    using st::testing::mouseEvent;
    StSampleProcessor p;
    p.getKit().waitUntilLoaded();
    p.uiState.setProperty ("selectedPad", 0, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (StSampleEditor::designWidth, StSampleEditor::designHeight);
    auto& view = *dynamic_cast<StSampleEditor&> (*ed).getPadView();
    constexpr int shift = juce::ModifierKeys::shiftModifier;
    auto near = [] (float a, float b, float by) { return std::abs (a - b) <= by; };
    auto find = [&view]<typename T> (T*) { for (auto* c : view.getChildren()) if (auto* t = dynamic_cast<T*> (c)) return t; return (T*) nullptr; };
    auto wheel = [] (juce::Component& c, juce::Point<float> at, juce::MouseWheelDetails w, int mods = 0) { c.mouseWheelMove (mouseEvent (c, at, 1, mods), w); };
   #if JUCE_WINDOWS
    constexpr float aNotch = 60.0f / 256.0f;        // always as much there: less is a piece of one, from a touchpad
   #else
    constexpr float aNotch = 0.05f;                 // a wheel turned slowly: how much it is doesn't matter
   #endif
    const juce::MouseWheelDetails up { 0.0f, aNotch, false, false, false },
                                  reversed { 0.0f, -aNotch, true, false, false }, after { 0.0f, 0.4f, false, true, true };
    auto drag = [] (juce::Component& c, juce::Point<float> from, juce::Point<float> by, int mods = 0)
    {
        auto e = mouseEvent (c, from, 1, mods);
        c.mouseDown (e);
        for (int i = 1; i <= 10; ++i) c.mouseDrag (e.withNewPosition (from + by * (0.1f * (float) i)));
        c.mouseUp (e.withNewPosition (from + by));
    };

    // the note
    auto& note = *find ((NotePill*) nullptr);
    const int first = p.getPadNote (0);
    wheel (note, { 20.0f, 10.0f }, up);
    check (p.getPadNote (0) == first + 1, "note: a notch is a semitone");
    wheel (note, { 20.0f, 10.0f }, reversed);
    wheel (note, { 20.0f, 10.0f }, after);
    check (p.getPadNote (0) == first + 2, "note: a reversed wheel goes the same way, and nothing moves after the fingers have left");
    p.apvts.copyState();
    p.undoManager.undo();
    check (p.getPadNote (0) == first, "note: a turn of the wheel is one undo step");
    // (the drag begins after 3 px)
    drag (note, { 20.0f, 10.0f }, { 0.0f, -40.0f });
    const int coarse = p.getPadNote (0) - first;
    p.setPadNote (0, first);
    drag (note, { 20.0f, 10.0f }, { 0.0f, -100.0f }, shift);
    const int fine = p.getPadNote (0) - first;
    check (coarse >= 6 && coarse <= 7 && fine >= 3 && fine <= 4, "note: " + juce::String (coarse) + " semitones for 40 px, " + juce::String (fine) + " for 100 px with Shift");
    p.setPadNote (0, first);

    // Level and the ring around it (Pan)
    PadDial* dial = nullptr;
    for (auto* c : view.getChildren()) if (auto* d = dynamic_cast<PadDial*> (c); d != nullptr && &d->getParameter() == &p.padParam (0, "level")) dial = d;
    const auto middle = dial->getDialBounds().getCentre(), ring = middle.translated (0.0f, -dial->getDialBounds().getHeight() * 0.35f);
    for (auto* id : { "level", "pan" })
    {
        auto& prm = p.padParam (0, id);
        const bool isRing = juce::String (id) == "pan";
        auto moved = [&] (int mods) { prm.setValueNotifyingHost (0.5f); const float from = prm.getValue(); drag (*dial, isRing ? ring : middle, { 0.0f, -48.0f }, mods); return prm.getValue() - from; };
        const float whole = 48.0f / st::feel::pixelsFor (prm), one = moved (0), slow = moved (shift);
        prm.setValueNotifyingHost (0.5f);
        const float plain = prm.convertFrom0to1 (prm.getValue());
        wheel (*dial, isRing ? ring : middle, up);
        const float notch = prm.convertFrom0to1 (prm.getValue()) - plain;
        check (near (one, whole, 0.006f) && near (slow, st::feel::fine * whole, 0.006f), juce::String (id) + ": the family's pace, Shift a fifth (" + juce::String (one, 4) + ", " + juce::String (slow, 4) + ")");
        check (isRing ? near (notch, 1.0f, 0.01f) : near (notch, st::feel::wheelDb, 0.06f), juce::String (id) + ": a notch is " + juce::String (notch, 2));
    }

    // a handle of the waveform stays under the pointer, taken beside its middle too
    auto& wave = view.getWave();
    const auto lane = wave.laneBounds (0);
    auto start = [&p] { return p.getLayerValue (0, 0, "start"); };
    auto end = [&p] { const float s = p.getLayerValue (0, 0, "start") * 0.01f; return 100.0f * s + (1.0f - s) * p.getLayerValue (0, 0, "length"); };
    float left = lane.getX();
    while (left < lane.getRight() && (wave.mouseMove (mouseEvent (wave, { left, lane.getCentreY() })), wave.getMouseCursor() != juce::MouseCursor (juce::MouseCursor::LeftRightResizeCursor))) left += 1.0f;
    const auto grip = juce::Point<float> (left + 2.0f, lane.getCentreY());
    const auto e = mouseEvent (wave, grip);
    wave.mouseDown (e);
    wave.mouseDrag (e.withNewPosition (grip.translated (100.0f, 0.0f)));
    const float far = start();
    wave.mouseUp (e);
    drag (wave, grip.translated (100.0f, 0.0f), { 100.0f, 0.0f }, shift);
    check (far > 5.0f && near (start() - far, st::feel::fine * far, 0.25f), "the start follows the pointer, with Shift a fifth of the way (" + juce::String (far, 2) + " %, then " + juce::String (start() - far, 2) + ")");
    check (near (end(), 100.0f, 0.02f), "the end stays where it is");

    // the blend: a click jumps, Shift can come and go without a jump
    auto& xy = view.getXY();
    auto at = [&] { return juce::Point<float> (p.getPadValue (0, "x"), p.getPadValue (0, "y")); };
    const auto centre = xy.getLocalBounds().toFloat().getCentre();
    const float width = (float) xy.getWidth() - 22.0f;
    const auto held = mouseEvent (xy, centre);
    xy.mouseDown (held);
    xy.mouseDrag (held.withNewPosition (centre.translated (20.0f, 0.0f)));
    const float direct = at().x;
    xy.mouseDrag (mouseEvent (xy, centre.translated (60.0f, 0.0f), 1, shift));
    const float slow = at().x;
    xy.mouseDrag (mouseEvent (xy, centre.translated (61.0f, 0.0f)));
    check (near (direct, 0.5f + 20.0f / width, 0.002f) && near (slow - direct, 8.0f / width, 0.002f) && near (at().x - slow, 1.0f / width, 0.002f), "the blend's puck: under the pointer, a fifth with Shift, no jump afterwards");
    xy.mouseUp (held);
}

/** What a host hears: every gesture it is told of ends, and no value changes outside of one. */
struct Host : juce::AudioProcessorListener
{
    explicit Host (juce::AudioProcessor& proc) : p (proc) { p.addListener (this); }
    ~Host() override { p.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int i, float) override { if (open.count (i) == 0) ++loose; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int i) override { ++begun; if (! open.insert (i).second) ++bad; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int i) override { if (open.erase (i) == 0) ++bad; }
    bool clean() const { return begun > 0 && open.empty() && bad == 0 && loose == 0; }
    juce::String text() const { return " (" + juce::String (begun) + " begun, " + juce::String (open.size()) + " open, " + juce::String (loose) + " changes outside of one)"; }
    juce::AudioProcessor& p;
    std::set<int> open;
    int begun = 0, loose = 0, bad = 0;
};

/** What a host is asked for its items when a right-click opens a menu. */
struct Asked : juce::AudioProcessorEditorHostContext
{
    std::unique_ptr<juce::HostProvidedContextMenu> getContextMenuForParameter (const juce::AudioProcessorParameter* p) const override
    {
        names.add (p->getName (64));
        return {};
    }
    mutable juce::StringArray names;
};

/** Gestures end with the window too, each is one undo step with its name, and the wheel stays with the handle it turns. */
void gestureTests()
{
    std::cout << "Gestures\n";
    using st::testing::mouseEvent;
    using K = juce::ModifierKeys;
    StSampleProcessor p;
    p.getKit().waitUntilLoaded();
    std::unique_ptr<StSampleEditor> ed;
    auto open = [&]
    {
        ed.reset (dynamic_cast<StSampleEditor*> (p.createEditor()));
        ed->useExternalClock();
        ed->setSize (StSampleEditor::designWidth, StSampleEditor::designHeight);
        for (int i = 0; i < 60; ++i) ed->advanceFrame (1.0 / 60.0);
    };
    auto frame = [&] { ed->advanceFrame (1.0 / 60.0); };
    auto wave = [&]() -> WaveDisplay& { return ed->getPadView()->getWave(); };
    auto note = [&]() -> juce::Component& { for (auto* c : ed->getPadView()->getChildren()) if (auto* n = dynamic_cast<NotePill*> (c)) return *n; std::abort(); };
    auto& start = p.layerParam (0, 0, "start");
    auto& length = p.layerParam (0, 0, "length");
    auto plain = [] (juce::RangedAudioParameter& prm) { return prm.convertFrom0to1 (prm.getValue()); };
    auto endAt = [&] { const float s = plain (start) * 0.01f; return 100.0f * (s + (1.0f - s) * plain (length) * 0.01f); };
    /** A handle of the first lane, by what the pointer meets there. */
    auto handle = [&] (bool first)
    {
        const auto lane = wave().laneBounds (0);
        const float x0 = lane.getX() + 9.6f, w = lane.getWidth() - 20.0f;
        return juce::Point<float> (x0 + 0.01f * (first ? plain (start) : endAt()) * w, lane.getCentreY());
    };
    auto fresh = [&]
    {
        p.setPlain (start, 20.0f);
        p.setPlain (length, 75.0f);          // the end at 80 %
        p.setPadNote (0, 60);
        p.setPlain (p.padParam (0, "x"), 0.5f);
        p.setPlain (p.padParam (0, "y"), 0.5f);
        p.undoManager.takeValues();
        p.undoManager.clearUndoHistory();
        st::WheelTurn::endAny();
    };
    struct Place { juce::String name; std::function<juce::Component&()> c; std::function<juce::Point<float>()> at; juce::Point<float> by; };
    const Place places[] = { { "the note", [&]() -> juce::Component& { return note(); }, [] { return juce::Point<float> (20.0f, 10.0f); }, { 0.0f, -60.0f } },
                             { "the start", [&]() -> juce::Component& { return wave(); }, [&] { return handle (true); }, { 40.0f, 0.0f } },
                             { "the end", [&]() -> juce::Component& { return wave(); }, [&] { return handle (false); }, { -40.0f, 0.0f } },
                             { "the blend", [&]() -> juce::Component& { return ed->getPadView()->getXY(); }, [] { return juce::Point<float> (90.0f, 90.0f); }, { 30.0f, 20.0f } } };
    for (const auto& place : places)
        for (int way = 0; way < 3; ++way)
        {
            open();
            fresh();
            Host host (p);
            auto& c = place.c();
            const auto e = mouseEvent (c, place.at());
            const float end = endAt();
            c.mouseDown (e);
            for (int i = 1; i <= 40; ++i) c.mouseDrag (e.withNewPosition (e.position + place.by * ((float) i / 40.0f)));
            const bool held = ! host.open.empty();
            if (way == 0) c.mouseUp (e.withNewPosition (e.position + place.by));
            else if (way == 1) ed.reset();
            else { ed->selectPad (3); for (int i = 0; i < 60; ++i) frame(); ed->selectPad (0); }
            check (held && host.clean(), place.name + (way == 0 ? ", let go: " : way == 1 ? ", the window closes: " : ", another pad is chosen: ") + "every gesture ends" + host.text());
            if (way != 0) continue;
            if (place.name == "the start") check (std::abs (endAt() - end) < 0.011f, "the end stays where it is: " + juce::String (endAt(), 3));
            p.undoManager.takeValues();
            const auto name = p.undoManager.getUndoDescription();
            check (name.startsWith ("Pad 1"), place.name + ": the step is named \"" + name + "\"");
            p.undoManager.undo();
            check (std::abs (plain (start) - 20.0f) < 0.02f && std::abs (endAt() - 80.0f) < 0.02f && p.getPadNote (0) == 60 && ! p.undoManager.canUndo(), place.name + ": one undo step");
        }

    // round robin has no blend to move: the corner pad plays its layers instead
    {
        open();
        fresh();
        p.setPlain (p.padParam (0, "rr"), 1.0f);
        frame();
        p.undoManager.takeValues();
        p.undoManager.clearUndoHistory();
        Host host (p);
        auto& xy = ed->getPadView()->getXY();
        const auto e = mouseEvent (xy, { 30.0f, 30.0f });
        xy.mouseDown (e);
        for (int i = 1; i <= 20; ++i) xy.mouseDrag (e.withNewPosition (juce::Point<float> (30.0f + 5.0f * (float) i, 60.0f)));
        xy.mouseUp (e);
        xy.mouseDoubleClick (e);
        check (host.begun == 0 && host.loose == 0 && juce::approximatelyEqual (p.getPadValue (0, "x"), 0.5f) && juce::approximatelyEqual (p.getPadValue (0, "y"), 0.5f) && ! p.undoManager.canUndo(),
               "round robin: the corner pad leaves the blend as it is" + host.text());
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer none;
        p.setPlayConfigDetails (0, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        p.processBlock (buf, none);
        check (p.getEngine().getPlayhead (0, 0) >= 0.0f && p.getEngine().getPlayhead (0, 1) < 0.0f, "round robin: a click on a corner plays that layer");

        // switched over while the blend is held
        p.setPlain (p.padParam (0, "rr"), 0.0f);
        frame();
        xy.mouseDown (e);
        const bool held = ! host.open.empty();
        p.setPlain (p.padParam (0, "rr"), 1.0f);
        frame();
        check (held && host.open.empty(), "round robin: a drag of the blend ends when it is switched on");
        xy.mouseUp (e);
        p.setPlain (p.padParam (0, "rr"), 0.0f);
        frame();
    }

    // back to where it was at first, and typed: a step of its own, not part of the one before, and the other handle stays
    open();
    const double ms = 1000.0 * p.getKit().getLayer (0, 0).data->getLengthSeconds();
    auto type = [&] (const juce::String& text) { if (auto* field = st::testing::openField (wave())) { field->setText (text, false); field->onReturnKey(); st::pumpMessages (0.02); } };
    for (bool first : { true, false })
    {
        const juce::String what (first ? "the start" : "the end");
        auto at = [&] { return first ? plain (start) : endAt(); };
        auto other = [&] { return first ? endAt() : plain (start); };
        auto oneStep = [&] (const juce::String& how, float wanted)
        {
            check (std::abs (at() - wanted) < 0.02f && std::abs (other() - (first ? 80.0f : 20.0f)) < 0.02f, what + how + juce::String (at(), 2) + " %, the other one at " + juce::String (other(), 2));
            p.undoManager.takeValues();
            check (p.undoManager.getUndoDescription().startsWith ("Pad 1 A"), what + how + "the step is named \"" + p.undoManager.getUndoDescription() + "\"");
            p.undoManager.undo();
            check (p.getPadNote (0) == 65 && std::abs (plain (start) - 20.0f) < 0.02f && std::abs (plain (length) - 75.0f) < 0.02f, what + how + "an undo step of its own");
        };
        for (const auto& [mods, name] : { std::pair ((int) K::commandModifier, ", Cmd-click: "), std::pair ((int) K::altModifier, ", Alt-click: ") })
        {
            fresh();
            p.setPadNote (0, 65);
            st::testing::click (wave(), handle (first), mods);
            oneStep (name, first ? 0.0f : 100.0f);
        }
        const juce::String comma = juce::String (ms * 0.0005, 5).replaceCharacter ('.', ',') + " s";
        for (const auto& [text, wanted] : { std::pair (juce::String (ms * 0.4, 2), 40.0f), std::pair (juce::String (ms * 0.6, 2) + " ms", 60.0f), std::pair (comma, 50.0f), std::pair (juce::String ("35 %"), 35.0f),
                                            std::pair (juce::String (first ? "95%" : "3%"), first ? 79.0f : 20.8f) })    // (not past the other one, and 1 % of Length is the least)
        {
            fresh();
            p.setPadNote (0, 65);
            st::testing::doubleClick (wave(), handle (first));
            check (st::testing::openField (wave()) != nullptr && std::abs (plain (start) - 20.0f) < 0.02f && std::abs (endAt() - 80.0f) < 0.02f, what + ": a double-click opens a field and changes nothing");
            type (text);
            oneStep (", typed " + text + ": ", wanted);
        }
        // only looked at, emptied, or not a number: nothing
        for (const auto* text : { "", "soon" })
        {
            fresh();
            st::testing::doubleClick (wave(), handle (first));
            if (*text == 0) if (auto* field = st::testing::openField (wave())) { field->onReturnKey(); st::pumpMessages (0.02); st::testing::doubleClick (wave(), handle (first)); }
            type (text);
            p.undoManager.takeValues();
            check (std::abs (plain (start) - 20.0f) < 0.02f && std::abs (plain (length) - 75.0f) < 0.02f && ! p.undoManager.canUndo(), what + ": an untouched field, or \"" + text + "\" in it, changes nothing");
        }
    }

    // the blend moves two ways and has nothing to type: all three put it back to the middle. The note has its list on a click.
    for (const auto& [mods, name] : { std::pair (0, "double-click"), std::pair ((int) K::commandModifier, "Cmd-click"), std::pair ((int) K::altModifier, "Alt-click") })
    {
        fresh();
        p.setPlain (p.padParam (0, "x"), 0.2f);
        p.setPlain (p.padParam (0, "y"), 0.9f);
        p.undoManager.takeValues();
        p.undoManager.clearUndoHistory();
        auto& xy = ed->getPadView()->getXY();
        const juce::Point<float> at { 60.0f, 200.0f };
        if (mods == 0) st::testing::doubleClick (xy, at); else st::testing::click (xy, at, mods);
        check (std::abs (p.getPadValue (0, "x") - 0.5f) < 0.001f && std::abs (p.getPadValue (0, "y") - 0.5f) < 0.001f, juce::String ("the blend, ") + name + ": back in the middle");
        if (mods == 0) continue;
        p.undoManager.takeValues();
        p.undoManager.undo();
        check (std::abs (p.getPadValue (0, "x") - 0.2f) < 0.001f && std::abs (p.getPadValue (0, "y") - 0.9f) < 0.001f && ! p.undoManager.canUndo(), juce::String ("the blend, ") + name + ": one undo step");
        st::testing::click (note(), { 20.0f, 10.0f }, mods);
        check (p.getPadNote (0) == kFirstDefaultNote, juce::String ("the note, ") + name + ": back to the pad's own");
    }

    // right-clicks: a handle has the menu of its parameter, beside it there is the sample's. (Each window goes before its menu can come up.)
    const std::tuple<const char*, std::function<juce::Component&()>, std::function<juce::Point<float>()>, const char*> clicks[] = {
        { "the start", [&]() -> juce::Component& { return wave(); }, [&] { return handle (true); }, "Pad 1 A Start" },
        { "the end", [&]() -> juce::Component& { return wave(); }, [&] { return handle (false); }, "Pad 1 A Length" },
        { "between them", [&]() -> juce::Component& { return wave(); }, [&] { return (handle (true) + handle (false)) * 0.5f; }, "" },
        { "the note", [&]() -> juce::Component& { return note(); }, [] { return juce::Point<float> (20.0f, 10.0f); }, "Pad 1 Note" },
        { "the blend's puck", [&]() -> juce::Component& { return ed->getPadView()->getXY(); }, [&] { return ed->getPadView()->getXY().getLocalBounds().toFloat().getCentre(); }, "Pad 1 Blend X, Pad 1 Blend Y" },
        { "a corner of the blend", [&]() -> juce::Component& { return ed->getPadView()->getXY(); }, [] { return juce::Point<float> (50.0f, 50.0f); }, "" } };
    for (const auto& [name, where, place, wanted] : clicks)
    {
        fresh();
        open();
        Asked asked;
        Host host (p);
        ed->setHostContext (&asked);
        auto& c = where();
        const auto at = place();
        const auto now = juce::Time::getCurrentTime();
        for (int press : { 1, 2 })
        {
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at, K::rightButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, press, false);
            c.mouseDown (e);
            c.mouseUp (e);
            if (press == 2) c.mouseDoubleClick (e);
            else check (asked.names.joinIntoString (", ") == wanted, juce::String ("a right-click on ") + name + " asks the host for \"" + asked.names.joinIntoString (", ") + "\"");
        }
        check (host.begun == 0, juce::String ("a right-click on ") + name + " changes nothing");
        ed.reset();
        juce::PopupMenu::dismissAllActiveMenus();
        st::pumpMessages (0.02);
    }
    open();

    // The wheel as it comes from the system: after every event JUCE reports the resting mouse once more, and the handle has moved on.
    ed->setTopLeftPosition (-6000, -6000);
    ed->setVisible (true);
    ed->addToDesktop (juce::ComponentPeer::windowIsTemporary);
    auto turn = [&] (juce::Component& c, juce::Point<float> at, int notches, float by, int mods)
    {
        const juce::ScopedValueSetter<K> keys (K::currentModifiers, K (mods));
        const auto rest = ed->getLocalPoint (&c, at);
        for (int i = 0; i < notches; ++i)
        {
            const bool sideways = mods == K::shiftModifier;      // as a Mac does it
            ed->getPeer()->handleMouseWheel (juce::MouseInputSource::InputSourceType::mouse, rest.translated ((float) (i % 3) - 1.0f, 0.0f), juce::Time::currentTimeMillis(),
                                             { sideways ? by : 0.0f, sideways ? 0.0f : by, false, false, false });
            st::pumpMessages (0.002);
            frame();
        }
    };
    for (const auto& [mods, name] : { std::pair (0, ""), std::pair ((int) K::shiftModifier, " with Shift"), std::pair ((int) K::commandModifier, " with Cmd"), std::pair ((int) K::altModifier, " with Alt") })
        for (float by : { 0.25f, -0.25f })
            for (bool first : { true, false })
            {
                fresh();
                p.setPlain (start, first && by < 0.0f ? 40.0f : 20.0f);
                p.setPlain (length, first ? 75.0f : by > 0.0f ? 50.0f : 75.0f);
                p.undoManager.takeValues();
                p.undoManager.clearUndoHistory();
                Host host (p);
                const float from = plain (start), end = endAt();
                turn (wave(), handle (first), 60, by, mods);
                const float moved = (first ? plain (start) - from : endAt() - end) * (by > 0.0f ? 2.0f : -2.0f) * (mods == K::shiftModifier ? 4.0f : 1.0f), other = first ? endAt() - end : plain (start) - from;
                const juce::String what = juce::String (first ? "the start" : "the end") + name + (by > 0.0f ? ", up: " : ", down: ");
                check (std::abs (moved - 60.0f) < 0.2f && std::abs (other) < 0.02f && host.clean(), what + juce::String (moved, 1) + " of 60 notches, the other one by " + juce::String (other, 3) + host.text());
                p.undoManager.undo();
                check (std::abs (plain (start) - from) < 0.02f && std::abs (endAt() - end) < 0.02f && ! p.undoManager.canUndo(), what + "one undo step");
            }
    fresh();
    const auto onStart = handle (true), onEnd = handle (false);
    turn (wave(), onStart, 20, 0.25f, 0);
    turn (wave(), onEnd, 10, -0.25f, 0);
    check (std::abs (plain (start) - 30.0f) < 0.1f && std::abs (endAt() - 75.0f) < 0.1f, "on to the other handle: it turns at once (" + juce::String (plain (start), 2) + ", " + juce::String (endAt(), 2) + ")");
    turn (wave(), onStart, 10, 0.25f, 0);
    check (std::abs (plain (start) - 30.0f) < 0.1f, "where a handle stood before there is nothing to turn");
    fresh();
    turn (wave(), handle (true), 200, 0.25f, 0);
    {
        Host host (p);
        turn (wave(), handle (true), 3, 0.25f, 0);
        check (host.begun == 0, "and at its end the host hears nothing");
    }
    check (plain (start) < endAt() && std::abs (endAt() - 80.0f) < 0.3f, "the start ends at the end: " + juce::String (plain (start), 2) + ", " + juce::String (endAt(), 2));
    fresh();
    turn (note(), { 20.0f, 10.0f }, 12, 0.25f, 0);
    check (p.getPadNote (0) == 72, "the note: 12 notches are an octave");
    const float x = p.getPadValue (0, "x"), y = p.getPadValue (0, "y");
    turn (ed->getPadView()->getXY(), ed->getPadView()->getXY().getLocalBounds().toFloat().getCentre(), 60, 0.25f, 0);
    check (juce::exactlyEqual (x, p.getPadValue (0, "x")) && juce::exactlyEqual (y, p.getPadValue (0, "y")), "the blend has two directions, the wheel leaves it alone");

    // another size of the window, and the other kinds of wheels and trackpads
    ed->setScale (0.75f);
    frame();
    const std::tuple<const char*, int, juce::MouseWheelDetails> kinds[] = { { "a reversed wheel", 60, { 0.0f, -0.25f, true, false, false } }, { "a trackpad", 240, { 0.0f, 1.0f / 128.0f, false, true, false } },
                                                                            { "a wheel to the left", 60, { -0.25f, 0.0f, false, false, false } }, { "fingers that have left", 60, { 0.0f, 0.4f, false, true, true } } };
    for (const auto& [name, events, by] : kinds)
    {
        fresh();
        const auto rest = ed->getLocalPoint (&wave(), handle (true));
        for (int i = 0; i < events; ++i)
        {
            ed->getPeer()->handleMouseWheel (juce::MouseInputSource::InputSourceType::mouse, rest, juce::Time::currentTimeMillis(), by);
            st::pumpMessages (0.002);
            frame();
        }
        check (std::abs (plain (start) - (by.isInertial ? 20.0f : 50.0f)) < 0.1f && std::abs (endAt() - 80.0f) < 0.02f, juce::String (name) + ": the start goes to " + juce::String (plain (start), 2) + " %, the end stays");
    }
    ed->removeFromDesktop();
}

/** The handles by a hand on the mouse and the keyboard, in the window's own way and at its sizes. */
void typingTests()
{
    std::cout << "Typing on the waveform\n";
    using K = juce::ModifierKeys;
    StSampleProcessor p;
    p.getKit().waitUntilLoaded();
    auto& start = p.layerParam (0, 0, "start");
    auto& length = p.layerParam (0, 0, "length");
    auto plain = [] (juce::RangedAudioParameter& prm) { return prm.convertFrom0to1 (prm.getValue()); };
    auto endAt = [&] { const float s = plain (start); return s + (100.0f - s) * plain (length) * 0.01f; };
    auto time = juce::Time::currentTimeMillis() + 100000;
    for (float scale : { 1.0f, 0.75f })
    {
        st::testing::Window window (juce::roundToInt ((float) StSampleEditor::designWidth * scale), juce::roundToInt ((float) StSampleEditor::designHeight * scale));
        auto* ed = dynamic_cast<StSampleEditor*> (p.createEditor());
        window.addAndMakeVisible (ed);
        ed->useExternalClock();
        ed->setScale (scale);
        auto settle = [&] { st::pumpMessages (0.02); for (int i = 0; i < 30; ++i) ed->advanceFrame (1.0 / 60.0); };
        settle();
        auto& wave = ed->getPadView()->getWave();
        auto send = [&] (juce::Point<float> at, int mods, int later)
        {
            K::currentModifiers = K (mods);
            window.getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at, K (mods), 0.0f, 0.0f, time += later);
        };
        auto clicks = [&] (juce::Point<float> at, int n, int mods = 0) { for (int i = 0; i < n; ++i) { send (at, mods, i == 0 ? 1500 : 60); send (at, mods | K::leftButtonModifier, 20); send (at, mods, 20); } };
        auto handle = [&] (bool first)
        {
            const auto lane = wave.laneBounds (0);
            return window.getLocalPoint (&wave, juce::Point<float> (lane.getX() + 9.6f + 0.01f * (first ? plain (start) : endAt()) * (lane.getWidth() - 20.0f), lane.getCentreY()));
        };
        auto type = [&] (const juce::String& text, int last)
        {
            for (auto c = text.getCharPointer(); ! c.isEmpty(); ++c) window.getPeer()->handleKeyPress (juce::KeyPress ((int) *c, {}, *c));
            window.getPeer()->handleKeyPress (juce::KeyPress (last));
            settle();
        };
        auto fresh = [&] (float from, float share)
        {
            p.setPlain (start, from);
            p.setPlain (length, share);
            settle();
            p.undoManager.takeValues();
            p.undoManager.clearUndoHistory();
        };
        auto undone = [&] { p.undoManager.takeValues(); return p.undoManager.undo() && ! p.undoManager.canUndo(); };
        // in the middle and at either end of the lane
        for (const auto& [from, share] : { std::pair (20.0f, 75.0f), std::pair (0.0f, 100.0f), std::pair (97.0f, 50.0f) })
            for (bool first : { true, false })
            {
                fresh (from, share);
                const float end = endAt(), wanted = first ? 50.0f : juce::jmax (50.0f, from + 0.5f);
                const juce::String what = juce::String (first ? "the start" : "the end") + " of " + juce::String (from, 0) + " to " + juce::String (end, 1) + " % at " + juce::String (scale);
                clicks (handle (first), 2);
                auto* field = st::testing::openField (wave);
                check (field != nullptr && field->hasKeyboardFocus (true) && window.getLocalArea (&wave, wave.getLocalBounds()).contains (window.getLocalArea (field, field->getLocalBounds())), what + ": the field lies on the waveform and has the keys");
                type ("50%", juce::KeyPress::escapeKey);
                p.undoManager.takeValues();
                check (st::testing::openField (wave) == nullptr && std::abs (plain (start) - from) < 0.01f && std::abs (endAt() - end) < 0.01f && ! p.undoManager.canUndo(), what + ": Escape takes the field away and changes nothing");
                clicks (handle (first), 2);
                type ("50%", juce::KeyPress::returnKey);
                check (std::abs ((first ? plain (start) : endAt()) - wanted) < 0.02f && std::abs (first ? endAt() - end : plain (start) - from) < 0.02f && undone(), what + ": Return takes it over, as one undo step");
            }
        // two that stand close: quick clicks reset the one under them
        for (int mods : { (int) K::commandModifier, (int) K::altModifier })
        {
            fresh (20.0f, 1.0f);
            clicks (handle (false), 2, mods);
            check (std::abs (plain (start) - 20.0f) < 0.01f && endAt() > 99.9f && undone(), juce::String (mods == K::altModifier ? "Alt" : "Cmd") + "-click twice on the end close to the start: the end alone");
        }
        send ({ -1000.0f, -1000.0f }, 0, 500);          // the pointer doesn't stay for the next window
    }
}

int runTests()
{
    juce::ScopedJuceInitialiser_GUI gui;
    engineTests();
    processorTests();
    feelTests();
    gestureTests();
    typingTests();
    failures += runPictureTests();
    failures += runStateCompat();
    std::cout << (failures == 0 ? "\nAll tests passed\n" : "\n" + juce::String (failures) + " FAILED\n");
    return failures == 0 ? 0 : 1;
}

//==============================================================================
struct Snapshotter : juce::Timer
{
    struct Job { std::function<void()> setup; juce::String name; float scale = 1.0f; std::function<void (StSampleEditor&)> afterOpen; std::vector<int> hits {}; };
    StSampleProcessor& p;
    juce::File dir;
    std::vector<Job> jobs;
    size_t index = 0;
    int ticks = 0;
    bool opened = false;
    std::unique_ptr<juce::AudioProcessorEditor> ed;

    Snapshotter (StSampleProcessor& proc, juce::File d) : p (proc), dir (d) {}

    void timerCallback() override
    {
        if (ed == nullptr)
        {
            if (index >= jobs.size()) { stopTimer(); juce::JUCEApplicationBase::quit(); return; }
            if (jobs[index].setup) jobs[index].setup();
            p.getKit().waitUntilLoaded();
            ed.reset (p.createEditor());
            ed->setSize (juce::roundToInt ((float) StSampleEditor::designWidth * jobs[index].scale),
                         juce::roundToInt ((float) StSampleEditor::designHeight * jobs[index].scale));
            ticks = 0;
            opened = false;
        }

        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        for (int note : jobs[index].hits)
            if (ticks == 38) midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 120), 0);
        p.processBlock (buf, midi);

        if (! opened && ticks > 6 && jobs[index].afterOpen)
        {
            if (auto* e = dynamic_cast<StSampleEditor*> (ed.get())) jobs[index].afterOpen (*e);
            opened = true;
        }

        if (++ticks > 46)
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
            auto file = dir.getChildFile (jobs[index].name + ".png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (img, out);
            std::cout << "wrote " << file.getFullPathName() << "\n";
            ed.reset();
            ++index;
        }
    }
};

juce::File snapshotDir;

/** Renders a looping clip's frames (1560 x 1036 at 46.875 fps = 1024 samples per frame at 48 kHz): a groove on the
    Layer Lab kit, the XY puck circling, the selection moving from the kick to the snare halfway. */
int renderVideo (const juce::File& dir, int frames)
{
    juce::ScopedJuceInitialiser_GUI gui;
    dir.createDirectory();
    StSampleProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 1024);
    p.prepareToPlay (48000.0, 1024);
    for (int i = 0; i < (int) p.presets.getPresets().size(); ++i)
        if (p.presets.getPresets()[(size_t) i].name == "Layer Lab") p.presets.loadPreset (i);
    p.getKit().waitUntilLoaded();
    p.uiState.setProperty ("selectedPad", 0, nullptr);

    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* editor = dynamic_cast<StSampleEditor*> (ed.get());
    editor->useExternalClock();
    ed->setSize (StSampleEditor::designWidth, StSampleEditor::designHeight);

    // 16ths at 100 BPM; pattern per step: kick, snare, closed hat, open hat, clap
    const int step = 7200;
    const char* kick  = "x.....x...x.....x.....x..x......";
    const char* snare = "....x.......x.......x.......x..x";
    const char* hat   = "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.";
    const char* open  = "..............x...............x.";
    const double dt = 1024.0 / 48000.0;
    juce::AudioBuffer<float> buf (2, 1024);
    for (int f = 0; f < frames; ++f)
    {
        const juce::int64 t0 = (juce::int64) f * 1024;
        juce::MidiBuffer midi;
        for (juce::int64 s = ((t0 + step - 1) / step) * step; s < t0 + 1024; s += step)
        {
            const int i = (int) ((s / step) % 32);
            const int off = (int) (s - t0);
            auto hit = [&] (int note, int vel) { midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) vel), off); };
            if (kick[i] == 'x') hit (36, 120);
            if (snare[i] == 'x') hit (38, i == 31 ? 70 : 115);
            if (hat[i] == 'x' && open[i] != 'x') hit (42, i % 4 == 0 ? 100 : 70);
            if (open[i] == 'x') hit (46, 95);
        }

        const int pad = f < frames / 2 ? 0 : 2;
        if (f == frames / 2) editor->selectPad (2);
        const double ph = juce::MathConstants<double>::twoPi * (double) f / (double) (frames / 2);
        p.setPlain (p.padParam (pad, "x"), (float) (0.5 + 0.32 * std::cos (ph + (pad == 0 ? 2.4 : 0.6))), false);
        p.setPlain (p.padParam (pad, "y"), (float) (0.5 + 0.30 * std::sin (ph + (pad == 0 ? 2.4 : 0.6))), false);

        p.processBlock (buf, midi);
        editor->advanceFrame (dt);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f);
        auto file = dir.getChildFile (juce::String (f).paddedLeft ('0', 4) + ".png");
        juce::FileOutputStream out (file);
        out.setPosition (0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream (img, out);
    }
    std::cout << "wrote " << frames << " frames to " << dir.getFullPathName() << "\n";
    return 0;
}

struct SnapshotApp : juce::JUCEApplicationBase
{
    std::unique_ptr<StSampleProcessor> proc;
    std::unique_ptr<Snapshotter> snap;

    const juce::String getApplicationName() override { return "StSampleSnapshots"; }
    const juce::String getApplicationVersion() override { return "1"; }
    bool moreThanOneInstanceAllowed() override { return true; }
    void anotherInstanceStarted (const juce::String&) override {}
    void suspended() override {}
    void resumed() override {}
    void systemRequestedQuit() override { quit(); }
    void unhandledException (const std::exception*, const juce::String&, int) override {}
    void shutdown() override { snap.reset(); proc.reset(); }

    int presetIndex (const juce::String& name) const
    {
        for (int i = 0; i < (int) proc->presets.getPresets().size(); ++i)
            if (proc->presets.getPresets()[(size_t) i].name == name) return i;
        return 0;
    }

    void initialise (const juce::String&) override
    {
        proc = std::make_unique<StSampleProcessor>();
        auto& p = *proc;
        p.setPlayConfigDetails (0, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        snapshotDir.createDirectory();

        snap = std::make_unique<Snapshotter> (p, snapshotDir);
        snap->jobs.push_back ({ [&p] { p.uiState.setProperty ("selectedPad", 0, nullptr); }, "01_st_kit_kick", 1.0f, {}, { 36 } });
        snap->jobs.push_back ({ [&p] { p.uiState.setProperty ("selectedPad", 2, nullptr); }, "02_snare_playing", 1.0f, {}, { 38, 42 } });
        snap->jobs.push_back ({ [&p, this]
        {
            p.presets.loadPreset (presetIndex ("Layer Lab"));
            p.uiState.setProperty ("selectedPad", 0, nullptr);
        }, "03_layer_lab", 1.0f, {}, { 36 } });
        snap->jobs.push_back ({ [&p]
        {
            p.uiState.setProperty ("selectedPad", 2, nullptr);
            auto& l = p.layerParam (2, 2, "length");
            l.setValueNotifyingHost (l.convertTo0to1 (35.0f));
            auto& s = p.layerParam (2, 0, "start");
            s.setValueNotifyingHost (s.convertTo0to1 (6.0f));
            p.padParam (2, "solo").setValueNotifyingHost (1.0f);
        }, "04_snare_trimmed_solo", 1.0f, {}, { 38 } });
        snap->jobs.push_back ({ [&p]
        {
            p.padParam (2, "solo").setValueNotifyingHost (0.0f);
            p.presets.loadPreset (1);
            p.getKit().waitUntilLoaded();
            const auto wav = writeTestWav ("Room Kick 03", 44100.0, 30000, 70.0f, 2);
            p.getKit().setLayerSource (0, 3, wav.getFullPathName());
            p.getKit().setLayerSource (0, 2, "/Volumes/Samples/Kicks/Missing Kick.wav");
            p.uiState.setProperty ("selectedPad", 0, nullptr);
        }, "05_user_files_missing" });
        snap->jobs.push_back ({ [&p] { p.presets.loadPreset (0); p.uiState.setProperty ("selectedPad", 0, nullptr); }, "06_init_empty" });
        snap->jobs.push_back ({ [&p, this] { p.presets.loadPreset (presetIndex ("ST Kit")); p.uiState.setProperty ("selectedPad", 10, nullptr); }, "07_small_scale", 0.75f });
        snap->jobs.push_back ({ [&p] { p.uiState.setProperty ("selectedPad", 6, nullptr); }, "08_learning", 1.0f,
                                [&p] (StSampleEditor&) { p.setLearnPad (6); } });
        snap->jobs.push_back ({ [&p] { p.setLearnPad (-1); p.uiState.setProperty ("selectedPad", 0, nullptr); p.setPlain (p.layerParam (0, 0, "start"), 20.0f); }, "09_typing_start", 1.0f,
                                [] (StSampleEditor& e)
                                {
                                    auto& wave = e.getPadView()->getWave();
                                    const auto lane = wave.laneBounds (0);
                                    st::testing::doubleClick (wave, { lane.getX() + 9.6f + 0.2f * (lane.getWidth() - 20.0f), lane.getCentreY() });
                                } });
        snap->jobs.push_back ({ [&p, this]
        {
            p.presets.loadPreset (presetIndex ("Layer Lab"));
            p.setPlain (p.padParam (2, "rr"), 1.0f);
            p.uiState.setProperty ("selectedPad", 2, nullptr);
        }, "10_round_robin", 1.0f, {}, { 38 } });
        snap->jobs.push_back ({ [&p] { p.getKit().setPadName (2, "Snare with a Very Long Name 01"); p.getKit().clearLayer (2, 2); }, "11_round_robin_long_name", 1.0f,
                                [&p] (StSampleEditor&) { p.setLearnPad (2); } });
        snap->startTimerHz (60);
    }
};

juce::JUCEApplicationBase* createSnapshotApp() { return new SnapshotApp(); }
} // namespace

int runUseCaseVideos (int argc, char** argv);   // UseCases.cpp

int main (int argc, char** argv)
{
    juce::StringArray args (argv + 1, argc - 1);
    if (args.contains ("--load"))
    {
        // processor time while it plays, as a DAW's meter shows it (options: st_load.h). The tool's chords become short hits on
        // kick, snare and closed hat of the built-in kit, so that pads and keys flash and playheads run in the selected pad's lanes.
        struct Groove : StSampleProcessor
        {
            void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& chords) override
            {
                static constexpr int drums[] = { 36, 38, 42 };
                if (blend)      // the host moves the first pad's blend in circles
                {
                    angle += juce::MathConstants<float>::twoPi * 0.25f * (float) audio.getNumSamples() / (float) getSampleRate();
                    padParam (0, "x").setValueNotifyingHost (0.5f + 0.35f * std::cos (angle));
                    padParam (0, "y").setValueNotifyingHost (0.5f + 0.35f * std::sin (angle));
                }
                hits.clear();
                if (held > 0 && --held == 0)
                    for (int note : drums) hits.addEvent (juce::MidiMessage::noteOff (1, note), 0);
                int next = 0;
                for (const auto m : chords)
                {
                    if (! m.getMessage().isNoteOn()) continue;
                    hits.addEvent (juce::MidiMessage::noteOn (1, drums[next++ % 3], m.getMessage().getVelocity()), m.samplePosition);
                    held = 6;       // blocks: 60 ms
                }
                StSampleProcessor::processBlock (audio, hits);
            }
            using StSampleProcessor::processBlock;
            juce::MidiBuffer hits;
            int held = 0;
            float angle = 0.0f;
            std::atomic<bool> blend { false };
        };
        juce::ScopedJuceInitialiser_GUI gui;
        Groove p;
        p.getKit().waitUntilLoaded();
        auto select = [&p] (const char* kit, int pad)
        {
            for (int i = 0; i < (int) p.presets.getPresets().size(); ++i)
                if (p.presets.getPresets()[(size_t) i].name == kit) p.presets.loadPreset (i);
            p.getKit().waitUntilLoaded();
            p.uiState.setProperty ("selectedPad", pad, nullptr);
        };
        return st::runLoadTool (p, args, { { "layers", [select] { select ("Layer Lab", 0); } }, { "blend", [&p] { p.blend = true; } } });
    }
    if (args.contains ("--pictures"))
    {
        juce::ScopedJuceInitialiser_GUI gui;
        return runPictureTests() == 0 ? 0 : 1;
    }
    if (args.contains ("--state-compat"))
    {
        juce::ScopedJuceInitialiser_GUI gui;
        return runStateCompat() == 0 ? 0 : 1;
    }
    if (args.contains ("--usecases"))
        return runUseCaseVideos (argc, argv);
    if (args.contains ("--video"))
        return renderVideo (juce::File (args[args.indexOf ("--video") + 1]), 367);
    if (args.contains ("--snapshot"))
    {
        snapshotDir = juce::File (args[args.indexOf ("--snapshot") + 1]);
        juce::JUCEApplicationBase::createInstance = &createSnapshotApp;
        return st::runTestApp (argc, argv);
    }
    return runTests();
}
