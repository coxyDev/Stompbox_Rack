// Stompbox Rack: a free-form pedalboard with NAM amps and impulse responses.
#include "Processor.h"
#include "../src/ui/Editor.h"

juce::AudioProcessorEditor* RackProcessor::createEditor() { return new ui::RackEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RackProcessor();
}
