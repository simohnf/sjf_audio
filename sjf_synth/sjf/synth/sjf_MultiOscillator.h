/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 13/11/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>

#include <sjf/helpers/Utility/sjf_GainWrapper.h>
#include <sjf/helpers/sjf_BypassWrapper.h>
#include <sjf/helpers/sjf_ProcessorSelector.h>

#include <sjf/synth/helpers/sjf_MultiCopyDetuneWrapper.h>
#include <sjf/synth/helpers/sjf_DetuneWrapper.h>
#include <sjf/helpers/Utility/sjf_BalanceWrapper.h>

namespace sjf::synth{
template<size_t NumOscillators, typename ... OscillatorChoices>
class MultiOscillator
{
	static_assert(sizeof...(OscillatorChoices) > 0, "MultiOscillator requires at least one oscillator type");

public:
	using OscSlot = sjf::helpers::BypassWrapper<sjf::helpers::GainWrapper<sjf::helpers::BalanceWrapper<sjf::helpers::DetuneWrapper<sjf::helpers::MultiCopyDetune<sjf::helpers::ProcessorSelector<OscillatorChoices...>>>>, false, true>, sjf::helpers::bypass_wrapper_config::OnOff>;

    struct Parameters : public sjf::helpers::AudioParametersBase
    {
        std::unique_ptr<sjf::helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
        {
            auto factory = sjf::helpers::ParameterFactory::create (factoryID, factoryName);
        	factory->setIsSelectorGroup(true);
            return factory;
        }
    } parameters;


    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
        spec = spec_;
        parameters.prepare(spec);
    	for (auto& osc : oscillatorSlots)
    		osc.prepare(spec);

    	oscBuffer.setSize(static_cast<int>(spec.numChannels), static_cast<int>(spec.maximumBlockSize));
        reset();
    }

    void reset()
    {
        parameters.reset();
    	for (auto& osc : oscillatorSlots)
    		osc.reset();
    }

    template <typename ProcessContext>
    void process (const ProcessContext& context) noexcept
    {
        [[maybe_unused]] const auto& inputBlock = context.getInputBlock();
        [[maybe_unused]] auto& outputBlock      = context.getOutputBlock();
        [[maybe_unused]] const auto numChannels = outputBlock.getNumChannels();
        [[maybe_unused]] const auto numSamples  = outputBlock.getNumSamples();

    	outputBlock.clear();

        jassert (inputBlock.getNumChannels() == numChannels);
        jassert (inputBlock.getNumSamples() == numSamples);

    	auto  oscBlock = juce::dsp::AudioBlock<float>{oscBuffer}.getSubBlock(0, numSamples);

    	for (auto& osc : oscillatorSlots)
    	{
    		oscBlock.clear();
    		auto oscContext = juce::dsp::ProcessContextReplacing<float>{oscBlock};
    		osc.process(oscContext);
    		outputBlock.add(oscBlock);
    	}
    }

	void setFrequency(const float frequency)
    {
    	for (auto i = 0ul; i < NumOscillators; i++)
    		oscillatorSlots[i].getProcessor().getProcessor().getProcessor().setFrequency(frequency);
    }

    std::unique_ptr<sjf::helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
    {
        auto factory = parameters.createParameters (factoryID, factoryName);


    	// a new instance starts with the first slot switched on. Making it the parameter's default (rather than setting it
    	// after the parameters exist) means nothing changes on load, so there's nothing for the undo manager to record
    	if constexpr (NumOscillators > 0)
    		oscillatorSlots[0].parameters.setDefaultOnState(true);

    	for (auto i = 0ul; i < NumOscillators; i++)
    	{
    		auto oscSlotParams = oscillatorSlots[i].createParameters(	factoryID+"Osc"+String{i},
    																	factoryName+" Osc " + String{i},
    																	sjf::helpers::processor_sequence::SubFactoryConfig{
																			OscillatorChoices::getId(),
																			OscillatorChoices::getName()
																		}...);
    		factory->addChildFactory(std::move(oscSlotParams));
    		parameters.addChildParameters(&oscillatorSlots[i].parameters);
    	}

    	return factory;
    }

    void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo_)
    {
    	for (auto& osc : oscillatorSlots)
    	{
    		sjf::optional_calls::setPositionInfo(osc, positionInfo_);
    	}
    }

    void attachAPVTS(juce::AudioProcessorValueTreeState& apvts)
    {
    	for (auto& osc : oscillatorSlots)
    	{
    		sjf::optional_calls::attachAPVTS(osc, apvts);
    	}
    }

	void noteStarted()
    {
    	for ( auto i = 0ul; i < NumOscillators; i++ )
    	{
    		if (!oscillatorSlots[i].parameters.bypass.currentValue)
				oscillatorSlots[i].getProcessor().getProcessor().getProcessor().noteStarted();
    	}
    }

private:
	std::array<OscSlot, NumOscillators> oscillatorSlots;
	juce::AudioBuffer<float> oscBuffer;
    juce::dsp::ProcessSpec spec{};
};

}


