// Sessions and presets saved by the released ST Sample must open unchanged: loads what version 0.1.1 saved
// (tests/fixtures, see the README there) and compares the parameter list, every value, the kit, the editor's state
// and the sound; saves again; opens the editor, which must not change anything.
//   StSamplePluginTests --state-compat   (also part of the normal run)
#include "StateCompatShared.h"
#include "StateFixtures.h"

using namespace compat;

int runStateCompat();

namespace
{
// Values: a millionth of the parameter's range, far below any step.
constexpr double kValueTolerance = 1.0e-6;
// Sound, absolute (full scale = 1). The references come from an arm64 Mac build; the same arithmetic gives the same bits.
// Other CPUs round differently, and the built-in sounds are synthesised, so there it is a little wider (README).
#if JUCE_MAC && JUCE_ARM && ! JUCE_DEBUG
constexpr double kSoundTolerance = 1.0e-6;
#else
constexpr double kSoundTolerance = 1.0e-3;
#endif

int failed = 0, comparisons = 0;

/** Many comparisons of one kind, reported as one line with the first few differences. */
struct Tally
{
    juce::String what, info;
    int count = 0, bad = 0;
    double worst = 0.0;
    juce::StringArray examples;

    explicit Tally (const juce::String& w) : what (w) {}
    ~Tally()
    {
        const bool ok = bad == 0 && count > 0;
        if (! ok) ++failed;
        comparisons += count;
        std::cout << (ok ? "  ok   " : "  FAIL ") << what << " (" << count << " compared" << (info.isEmpty() ? "" : ", ") << info << ")\n";
        if (bad > 0) std::cout << "         " << bad << " differ:\n";
        for (auto& e : examples) std::cout << "         " << e << "\n";
    }
    void add (bool ok, const juce::String& example)
    {
        ++count;
        if (! ok) { ++bad; if (examples.size() < 8) examples.add (example); }
    }
    void same (const juce::String& got, const juce::String& was, const juce::String& name)
    {
        add (got == was, name + " = \"" + got + "\", was \"" + was + "\"");
    }
    void isNear (double got, double was, double tolerance, const juce::String& name)
    {
        const double d = std::abs (got - was);
        worst = juce::jmax (worst, d);
        add (d <= tolerance, name + " = " + juce::String (got, 9) + ", was " + juce::String (was, 9));   // NaN fails
    }
};

//==============================================================================
/** A fixture file (embedded, so the tool runs anywhere), unpacked if it ends in .gz. */
juce::MemoryBlock fixture (const juce::String& fileName)
{
    juce::MemoryBlock mb;
    for (int i = 0; i < StateFixtures::namedResourceListSize; ++i)
    {
        if (fileName != StateFixtures::originalFilenames[i]) continue;
        int size = 0;
        const char* data = StateFixtures::getNamedResource (StateFixtures::namedResourceList[i], size);
        if (! fileName.endsWith (".gz")) return { data, (size_t) size };
        juce::MemoryInputStream in (data, (size_t) size, false);
        juce::GZIPDecompressorInputStream z (&in, false, juce::GZIPDecompressorInputStream::gzipFormat);
        z.readIntoMemoryBlock (mb);
    }
    if (mb.isEmpty()) { ++failed; std::cout << "  FAIL fixture " << fileName << " is missing\n"; }
    return mb;
}

juce::StringArray csvRow (const juce::String& line)
{
    juce::StringArray cells;
    juce::String cell;
    bool quoted = false;
    for (auto t = line.getCharPointer(); ! t.isEmpty();)
    {
        const auto c = t.getAndAdvance();
        if (c == '"' && quoted && *t == '"') { cell << '"'; ++t; }
        else if (c == '"') quoted = ! quoted;
        else if (c == ',' && ! quoted) { cells.add (cell); cell.clear(); }
        else cell << juce::String::charToString (c);
    }
    cells.add (cell);
    return cells;
}
std::vector<juce::StringArray> csv (const juce::String& fileName)
{
    std::vector<juce::StringArray> rows;
    for (auto& line : juce::StringArray::fromLines (fixture (fileName).toString()))
        if (line.isNotEmpty()) rows.push_back (csvRow (line));
    return rows;
}

void mapPaths (juce::XmlElement& e, juce::String (*map) (const juce::String&))
{
    for (int i = 0; i < e.getNumAttributes(); ++i)
        if (const auto v = e.getAttributeValue (i); map (v) != v) e.setAttribute (e.getAttributeName (i), map (v));
    for (auto* c : e.getChildIterator()) mapPaths (*c, map);
}

struct Released
{
    std::vector<juce::StringArray> params = csv ("params.csv"), values = csv ("values.csv"), segments = csv ("renders.csv.gz");
    std::unique_ptr<juce::XmlElement> states = juce::parseXML (fixture ("states.xml").toString());
    juce::MemoryBlock sound = fixture ("renders.f32.gz");
    juce::StringArray names;                                        // of the saved states
    std::map<juce::String, std::unique_ptr<juce::XmlElement>> saved; // as XML
    std::map<juce::String, juce::MemoryBlock> blobs;                 // as a host hands them over

