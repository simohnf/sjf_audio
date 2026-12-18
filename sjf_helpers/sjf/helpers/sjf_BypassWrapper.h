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
#include <sjf/helpers/sjf_SharedStrings.h>

#include "sjf_AsyncCallbackInvoker.h"
#include "sjf_OptionalCalls.h"
#include "sjf_SoloSet.h"

namespace sjf::helpers
{
/**
 * @brief Configuration tags used to customise the behaviour and parameter set of sjf::helpers::BypassWrapper at compile time.
 *
 * Passing these tags into the BypassWrapper template parameter pack selectively enables parameters
 * and internal signal calculation logic (such as smooth dry/wet mixing, soft bypassing, or total muting)
 * with zero runtime overhead.
 */
namespace bypass_wrapper_config
{
    /** @brief Configuration tag enabling a soft-bypass control parameter with a click-free 50ms ramp transition. */
    struct Bypass{};
	/** @brief Configuration tag enabling a soft-bypass control parameter with a click-free 50ms ramp transition, Opposite of Bypass. */
	struct OnOff{};

    /** @brief Configuration tag enabling an adjustable Dry/Wet Mix parameter using constant-power crossfading curves. */
    struct Mix{};

	/** @brief Configuration tag enabling an adjustable Dry/Wet Mix parameter using constant-power crossfading curves. */
	template<float DefaultLevel = 100.0f>
	struct DefaultMixLevel
	{
		static_assert(DefaultLevel >= 0.0f && DefaultLevel <= 100.0f, "Default mix level must be in the range [0, 100]%");
		static constexpr float defaultLevel = DefaultLevel;
	};

    /** @brief Configuration tag enabling a hard mute switch parameter with a 50ms gain ramp down. */
    struct Mute{};

    /** @brief Configuration tag enabling a solo, requires an enclosing processor that has a SoloSet, see @MultiCrossoverWrapper. */
    struct Solo{};

    /** @brief Configuration tag disabling auto reset of processor when muted bypassed. */
    struct SoftBypass{};
}

/**
 * @brief A compile-time configurable wrapper that adds smooth bypassing, mixing, and muting capabilities to any DSP processor.
 *
 * The `BypassWrapper` wraps a raw mono or multi-channel DSP processor and overlays mixing controls
 * without modifying the wrapped class's core DSP code. By evaluating the template configurations,
 * it conditionally instantiates and updates target parameters (`Bypass`, `Mix`, `Mute`).
 *
 *
 * @tparam Processor The underlying DSP class to wrap (which must implement standard `prepare()`, `reset()`,
 *                   `process()`, and `createParameters()` interfaces).
 * @tparam Configs A variadic parameter pack consisting of configuration tags from `bypass_wrapper_config`.
 */
template <typename Processor, typename... Configs>
class BypassWrapper
{
    static constexpr auto hasBypass = helpers::functions::utilities::configurationAvailable<bypass_wrapper_config::Bypass, Configs...>;
    static constexpr auto hasOnOff = helpers::functions::utilities::configurationAvailable<bypass_wrapper_config::OnOff, Configs...>;
	static_assert(!(hasBypass&&hasOnOff), "You can't have both Bypass and OnOff");

	using DefaultMixLevel_ = bypass_wrapper_config::DefaultMixLevel<>;
	using DefaultMixLevel = helpers::functions::utilities::find_value_instantiation_of_t<			bypass_wrapper_config::DefaultMixLevel,
																									DefaultMixLevel_,
																									Configs...
																								 >;
    static constexpr auto hasMix		= helpers::functions::utilities::configurationAvailable<bypass_wrapper_config::Mix, Configs...>;
    static constexpr auto hasMute		= helpers::functions::utilities::configurationAvailable<bypass_wrapper_config::Mute, Configs...>;
    static constexpr auto forceReset	= !helpers::functions::utilities::configurationAvailable<bypass_wrapper_config::SoftBypass, Configs...>;
    static constexpr auto hasSolo		= helpers::functions::utilities::configurationAvailable<bypass_wrapper_config::Solo, Configs...>;
public:
    BypassWrapper() = default;
    ~BypassWrapper() = default;

