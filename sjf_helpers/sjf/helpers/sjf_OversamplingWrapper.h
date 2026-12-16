/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */

//
// Created by Simon Fay on 14/07/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>
#include <sjf/helpers/sjf_ChunkedWrapper.h>
#include "sjf_OptionalCalls.h"

namespace sjf::helpers
{
    /**
     * @brief A compile-time wrapper that adds dynamic, runtime-configurable oversampling
     *        to any compatible DSP processor.
     *
     * This wrapper transparently handles the upsampling, downsampling, and block sizing requirements
     * of a nested `Processor` instance. It leverages the `AudioParametersBase` architecture to watch
     * for live host changes to the oversampling factor or filter choices.
     *
     * If a parameter change is intercepted at the boundary of a processing block, the wrapper
     * dynamically tears down and reinitializes the underlying `juce::dsp::Oversampling` object
     * and recalculates the upsampled `juce::dsp::ProcessSpec` allocations on-the-fly.
     *
     * @tparam Processor A DSP class type that implements the standard JUCE lifecycle methods:
     *                   `prepare(const juce::dsp::ProcessSpec&)`, `reset()`, and `process(const Context&)`.
     *                   And also provides a std::unique_ptr<ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) method
     *                      (see @sjf::helpers::DummyProcessor)
     */
    template <typename Processor>
    class OversamplingWrapper
    {
    public:
        struct Parameters : sjf::helpers::AudioParametersBase
        {
            ChoiceState ratio, filterType;
            std::unique_ptr<ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
            {
                auto factory = ParameterFactory::create (factoryID, factoryName);
                const auto attributes = AudioParameterChoiceAttributes {}.withAutomatable(false);
            	auto ratioMapping = [this, max = 48000.0 * std::pow(2.0, 4.0)](int i){
            		while (spec.sampleRate * std::pow(2.0, i) > max && i > 0)
            			i--;
            		return i;
            	};
                auto p = createTrackedParameter(*factory, ratio, "Ratio", "Ratio",{"Off", "2X", "4X", "8X", "16X"}, 0, ratioMapping, attributes);
            	sjf::helpers::ParameterFactory::setTooltip(p, "The oversampling factor. Higher values reduce aliasing but use more CPU.");
            	if (auto m = dynamic_cast<parameters::ParameterBase*>(p))
            		m->setModulatable(false);
                p = createTrackedParameter(*factory, filterType, "FilterType", "Filter Type", {"FIR Equiripple", "IIR Polyphase"}, 0, {}, attributes);
            	sjf::helpers::ParameterFactory::setTooltip(p, "FIR: linear phase, but more latency. IIR: less latency, but not linear phase.");
            	if (auto m = dynamic_cast<parameters::ParameterBase*>(p))
            		m->setModulatable(false);
                return factory;
            }

        } parameters;

        template <typename... Args>
        OversamplingWrapper (Args&&... args) : processor (std::forward<Args> (args)...)
        {
        	midiBuffer.ensureSize(4096);
        }

        /** Initialises the processor and internal specs. */
        void prepare (const juce::dsp::ProcessSpec& spec_) noexcept
        {
            spec = spec_;
        	parameters.prepare(spec);
            createOversampling();
            prepareProcessorUpsampled();

            reset();
        }
        void reset () noexcept
        {
            if (parameters.checkForStateChange() || !oversampling)
            {
                parameters.reset();
                createOversampling();
                prepareProcessorUpsampled();
            }
            else
            {
                oversampling->reset();
                latencyPadding.reset();
            }
            processor.reset();

        }

