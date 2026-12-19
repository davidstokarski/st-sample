// What the state fixtures' writer (fixtures/capture, built with the OLD plug-in) and their test (StateCompat.cpp, built
// with the current one) must do in exactly the same way: the user's sample files, the MIDI pattern, reading a kit.
#pragma once
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <st_shell/testing/st_test_app.h>

namespace compat
{
using namespace stsample;

//==============================================================================
// User files. Sessions store absolute paths, so the saved states expect them here; the files are written when needed.
inline const juce::String neutralFolder = "/tmp/st-sample-compat";

/** Where the files really are: the neutral folder, or (Windows, which has no such path) a temporary one. */
inline juce::File sampleFolder()
{
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("st-sample-compat");
   #else
    return juce::File (neutralFolder);
   #endif
}

/** A path as the fixtures write it → as it is on this computer, and back. The same string except on Windows. */
inline juce::String toLocalPath (const juce::String& s)
{
   #if JUCE_WINDOWS
    if (s == neutralFolder) return sampleFolder().getFullPathName();
    if (s.startsWith (neutralFolder + "/"))
        return sampleFolder().getChildFile (s.substring (neutralFolder.length() + 1)).getFullPathName();
   #endif
    return s;
}
inline juce::String toNeutralPath (const juce::String& s)
{
   #if JUCE_WINDOWS
    const auto dir = sampleFolder().getFullPathName();
    if (s.startsWith (dir)) return neutralFolder + s.substring (dir.length()).replaceCharacter ('\\', '/');
   #endif
    return s;
}

inline juce::String utf8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

struct UserFile { juce::String name; double rate; int channels, frames, bits; };
inline std::vector<UserFile> userFiles()
{
    return { { "Room Kick 03.wav", 44100.0, 2, 15000, 24 },
             { "Old Tape Hat.aiff", 22050.0, 1, 4000, 16 },
             { utf8 ("Sn\xc3\xa4re & Rim #2.flac"), 96000.0, 2, 20000, 24 } };
}
inline juce::String userFile (int i) { return neutralFolder + "/" + userFiles()[(size_t) i].name; }
/** Never written: a sample the user has moved or deleted. */
inline const juce::String missingFile = neutralFolder + "/Moved away/Lost Clap.wav";

/** Writes the user files (decaying noise and a saw from integer arithmetic, so the same numbers on every computer).
    Leaves a file alone when it is already right: another run may be reading it. */
inline bool writeUserFiles()
{
    const auto dir = sampleFolder();
    if (! dir.createDirectory()) return false;
    int index = 0;
    for (auto& u : userFiles())
    {
        juce::AudioBuffer<float> b (u.channels, u.frames);
        juce::uint32 noise = 12345u + (juce::uint32) (++index) * 977u;
        for (int i = 0; i < u.frames; ++i)
            for (int c = 0; c < u.channels; ++c)
            {
                noise = noise * 1664525u + 1013904223u;
                const int saw = ((i * (3 + index * 2 + c)) % 512) * 64 - 16384;
                const int hiss = (int) (noise >> 18) - 8192;
                const auto v = (juce::int64) (saw + hiss) * (u.frames - i) / u.frames;   // within 16 bits
                b.setSample (c, i, (float) v / 32768.0f);
            }

        const auto name = juce::File::createFileWithoutCheckingPath (dir.getFullPathName() + juce::File::getSeparatorString() + u.name);
        std::unique_ptr<juce::AudioFormat> format;
        if (u.name.endsWith (".wav")) format = std::make_unique<juce::WavAudioFormat>();
        else if (u.name.endsWith (".aiff")) format = std::make_unique<juce::AiffAudioFormat>();
        else format = std::make_unique<juce::FlacAudioFormat>();

        juce::MemoryBlock bytes;
        {
            std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::MemoryOutputStream> (bytes, false);
            auto writer = format->createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (u.rate)
                                                           .withNumChannels (u.channels).withBitsPerSample (u.bits));
            if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (b, 0, u.frames)) return false;
        }
        juce::MemoryBlock existing;
        if (name.loadFileAsData (existing) && existing == bytes) continue;
        juce::TemporaryFile temp (name);
        if (! temp.getFile().replaceWithData (bytes.getData(), bytes.getSize()) || ! temp.overwriteTargetFileWithTemporary()) return false;
    }
    return ! juce::File (toLocalPath (missingFile)).exists();
}

//==============================================================================
// The MIDI pattern: 2 s (at 48 kHz), 120 hits with a note-off each, on the 16 default notes, the 16 notes of the
// "dense" states and the other notes used in the fixtures. Positions are in samples, whatever the rate and block size.
constexpr int kPatternLength = 96000;
constexpr int kDenseFirstNote = 60;