    /**
        Nested Parameters class matching the DummyProcessor structural layout.
    */
    struct Parameters : public helpers::AudioParametersBase
    {
        FloatState mix;
        BoolState bypass, mute, solo;

        std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String&, const juce::String&) override
        {
            using namespace bypass_wrapper_config;
            if (targetFactory)
            {
                /// we insert the parameters into the processors parameter tree,
                /// BUT The BypassWrapper::Parameters struct handles smoothing/reset etc the


                if constexpr (hasBypass)
                {
                    auto p = createTrackedParameter (*targetFactory, bypass, bypass_wrapper::strings::bypass, bypass_wrapper::strings::bypass, defaultBypassState);
                	ParameterFactory::setTooltip(p, "Bypass/activate this processor.");
                }
            	else if constexpr (hasOnOff)
            	{
            		auto p = createTrackedParameter (*targetFactory, bypass, bypass_wrapper::strings::on, bypass_wrapper::strings::on, defaultOnState, [](const bool x){ return !x;});
            		ParameterFactory::setTooltip(p, "Turn this processor on/off.");
            	}
                else
                {
                    bypass.currentValue = false;
                }

                if constexpr (hasMute)
                {
                    auto p = createTrackedParameter (*targetFactory, mute, bypass_wrapper::strings::mute, bypass_wrapper::strings::mute, false);
                	ParameterFactory::setTooltip(p, "Mute this processor.");
                }
                else
                {
                    mute.currentValue = false;
                }

            	if constexpr (hasMix)
            	{
            		auto p = createTrackedPercentParameter(*targetFactory, mix, bypass_wrapper::strings::mix, bypass_wrapper::strings::mix, 0.0f, 100.0f, 50.0f, DefaultMixLevel::defaultLevel);
            		ParameterFactory::setTooltip(p, "Set the mix of dry/wet signals for this processor (100% means fully wet).");
            	}
            	else
            	{
            		mix.currentValue = 1.0f;
            	}

            	if constexpr (hasSolo)
            	{
            		soloParam = createTrackedParameter (*targetFactory, solo, bypass_wrapper::strings::solo, bypass_wrapper::strings::solo, false);
            		ParameterFactory::setTooltip(soloParam, "Solo this processor.");
            	}
            }
            else
            {
                jassertfalse;
            }

            targetFactory = nullptr;

            return std::unique_ptr<helpers::ParameterFactory>{nullptr};
        }

        void setParameterFactory(ParameterFactory* factoryToUse)
        {
            targetFactory = factoryToUse;
        }

    	/** Sets the Bypass parameter's default (false unless set). Must be called before createParameters. */
    	void setDefaultBypassState(const bool shouldBeBypassed) requires hasBypass
        {
	        defaultBypassState = shouldBeBypassed;
        }

    	/** Sets the On parameter's default (false unless set). Must be called before createParameters. */
    	void setDefaultOnState(const bool shouldBeOn) requires hasOnOff
        {
	        defaultOnState = shouldBeOn;
        }

    	void attachToSoloSet(SoloSet* soloSet_) const
        {
	        if constexpr (hasSolo)
	        {
		        if (soloParam)
		        {
		        	soloSet_->addToSoloSet(soloParam);
		        }
	        	else
	        	{
	        		jassertfalse;
	        	}
	        }
        }

    private:
        ParameterFactory* targetFactory{nullptr};
    	bool defaultBypassState{false}, defaultOnState{false};
    	RangedAudioParameter* soloParam{nullptr};
    } parameters;

    //==============================================================================
    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
        spec = spec_;
        processor.prepare (spec);
        parameters.prepare (spec);
        wetRamp.reset(spec.sampleRate, 0.1); // 50ms
        dryRamp.reset(spec.sampleRate, 0.1); // 50ms

        inputBuffer.setSize(static_cast<int>(spec.numChannels), static_cast<int>(spec.maximumBlockSize));

