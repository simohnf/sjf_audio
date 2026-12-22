/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 24/11/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>
#include <sjf/helpers/sjf_OptionalCalls.h>

namespace sjf::helpers{
template <typename Processor, size_t MaxCopies = 8>
class MultiCopyDetune
{
public:
    struct Parameters : public sjf::helpers::AudioParametersBase
    {
    	FloatState tuning;
    	IntState copies;
        std::unique_ptr<sjf::helpers::ParameterFactory> createParameters (const juce::String&, const juce::String&) override
        {
            if (targetFactory)
            {
                /// we insert the parameters into the processors parameter tree,
                /// BUT The MultiCopyDetune::Parameters struct handles smoothing/reset etc the
                if constexpr (MaxCopies > 1)
	            {
		            auto att = juce::AudioParameterIntAttributes{}.withAutomatable(false);
	            	auto p = createTrackedParameter(*targetFactory, copies, "NCopies", "Num Copies", 1, MaxCopies, 1);
	            	sjf::helpers::ParameterFactory::setTooltip(p, "The number of detuned copies of the oscillator.");
	            	if (auto modulatable = dynamic_cast<sjf::helpers::parameters::ParameterBase*>(p))
	            		modulatable->setModulatable(false);

                	sjf::helpers::ParameterFactory::setTooltip(createTrackedPercentParameter(*targetFactory, tuning, "TSpread", "Tuning Spread", 0.0f, 100.0f, 50.0f, 20.0f, [](float x){
                		x *= 0.01f;
                		x *= 0.5f;
                		x *= x;

                		return x;
                	}), "How far the copies are detuned from each other.");
	            }

            }
            else
            {
                jassertfalse;
            }

            targetFactory = nullptr;

            return std::unique_ptr<sjf::helpers::ParameterFactory>{nullptr};
        }

        void setParameterFactory(sjf::helpers::ParameterFactory* factoryToUse)
        {
            targetFactory = factoryToUse;
        }
    private:
        sjf::helpers::ParameterFactory* targetFactory{nullptr};
    } parameters;

    //==============================================================================
    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
        spec = spec_;
    	for (auto& processor : processors)
			processor.prepare (spec);
        parameters.prepare (spec);

    	buffer.setSize(static_cast<int>(spec.numChannels), static_cast<int>(spec.maximumBlockSize));
        
        reset();
    }

    void reset()
    {
        parameters.reset();
    	// the copies reset to their current frequencies, not whatever they were last given
    	spreadFrequencyAcrossCopies();
    	for (auto& processor : processors)
			processor.reset();
    }

    //==============================================================================
    template <typename ProcessContext>
    void process (const ProcessContext& context) noexcept
    {
    	context.getOutputBlock().clear();

    	auto block = juce::dsp::AudioBlock<float>(buffer).getSubBlock(0, context.getOutputBlock().getNumSamples());
    	juce::dsp::ProcessContextReplacing<float> contextReplacing{block};

    	parameters.checkForStateChange();
    	parameters.reset();
    	const auto scale = 1.0f / static_cast<float>(std::sqrt(parameters.copies.currentValue));
    	spreadFrequencyAcrossCopies();
    	for (auto i = 0ul; i < static_cast<size_t>(parameters.copies.currentValue); ++i)
    	{
    		block.clear();
    		processors[i].process (contextReplacing);
    		block.multiplyBy(scale);
    		context.getOutputBlock().add(block);
    	}
    }

    //==============================================================================
    template <typename... Args>
    std::unique_ptr<sjf::helpers::ParameterFactory> createParameters (
        const juce::String& factoryID,
        const juce::String& factoryName,
        Args&&... configArgs)
    {
        // 1. Ask the wrapped processor to generate its parameter factory layout first
        auto factory = processors[0].createParameters (factoryID, factoryName, std::forward<Args> (configArgs)...);

        if (factory == nullptr)
        {
            jassertfalse;
            return nullptr;
        }

    	for (auto i = 1ul; i < MaxCopies; i++)
    	{
    		auto params = processors[i].createParameters (factoryID + juce::String{i}, factoryName + juce::String{i}, std::forward<Args>(configArgs)...);
    		processors[i].parameters.setMasterAudioParameters(&(processors[0].parameters));
    	}

        parameters.setParameterFactory (factory.get());

        parameters.createParameters (factoryID, factoryName);

    	for (auto i = 0ul; i < MaxCopies; i++)
    		parameters.addChildParameters(&processors[i].parameters);

        return factory;
    }

