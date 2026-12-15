// Loads the built .vst3 file the way a DAW does and pushes audio through it.
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdio>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2) return 2;

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, argv[1]);
    if (found.isEmpty()) { std::printf ("FAIL  no plugin found in %s\n", argv[1]); return 1; }

    juce::String error;
    auto plugin = format.createInstanceFromDescription (*found[0], 48000.0, 512, error);
    if (plugin == nullptr) { std::printf ("FAIL  could not load: %s\n", error.toRawUTF8()); return 1; }

    plugin->prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (juce::jmax (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), 512);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    for (int block = 0; block < 100; ++block)
    {
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (c, i, 0.3f * std::sin (0.0288f * (float) (block * 512 + i)));
        plugin->processBlock (buffer, midi);
        peak = juce::jmax (peak, buffer.getMagnitude (0, 512));
    }

    const bool ok = std::abs (peak - 0.3f) < 0.01f && plugin->getLatencySamples() == 32;
    std::printf ("%s  host loaded \"%s\", peak %.3f, latency %d\n", ok ? "ok  " : "FAIL",
                 found[0]->name.toRawUTF8(), peak, plugin->getLatencySamples());
    plugin->releaseResources();
    return ok ? 0 : 1;
}
