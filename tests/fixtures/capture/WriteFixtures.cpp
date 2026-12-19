// Writes the state fixtures. Built with the RELEASED plug-in's code (see ../README.md), never with new code.
//   WriteFixtures <output folder>
#include "StateCompatShared.h"

using namespace compat;

namespace
{
juce::File outDir;
juce::StringArray stateNames;
std::map<juce::String, juce::MemoryBlock> blobs;
std::map<juce::String, std::vector<float>> savedValues, loadedValues;
juce::XmlElement states ("STATES");
int problems = 0;

void expect (bool ok, const juce::String& what)
{
    if (! ok) { ++problems; std::cout << "PROBLEM: " << what << "\n"; }
}

void writeGz (const juce::String& name, const void* data, size_t size)
{
    juce::MemoryBlock packed;
    {
        juce::MemoryOutputStream mo (packed, false);
        juce::GZIPCompressorOutputStream z (mo, 9, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        z.write (data, size);
    }
    expect (outDir.getChildFile (name + ".gz").replaceWithData (packed.getData(), packed.getSize()), "write " + name);
}
void writeText (const juce::String& name, const juce::String& text) { expect (outDir.getChildFile (name).replaceWithText (text, false, false, "\n"), "write " + name); }

/** The plain values the audio thread reads, in the plug-in's order. */
std::vector<float> valuesOf (StSampleProcessor& p)
{
    std::vector<float> v;
    for (auto* base : p.getParameters())
        v.push_back (p.apvts.getRawParameterValue (dynamic_cast<juce::RangedAudioParameter*> (base)->paramID)->load());
    return v;
}

std::unique_ptr<StSampleProcessor> newInstance (double rate = 48000.0, int block = 512, int channels = 2)
{
    notes::middleCOctave() = 3;   // as in a freshly started host (static: an editor changes it for every instance)
    auto p = std::make_unique<StSampleProcessor>();
    p->setPlayConfigDetails (0, channels, rate, block);
    p->prepareToPlay (rate, block);
    expect (p->getKit().waitUntilLoaded(), "kit loads");
    st::pumpMessages (0.01);
    return p;
}

/** Saves an instance as the fixture `name`, opens it again in a new old instance and notes down what that one shows. */
void save (StSampleProcessor& p, const juce::String& name)
{
    expect (p.getKit().waitUntilLoaded(), name + ": loads");
    auto& blob = blobs[name];
    p.getStateInformation (blob);
    stateNames.add (name);
    savedValues[name] = valuesOf (p);
    writeGz (name + ".state", blob.getData(), blob.getSize());

    auto q = newInstance();
    expect (loadState (*q, blob), name + ": loads again");
    loadedValues[name] = valuesOf (*q);
    expect (loadedValues[name] == savedValues[name], name + ": the old plug-in gives back other values itself");
    juce::MemoryBlock again;
    q->getStateInformation (again);
    expect (again == blob, name + ": the old plug-in saves other bytes after loading");

    auto* s = states.createNewChildElement ("STATE");
    s->setAttribute ("name", name);
    describe (*q, *s);

    auto* after = s->createNewChildElement ("EDITOR");
    const auto before = q->apvts.copyState().toXmlString();
    withEditor (*q, [&] (StSampleEditor& e)
    {
        after->setAttribute ("width", e.getWidth());
        after->setAttribute ("height", e.getHeight());
        after->setAttribute ("selectedPad", e.getSelectedPad());
        after->setAttribute ("middleC", notes::middleCOctave());
    });
    expect (q->apvts.copyState().toXmlString() == before, name + ": the old editor changes the state itself");
    after->addChildElement (q->uiState.createXml().release());
}

int presetIndex (StSampleProcessor& p, const juce::String& name)
{
    for (int i = 0; i < (int) p.presets.getPresets().size(); ++i)
        if (p.presets.getPresets()[(size_t) i].name == name) return i;
    expect (false, "preset " + name);
    return 0;
}

/** Every parameter away from its default, neighbours different from each other. `audible`: mostly worth hearing. */
void setDense (StSampleProcessor& p, bool audible)
{
    int i = 0;
    for (auto* base : p.getParameters())
    {
        auto* q = dynamic_cast<juce::RangedAudioParameter*> (base);
        const auto& id = q->paramID;
        const double golden = 0.11 + i * 0.6180339887498949;
        const float spread = (float) (0.04 + 0.92 * (golden - std::floor (golden)));   // 0.04 .. 0.96, all different
        float v = spread;
        const int pad = id.startsWith ("p") && id.containsChar ('_') ? id.substring (1).getIntValue() - 1 : -1;

        if (id.endsWith ("_note")) v = q->convertTo0to1 ((float) (kDenseFirstNote + (pad * 5) % 16));
        else if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (q))
        {
            const int n = c->choices.size(), def = (int) q->convertFrom0to1 (q->getDefaultValue());
            v = q->convertTo0to1 ((float) ((def + 1 + i % (n - 1)) % n));
        }
        else if (q->isBoolean()) v = 1.0f - q->getDefaultValue();

        if (audible)
        {
            if (id == ids::outputGain) v = q->convertTo0to1 (-7.31f);
            if (id == ids::polyphony) v = 0.0f;   // 8 voices: stealing is heard
            if (id.endsWith ("_mute")) v = pad == 3 || pad == 9 ? 1.0f : 0.0f;
            if (id.endsWith ("_solo")) v = 0.0f;
            if (id.endsWith ("_mode")) v = (float) (pad % 2);
            if (id.endsWith ("_invert")) v = (float) ((i / 5 + pad) % 2);
            if (id.endsWith ("_level") || id.endsWith ("_gain")) v = 0.45f + 0.5f * spread;
            if (id.endsWith ("_start")) v = 0.35f * spread;
            if (id.endsWith ("_length")) v = 0.3f + 0.65f * spread;
        }
        q->setValueNotifyingHost (v);
        if (! audible) expect (std::abs (q->getValue() - q->getDefaultValue()) > 1.0e-4f, id + " is still at its default");
        ++i;
    }
    // a sound in every layer, so every layer's parameters are heard
    int n = 0;
    for (int pad = 0; pad < kNumPads; ++pad)
        for (int l = 0; l < kNumLayers; ++l, ++n)
            if (p.getKit().getLayer (pad, l).source.isEmpty())
                p.getKit().setLayerSource (pad, l, sources::factory (factory::names()[(n * 7) % factory::names().size()]));
    p.getKit().waitUntilLoaded();
}

void setPad (StSampleProcessor& p, int pad, const char* suffix, float v) { p.setPlain (p.padParam (pad, suffix), v); }
void setLayer (StSampleProcessor& p, int pad, int layer, const char* suffix, float v) { p.setPlain (p.layerParam (pad, layer, suffix), v); }

void writeStates()
{
    save (*newInstance(), "default");

    for (auto [preset, name] : { std::pair { "Init", "init" }, std::pair { "Layer Lab", "layer_lab" }, std::pair { "Boom Kit", "boom" } })
    {
        auto p = newInstance();
        p->presets.loadPreset (presetIndex (*p, preset));
        save (*p, name);
    }
    for (int percent : { 0, 37, 100 })   // every parameter there
    {
        auto p = newInstance();
        for (auto* q : p->getParameters()) q->setValueNotifyingHost ((float) percent * 0.01f);
        save (*p, "sweep" + juce::String (percent).paddedLeft ('0', 3));
    }
    {
        auto p = newInstance();
        setDense (*p, false);
        save (*p, "dense");
    }
    {
        auto p = newInstance();
        setDense (*p, true);
        save (*p, "dense_audible");
        for (int pad : { 2, 5, 7, 12 }) setPad (*p, pad, "solo", 1.0f);
        setPad (*p, 7, "mute", 1.0f);   // muted and soloed
        save (*p, "solo");
    }

    // ---- a kit someone has worked on, through the kit's own edits and the editor
    {
        auto p = newInstance();
        auto& kit = p->getKit();
        kit.setPadName (0, "Big & \"Loud\" <Kick>");
        kit.setPadName (2, utf8 ("Sn\xc3\xa4re \xe5\xa4\xaa\xe9\xbc\x93"));
        kit.setPadName (10, "");                                          // back to the sample's name
        p->setPadNote (4, 84);
        p->setPadNote (7, 24);
        p->setPadNote (9, 36);                                            // the kick's note too: both play
        p->setPadNote (14, 127);
        for (int pad : { 13, 15 }) setPad (*p, pad, "choke", 3.0f);
        setPad (*p, 6, "choke", 0.0f);
        setPad (*p, 15, "mode", 1.0f);
        kit.clearLayer (0, 1);                                            // a hole between two layers
        kit.clearPad (11);
        kit.setLayerSource (0, 3, sources::factory ("Cowbell"));
        kit.setLayerSource (3, 0, sources::factory ("Shaker"));           // replaced
        kit.setLayerSource (1, 1, userFile (1));
        kit.loadFiles (5, 1, { userFile (2), userFile (0) });
        kit.setLayerSource (2, 1, missingFile);                           // replaced by a file that is gone
        kit.setLayerSource (8, 1, sources::factory ("No Such Sound"));
        kit.setLayerSource (13, 0, sources::factory ("Clap"));
        p->undoManager.undo();                                            // the crash is back
        kit.waitUntilLoaded();
        expect (kit.getLayer (13, 0).source == sources::factory ("Crash"), "undo");
        setLayer (*p, 5, 1, "pitch", -7.25f);
        setLayer (*p, 5, 1, "start", 12.5f);
        setLayer (*p, 5, 2, "length", 41.3f);
        setLayer (*p, 5, 2, "invert", 1.0f);
        setPad (*p, 5, "x", 0.61f);
        setPad (*p, 5, "y", 0.27f);
        setPad (*p, 1, "vel", 73.3f);
        kit.pastePad (12, kit.copyPad (5));
        kit.setPadName (12, "Copy of tom");
        p->param (ids::outputGain).setValueNotifyingHost (p->param (ids::outputGain).convertTo0to1 (-3.3f));
        kit.waitUntilLoaded();
        p->uiState.setProperty ("middleC", 4, nullptr);                   // as the footer's menu does
        withEditor (*p, [&] (StSampleEditor& e)
        {
            e.dropFiles (1, 0, { userFile (0) });                         // remembers the folder, selects the pad
            kit.waitUntilLoaded();
            e.selectPad (4);                                              // its note scrolls the keyboard
            e.setSize (1300, 863);                                        // 125 %
        });
        save (*p, "edited");
    }

    // ---- A / B: a session keeps the slot that is showing
    {
        auto p = newInstance();
        p->presets.loadPreset (presetIndex (*p, "Layer Lab"));
        setPad (*p, 0, "x", 0.83f);
        setLayer (*p, 2, 1, "pitch", 5.5f);
        p->getKit().setPadName (0, "Slot A");
        p->ab.copyActiveToOther();
        p->ab.toggle();                                                   // B: start from a copy of A
        setPad (*p, 0, "x", 0.12f);
        setPad (*p, 0, "level", -9.5f);
        p->getKit().setPadName (0, "Slot B");
        p->getKit().setLayerSource (0, 0, sources::factory ("Kick Sub"));
        p->getKit().clearLayer (2, 3);
        save (*p, "ab_b");
        p->ab.toggle();
        save (*p, "ab_a");
    }

    // ---- the editor's own state: smallest window, last pad, middle C = C5
    {
        auto p = newInstance();
        p->uiState.setProperty ("middleC", 5, nullptr);
        p->setPadNote (15, 100);
        withEditor (*p, [] (StSampleEditor& e) { e.selectPad (15); e.setSize (624, 414); });
        save (*p, "ui_small");
    }

    // ---- a user preset: the file, and the session after saving it
    {
        auto p = newInstance();
        p->presets.loadPreset (presetIndex (*p, "Boom Kit"));
        p->getKit().setPadName (0, "Preset & Kick");
        p->getKit().setLayerSource (2, 2, userFile (0));
        p->getKit().setLayerSource (3, 1, missingFile);
        setPad (*p, 2, "y", 0.44f);
        setPad (*p, 12, "pan", -37.0f);
        setLayer (*p, 0, 0, "gain", -2.22f);
        p->getKit().waitUntilLoaded();
        expect (p->presets.saveUserPreset ("Compat Kit"), "preset saved");
        juce::MemoryBlock file;
        p->presets.getUserDirectory().getChildFile ("Compat Kit.stpreset").loadFileAsData (file);
        expect (! file.isEmpty(), "preset file");
        writeGz ("preset.stpreset", file.getData(), file.getSize());
        save (*p, "preset");
    }
}

void writeTables()
{
    auto p = newInstance();
    juce::String params = parameterColumns().joinIntoString (",") + "\n";
    juce::StringArray idList;
    for (auto& row : parameterRows (*p))
    {
        juce::StringArray cells;
        for (auto& c : row) cells.add (csvCell (c));
        params << cells.joinIntoString (",") << "\n";
        idList.add (row[1]);
    }
    writeText ("params.csv", params);

    juce::String values = "id," + stateNames.joinIntoString (",") + "\n";
    for (int i = 0; i < idList.size(); ++i)
    {
        values << idList[i];
        for (auto& s : stateNames) values << "," << floatText (loadedValues[s][(size_t) i]);
        values << "\n";
    }
    writeText ("values.csv", values);

    for (int i = 0; i < 4; ++i)
        states.createNewChildElement ("FACTORYPRESET")->setAttribute ("name", p->presets.getPresets()[(size_t) i].name);
    auto list = states.getChildByName ("FACTORYPRESET");
    for (int i = 0; i < 4; ++i, list = list->getNextElementWithTagName ("FACTORYPRESET"))
        list->setAttribute ("category", p->presets.getPresets()[(size_t) i].category);
    expect (p->presets.getPresets().size() == 5, "four factory presets and the saved one: use an empty home folder");
    writeText ("states.xml", states.toString());
}

void writeRenders()
{
    // per render: a line per 1024 samples and channel
    juce::String csv = "render,segment,channel,hash,peak,rms\n";
    juce::MemoryOutputStream raw;
    for (auto& r : renderSpecs())
    {
        auto play = [&]
        {
            auto p = newInstance (r.rate, r.block, r.channels);
            expect (loadState (*p, blobs[r.state]), r.name + " loads");
            return playPattern (*p, r.block, r.channels);
        };
        const auto a = play(), b = play();
        bool same = true;
        for (int c = 0; c < r.channels; ++c)
            same &= std::memcmp (a.getReadPointer (c), b.getReadPointer (c), sizeof (float) * (size_t) kPatternLength) == 0;
        expect (same, r.name + " is not deterministic");
        std::cout << r.name << ": peak " << a.getMagnitude (0, kPatternLength) << "\n";
        expect ((a.getMagnitude (0, kPatternLength) > 0.1f) == (r.state != "init"), r.name + ": level");

        for (int s = 0; s < kNumSegments; ++s)
            for (int c = 0; c < r.channels; ++c)
                csv << r.name << "," << s << "," << c << "," << juce::String::toHexString ((juce::int64) hashOf (a.getReadPointer (c, s * kSegment), kSegment)) << ","
                    << floatText (a.getMagnitude (c, s * kSegment, kSegment)) << "," << floatText (a.getRMSLevel (c, s * kSegment, kSegment)) << "\n";
        for (int w = 0; w < kNumWindows; ++w)
            for (int c = 0; c < r.channels; ++c)
                for (int i = 0; i < kWindowLength; ++i) raw.writeFloat (a.getSample (c, windowStart (w) + i));   // little-endian
    }
    writeGz ("renders.csv", csv.toRawUTF8(), csv.getNumBytesAsUTF8());
    writeGz ("renders.f32", raw.getData(), raw.getDataSize());
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2) { std::cout << "WriteFixtures <output folder>\n"; return 1; }
    outDir = juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[1]));
    outDir.createDirectory();
    expect (writeUserFiles(), "user files");
    writeStates();
    writeTables();
    writeRenders();
    std::cout << stateNames.size() << " states, " << problems << " problems\n";
    return problems == 0 ? 0 : 1;
}