    Released()
    {
        if (values.empty() || params.empty() || states == nullptr) return;
        names = values[0];
        names.remove (0);
        for (auto& n : names)
        {
            blobs[n] = fixture (n + ".state.gz");
            saved[n] = stateXml (blobs[n]);
            if (saved[n] == nullptr) { ++failed; std::cout << "  FAIL " << n << " is not a saved state\n"; continue; }
            if (toLocalPath (neutralFolder) == neutralFolder) continue;   // the untouched bytes
            juce::XmlElement local (*saved[n]);
            mapPaths (local, toLocalPath);
            blobs[n].reset();
            juce::AudioProcessor::copyXmlToBinary (local, blobs[n]);
        }
    }
    const juce::XmlElement* state (const juce::String& name) const { return states->getChildByAttribute ("name", name); }
};

/** Compares two XML trees: names, number and order of elements, every attribute. Numbers that may round get a tolerance. */
void compareXml (Tally& t, const juce::XmlElement* got, const juce::XmlElement* was, const juce::String& path, double valueTolerance = kValueTolerance)
{
    if (got == nullptr || was == nullptr) { t.add (got == was, path + (got == nullptr ? " is missing" : " is new")); return; }
    t.same (got->getTagName(), was->getTagName(), path);
    auto here = path + "/" + was->getTagName();
    for (auto* key : { "i", "id" }) if (was->hasAttribute (key)) here << "[" << was->getStringAttribute (key) << "]";

    for (int i = 0; i < was->getNumAttributes(); ++i)
    {
        const auto& name = was->getAttributeName (i);
        const auto a = got->getStringAttribute (name), b = was->getAttributeValue (i);
        const auto label = here + " " + name;
        if (! got->hasAttribute (name)) t.add (false, label + " is missing");
        else if (a == b) t.add (true, {});
        else if (name == "value") t.isNear (a.getDoubleValue(), b.getDoubleValue(), valueTolerance * 200.0, label);   // checked per range elsewhere
        else if (name == "scale") t.isNear (a.getDoubleValue(), b.getDoubleValue(), 1.0e-6, label);
        else if (name == "peak") t.isNear (a.getDoubleValue(), b.getDoubleValue(), 2.0e-4, label);                    // 4 decimals
        else t.same (a, b, label);
    }
    for (int i = 0; i < got->getNumAttributes(); ++i)
        if (! was->hasAttribute (got->getAttributeName (i))) t.add (false, here + " has a new attribute " + got->getAttributeName (i));

    t.add (got->getNumChildElements() == was->getNumChildElements(), here + " has " + juce::String (got->getNumChildElements())
                                                                       + " children, was " + juce::String (was->getNumChildElements()));
    for (int i = 0; i < juce::jmin (got->getNumChildElements(), was->getNumChildElements()); ++i)
        compareXml (t, got->getChildElement (i), was->getChildElement (i), here, valueTolerance);
}

/** What came after the release: parameters behind all of its own, with a later version hint (for the order in Logic). An old
    session knows nothing of them, so they must be at their defaults, and are left out of what is compared. */
bool isNewer (const Released& r, const juce::String& paramID)
{
    for (size_t i = 1; i < r.params.size(); ++i)
        if (r.params[i][1] == paramID) return false;
    return true;
}
void dropNewer (Tally& t, const Released& r, StSampleProcessor& p, juce::XmlElement& state)
{
    for (auto* e = state.getFirstChildElement(); e != nullptr;)
    {
        auto* next = e->getNextElement();
        if (const auto id = e->getStringAttribute ("id"); e->hasTagName ("PARAM") && isNewer (r, id))
        {
            const auto* q = p.apvts.getParameter (id);
            t.add (q != nullptr && juce::exactlyEqual (q->getValue(), q->getDefaultValue()), id + " is not at its default");
            state.removeChildElement (e, true);
        }
        else dropNewer (t, r, p, *e);
        e = next;
    }
}

//==============================================================================
std::unique_ptr<StSampleProcessor> newInstance (double rate = 48000.0, int block = 512, int channels = 2)
{
    notes::middleCOctave() = 3;   // static: the last editor set it for every instance
    auto p = std::make_unique<StSampleProcessor>();
    p->setPlayConfigDetails (0, channels, rate, block);
    p->prepareToPlay (rate, block);
    return p;
}

juce::String stateText (StSampleProcessor& p) { return p.apvts.copyState().toXmlString(); }

void compareValues (Tally& t, StSampleProcessor& p, const Released& r, const juce::String& state)
{
    const int column = r.values[0].indexOf (state);
    int identical = 0;
    for (size_t i = 1; i < r.values.size(); ++i)
    {
        const auto& row = r.values[i];
        const auto label = state + " " + row[0];
        auto* q = p.apvts.getParameter (row[0]);
        if (q == nullptr) { t.add (false, label + " is gone"); continue; }
        const auto& range = q->getNormalisableRange();
        const double tolerance = kValueTolerance * (range.end - range.start);
        const float was = row[column].getFloatValue(), plain = p.apvts.getRawParameterValue (row[0])->load();
        t.isNear (plain, was, tolerance, label);                                                         // what is heard
        t.isNear (q->convertFrom0to1 (q->getValue()), was, tolerance, label + " (host)");                // what the host shows
        identical += juce::exactlyEqual (plain, was) ? 1 : 0;
    }
    t.info = juce::String (identical) + " of " + juce::String ((int) r.values.size() - 1) + " the same float";
}

/** Preset name, KIT tree, pad names, notes, every layer's file / status / decoded size, uiState. */
void compareKit (Tally& t, StSampleProcessor& p, const Released& r, const juce::String& state, bool withUi = true, bool withModified = true)
{
    juce::XmlElement now ("STATE");
    now.setAttribute ("name", state);
    describe (p, now);
    mapPaths (now, toNeutralPath);
    const auto* stored = r.state (state);
    if (stored == nullptr) { t.add (false, state + " is not in states.xml"); return; }
    juce::XmlElement was (*stored);
    was.deleteAllChildElementsWithTagName ("EDITOR");
    if (! withUi)
        for (auto* e : { &now, &was }) e->deleteAllChildElementsWithTagName ("UI");
    if (! withModified)
        for (auto* e : { &now, &was }) e->removeAttribute ("modified");
    compareXml (t, &now, &was, state);
}

void compareSound (Tally& t, const juce::AudioBuffer<float>& got, const Released& r, const juce::String& render)
{
    size_t offset = 0;   // in floats, into renders.f32
    for (auto& spec : renderSpecs())
    {
        if (spec.name == render) break;
        offset += (size_t) (spec.channels * kNumWindows * kWindowLength);
    }
    const int channels = got.getNumChannels();
    if (r.sound.getSize() < 4 * (offset + (size_t) (channels * kNumWindows * kWindowLength))) { t.add (false, render + " is not in renders.f32"); return; }

    juce::MemoryInputStream in (r.sound, false);
    in.setPosition ((juce::int64) offset * 4);
    for (int w = 0; w < kNumWindows; ++w)
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < kWindowLength; ++i)
                t.isNear (got.getSample (c, windowStart (w) + i), in.readFloat(), kSoundTolerance, render + " sample " + juce::String (windowStart (w) + i));