inline std::vector<std::pair<int, juce::MidiMessage>> midiPattern()
{
    std::vector<int> notes;
    for (int n = 0; n < 16; ++n) notes.push_back (36 + n);
    for (int n = 0; n < 16; ++n) notes.push_back (kDenseFirstNote + n);
    for (int n : { 24, 27, 84, 86, 20, 100, 0, 127 }) notes.push_back (n);

    std::vector<std::pair<int, juce::MidiMessage>> events;
    for (int step = 0; step < 120; ++step)
    {
        const int note = notes[(size_t) ((step * 13) % (int) notes.size())];
        const int at = step * 640 + (step * 31) % 97;
        events.push_back ({ at, juce::MidiMessage::noteOn (1, note, (juce::uint8) (1 + (step * 53) % 127)) });
        events.push_back ({ at + 500 + (step * 97) % 3000, juce::MidiMessage::noteOff (1, note) });
    }
    std::stable_sort (events.begin(), events.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    return events;
}

struct RenderSpec { juce::String name, state; double rate; int block, channels; };
inline std::vector<RenderSpec> renderSpecs()
{
    std::vector<RenderSpec> r;
    for (auto* s : { "default", "init", "layer_lab", "boom", "dense_audible", "solo", "edited", "ab_a", "ab_b", "preset" })
        r.push_back ({ s, s, 48000.0, 512, 2 });
    r.push_back ({ "dense_audible_44k", "dense_audible", 44100.0, 333, 2 });
    r.push_back ({ "dense_audible_96k", "dense_audible", 96000.0, 64, 2 });
    r.push_back ({ "dense_audible_mono", "dense_audible", 48000.0, 512, 1 });
    r.push_back ({ "edited_44k", "edited", 44100.0, 333, 2 });
    return r;
}

/** Plays the pattern through a processor that is ready to play. */
inline juce::AudioBuffer<float> playPattern (StSampleProcessor& p, int block, int channels, std::function<void()> betweenBlocks = {})
{
    const auto events = midiPattern();
    juce::AudioBuffer<float> out (channels, kPatternLength), buf (channels, block);
    size_t next = 0;
    for (int pos = 0; pos < kPatternLength; pos += block)
    {
        juce::MidiBuffer midi;
        for (; next < events.size() && events[next].first < pos + block; ++next)
            midi.addEvent (events[next].second, events[next].first - pos);
        p.processBlock (buf, midi);
        for (int c = 0; c < channels; ++c)
            out.copyFrom (c, pos, buf, c, 0, juce::jmin (block, kPatternLength - pos));
        if (betweenBlocks) betweenBlocks();
    }
    return out;
}

// What is kept of a render: hash, peak and RMS of every 1024 samples, and the raw floats of 8 stretches.
constexpr int kSegment = 1024, kNumSegments = kPatternLength / kSegment;
constexpr int kWindowLength = 256, kNumWindows = 8;
inline int windowStart (int w) { return 700 + w * 9600; }

inline juce::uint32 hashOf (const float* d, int n)
{
    juce::uint32 h = 2166136261u;
    for (int i = 0; i < n; ++i)
    {
        juce::uint32 bits;
        const float v = d[i] == 0.0f ? 0.0f : d[i];   // -0 is 0
        std::memcpy (&bits, &v, 4);
        for (int k = 0; k < 4; ++k) { h ^= (bits >> (8 * k)) & 255u; h *= 16777619u; }
    }
    return h;
}

//==============================================================================
/** Loads a saved state like a host does and waits for the samples and the plug-in's own follow-up. */
inline bool loadState (StSampleProcessor& p, const juce::MemoryBlock& state)
{
    p.setStateInformation (state.getData(), (int) state.getSize());
    const bool loaded = p.getKit().waitUntilLoaded();
    st::pumpMessages (0.01);
    return loaded && p.getKit().waitUntilLoaded();
}

/** Opens the editor, lets it run for a while (frames, timers, painting), does something with it and closes it. */
inline void withEditor (StSampleProcessor& p, std::function<void (StSampleEditor&)> use = {})
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* e = dynamic_cast<StSampleEditor*> (ed.get());
    if (e == nullptr) { std::cout << "no editor\n"; return; }
    e->useExternalClock();
    auto run = [&]
    {
        for (int i = 0; i < 12; ++i) { e->advanceFrame (1.0 / 60.0); st::pumpMessages (0.005); }
        juce::ignoreUnused (e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f));
    };
    run();
    if (use) { use (*e); run(); }
}

inline std::unique_ptr<juce::XmlElement> stateXml (const juce::MemoryBlock& state)
{
    return juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
}

