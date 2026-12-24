#include "Piano.h"

namespace
{
    struct AnyKey final : juce::SynthesiserSound
    {
        bool appliesToNote (int) override { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    class String final : public juce::SynthesiserVoice
    {
    public:
        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<AnyKey*> (s) != nullptr; }
        void pitchWheelMoved (int) override {}
        void controllerMoved (int, int) override {}

        void startNote (int key, float velocity, juce::SynthesiserSound*, int) override
        {
            const auto pitch = juce::MidiMessage::getMidiNoteInHertz (key);
            const auto rate = getSampleRate();
            const auto stiffness = 0.0002 * std::pow (2.0, (key - 60) / 12.0);

            for (std::size_t i = 0; i < partials.size(); ++i)
            {
                const auto n = static_cast<double> (i + 1);
                const auto frequency = pitch * n * std::sqrt (1.0 + stiffness * n * n);
                auto& p = partials[i];

                // Higher partials are softer, die sooner, and come out when struck harder.
                const auto audible = frequency < 0.45 * rate;
                p.level = audible ? static_cast<float> (std::pow (n, -1.1 - 1.4 * (1.0 - velocity)) * 0.22 * std::pow (velocity, 1.4)) : 0.0f;
                p.fade = static_cast<float> (std::exp (-(0.5 + 0.35 * n) * std::pow (2.0, (key - 60) / 18.0) / rate));
                p.step = juce::MathConstants<double>::twoPi * frequency / rate;
                p.phase = 0.0;
            }

            attack = 0.0f;
            attackStep = static_cast<float> (1.0 / (0.002 * rate));
            damper = 1.0f;
            damping = 1.0f;

            const auto side = juce::jlimit (0.25f, 0.75f, 0.5f + static_cast<float> (key - 60) / 100.0f);
            left = std::sqrt (1.0f - side);
            right = std::sqrt (side);
        }

        void stopNote (float, bool allowTailOff) override
        {
            if (allowTailOff) damping = static_cast<float> (std::exp (-1.0 / (0.07 * getSampleRate())));
            else clearCurrentNote();
        }

        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int count) override
        {
            if (! isVoiceActive()) return;

            for (int i = start; i < start + count; ++i)
            {
                float sum = 0.0f;

                for (auto& p : partials)
                {
                    if (p.level < 1.0e-6f) continue;
                    sum += p.level * static_cast<float> (std::sin (p.phase));
                    p.phase += p.step;
                    if (p.phase > juce::MathConstants<double>::twoPi) p.phase -= juce::MathConstants<double>::twoPi;
                    p.level *= p.fade;
                }

                attack = std::min (1.0f, attack + attackStep);
                damper *= damping;
                sum *= attack * damper;
                out.addSample (0, i, sum * left);
                if (out.getNumChannels() > 1) out.addSample (1, i, sum * right);
            }

            if (damper < 0.001f || partials[0].level < 1.0e-5f) clearCurrentNote();
        }

    private:
        struct Partial { double phase = 0.0, step = 0.0; float level = 0.0f, fade = 1.0f; };
        std::array<Partial, 9> partials;
        float attack = 0.0f, attackStep = 0.0f, damper = 1.0f, damping = 1.0f, left = 0.7f, right = 0.7f;
    };
}

std::unique_ptr<juce::Synthesiser> makePiano()
{
    auto piano = std::make_unique<juce::Synthesiser>();
    for (int i = 0; i < 40; ++i) piano->addVoice (new String());
    piano->addSound (new AnyKey());
    return piano;
}
