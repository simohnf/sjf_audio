/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */

//
// Created by Simon Fay on 13/07/2026.
//

#pragma once
#include <JuceHeader.h>

#include <sjf/helpers/sjf_ParameterFactory.h>

#include "sjf_HelperFunctions.h"
#include "sjf_OptionalCalls.h"
#include <sjf/helpers/sjf_ProcessorSequenceConfigs.h>
namespace sjf::helpers
{

/**
 * @brief A static, compile-time variadic chain container that sequences multiple execution
 *        processors into a unified DSP pipeline.
 *
 * This class eliminates runtime allocation overheads by packing all underlying modules into a
 * contiguous `std::tuple`. Lifecycle functions (`prepare`, `reset`, `process`, and `setPositionInfo`)
 * are executed sequentially across all nodes using unrolled compile-time loop expansions.
 *
 * It provides a powerful parameter reflection driver (`createParameters`) that matches the
 * sequential type signature of your processors, dynamically assembling an interconnected
 * hierarchy of nested parameter trees for the host DAW.
 *
 * @tparam Processors Variadic list of class types to compose into the serial audio lane.
 *                    Each type must expose standard JUCE-style `prepare`, `reset`, `process`,
 *                    and `createParameters` interfaces.
 */
template <typename... Processors>
class ProcessorSequence
{
public:
    // Enforce that the sequence must contain at least one processor module
    static_assert (sizeof...(Processors) > 0, "ProcessorSequence must be instantiated with at least one Processor type!");

	struct Parameters : public sjf::helpers::AudioParametersBase
	{
		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName, bool supportsChildSubPresets_)
		{
			return ParameterFactory::create(factoryID, factoryName, true, supportsChildSubPresets_);
		}

		private:
			std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String&, const juce::String&) override
			{
				jassertfalse;
				return nullptr;
			}

	} parameters;


	explicit ProcessorSequence(const bool allowChildSubPresets = true)
	: supportsChildSubPresets(allowChildSubPresets)
	{}


    /**
        Creates a parent ParameterFactory and recursively builds nested sub-factories
        for each processor in the sequence.

        Accepts any combination of SubFactoryConfig objects or nested NestedConfig tokens
        matching the architectural tree of your processors.
    */
    template <typename... Configs>
    std::unique_ptr<ParameterFactory> createParameters (
        const juce::String& factoryID,
        const juce::String& factoryName,
        Configs&&... subConfigs)
    {
        static_assert (sizeof...(Configs) == sizeof...(Processors),
            "The number of configuration parameters must match the number of processors!");

        auto mainFactory = parameters.createParameters (factoryID, factoryName, supportsChildSubPresets);

        if (mainFactory == nullptr)
        {
            jassertfalse;
            return nullptr;
        }

        auto configTuple = std::forward_as_tuple (std::forward<Configs> (subConfigs)...);

        [&]<std::size_t... Is>(std::index_sequence<Is...>)
        {
            (processor_sequence::invokeCreateParameters (
                std::get<Is> (processors),
                mainFactory.get(),
                std::forward<std::tuple_element_t<Is, decltype(configTuple)>> (std::get<Is> (configTuple))
             ), ...);
        }(std::make_index_sequence<sizeof...(Processors)>{});

		sjf::helpers::functions::utilities::forEach(processors, [&](auto& processor) { addChildParameters(processor); });

        return mainFactory;
    }

    //==============================================================================
    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
    	spec = spec_;
	    sjf::helpers::functions::utilities::forEach (processors, [&](auto& proc) { proc.prepare (spec); }); reset();
    }

    void reset()
    {
	    sjf::helpers::functions::utilities::forEach (processors,[](auto& proc) { proc.reset(); });
    }

    template <typename ProcessContext>
    void process (const ProcessContext& context)
    {
		if constexpr(ProcessContext::usesSeparateInputAndOutputBlocks())
		{
			context.getOutputBlock().copyFrom(context.getInputBlock());
			const auto contextReplacing = juce::dsp::ProcessContextReplacing<float>{context.getOutputBlock()};
			processInternal(contextReplacing);
		}
		else
		{
			processInternal (context);
		}
    }

    //==============================================================================
    /** Access an individual processor by index at compile-time */
    template <size_t Index> [[nodiscard]] decltype(auto) get() noexcept       { return std::get<Index> (processors); }
    template <size_t Index> [[nodiscard]] decltype(auto) get() const noexcept { return std::get<Index> (processors); }

    void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo_)
    {
    	positionInfo = positionInfo_;
    }

	int getLatencySamples()
    {
    	auto sum = 0;
    	sjf::helpers::functions::utilities::forEach (processors,[&](auto& proc){ sum += sjf::optional_calls::getLatencySamples(proc); });
    	return sum;
    }


	void attachToState (juce::ValueTree& parentTree)
    {
    	sjf::helpers::functions::utilities::forEach (processors,[&](auto& proc){
    		sjf::optional_calls::attachToState(proc, parentTree);
    	});
    }

	void attachAPVTS(juce::AudioProcessorValueTreeState& apvts)
	{
		sjf::helpers::functions::utilities::forEach(processors,[&](auto& proc){
			sjf::optional_calls::attachAPVTS(proc, apvts);
		});
	}

	void pushMidiBuffer(const juce::MidiBuffer& midiBuffer)
	{
		helpers::functions::utilities::forEach(processors, [&midiBuffer](auto& proc){
			optional_calls::pushMidiBuffer(proc, midiBuffer);
		});
	}

private:
	template<typename Processor>
	void addChildParameters(Processor& processor)
	{
		if constexpr( requires {processor.parameters;})
			parameters.addChildParameters(&processor.parameters);
	}

	template<typename ProcessContext>
	void processInternal(const ProcessContext& context)
	{
		auto latency_ = 0;

		sjf::helpers::functions::utilities::forEach (processors,[&](auto& proc){
			const auto pos = sjf::helpers::functions::utilities::advancePositionInfo(positionInfo, -latency_, spec); // negative, as input is delayed by the previous processors' latency

			sjf::optional_calls::setPositionInfo(proc, pos);

			proc.process (context);

			latency_ += sjf::optional_calls::getLatencySamples(proc);
		});
	}
    //==============================================================================
    std::tuple<Processors...> processors;

	juce::AudioPlayHead::PositionInfo positionInfo{};
	juce::dsp::ProcessSpec spec{};
	const bool supportsChildSubPresets{true};
};

}