    int identical = 0, total = 0;
    for (auto& row : r.segments)
    {
        if (row[0] != render) continue;
        const int s = row[1].getIntValue(), c = row[2].getIntValue();
        const auto label = render + " samples " + juce::String (s * kSegment) + "+ channel " + juce::String (c);
        ++total;
        if (hashOf (got.getReadPointer (c, s * kSegment), kSegment) == (juce::uint32) row[3].getHexValue32()) ++identical;
        t.isNear (got.getMagnitude (c, s * kSegment, kSegment), row[4].getDoubleValue(), kSoundTolerance, label + " peak");
        t.isNear (got.getRMSLevel (c, s * kSegment, kSegment), row[5].getDoubleValue(), kSoundTolerance, label + " RMS");
    }
    t.add (total == kNumSegments * channels, render + " is complete in renders.csv");
    t.info = juce::String (identical) + " of " + juce::String (total) + " blocks bit-identical, worst difference " + juce::String (t.worst, 9);
}

/** Counts what an instance tells its host. */
struct HostListener : juce::AudioProcessorListener
{
    int changes = 0;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { if (d.parameterInfoChanged || d.latencyChanged) ++changes; }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++changes; }
};

//==============================================================================
void parameterList (const Released& r)
{
    Tally t ("the parameter list: IDs, order, names, ranges, defaults, texts");
    auto p = newInstance();
    t.same (r.params[0].joinIntoString (","), parameterColumns().joinIntoString (","), "columns");
    const auto now = parameterRows (*p);
    t.add (now.size() + 1 >= r.params.size(), juce::String (now.size()) + " parameters, was " + juce::String (r.params.size() - 1));
    for (size_t i = r.params.size() - 1; i < now.size(); ++i)
        t.add (now[i].size() > 2 && isNewer (r, now[i][1]) && now[i][2].getIntValue() > 1, now[i][1] + " is new and needs a later version hint");
    for (size_t i = 0; i < juce::jmin (now.size(), r.params.size() - 1); ++i)
    {
        const auto& was = r.params[i + 1];
        const double size = was[7].getDoubleValue() - was[6].getDoubleValue();
        for (int c = 0; c < juce::jmin (was.size(), now[i].size()); ++c)
        {
            const auto column = r.params[0][c];
            const auto label = was[1] + " " + column;
            // 0.1.1 writes a pitch a hair off zero as "-5.36e-07 st", which reads back as -5.36: nothing to hold on to
            const auto text = column.startsWith ("typed_") ? was[r.params[0].indexOf ("text_" + column.substring (6))] : was[c];
            if ((column.startsWith ("text_") || column.startsWith ("typed_")) && text.contains ("e-")) continue;
            if (column == "min" || column == "max" || column == "step" || column == "skew" || column == "default" || column.startsWith ("typed_"))
                t.isNear (now[i][c].getDoubleValue(), was[c].getDoubleValue(), kValueTolerance * size, label);
            else t.same (now[i][c], was[c], label);
        }
    }
}