    	// OversamplingWrapper can call prepare on the audio thread, where the resize may be running
    	if (!needsResize || juce::MessageManager::existsAndIsCurrentThread())
    	{
    		latencyDelay.prepare(spec);
    		latencyDelay.setMaximumDelayInSamples(getLatencySamples() * 2 + 10);
    	}
        reset();
    }

    void reset()
    {
        processor.reset();
        parameters.reset();
        dryRamp.setCurrentAndTargetValue(getDryTargetLevel());
        wetRamp.setCurrentAndTargetValue(getWetTargetLevel());
    	if (!needsResize)
    		latencyDelay.reset();
    }

    //==============================================================================
    template <typename ProcessContext>
    void process (const ProcessContext& context) noexcept
    {
        const auto& inputBlock = context.getInputBlock();
        auto& outputBlock      = context.getOutputBlock();

    	const auto numSamples = outputBlock.getNumSamples();

        if (context.isBypassed)
        {
            jassertfalse; // This should never happen! Top level processor needs to handle host setting bypass
        }

        if (!wetRamp.isSmoothing() && !dryRamp.isSmoothing())
        {
        	parameters.reset(); // we handle smoothing manually
            wetRamp.setTargetValue(getWetTargetLevel());
            dryRamp.setTargetValue(getDryTargetLevel());
        }

        if (!wetRamp.isSmoothing() && !dryRamp.isSmoothing() && juce::approximatelyEqual(wetRamp.getCurrentValue(), 0.0f))
        {
        	if constexpr (forceReset)
        	{
        		if (processorNeedsReset)
        			processor.reset();
        	}

        	processorNeedsReset = false;

        	if constexpr (ProcessContext::usesSeparateInputAndOutputBlocks())
        		outputBlock.copyFrom(inputBlock);

        	juce::dsp::ProcessContextReplacing<float> delayContext(outputBlock);

			delayDrySignal(delayContext);

        	if (dryRamp.getCurrentValue() < 1.0f)
				outputBlock.multiplyBy(dryRamp.getCurrentValue());

            wetRamp.skip(static_cast<int>(inputBlock.getNumSamples()));
        }
        else
        {
        	processorNeedsReset = true;

            juce::dsp::AudioBlock<float> _block(inputBuffer);
        	auto dryBlock = _block.getSubBlock(0, numSamples);

            dryBlock.copyFrom(inputBlock);
        	juce::dsp::ProcessContextReplacing<float> delayContext(dryBlock);
            processor.process (context);
        	delayDrySignal(delayContext); // after processing, as the processor may have changed its latency
            dryBlock.multiplyBy(dryRamp);
            outputBlock.multiplyBy(wetRamp);
            outputBlock.add(dryBlock);
        }
    }

    //==============================================================================
    /**
        Generates the internal processor's parameter factory, hands it to our local
        parameters object to append the bypass state, and cleans up the transient pointer.
    */
    template <typename... Args>
    std::unique_ptr<helpers::ParameterFactory> createParameters (
        const juce::String& factoryID,
        const juce::String& factoryName,
        Args&&... configArgs)
    {
        // 1. Ask the wrapped processor to generate its parameter factory layout first
        auto factory = processor.createParameters (factoryID, factoryName, std::forward<Args> (configArgs)...);

        if (factory == nullptr)
        {
            jassertfalse;
            return nullptr;
        }

        parameters.setParameterFactory (factory.get());

        parameters.createParameters (factoryID, factoryName);

    	addChildParameters ();
    	// parameters.addChildParameters(&processor.parameters);

        return factory;
    }

    //==============================================================================
    [[nodiscard]] Processor& getProcessor() noexcept { return processor; }
    [[nodiscard]] const Processor& getProcessor() const noexcept { return processor; }

    void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
    {
        sjf::optional_calls::setPositionInfo(processor, positionInfo);
    }

	int getLatencySamples()
    {
    	return sjf::optional_calls::getLatencySamples(processor);
    }

	void attachToState (juce::ValueTree& parentTree)
    {
    	sjf::optional_calls::attachToState(processor, parentTree);
    }

	void attachAPVTS(juce::AudioProcessorValueTreeState& apvts) { sjf::optional_calls::attachAPVTS(processor, apvts); }

	void attachToSoloSet (SoloSet* soloSet_)
    {
	    if constexpr (hasSolo)
	    {
		    soloSet = soloSet_;
	    	parameters.attachToSoloSet(soloSet);
	    }
    	else
    	{
    		DBG("BypassWrapper: attachToSoloSet called, but this instance does not have bypass_wrapper_config::Solo tag.");
    	}
    }

	void pushMidiBuffer(const juce::MidiBuffer& midiBuffer)
    {
    	sjf::optional_calls::pushMidiBuffer(processor, midiBuffer);
    }