    //==============================================================================
    [[nodiscard]] Processor& getProcessor() noexcept { return processors[0]; }
    [[nodiscard]] const Processor& getProcessor() const noexcept { return processors[0]; }

    void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
    {
    	for (auto& processor : processors)
			sjf::optional_calls::setPositionInfo(processor, positionInfo);
    }

	int getLatencySamples()
    {
    	return sjf::optional_calls::getLatencySamples(processors[0]);
    }

	void attachToState (juce::ValueTree& parentTree)
    {
    	for (auto& processor : processors)
			sjf::optional_calls::attachToState(processor, parentTree);
    }

	void setFrequency(const float frequency_)
    {
    	frequency = frequency_;
    }

	void noteStarted()
    {
    	parameters.checkForStateChange();
    	parameters.reset();
    	spreadFrequencyAcrossCopies();
    	for (auto i = 0ul; i < static_cast<size_t>(parameters.copies.currentValue); ++i)
    		dispatchNoteStarted(processors[i]);
    }

private:
	/** Sends each active copy its frequency: the base frequency, spread across +/- the tuning spread */
	void spreadFrequencyAcrossCopies()
	{
		const auto numCopies = parameters.copies.currentValue;
		for (auto i = 0ul; i < static_cast<size_t>(numCopies); ++i)
		{
			if (numCopies > 1)
			{
				auto dt = juce::jmap(static_cast<float>(i), static_cast<float>(0), static_cast<float>(numCopies - 1), -parameters.tuning.currentValue, parameters.tuning.currentValue);
				dispatchSetFrequency(processors[i], frequency * std::pow(2.0f, dt/12.0f));
			}
			else
			{
				dispatchSetFrequency(processors[i], frequency);
			}
		}
	}


	void dispatchSetFrequency(Processor& processor, const float frequency_)
	{
		if constexpr(sjf::helpers::functions::utilities::is_instantiation_of<ProcessorSelector, Processor>)
		{
			dispatchSetFrequency<0>(processor, frequency_);
		}
		else
		{
			processor.setFrequency(frequency_);
		}
	}

	template<size_t Index>
	void dispatchSetFrequency(Processor& processor, const float frequency_)
	{
		if constexpr(sjf::helpers::functions::utilities::is_instantiation_of<ProcessorSelector, Processor>)
		{
			if constexpr( Index < Processor::NumProcessors)
			{
				if (processor.parameters.selectedProcessor.getParameterValue() == Index)
					processor.template get<Index>().setFrequency(frequency_);
				dispatchSetFrequency<Index+1>(processor, frequency_);
			}
		}
	}


	void dispatchNoteStarted(Processor& processor)
	{
		if constexpr(sjf::helpers::functions::utilities::is_instantiation_of<ProcessorSelector, Processor>)
		{
			dispatchNoteStarted<0>(processor);
		}
		else
		{
			processor.noteStarted();
		}
	}

	template<size_t Index>
	void dispatchNoteStarted(Processor& processor)
	{
		if constexpr(sjf::helpers::functions::utilities::is_instantiation_of<ProcessorSelector, Processor>)
		{
			if constexpr( Index < Processor::NumProcessors)
			{
				if (processor.parameters.selectedProcessor.getParameterValue() == Index)
					processor.template get<Index>().noteStarted();
				dispatchNoteStarted<Index+1>(processor);
			}
		}
	}

    juce::dsp::ProcessSpec spec{};
    std::array<Processor, MaxCopies> processors;
	juce::AudioBuffer<float> buffer;
	float frequency {440};
};

}
