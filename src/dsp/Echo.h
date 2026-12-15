// Three more echoes, alongside the tape one:
//   twin   clean stereo delay with its own right-hand time, cross-feed and ducking
//   ember  dark bucket-brigade style, always coloured, runs away at the top of Feedback
//   star   repeats that climb in pitch each time round
// In all three the filters sit inside the feedback loop, so each repeat is filtered again.
#pragma once
#include "Motion.h"

namespace fx
{
class Echo
{
public:
    enum class Voice { twin, ember, star };
    static constexpr float kMaxSeconds = 2.0f;

    struct Params
    {
        float timeMs = 400.0f;
        float feedback = 0.35f;
        float mix = 0.35f;
        float lowCutHz = 120.0f, highCutHz = 6000.0f;   // twin, star
        float toneHz = 2600.0f;                         // ember
        float grit = 0.35f;                             // ember
        float mod = 0.2f;                               // how far the repeats waver
        float modHz = 1.1f;                             // ember
        float cross = 0.0f;                             // twin
        float duck = 0.0f;                              // twin
        float sparkle = 0.6f;                           // star
        int side = 0;       // twin: same, dotted, triplet, half, ping-pong
        int interval = 0;   // star: +12, +24, +7, -12 semitones
    };

    explicit Echo (Voice v) : voice (v) {}

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& t : tape) t.prepare ((size_t) (sr * (kMaxSeconds + 0.1)));
        for (auto* s : { &feedback, &mix, &active, &mod, &cross, &sparkle, &grit, &duck }) s->prepare (sr);
        time.prepare (sr, 0.15f);       // a change of time glides, bending the repeats
        rightScale.prepare (sr, 0.15f);
        setParams (params);
        for (auto* s : { &time, &rightScale, &feedback, &mix, &mod, &cross, &sparkle, &grit, &duck }) s->snap();
        reset();
    }

    void reset()
    {
        for (auto& t : tape) t.reset();
        for (auto* bank : { &lowCut, &highCut })
            for (auto& f : *bank) f.reset();
        for (auto& f : smear) f.reset();
        lfo.reset();
        head = envelope = 0.0f;
    }

    void setActive (bool on) { active.set (on ? 1.0f : 0.0f); }

    void setParams (const Params& p)
    {
        params = p;
        const float ms = clampf (p.timeMs, 30.0f, kMaxSeconds * 1000.0f);
        time.set (ms * 0.001f * (float) sr);
        static constexpr float scales[] = { 1.0f, 0.75f, 2.0f / 3.0f, 0.5f, 1.0f };
        rightScale.set (voice == Voice::twin ? scales[std::max (0, std::min (4, p.side))] : 1.0f);
        feedback.set (clampf (p.feedback, 0.0f, 1.0f) * (voice == Voice::ember ? 1.15f : 0.95f));
        mix.set (p.mix);
        mod.set (p.mod);
        cross.set (voice == Voice::twin ? p.cross : 0.0f);
        sparkle.set (voice == Voice::star ? p.sparkle : 0.0f);
        grit.set (p.grit);
        duck.set (voice == Voice::twin ? p.duck : 0.0f);

        if (voice == Voice::ember)
        {
            // as in a real bucket-brigade line, longer times lose more top end
            const float hz = p.toneHz * clampf (std::sqrt (350.0f / ms), 0.65f, 1.25f);
            for (auto& f : lowCut) f.highpass (sr, 90.0, 0.6);
            for (auto& f : highCut) f.lowpass (sr, hz, 0.8);
            for (auto& f : smear) f.setCutoff (hz * 1.8f, sr);
        }
        else
        {
            for (auto& f : lowCut) f.highpass (sr, p.lowCutHz, 0.6);
            for (auto& f : highCut) f.lowpass (sr, p.highCutHz, 0.6);
        }
    }

    void process (float* left, float* right, int n)
    {
        static constexpr float ratios[] = { 2.0f, 4.0f, 1.4983071f, 0.5f };
        const float ratio = ratios[std::max (0, std::min (3, params.interval))];
        const float window = 0.06f * (float) sr;
        const double modHz = voice == Voice::ember ? params.modHz : voice == Voice::twin ? 0.7 : 0.45;
        const float modDepth = (voice == Voice::ember ? 0.0022f : 0.0015f) * (float) sr;
        const bool pingPong = voice == Voice::twin && params.side == 4;
        const float attack = timeCoeff (0.003f, sr), release = timeCoeff (0.2f, sr);

        for (int i = 0; i < n; ++i)
        {
            const float T = time.next(), scale = rightScale.next(), fb = feedback.next();
            const float m = mix.next(), a = active.next(), md = mod.next(), c = cross.next();
            const float sp = sparkle.next(), gr = grit.next(), dk = duck.next();
            const float phase = lfo.advance (modHz, sr);

            float wet[2];
            for (int k = 0; k < 2; ++k)
            {
                const float d = T * (k == 1 ? scale : 1.0f) + md * modDepth * sinTurns (phase + 0.25f * (float) k);
                float y = tape[k].read (d);
                if (voice == Voice::star && sp > 0.0001f)
                {
                    // crossfading heads either side of the echo point, moving at the new pitch
                    float shifted = 0.0f;
                    for (int h = 0; h < 2; ++h)
                    {
                        const float p = fract (head + 0.5f * (float) h + 0.25f * (float) k);
                        const float s = std::sin (kPi * p);
                        shifted += s * s * tape[k].read (d + (p - 0.5f) * window);
                    }
                    y += sp * (shifted - y);
                }
                y = highCut[k].process (lowCut[k].process (y));
                if (voice == Voice::ember) y = smear[k].lp (y);
                wet[k] = y;
            }
            head = fract (head + (1.0f - ratio) / window);

            const float in[2] = { left[i] * a, right[i] * a };
            const float loop = a * fb + (1.0f - a) * std::min (fb, 0.55f);   // held repeats fade once bypassed
            float push[2];
            if (pingPong)
            {
                push[0] = 0.5f * (in[0] + in[1]) + loop * wet[1];
                push[1] = loop * wet[0];
            }
            else
                for (int k = 0; k < 2; ++k)
                    push[k] = in[k] + loop * (wet[k] + c * (wet[1 - k] - wet[k]));

            for (int k = 0; k < 2; ++k)
            {
                if (voice == Voice::ember)
                {
                    const float g = 0.6f + 2.4f * gr;
                    push[k] = std::tanh (g * push[k]) / g;     // unity for quiet signals
                }
                else
                    push[k] = limit (push[k]);
                tape[k].push (flush (push[k]));
            }

            // ducking: repeats step back while you play
            const float level = 0.5f * (std::abs (in[0]) + std::abs (in[1]));
            envelope += (level > envelope ? attack : release) * (level - envelope);
            const float ducked = 1.0f - 0.9f * dk * clampf (envelope / 0.12f, 0.0f, 1.0f);

            // the dry signal stays at full until the last quarter of the knob
            const float wetGain = m >= 0.8f ? 1.0f : std::pow (std::max (0.0f, m) / 0.8f, 1.5f);
            const float dryGain = m <= 0.75f ? 1.0f : std::max (0.0f, (1.0f - m) * 4.0f);
            left[i]  = left[i]  * (1.0f - a * (1.0f - dryGain)) + wetGain * ducked * wet[0];
            right[i] = right[i] * (1.0f - a * (1.0f - dryGain)) + wetGain * ducked * wet[1];
        }
    }

private:
    // untouched below 1, then bends so it never passes 2
    static float limit (float x)
    {
        const float over = std::abs (x) - 1.0f;
        return over <= 0.0f ? x : std::copysign (1.0f + std::tanh (over), x);
    }

    const Voice voice;
    Params params;
    double sr = 48000.0;
    DelayLine tape[2];
    Biquad lowCut[2], highCut[2];
    OnePole smear[2];
    Lfo lfo;
    float head = 0.0f, envelope = 0.0f;
    Smoothed time, rightScale, feedback, mix, active, mod, cross, sparkle, grit, duck;
};
} // namespace fx
