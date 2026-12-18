/*
    Strings which one part of the code sets and another part matches.

    For the identifiers used in saved state see sjf_StateIds.h.
*/

#pragma once

#include <JuceHeader.h>

namespace sjf::helpers::plugin::strings
{
    inline const juce::String name{JucePlugin_Name};
    inline const juce::String nameNoSpaces{name.replace(" ", "")}; // used for the root of preset state
}

namespace sjf::gui::modulation::ids
{
    inline const juce::Identifier modulatedID{"modulated"}; // set on components which are being modulated
    // optional override: the parameter a component controls, when that isn't its component ID
    inline const juce::Identifier parameterID{"parameterID"};
}

// parameter names added by the BypassWrapper, also used as the end of their IDs, so changing them breaks presets
namespace sjf::helpers::bypass_wrapper::strings
{
    inline const juce::String bypass{"Bypass"};
    inline const juce::String on{"On"};
    inline const juce::String mute{"Mute"};
    inline const juce::String mix{"Mix"};
    inline const juce::String solo{"Solo"};
}

// used to recognise the bands of multiband processors, changing bandIdPrefix breaks presets
namespace sjf::helpers::multiband::strings
{
    inline const juce::String bandName{"Band"};
    inline const juce::String bandIdPrefix{"B"};
}