void sessions (const Released& r)
{
    for (auto& name : r.names)
    {
        auto p = newInstance();
        const bool loaded = loadState (*p, r.blobs.at (name));
        {
            Tally t (name + ": values");
            t.add (loaded, "samples did not finish loading");
            compareValues (t, *p, r, name);
        }
        {
            Tally t (name + ": kit, samples, pad names, preset name, UI state");
            compareKit (t, *p, r, name);
        }
        {
            Tally t (name + ": saved again");
            juce::MemoryBlock again, third;
            p->getStateInformation (again);
            auto xml = stateXml (again);
            if (xml != nullptr)
            {
                dropNewer (t, r, *p, *xml);
                mapPaths (*xml, toNeutralPath);
                xml->setAttribute ("version", r.saved.at (name)->getStringAttribute ("version"));   // the one thing a release changes
            }
            compareXml (t, xml.get(), r.saved.at (name).get(), name);
            auto q = newInstance();
            loadState (*q, again);
            compareValues (t, *q, r, name);
            q->getStateInformation (third);
            t.add (third == again, "a second trip changes the state");
            t.info = again == r.blobs.at (name) ? "the same bytes as the old plug-in" : "";
        }
    }
}

/** A host may load one session after the other into the same instance. */
void reusedInstance (const Released& r)
{
    Tally t ("every state after the other in one instance");
    auto p = newInstance();
    juce::StringArray order (r.names);
    order.addArray ({ "dense", "init", "edited", "default" });
    for (auto& name : order)
    {
        t.add (loadState (*p, r.blobs.at (name)), name + " did not finish loading");
        compareValues (t, *p, r, name);
        compareKit (t, *p, r, name, false);   // uiState: checked with new instances
    }
    t.info.clear();
}