/** Everything about the kit and the UI state after loading: the KIT tree itself, what the pads show, every decoded layer. */
inline void describe (StSampleProcessor& p, juce::XmlElement& into)
{
    auto& kit = p.getKit();
    into.setAttribute ("preset", p.presets.getCurrentName());
    into.setAttribute ("modified", p.presets.isModified() ? 1 : 0);
    into.setAttribute ("canUndo", p.undoManager.canUndo() ? 1 : 0);

    if (auto tree = p.apvts.state.getChildWithName (Kit::kitType); tree.isValid())
        into.addChildElement (tree.createXml().release());
    auto* pads = into.createNewChildElement ("PADS");
    for (int pad = 0; pad < kNumPads; ++pad)
    {
        auto* e = pads->createNewChildElement ("PAD");
        e->setAttribute ("i", pad);
        e->setAttribute ("shownName", kit.getPadName (pad));
        e->setAttribute ("customName", kit.hasCustomName (pad) ? 1 : 0);
        e->setAttribute ("note", p.getPadNote (pad));
        e->setAttribute ("engineMask", (int) p.getEngine().getLoadedMask (pad));
        for (int l = 0; l < kNumLayers; ++l)
        {
            const auto& L = kit.getLayer (pad, l);
            if (L.source.isEmpty() && L.status == Kit::Status::empty && L.data == nullptr) continue;
            static const char* const status[] = { "empty", "loading", "ready", "missing" };
            auto* le = e->createNewChildElement ("LAYER");
            le->setAttribute ("i", l);
            le->setAttribute ("source", toNeutralPath (L.source));
            le->setAttribute ("name", L.name);
            le->setAttribute ("status", status[(int) L.status]);
            if (L.error.isNotEmpty()) le->setAttribute ("error", L.error);
            if (L.data != nullptr)
            {
                le->setAttribute ("frames", L.data->numFrames);
                le->setAttribute ("rate", L.data->sampleRate);
                le->setAttribute ("channels", L.data->getNumChannels());
                le->setAttribute ("peak", juce::String (L.data->peak, 4));
            }
        }
    }
    if (auto ui = p.uiState.createXml()) into.addChildElement (ui.release());
}

/** A parameter value with enough digits to give back the same float. */
inline juce::String floatText (float v)
{
    char s[40];
    std::snprintf (s, sizeof (s), "%.9g", (double) v);
    return s;
}
inline juce::String csvCell (const juce::String& s)
{
    return s.containsAnyOf (",\"\n") ? "\"" + s.replace ("\"", "\"\"") + "\"" : s;
}

/** One row per parameter: everything a host or a saved session relies on, in the plug-in's order. */
inline juce::StringArray parameterColumns()
{
    return { "index", "id", "version", "name", "group", "unit", "min", "max", "step", "skew", "symmetric", "default", "steps", "discrete",
             "boolean", "automatable", "meta", "choices", "text_0", "text_25", "text_50", "text_75", "text_100", "text_default", "typed_25", "typed_default" };
}
inline std::vector<juce::StringArray> parameterRows (StSampleProcessor& p)
{
    std::vector<juce::StringArray> rows;
    for (auto* base : p.getParameters())
    {
        auto* q = dynamic_cast<juce::RangedAudioParameter*> (base);
        if (q == nullptr) { rows.push_back ({ juce::String (base->getParameterIndex()), "not a ranged parameter" }); continue; }
        juce::StringArray groups;
        for (auto* g : p.getParameterTree().getGroupsForParameter (q)) groups.add (g->getID() + "=" + g->getName());
        const auto& r = q->getNormalisableRange();
        juce::StringArray row { juce::String (q->getParameterIndex()), q->paramID, juce::String (q->getVersionHint()), q->getName (200), groups.joinIntoString ("/"),
                                q->getLabel(), floatText (r.start), floatText (r.end), floatText (r.interval), floatText (r.skew), juce::String ((int) r.symmetricSkew),
                                floatText (q->convertFrom0to1 (q->getDefaultValue())), juce::String (q->getNumSteps()), juce::String ((int) q->isDiscrete()),
                                juce::String ((int) q->isBoolean()), juce::String ((int) q->isAutomatable()), juce::String ((int) q->isMetaParameter()) };
        auto* choice = dynamic_cast<juce::AudioParameterChoice*> (q);
        row.add (choice != nullptr ? choice->choices.joinIntoString ("|") : juce::String());
        for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f, q->getDefaultValue() }) row.add (q->getText (v, 100));
        for (float v : { 0.25f, q->getDefaultValue() }) row.add (floatText (q->convertFrom0to1 (q->getValueForText (q->getText (v, 100)))));
        rows.push_back (row);
    }
    return rows;
}
} // namespace compat
