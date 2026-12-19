#include "ThreadWave.h"

namespace stsample
{

namespace
{
    // heights as parts of half the wave area (the drawing's 22.7 / 13 / 21 px around its centre line)
    constexpr float outlineHeight = 1.0f, innerWaveHeight = 0.574f, plainWaveHeight = 0.926f;
    constexpr float levels[] = { 1.0f, 0.78f, 0.57f, 0.37f, 0.19f };

    /** Loudest bin per column, 0..1 of the sample's peak. */
    std::vector<float> magnitudes (const SampleData& d, int columns)
    {
        std::vector<float> m ((size_t) juce::jmax (2, columns), 0.0f);
        const int bins = (int) d.peakMax.size();
        if (bins == 0 || d.peak <= 1.0e-6f) return m;
        const double perColumn = (double) bins / (double) (m.size() - 1);
        for (size_t i = 0; i < m.size(); ++i)
        {
            const int b0 = juce::jlimit (0, bins - 1, (int) std::floor (((double) i - 0.5) * perColumn));
            const int b1 = juce::jlimit (b0 + 1, bins, (int) std::ceil (((double) i + 0.5) * perColumn));
            float v = 0.0f;
            for (int b = b0; b < b1; ++b)
                v = juce::jmax (v, d.peakMax[(size_t) b], -d.peakMin[(size_t) b]);
            m[i] = juce::jlimit (0.0f, 1.0f, v / d.peak);
        }
        return m;
    }

    /** Straight lines from peak to peak, like a string laid over them. It spans the gaps between the lobes of one tone
        (peaks of similar height, the signal dipping only briefly), but never bridges silence or runs ahead of a hit. */
    std::vector<float> stringOver (const std::vector<float>& m, int reach)
    {
        const int n = (int) m.size();
        auto out = m;
        for (int i = 0; i < n - 1;)
        {
            const float from = m[(size_t) i];
            float best = -1.0e9f;
            int next = i + 1, quiet = 0;
            for (int j = i + 1; j < juce::jmin (n, i + reach + 1); ++j)
            {
                const float to = m[(size_t) j];
                const bool alike = to >= 0.35f * from && to <= 1.5f * from && quiet * 3 < j - i;
                const bool near = j - i <= (to <= from ? 4 : 1);
                const float slope = (to - from) / (float) (j - i);
                if ((alike || near) && slope >= best) { best = slope; next = j; }
                if (to < 0.12f * from) ++quiet;
            }
            for (int k = i + 1; k < next; ++k)
                out[(size_t) k] = juce::jmax (m[(size_t) k], from + best * (float) (k - i));
            i = next;
        }
        return out;
    }

    /** Evens out ripples but keeps big steps (a hit, a cut) where they are. */
    std::vector<float> calm (const std::vector<float>& v, float sigma)
    {
        const int n = (int) v.size(), r = (int) std::ceil (sigma * 2.5f);
        auto out = v;
        for (int i = 0; i < n; ++i)
        {
            const float c = v[(size_t) i];
            float sum = 0.0f, weight = 0.0f;
            for (int j = juce::jmax (0, i - r); j <= juce::jmin (n - 1, i + r); ++j)
            {
                const float d = (float) (j - i) / sigma;
                const float step = (v[(size_t) j] - c) / (0.02f + 0.3f * juce::jmax (c, v[(size_t) j]));
                const float w = std::exp (-0.5f * (d * d + step * step));
                sum += w * v[(size_t) j];
                weight += w;
            }
            out[(size_t) i] = sum / weight;
        }
        return out;
    }

