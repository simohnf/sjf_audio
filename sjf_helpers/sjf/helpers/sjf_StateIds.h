/*
    Every identifier that ends up in saved state (presets and DAW sessions).

    Changing any of these values stops existing presets and sessions from loading properly.
*/

#pragma once

#include <JuceHeader.h>

namespace sjf::helpers::preset_manager::ids
{
    inline const juce::Identifier param{"PARAM"};   // JUCE's tag for a parameter in the APVTS state
    inline const juce::Identifier idId{"id"};       // JUCE's property for the parameter's ID
    inline const juce::Identifier value{"value"};
    inline const juce::Identifier presetNameId{"preset"};
}

namespace sjf::helpers::dynamic_processor_sequence::ids
{
    inline const juce::Identifier sequenceTreeId{"Sequence"};
    inline const juce::Identifier sequencePropertyId{"Seq"};
}

namespace sjf::dsp::modulation::ids
{
    inline const juce::Identifier modulationConnectionsID{"ModulationConnections"};
    inline const juce::Identifier connectionID{"Connection"};
    inline const juce::Identifier modulatorID{"Modulator"};
    inline const juce::Identifier modulatableID{"Modulatable"};
    inline const juce::Identifier depthID{"Depth"};
    inline const juce::String seperator1{"|"};
    inline const juce::String seperator2{"/"};
    inline const juce::String bipolar{"Bipolar"};      // a connection's polarity
    inline const juce::String unipolar{"Unipolar"};
}