void editor (const Released& r)
{
    Tally t ("opening the editor changes nothing, at the saved size, pad and note names");
    for (auto& name : r.names)
    {
        auto p = newInstance();
        loadState (*p, r.blobs.at (name));
        const auto before = stateText (*p);
        const auto* was = r.state (name) != nullptr ? r.state (name)->getChildByName ("EDITOR") : nullptr;
        if (was == nullptr) { t.add (false, name + " has no EDITOR in states.xml"); continue; }
        HostListener host;
        p->addListener (&host);
        withEditor (*p, [&] (StSampleEditor& e)
        {
            for (auto [key, now] : { std::pair { "width", e.getWidth() }, std::pair { "height", e.getHeight() },
                                     std::pair { "selectedPad", e.getSelectedPad() }, std::pair { "middleC", notes::middleCOctave() } })
                t.same (juce::String (now), was->getStringAttribute (key), name + " editor " + key);
            t.add (stateText (*p) == before, name + ": the open editor changed the state");
        });
        p->removeListener (&host);
        t.add (stateText (*p) == before, name + ": the state changed");
        t.add (host.changes == 0, name + ": the host was told about " + juce::String (host.changes) + " changes");
        t.add (! p->undoManager.canUndo(), name + ": something to undo");
        t.add (! p->presets.isModified(), name + ": the preset is marked as modified");
        auto ui = p->uiState.createXml();
        mapPaths (*ui, toNeutralPath);
        compareXml (t, ui.get(), was->getChildByName ("UI"), name + " after the editor");
        notes::middleCOctave() = 3;
    }
    for (auto* name : { "dense", "edited" })   // every pad's page
    {
        auto p = newInstance();
        loadState (*p, r.blobs.at (name));
        const auto before = stateText (*p);
        HostListener host;
        p->addListener (&host);
        for (int pad = 0; pad < kNumPads; ++pad)
            withEditor (*p, [pad] (StSampleEditor& e) { e.selectPad (pad); });
        p->removeListener (&host);
        t.add (stateText (*p) == before && host.changes == 0, juce::String (name) + ": looking at every pad changed the state");
        notes::middleCOctave() = 3;
    }
}