private:

	void delayDrySignal(const juce::dsp::ProcessContextReplacing<float>& context)
	{
		if (needsResize)
		{
			context.getOutputBlock().clear();
			return;
		}

		const auto latency = getLatencySamples();

		if (latency == 0)
		{
			latencyDelay.setDelay(0.0f);
			return;
		}

		if (juce::exactlyEqual(latencyDelay.getDelay(), 0.0f))
			latencyDelay.reset(); // wasn't running, so contents are stale

		if (latency > latencyDelay.getMaximumDelayInSamples())
		{
			needsResize = true;
			asyncCallback.triggerUpdate();
			context.getOutputBlock().clear();
			return;
		}

		latencyDelay.setDelay(static_cast<float>(latency));
		latencyDelay.process(context);
	}

	void addChildParameters()
	{
		if constexpr( requires {processor.parameters;})
			parameters.addChildParameters(&processor.parameters);
	}

    float getWetTargetLevel()
    {
        if constexpr (hasMute)
            if (parameters.mute.currentValue)
                return 0.0f;

    	if constexpr (hasSolo)
    	{
    		jassert(soloSet);
    		if (soloSet && !parameters.solo.currentValue && soloSet->numberOfActiveSolos() > 0)
    			return 0.0f;
    	}

        if constexpr (hasBypass || hasOnOff)
            if (parameters.bypass.currentValue)
                return 0.0f; // Bypassed = no wet signal

        if constexpr (hasMix)
            return std::sqrt (parameters.mix.currentValue);

        return 1.0f;
    }

    float getDryTargetLevel()
    {
        if constexpr (hasMute)
            if (parameters.mute.currentValue)
                return 0.0f;



        if constexpr (hasBypass || hasOnOff)
            if (parameters.bypass.currentValue)
                return 1.0f;

    	if constexpr (hasSolo)
    	{
    		jassert(soloSet);
    		if (soloSet && !parameters.solo.currentValue && soloSet->numberOfActiveSolos() > 0)
    		{
    			// Parallel: Mute dry path completely
    			// Serial: Force dry path to unity (1.0) to pass signal through
    			return soloSet->isParallelSolo() ? 0.0f : 1.0f;
    		}
    	}

        if constexpr (hasMix)
            return std::sqrt (1.0f - parameters.mix.currentValue);

        return 0.0f;
    }


    juce::dsp::ProcessSpec spec{};
    Processor processor;

    juce::AudioBuffer<float> inputBuffer;
    juce::LinearSmoothedValue<float> wetRamp, dryRamp;
	juce::dsp::DelayLine<float> latencyDelay;
	std::atomic<bool> needsResize{false}; // true: the audio thread mustn't touch the delay line

	bool processorNeedsReset{false};

	using Callback = std::function<void()>;
	std::shared_ptr<int> guard = std::make_shared<int>(42);
	sjf::helpers::AsyncCallbackInvoker<Callback> asyncCallback{
		[this, safeGuard = std::weak_ptr(guard)](){
			if (!safeGuard.expired())
			{
				// the line starts tiny (10 samples with no latency), so jump to 4096 before doubling
				latencyDelay.setMaximumDelayInSamples(jmax(4096, latencyDelay.getMaximumDelayInSamples() * 2));
				needsResize = false; // must be last
			}
		}};

	[[maybe_unused]] SoloSet* soloSet{nullptr};
};

}