    std::vector<float> blur (const std::vector<float>& v, float sigma)
    {
        const int n = (int) v.size(), r = (int) std::ceil (sigma * 3.0f);
        std::vector<float> kernel, out (v.size());
        float total = 0.0f;
        for (int k = -r; k <= r; ++k) { kernel.push_back (std::exp (-0.5f * (float) (k * k) / (sigma * sigma))); total += kernel.back(); }
        for (int i = 0; i < n; ++i)
        {
            float sum = 0.0f;
            for (int k = -r; k <= r; ++k) sum += kernel[(size_t) (k + r)] * v[(size_t) juce::jlimit (0, n - 1, i + k)];
            out[(size_t) i] = sum / total;
        }
        return out;
    }
}

std::vector<float> ThreadWave::outline (const SampleData& d, int columns)
{
    auto m = magnitudes (d, columns);
    const int n = (int) m.size();

    // how far the string may span: a gap between two lobes of a low kick (15 ms), at least what reads as one shape
    const double seconds = juce::jmax (1.0e-4, d.getLengthSeconds());
    const int reach = juce::jlimit (16, juce::jmax (16, n / 4), juce::roundToInt (0.015 / seconds * n));
    auto v = calm (stringOver (m, reach), 7.0f);

    // a hit opens over a few px instead of a vertical edge: it starts at the attack, and the peak is held while it opens.
    // The very first one, at the lane's edge, opens a little slower.
    const auto opening = [] (int i) { return i < 10 ? 8 : 3; };
    auto held = v;
    for (int i = 0; i < n; ++i)
        for (int k = 1; k <= opening (i); ++k)
            if (i + k < n)
                held[(size_t) (i + k)] = juce::jmax (held[(size_t) (i + k)], v[(size_t) i] * (1.0f - juce::square ((float) k / (float) (opening (i) + 2))));
    float last = 0.25f * held[0];
    for (int i = 0; i < n; ++i)
        last = held[(size_t) i] = juce::jmin (held[(size_t) i], last + (i < 10 ? 0.1f : 0.3f));

    return blur (held, 2.2f);
}

juce::Point<float> ThreadWave::pixelPhase (const juce::Component& c, float scale)
{
    auto* top = c.getTopLevelComponent();
    const float own = juce::Component::getApproximateScaleFactorForComponent (&c);
    if (top == nullptr || own <= 0.0f) return {};
    const auto p = top->getLocalPoint (&c, juce::Point<float>()) * (scale / own);
    auto part = [] (float v) { const float f = std::round ((v - std::floor (v)) * 16.0f) / 16.0f; return f >= 1.0f ? 0.0f : f; };
    return { part (p.x), part (p.y) };
}

void ThreadWave::set (const SampleData* d, juce::Rectangle<float> area, juce::Colour colour)
{
    Key k { d, d != nullptr ? d->numFrames : 0, d != nullptr ? d->peak : 0.0f, area, colour };
    if (k == key) return;
    key = k;
    images = {};
    env.clear();
    wave.clear();
    inner.clear();
    if (d == nullptr || area.isEmpty()) return;
    const int columns = juce::jmax (2, juce::roundToInt (area.getWidth()) + 1);
    env = outline (*d, columns);
    wave = magnitudes (*d, columns * 2 - 1);
    inner = wave;
    for (size_t i = 0; i < inner.size(); ++i)
        inner[i] = juce::jmin (inner[i] * innerWaveHeight, 0.5f * (env[i / 2] + env[(i + 1) / 2]));   // stays inside the outline
}

float ThreadWave::xOf (size_t i, size_t count) const
{
    return key.area.getX() + key.area.getWidth() * (float) i / (float) (count - 1);
}

juce::Path ThreadWave::shape (const std::vector<float>& v, float height) const
{
    const float cy = key.area.getCentreY(), h = key.area.getHeight() * 0.5f * height;
    juce::Path p;
    p.preallocateSpace ((int) v.size() * 6 + 8);
    p.startNewSubPath (xOf (0, v.size()), cy - h * v[0]);
    for (size_t i = 1; i < v.size(); ++i) p.lineTo (xOf (i, v.size()), cy - h * v[i]);
    for (size_t i = v.size(); i-- > 0;) p.lineTo (xOf (i, v.size()), cy + h * v[i]);
    p.closeSubPath();
    return p;
}

juce::Path ThreadWave::thread (float height) const
{
    const float cy = key.area.getCentreY(), h = key.area.getHeight() * 0.5f * height;
    juce::Path p;
    p.preallocateSpace ((int) env.size() * 6 + 8);
    for (float side : { -1.0f, 1.0f })
    {
        p.startNewSubPath (xOf (0, env.size()), cy + side * h * env[0]);
        for (size_t i = 1; i < env.size(); ++i) p.lineTo (xOf (i, env.size()), cy + side * h * env[i]);
    }
    return p;
}

void ThreadWave::render (Part part)
{
    const int w = juce::roundToInt (std::ceil (key.area.getWidth() * scale)) + 5;
    const int h = juce::roundToInt (std::ceil (key.area.getHeight() * scale)) + 5;
    const auto c = key.colour;

    auto& img = images[(size_t) part];
    img = juce::Image (juce::Image::ARGB, w, h, true);
    juce::Graphics g (img);
    g.addTransform (juce::AffineTransform::scale (scale).translated (shownPhase.x - (float) margin.x, shownPhase.y - (float) margin.y));
    if (part == Part::plain)
    {
        g.setColour (c.withAlpha (0.15f));
        g.fillPath (shape (wave, plainWaveHeight));
        return;
    }
    g.setColour (c.withAlpha (0.2f));
    g.fillPath (shape (env, outlineHeight));
    g.fillPath (shape (inner, 1.0f));
    for (float level : levels)
    {
        const bool outer = level >= 1.0f;
        g.setColour (c.withAlpha (outer ? 1.0f : 0.28f + 0.3f * level));
        g.strokePath (thread (outlineHeight * level), juce::PathStrokeType (outer ? 1.2f : 0.72f, juce::PathStrokeType::curved));
    }
    g.setColour (c.withAlpha (0.5f));
    g.fillRect (juce::Rectangle<float> (key.area.getX(), key.area.getCentreY() - 0.4f, key.area.getWidth(), 0.8f));
}

void ThreadWave::draw (juce::Graphics& g, Part part, float x0, float x1, float opacity, juce::Point<float> phase)
{
    if (env.empty() || x1 <= x0) return;
    const float s = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (! juce::exactlyEqual (s, scale) || phase != shownPhase)
    {
        images = {};
        scale = s;
        shownPhase = phase;
    }
    // the area's corner in device px, from whole px outside: 2 px of room around for the line widths
    const auto corner = key.area.getTopLeft() * scale + phase;
    margin = { juce::roundToInt (std::floor (corner.x)) - 2, juce::roundToInt (std::floor (corner.y)) - 2 };

    const auto& img = images[(size_t) part];
    if (img.isNull()) render (part);
    const int left = juce::roundToInt (x0 * s + phase.x) - margin.x, right = juce::roundToInt (x1 * s + phase.x) - margin.x;
    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform::translation ((float) margin.x - phase.x, (float) margin.y - phase.y).scaled (1.0f / s));
    g.reduceClipRegion (left, 0, right - left, img.getHeight());
    g.setOpacity (opacity);
    g.drawImageAt (img, 0, 0);
}

} // namespace stsample
