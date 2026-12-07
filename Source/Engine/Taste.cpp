#include "Taste.h"
#include "Generator.h"
#include <cmath>

namespace bf
{

namespace
{
    float gammaSample (float shape, juce::Random& rng)
    {
        // Marsaglia & Tsang; shape < 1 boosted
        if (shape < 1.0f)
        {
            const float u = std::max (1.0e-7f, rng.nextFloat());
            return gammaSample (shape + 1.0f, rng) * std::pow (u, 1.0f / shape);
        }
        const float d = shape - 1.0f / 3.0f, c = 1.0f / std::sqrt (9.0f * d);
        for (;;)
        {
            float x, v;
            do
            {
                // Box-Muller
                const float u1 = std::max (1.0e-7f, rng.nextFloat()), u2 = rng.nextFloat();
                x = std::sqrt (-2.0f * std::log (u1)) * std::cos (juce::MathConstants<float>::twoPi * u2);
                v = 1.0f + c * x;
            } while (v <= 0.0f);
            v = v * v * v;
            const float u = std::max (1.0e-7f, rng.nextFloat());
            if (u < 1.0f - 0.0331f * x * x * x * x) return d * v;
            if (std::log (u) < 0.5f * x * x + d * (1.0f - v + std::log (v))) return d * v;
        }
    }

    constexpr float maxEvidence = 60.0f;   // older feedback fades once an option has this much
}

float betaSample (float a, float b, juce::Random& rng)
{
    const float x = gammaSample (a, rng), y = gammaSample (b, rng);
    return x + y > 0 ? x / (x + y) : 0.5f;
}

float Taste::preference (const juce::String& decision, int option) const
{
    auto d = table.find (decision);
    if (d == table.end()) return 0.5f;
    auto o = d->second.find (option);
    if (o == d->second.end()) return 0.5f;
    return o->second.pos / (o->second.pos + o->second.neg);
}

float Taste::weight (const juce::String& decision, int option, float amount, juce::Random& rng) const
{
    if (amount <= 0.0f) return 1.0f;
    Belief b;
    if (auto d = table.find (decision); d != table.end())
        if (auto o = d->second.find (option); o != d->second.end())
            b = o->second;
    const float t = betaSample (b.pos, b.neg, rng);
    return std::exp (amount * 4.0f * (t - 0.5f));
}

bool Taste::isDrumDecision (const juce::String& d)
{
    return d == "kit" || d == "groove" || d == "hats" || d == "drums" || d == "lab.7";
}

void Taste::reward (const std::map<juce::String, int>& decisions, float amount, Part part)
{
    if (std::abs (amount) < 1.0e-4f || decisions.empty()) return;
    ++signals;

    juce::String sampleKey;
    if (auto it = decisions.find ("sampleKey"); it != decisions.end()) sampleKey = juce::String (it->second);
    const int loopBars = decisions.count ("loop") ? std::max (1, decisions.at ("loop")) : 2;

    for (auto& [name, option] : decisions)
    {
        if (name == "sampleKey") continue;
        const bool drum = isDrumDecision (name);
        if ((part == Part::drums && ! drum) || (part == Part::sample && drum)) continue;

        if (name.startsWith ("bar."))
        {
            if (sampleKey.isEmpty()) continue;
            auto& reg = regions[sampleKey];
            for (int b = option; b < option + loopBars; ++b)
                reg[b] = juce::jlimit (-3.0f, 3.0f, reg[b] + 0.5f * amount);
            continue;
        }

        auto& b = table[name][option];
        if (amount > 0) b.pos += amount; else b.neg -= amount;
        const float total = b.pos + b.neg;
        if (total > maxEvidence)
        {
            b.pos *= maxEvidence / total;
            b.neg *= maxEvidence / total;
        }
    }
}

float Taste::regionPreference (const juce::String& sampleKey, int startBar, int numBars) const
{
    auto it = regions.find (sampleKey);
    if (it == regions.end() || numBars <= 0) return 0.0f;
    float sum = 0;
    for (int b = startBar; b < startBar + numBars; ++b)
        if (auto s = it->second.find (b); s != it->second.end()) sum += s->second;
    return std::tanh (sum / (float) numBars);
}

void Taste::reset()
{
    table.clear();
    regions.clear();
    signals = 0;
}

std::vector<Taste::Insight> Taste::insights (int maxItems) const
{
    std::vector<Insight> all;
    for (auto& [name, options] : table)
        for (auto& [option, b] : options)
        {
            const float evidence = b.pos + b.neg - 2.0f;
            if (evidence < 1.5f) continue;
            const float mean = b.pos / (b.pos + b.neg);
            const float score = (mean - 0.5f) * std::min (1.0f, evidence / 4.0f);
            if (std::abs (score) < 0.08f) continue;
            const auto text = describeDecision (name, option);
            if (text.isNotEmpty()) all.push_back ({ text, score });
        }
    std::sort (all.begin(), all.end(), [] (auto& x, auto& y) { return std::abs (x.score) > std::abs (y.score); });
    if ((int) all.size() > maxItems) all.resize ((size_t) maxItems);
    return all;
}

juce::var Taste::toVar() const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("version", 1);
    root->setProperty ("signals", signals);

    auto* t = new juce::DynamicObject();
    for (auto& [name, options] : table)
    {
        auto* o = new juce::DynamicObject();
        for (auto& [option, b] : options)
        {
            juce::Array<juce::var> pair { b.pos, b.neg };
            o->setProperty (juce::String (option), pair);
        }
        t->setProperty (name, juce::var (o));
    }
    root->setProperty ("table", juce::var (t));

    auto* r = new juce::DynamicObject();
    for (auto& [key, bars] : regions)
    {
        auto* o = new juce::DynamicObject();
        for (auto& [bar, s] : bars) o->setProperty (juce::String (bar), s);
        r->setProperty (key, juce::var (o));
    }
    root->setProperty ("regions", juce::var (r));
    return juce::var (root);
}

void Taste::fromVar (const juce::var& v)
{
    reset();
    if (! v.isObject()) return;
    signals = (int) v["signals"];
    if (auto* t = v["table"].getDynamicObject())
        for (auto& p : t->getProperties())
            if (auto* o = p.value.getDynamicObject())
                for (auto& q : o->getProperties())
                    if (auto* arr = q.value.getArray(); arr != nullptr && arr->size() == 2)
                        table[p.name.toString()][q.name.toString().getIntValue()] = { (float) (double) (*arr)[0], (float) (double) (*arr)[1] };
    if (auto* r = v["regions"].getDynamicObject())
        for (auto& p : r->getProperties())
            if (auto* o = p.value.getDynamicObject())
                for (auto& q : o->getProperties())
                    regions[p.name.toString()][q.name.toString().getIntValue()] = (float) (double) q.value;
}

} // namespace bf