void sound (const Released& r)
{
    for (auto& spec : renderSpecs())
    {
        Tally t ("sound: " + spec.name + ", " + juce::String (spec.rate / 1000.0, 1) + " kHz, " + juce::String (spec.block) + " samples, "
                 + (spec.channels == 1 ? "mono" : "stereo"));
        auto p = newInstance (spec.rate, spec.block, spec.channels);
        loadState (*p, r.blobs.at (spec.state));
        compareSound (t, playPattern (*p, spec.block, spec.channels), r, spec.name);
    }
    {
        Tally t ("sound: edited, loaded before the host prepares, editor open");
        notes::middleCOctave() = 3;
        StSampleProcessor p;
        loadState (p, r.blobs.at ("edited"));
        p.setPlayConfigDetails (0, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> out;
        withEditor (p, [&] (StSampleEditor& e)
        {
            out = playPattern (p, 512, 2, [&] { e.advanceFrame (512.0 / 48000.0); });
        });
        compareSound (t, out, r, "edited");
        notes::middleCOctave() = 3;
    }
}

void compareAll (Tally& t, StSampleProcessor& p, const Released& r, const juce::String& state, bool withModified = true)
{
    p.getKit().waitUntilLoaded();
    compareValues (t, p, r, state);
    compareKit (t, p, r, state, false, withModified);
    p.prepareToPlay (48000.0, 512);   // silence, as at the start of a render
    compareSound (t, playPattern (p, 512, 2), r, state);
    t.info.clear();
}

void presetsAndSlots (const Released& r)
{
    {
        Tally t ("a user preset file: values, kit, sound");
        auto xml = juce::parseXML (fixture ("preset.stpreset.gz").toString());
        if (xml != nullptr) mapPaths (*xml, toLocalPath);
        juce::TemporaryFile file (".stpreset");
        t.add (xml != nullptr && xml->writeTo (file.getFile()), "write the preset");
        auto p = newInstance();
        t.add (p->presets.loadPresetFile (file.getFile()), "the preset loads");
        compareAll (t, *p, r, "preset");
    }
    {
        Tally t ("factory presets: names, order, values, kits, sound");
        auto p = newInstance();
        const char* const states[] = { "init", "default", "layer_lab", "boom" };
        int i = 0;
        for (auto* was : r.states->getChildWithTagNameIterator ("FACTORYPRESET"))
        {
            const auto& list = p->presets.getPresets();
            t.add (i < (int) list.size() && list[(size_t) i].isFactory && list[(size_t) i].name == was->getStringAttribute ("name")
                   && list[(size_t) i].category == was->getStringAttribute ("category"), "factory preset " + juce::String (i) + " was " + was->getStringAttribute ("name"));
            t.add (p->presets.loadPreset (i), "preset " + juce::String (i) + " loads");
            compareAll (t, *p, r, states[i++]);
        }
        t.add (i == 4, "four factory presets in states.xml");
    }
    {
        Tally t ("A / B: an old session in each slot, switching between them");
        auto p = newInstance();
        loadState (*p, r.blobs.at ("ab_a"));
        p->ab.toggle();
        compareAll (t, *p, r, "ab_a");   // an unused slot starts as a copy
        loadState (*p, r.blobs.at ("ab_b"));
        for (int i = 0; i < 2; ++i)
        {
            // "modified" compares with the state loaded last, so a switch may set it (in 0.1.1 too)
            p->ab.toggle();
            compareAll (t, *p, r, "ab_a", false);
            p->ab.toggle();
            compareAll (t, *p, r, "ab_b", false);
        }
    }
}
} // namespace

int runStateCompat()
{
    std::cout << "Sessions of released versions\n";
    failed = comparisons = 0;
    if (! writeUserFiles())
    {
        std::cout << "  FAIL can't write the test samples to " << sampleFolder().getFullPathName() << "\n";
        return 1;
    }
    const Released r;
    if (failed == 0 && r.names.size() > 0)
    {
        parameterList (r);
        sessions (r);
        reusedInstance (r);
        editor (r);
        sound (r);
        presetsAndSlots (r);
    }
    else ++failed;
    notes::middleCOctave() = 3;
    std::cout << "  info " << comparisons << " comparisons with version 0.1.1\n";
    return failed;
}