        template <typename ProcessContext>
        void process (const ProcessContext& context) noexcept
        {
            if (parameters.checkForStateChange())
            {
                parameters.reset();
                createOversampling();
                prepareProcessorUpsampled();
            }
            if (parameters.ratio.currentValue != 0 /* OFF!!! */)
            {
                auto upsampledBlock = oversampling->processSamplesUp(context.getInputBlock());
                juce::dsp::ProcessContextReplacing<float> upsampledContext{upsampledBlock};
                processor.process(upsampledContext);

                // after processing, as the processor may have changed its latency
                const auto factor = static_cast<int>(oversampling->getOversamplingFactor());
                const auto processorLatency = sjf::optional_calls::getLatencySamples(processor);
                if (const auto padding = (factor - processorLatency % factor) % factor; padding > 0)
                {
                    latencyPadding.setDelay(static_cast<float>(padding));
                    latencyPadding.process(upsampledContext);
                }

                oversampling->processSamplesDown(context.getOutputBlock());
            }
            else
            {
                processor.process(context);
            }
        }

        std::unique_ptr<ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
        {
            auto factory = processor.createParameters (factoryID, factoryName);
            factory->addChildFactory(parameters.createParameters (factoryID + "OS", factoryName + " Oversampling"));
            return factory;
        }

    	template <typename... Args>
		std::unique_ptr<ParameterFactory> createParameters (
			const juce::String& factoryID,
			const juce::String& factoryName,
			Args&&... configArgs)
        {
        	// Simply unpacks everything and forwards the arguments down to the child processor
        	auto factory = processor.createParameters (factoryID,
											   factoryName,
											   std::forward<Args> (configArgs)...);
        	factory->addChildFactory(parameters.createParameters (factoryID + "OS", factoryName + " Oversampling"));

        	parameters.addChildParameters(&processor.parameters);

        	return factory;
        }

        [[nodiscard]] Processor& getProcessor() noexcept { return processor; }
        [[nodiscard]] const Processor& getProcessor() const noexcept { return processor; }

        void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
        {
            sjf::optional_calls::setPositionInfo(processor, positionInfo);
        }

    	int getLatencySamples()
        {
        	const auto processorLatency = sjf::optional_calls::getLatencySamples(processor);
        	if (!oversampling)
        		return processorLatency;

        	// processor latency is in upsampled samples, so round up to match latencyPadding
        	const auto factor = static_cast<int>(oversampling->getOversamplingFactor());
        	return static_cast<int>(oversampling->getLatencyInSamples()) + (processorLatency + factor - 1) / factor;
        }

    	void attachToState (juce::ValueTree& parentTree)
        {
        	sjf::optional_calls::attachToState(processor, parentTree);
        }

        void attachAPVTS(juce::AudioProcessorValueTreeState& apvts) { sjf::optional_calls::attachAPVTS(processor, apvts); }

    	void pushMidiBuffer(const juce::MidiBuffer& midiBuffer_)
        {
        	midiBuffer.clear();
        	for (auto event : midiBuffer_)
        	{
        		midiBuffer.addEvent(event.getMessage(), static_cast<int>(std::round(event.samplePosition * std::pow(2.0f, parameters.ratio.currentValue))));
        	}

			optional_calls::pushMidiBuffer(processor, midiBuffer);
        }
    private:
        void createOversampling()
        {
            oversampling = std::make_unique<juce::dsp::Oversampling<float>>(spec.numChannels, parameters.ratio.currentValue, static_cast<juce::dsp::Oversampling<float>::FilterType>(parameters.filterType.currentValue));
            oversampling->initProcessing(spec.maximumBlockSize);
        	oversampling->setUsingIntegerLatency(true);
        }

        void prepareProcessorUpsampled()
        {
            auto upsampledSpec = spec;
            upsampledSpec.sampleRate *= std::pow(2, parameters.ratio.currentValue);
            upsampledSpec.maximumBlockSize *= static_cast<uint32>(std::pow(2, parameters.ratio.currentValue));
            processor.prepare (upsampledSpec);
            latencyPadding.prepare (upsampledSpec);
        }

        std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
        Processor processor;
        // pads the processor's latency to a whole number of samples at the original rate (max needed is 15, at 16x)
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> latencyPadding{15};
        juce::dsp::ProcessSpec spec{};
    	juce::MidiBuffer midiBuffer;
    };
}
