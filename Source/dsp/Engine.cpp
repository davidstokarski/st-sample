#include "Engine.h"

namespace stsample
{

namespace
{
    inline float dbToGain (float db) noexcept { return db <= -59.95f ? 0.0f : std::pow (10.0f, db * 0.05f); }

    using st::dsp::Float4;
    using st::dsp::four;
    using st::dsp::load4;

    /** 4-point, 3rd-order Hermite through xm1, x0, x1, x2; `f` = 0..1 from x0 to x1. */
    inline Float4 hermite (Float4 xm1, Float4 x0, Float4 x1, Float4 x2, Float4 f) noexcept
    {
        const Float4 c1 = four (0.5f) * (x1 - xm1);
        const Float4 c2 = xm1 - four (2.5f) * x0 + four (2.0f) * x1 - four (0.5f) * x2;
        const Float4 c3 = four (0.5f) * (x2 - xm1) + four (1.5f) * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    /** `out` gets the sound at frame[i] + part[i] (both up to a multiple of 4). `d` may be read at [-2, numFrames + 2)
        (SampleData pads both ends). */
    inline void readBetween (const float* d, const int* frame, const float* part, float* out, int n) noexcept
    {
        for (int i = 0; i < n; i += 4)
        {
            Float4 a = load4 (d + frame[i] - 1), b = load4 (d + frame[i + 1] - 1), c = load4 (d + frame[i + 2] - 1), e = load4 (d + frame[i + 3] - 1);
            st::dsp::transpose (a, b, c, e);
            st::dsp::store4 (out + i, hermite (a, b, c, e, load4 (part + i)));
        }
    }

    /** The same for frames one after the other, from `d` on, all with the same part. */
    inline void readShifted (const float* d, float part, float* out, int n) noexcept
    {
        int i = 0;
        for (; i + 4 <= n; i += 4)
            st::dsp::store4 (out + i, hermite (load4 (d + i - 1), load4 (d + i), load4 (d + i + 1), load4 (d + i + 2), four (part)));
        for (; i < n; ++i)
            out[i] = st::dsp::lane (hermite (four (d[i - 1]), four (d[i]), four (d[i + 1]), four (d[i + 2]), four (part)), 0);
    }

    constexpr float stealSeconds = 0.004f, chokeSeconds = 0.012f, gateSeconds = 0.045f;

    /** Adding `inc` to `from` `steps` times, one after the other, adds the same amount every time while the sum stays
        between the same two powers of two (every sum is rounded to the same grid, and inc lands the same way on it, unless
        it lands exactly half way). Returns that amount, so that the k-th sum is from + k * amount exactly (and can be
        worked out for all k at once), or 0 when that doesn't hold. */
    inline double steadyStep (double from, double inc, int steps) noexcept
    {
        if (! (from > 0.0) || ! (inc > 0.0) || ! std::isfinite (from + inc * steps)) return 0.0;
        int e = 0;
        std::frexp (from, &e);                                       // from in [2^(e-1), 2^e): its grid is 2^(e-53)
        const double scaled = std::ldexp (inc, 53 - e);              // inc in grid steps (exact: a power of two)
        if (scaled >= 0x1p52) return 0.0;
        const double whole = std::floor (scaled), rest = scaled - whole;
        if (juce::exactlyEqual (rest, 0.5)) return 0.0;              // a tie: rounds to even, which alternates
        const double amount = std::ldexp (rest > 0.5 ? whole + 1.0 : whole, e - 53);
        if (! (std::fma ((double) steps, amount, from) < std::ldexp (1.0, e))) return 0.0;
        return amount;
    }
}

Engine::Engine()
{
    for (auto& p : playheads) p.store (-1.0f);
    restartRoundRobin();
}

void Engine::prepare (double sr)
{
    sampleRate = sr > 0.0 ? sr : 48000.0;
    reset();
}

void Engine::reset() noexcept
{
    for (auto& v : voices)
    {
        v.active = false;
        for (auto& l : v.layers) { l.active = false; l.data = nullptr; l.hold.reset(); }
    }
    notesDown[0] = 0; notesDown[1] = 0;
    activeVoices = 0;
    restartRoundRobin();
    for (auto& p : playheads) p.store (-1.0f, std::memory_order_relaxed);
}

SamplePtr Engine::setSample (int pad, int layer, SamplePtr sample)
{
    jassert (juce::isPositiveAndBelow (pad, kNumPads) && juce::isPositiveAndBelow (layer, kNumLayers));
    const bool loaded = sample != nullptr;
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        std::swap (samples[(size_t) pad][(size_t) layer], sample);
    }
    auto mask = loadedMask[(size_t) pad].load();
    mask = loaded ? (mask | (1u << layer)) : (mask & ~(1u << layer));
    loadedMask[(size_t) pad].store (mask);
    return sample;   // the previous one
}

SamplePtr Engine::getSample (int pad, int layer) const
{
    const juce::SpinLock::ScopedLockType sl (sampleLock);
    return samples[(size_t) pad][(size_t) layer];
}

bool Engine::isNoteDown (int note) const noexcept
{
    if (! juce::isPositiveAndBelow (note, 128)) return false;
    return ((notesDown[(size_t) (note >> 6)].load (std::memory_order_relaxed) >> (note & 63)) & 1u) != 0;
}

void Engine::setNoteDown (int note, bool down) noexcept
{
    if (! juce::isPositiveAndBelow (note, 128)) return;
    auto& word = notesDown[(size_t) (note >> 6)];
    const auto bit = (juce::uint64) 1 << (note & 63);
    word.store (down ? (word.load() | bit) : (word.load() & ~bit), std::memory_order_relaxed);
}

//==============================================================================
void Engine::noteOn (int note, float velocity) noexcept
{
    setNoteDown (note, true);
    for (int p = 0; p < kNumPads; ++p)
        if (settings.pads[(size_t) p].note == note)
            startVoice (p, velocity, 0xfu, false, note);
}

void Engine::noteOff (int note) noexcept
{
    setNoteDown (note, false);
    for (auto& v : voices)
        if (v.active && ! v.releasing && v.note == note && settings.pads[(size_t) v.pad].gate)
            release (v, gateSeconds);
}

void Engine::triggerPad (int pad, float velocity, unsigned layerMask, bool ignoreBlend) noexcept
{
    if (juce::isPositiveAndBelow (pad, kNumPads))
        startVoice (pad, velocity, layerMask, ignoreBlend, -1);
}

void Engine::releaseAll (bool fast) noexcept
{
    for (auto& v : voices)
        if (v.active) release (v, fast ? stealSeconds : gateSeconds);
    notesDown[0] = 0; notesDown[1] = 0;
}

void Engine::release (Voice& v, float seconds) noexcept
{
    const float step = 1.0f / juce::jmax (1.0f, seconds * (float) sampleRate);
    if (v.releasing && v.envStep >= step) return;   // already fading at least as fast
    v.releasing = true;
    v.envStep = juce::jmax (v.envStep, step);
}

Engine::Voice* Engine::allocateVoice() noexcept
{
    // Polyphony: the oldest sounding voice fades out quickly to make room.
    int sounding = 0;
    Voice* oldest = nullptr;
    for (auto& v : voices)
        if (v.active && ! v.releasing)
        {
            ++sounding;
            if (oldest == nullptr || v.order < oldest->order) oldest = &v;
        }
    if (sounding >= juce::jlimit (1, kMaxVoices, settings.polyphony) && oldest != nullptr)
        release (*oldest, stealSeconds);

    for (auto& v : voices)
        if (! v.active) return &v;

    // Every voice busy (all fading): take the quietest.
    Voice* quietest = &voices[0];
    for (auto& v : voices)
        if (v.env < quietest->env) quietest = &v;
    return quietest;
}

void Engine::startVoice (int pad, float velocity, unsigned layerMask, bool ignoreBlend, int note) noexcept
{
    const auto& ps = settings.pads[(size_t) pad];

    // Choke group: every voice in the same group (this pad included) fades out.
    if (ps.choke > 0)
        for (auto& v : voices)
            if (v.active && settings.pads[(size_t) v.pad].choke == ps.choke)
                release (v, chokeSeconds);

    // Grab the samples (try-lock: the message thread only holds the lock for a pointer swap).
    std::array<SamplePtr, kNumLayers> picked;
    {
        juce::SpinLock::ScopedTryLockType tl (sampleLock);
        for (int attempt = 0; ! tl.isLocked() && attempt < 64; ++attempt)
            tl.retryLock();
        if (! tl.isLocked()) return;

        // Round robin: one layer per hit, the next one that has something to play. (Listening to a layer takes no turn.)
        if (ps.roundRobin && ! ignoreBlend)
        {
            auto& last = lastTurn[(size_t) pad];
            for (int i = 1; i <= kNumLayers; ++i)
            {
                const int l = (last + i) % kNumLayers;
                const auto& s = samples[(size_t) pad][(size_t) l];
                if (((layerMask >> l) & 1u) == 0 || s == nullptr || s->numFrames <= 0) continue;
                last = l;
                layerMask = 1u << l;
                ignoreBlend = true;
                break;
            }
        }
        for (int l = 0; l < kNumLayers; ++l)
            if ((layerMask >> l) & 1u)
                picked[(size_t) l] = samples[(size_t) pad][(size_t) l];
    }

    unsigned mask = 0;
    for (int l = 0; l < kNumLayers; ++l)
        if (picked[(size_t) l] != nullptr) mask |= 1u << l;

    hits[(size_t) pad].fetch_add (1, std::memory_order_relaxed);
    lastVelocity[(size_t) pad].store (velocity, std::memory_order_relaxed);
    if (mask == 0) return;

    auto* v = allocateVoice();
    v->active = true;
    v->releasing = false;
    v->ignoreBlend = ignoreBlend;
    v->pad = pad;
    v->note = note;
    v->mask = mask;
    v->env = 1.0f;
    v->envStep = 0.0f;
    v->velGain = velocityGain (velocity, ps.velFloor);
    v->order = ++voiceCounter;
    v->gainsVersion = 0;

    for (int l = 0; l < kNumLayers; ++l)
    {
        auto& lv = v->layers[(size_t) l];
        lv.hold = std::move (picked[(size_t) l]);
        lv.data = lv.hold.get();
        lv.active = lv.data != nullptr && lv.data->numFrames > 0;   // an empty file has nothing to play
        lv.gainL = lv.gainR = 0.0f;
        if (! lv.active) continue;

        const auto& ls = ps.layers[(size_t) l];
        const auto& d = *lv.data;
        const double frames = (double) d.numFrames;
        lv.startPos = juce::jlimit (0.0, juce::jmax (0.0, frames - 1.0), (double) ls.start * frames);
        lv.endPos = juce::jlimit (lv.startPos + 1.0, frames, lv.startPos + (frames - lv.startPos) * (double) juce::jlimit (0.0f, 1.0f, ls.length));
        lv.pos = lv.startPos;
        lv.inc = d.sampleRate / sampleRate * std::exp2 ((double) ls.pitch / 12.0);
        // short fades where the sample is cut (start offset, shortened length) so cut points never click
        lv.fadeIn = lv.startPos > 0.0 ? juce::jmin (0.0015 * d.sampleRate, (lv.endPos - lv.startPos) * 0.25) : 0.0;
        const double region = lv.endPos - lv.startPos;
        lv.fadeOut = lv.endPos < frames - 0.5 ? juce::jlimit (0.002 * d.sampleRate, juce::jmax (0.002 * d.sampleRate, 0.06 * d.sampleRate), region * 0.2) : 0.0;
        lv.fadeOut = juce::jmin (lv.fadeOut, region * 0.5);
    }

    // first chunk starts at the target gains (no fade-in on the attack)
    updateTargets (*v);
    for (int l = 0; l < kNumLayers; ++l)
    {
        v->layers[(size_t) l].gainL = v->targetL[(size_t) l];
        v->layers[(size_t) l].gainR = v->targetR[(size_t) l];
    }
}

void Engine::updateTargets (Voice& v) const noexcept
{
    if (v.gainsVersion == settingsVersion) return;
    v.gainsVersion = settingsVersion;
    targetGains (v, v.targetL, v.targetR);
}

void Engine::targetGains (const Voice& v, std::array<float, kNumLayers>& gl, std::array<float, kNumLayers>& gr) const noexcept
{
    const auto& ps = settings.pads[(size_t) v.pad];
    const float padGain = ps.audible ? dbToGain (ps.levelDb) * v.velGain * outGain : 0.0f;
    const float pan = juce::jlimit (-1.0f, 1.0f, ps.pan);
    const float panL = juce::jmin (1.0f, 1.0f - pan), panR = juce::jmin (1.0f, 1.0f + pan);
    const auto weights = blendWeights (ps.x, ps.y, v.mask);

    for (int l = 0; l < kNumLayers; ++l)
    {
        const auto& ls = ps.layers[(size_t) l];
        const float w = v.ignoreBlend ? 1.0f : weights[(size_t) l];
        const float g = padGain * w * dbToGain (ls.gainDb) * (ls.invert ? -1.0f : 1.0f);
        gl[(size_t) l] = g * panL;
        gr[(size_t) l] = g * panR;
    }
}

void Engine::render (float* left, float* right, int n) noexcept
{
    if (const float g = dbToGain (settings.outputDb); ! juce::exactlyEqual (g, outGain))
    {
        outGain = g;
        ++settingsVersion;
    }
    for (int start = 0; start < n; start += chunk)
    {
        const int len = juce::jmin (chunk, n - start);
        for (auto& v : voices)
            if (v.active)
                renderVoice (v, left + start, right + start, len);
    }

    int active = 0;
    for (auto& v : voices) active += v.active ? 1 : 0;
    activeVoices.store (active, std::memory_order_relaxed);
}

void Engine::renderVoice (Voice& v, float* left, float* right, int n) noexcept
{
    updateTargets (v);

    bool anyActive = false;
    for (int l = 0; l < kNumLayers; ++l)
    {
        auto& lv = v.layers[(size_t) l];
        if (! lv.active) continue;

        const int played = renderLayer (v, lv, v.targetL[(size_t) l], v.targetR[(size_t) l], left, right, n);
        lv.gainL = v.targetL[(size_t) l];
        lv.gainR = v.targetR[(size_t) l];
        if (played < n || lv.pos >= lv.endPos)
        {
            lv.active = false;
            lv.data = nullptr;
            lv.hold.reset();   // never the last reference: the engine slot or the Kit's graveyard still owns it
        }
        else anyActive = true;
    }

    if (v.releasing)
    {
        // advance the envelope even if every layer ended inside this chunk
        v.env = juce::jmax (0.0f, v.env - v.envStep * (float) n);
        if (v.env <= 0.0f) anyActive = false;
    }

    if (! anyActive)
    {
        v.active = false;
        for (auto& lv : v.layers) { lv.active = false; lv.data = nullptr; lv.hold.reset(); }
    }
}

/** Adds up to n (<= chunk) samples of one layer and moves its position on; returns how many it had left to play. */
int Engine::renderLayer (const Voice& v, LayerVoice& lv, float targetL, float targetR, float* left, float* right, int n) noexcept
{
    alignas (16) float sound[2][chunk], part[chunk], shape[chunk], gl[chunk], gr[chunk];
    alignas (16) int frame[chunk];

    // where each sample is read
    const double first = lv.pos, endPos = lv.endPos;
    const bool oneToOne = juce::exactlyEqual (lv.inc, 1.0);   // same sample rate, no transposition
    int count = 0;
    double pos = first, last = first;
    if (oneToOne)
    {
        count = (int) juce::jlimit (0.0, (double) n, std::ceil (endPos - first));
        pos = first + (double) count;
        last = pos - 1.0;
    }
    else
    {
        const double inc = lv.inc;
        // a sample well before the end needs no check on the way
        const double amount = first + inc * (double) (n + 1) < endPos ? steadyStep (first, inc, n) : 0.0;
        if (amount > 0.0)
        {
            // the same sums as one after the other below, all at once
            for (int k = 0; k < n; ++k)
            {
                const double p = std::fma ((double) k, amount, first);
                const int i = (int) p;
                frame[k] = i;
                part[k] = (float) (p - (double) i);
            }
            count = n;
            last = std::fma ((double) (n - 1), amount, first);
            pos = std::fma ((double) n, amount, first);
        }
        else if (first + inc * (double) (n + 1) < endPos)
        {
            for (; count < n; ++count)
            {
                const int i = (int) pos;
                frame[count] = i;
                part[count] = (float) (pos - (double) i);
                last = pos;
                pos += inc;
            }
        }
        else
            for (; count < n && pos < endPos; ++count)
            {
                const int i = (int) pos;
                frame[count] = i;
                part[count] = (float) (pos - (double) i);
                last = pos;
                pos += inc;
            }
    }
    lv.pos = pos;
    if (count == 0) return 0;

    const bool moving = ! juce::exactlyEqual (lv.gainL, targetL) || ! juce::exactlyEqual (lv.gainR, targetR);
    if (! moving && juce::exactlyEqual (targetL, 0.0f) && juce::exactlyEqual (targetR, 0.0f)) return count;   // blended out or muted

    // what is there
    const auto& d = *lv.data;
    const bool stereo = d.getNumChannels() > 1;
    const float* sounds[2] = { sound[0], stereo ? sound[1] : sound[0] };
    if (! oneToOne)
        for (int i = count; (i & 3) != 0; ++i) { frame[i] = frame[count - 1]; part[i] = 0.0f; }
    for (int c = 0; c < (stereo ? 2 : 1); ++c)
    {
        const float* data = d.channel (c);
        if (! oneToOne) { readBetween (data, frame, part, sound[c], count); continue; }
        const int i = (int) first;
        const auto f = (float) (first - (double) i);
        if (f > 0.0f) readShifted (data + i, f, sound[c], count);
        else          sounds[c] = data + i;
    }
    if (oneToOne && ! stereo) sounds[1] = sounds[0];

    // how loud it is
    const bool fadesOut = lv.fadeOut > 0.0 && endPos - last < lv.fadeOut;
    const bool fadesIn = lv.fadeIn > 0.0 && first - lv.startPos < lv.fadeIn;
    const float* s0 = sounds[0];
    const float* s1 = sounds[1];
    if (! moving && ! v.releasing && ! fadesOut && ! fadesIn)
    {
        const float env = v.env;
        for (int i = 0; i < count; ++i) left[i] += s0[i] * targetL * env;
        for (int i = 0; i < count; ++i) right[i] += s1[i] * targetR * env;
        return count;
    }

    const float invN = 1.0f / (float) n;
    const float dl = (targetL - lv.gainL) * invN, dr = (targetR - lv.gainR) * invN;
    float gL = lv.gainL, gR = lv.gainR, env = v.env;
    for (int i = 0; i < count; ++i)
    {
        gL += dl; gR += dr;
        if (v.releasing) env = juce::jmax (0.0f, env - v.envStep);
        gl[i] = gL; gr[i] = gR; shape[i] = env;
    }
    if (fadesOut || fadesIn)
    {
        double at[chunk], p = first;
        for (int i = 0; i < count; ++i) { at[i] = p; p += lv.inc; }
        if (fadesOut)
            for (int i = 0; i < count; ++i)
            {
                const double toGo = endPos - at[i];
                const float faded = shape[i] * (float) (toGo / lv.fadeOut);
                shape[i] = toGo < lv.fadeOut ? faded : shape[i];
            }
        if (fadesIn)
            for (int i = 0; i < count; ++i)
            {
                const double since = at[i] - lv.startPos;
                const float faded = shape[i] * (float) (since / lv.fadeIn);
                shape[i] = since < lv.fadeIn ? faded : shape[i];
            }
    }
    for (int i = 0; i < count; ++i) left[i] += s0[i] * gl[i] * shape[i];
    for (int i = 0; i < count; ++i) right[i] += s1[i] * gr[i] * shape[i];
    return count;
}

void Engine::publishPlayheads() noexcept
{
    std::array<const Voice*, kNumPads> newest {};
    for (auto& v : voices)
        if (v.active && (newest[(size_t) v.pad] == nullptr || v.order > newest[(size_t) v.pad]->order))
            newest[(size_t) v.pad] = &v;

    for (int p = 0; p < kNumPads; ++p)
        for (int l = 0; l < kNumLayers; ++l)
        {
            float pos = -1.0f;
            if (auto* v = newest[(size_t) p])
            {
                const auto& lv = v->layers[(size_t) l];
                if (lv.active && lv.data != nullptr && lv.data->numFrames > 0)
                    pos = (float) (lv.pos / (double) lv.data->numFrames);
            }
            playheads[(size_t) (p * kNumLayers + l)].store (pos, std::memory_order_relaxed);
        }
}

} // namespace stsample
