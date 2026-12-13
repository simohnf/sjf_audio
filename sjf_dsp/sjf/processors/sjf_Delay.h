/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */

//
// Created by Simon Fay on 10/07/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>
#include <sjf/helpers/sjf_DelayLine.h>

#include "sjf_Filter_juce.h"
#include "sjf/helpers/sjf_DCBlock.h"
#include "sjf/helpers/sjf_ProcessDuplicator.h"
#include <sjf/processors/Waveshaper/sjf_WaveshaperTypeProvider.h>
#include "sjf/oscillators/LFO/sjf_LFO.h"
#include <sjf/helpers/sjf_BypassWrapper.h>

namespace sjf::dsp
{
/**
 * @brief Configuration tags used to customise the features of sjf::dsp::Delay at compile time.
 *
 * Passing these tags into the Delay template parameter pack selectively enables parameters,
 * internal processors, and DSP routing options with zero runtime overhead.
 */
namespace delay_config
{
    /** @brief Forces the delay processor to run in single-channel mono mode. */
    struct Mono{};

    /** @brief Enables independent delay time offsets (percentage-based scaling) per channel. */
    struct Offset{};

    /** @brief Enables a feedback path for repeating echoes, complete with a smooth parameter control. */
    struct Feedback{};

    /** @brief Enables ping-pong style stereo echo routing (requires stereo mode). */
    struct PingPong{};

    /** @brief Inserts an internal State Variable Filter (SVF) directly into the feedback loop. */
    struct Filter{};

    /** @brief Enables pitch-shifting delay lines for micro-tonal pitch detuning per channel. */
    struct Detune{};

    /** @brief Switches the delay time controls to synchronise with the host tempo (musical grid). */
    struct TempoSync{};

	/** @brief Configuration tag enabling configuration of synced rates used.
	 * NOTE: must adhere to layout as per DefaultSyncedRatesProvider
	 * NOTE: including this will automatically enable tempo syncing, without the need to include TempoSync tag
	 */
	template<typename SyncRatesProvider>
	struct SyncRates : public SyncRatesProvider{};

    /** @brief Enables a parameter to link the delay timings of both stereo channels together. */
    struct Link{};

    /** @brief Enables a overriding of the default min, max, default, and centre values for delay time. */
    template<float minMS = 1.0f, float maxMS = 5000.0f,  float defaultMS = 500.0f, float skew = 1000.0f>
    struct TimeValues
    {
        static constexpr float minTimeMS       = minMS;
        static constexpr float maxTimeMS       = maxMS;
        static constexpr float defaultTimeMS   = defaultMS;
        static constexpr float skewForCentre   = skew;
    };
}

/**
 * @brief A highly flexible, compile-time optimized stereo/mono delay line processor.
 *
 * The `Delay` class utilizes modern template metaprogramming techniques to parse features
 * directly out of its variadic parameter pack. It accepts structural configuration flags from the
 * `delay_config` namespace alongside fully instantiated processing engines.
 *
 * ### Advanced Ecosystem Component Resolution:
 *
 * 1. **Dynamic LFO Modulation Engine Detection:**
 *    Instead of relying on a simplified boolean flag layout, this class introspects its template
 *    parameters using `has_any_instantiation`. If any configured instance of **sjf::dsp::oscillators::lfo::LFO**
 *    is found inside the template parameters, `hasModulation` evaluates to `true`. The delay line will then
 *    extract the precise type mapping automatically to instantiate the underlying LFO engine. This engine
 *    modulates the fractional delay time pointers on a per-sample basis for chorus, flanging, or vibrato effects.
 *
 * 2. **Dynamic Feedback Loop Saturation Detection:**
 *    The class searches the parameter pack for an instantiation of the **sjf::dsp::waveshaper::WaveshaperTypeProvider**
 *    container. If discovered, `hasSaturation` evaluates to `true` and the type map is drawn out. This integrates the
 *    waveshaper provider's multi-algorithmic clipping/saturation layers directly into the delay lines feedback accumulation path.
 *    If missing, it safe-defaults to a clean `WaveshaperTypeProvider<sjf::dsp::waveshaper::None>` profile.
 *
 * ### Example Configurations:
 * @code
 * // Example 1: High-performance, clean stereo digital delay (No LFO or Saturation)
 * using DigitalDelay = sjf::dsp::Delay<
 *     sjf::dsp::delay_config::Feedback,
 *     sjf::dsp::delay_config::Filter
 * >;
 *
 * // Example 2: Vintage modulated tape echo featuring internal LFO and warm saturation choices
 * using CustomLFO = sjf::dsp::oscillators::lfo::LFO<
 *     sjf::dsp::oscillators::lfo::DefaultWaveformProvider,
 *     sjf::dsp::oscillators::lfo::lfo_config::PhaseOffset
 * >;
 * using CustomSaturator = sjf::dsp::waveshaper::WaveshaperTypeProvider<Tape, SoftClip>;
 *
 * using ModulatedTapeEcho = sjf::dsp::Delay<
 *     sjf::dsp::delay_config::Feedback,
 *     sjf::dsp::delay_config::PingPong,
 *     CustomLFO,       // Instantiated LFO config type activates modulation
 *     CustomSaturator  // Instantiated Waveshaper type activates saturation options
 * >;
 * @endcode
 *
 * @tparam Configurations A variadic parameter pack containing `delay_config` tags, an optional
 *                        `sjf::dsp::oscillators::lfo::LFO` template type instantiation, and an optional
 *                        `sjf::dsp::waveshaper::WaveshaperTypeProvider` template type instantiation.
 *                        NOTE: This processor only works with STATELESS saturation algorithms...
 */
template<typename ... Configurations>
class Delay
{
public:

    static constexpr auto ModulationDepthScale = 0.499f;

    static constexpr auto hasMono = sjf::helpers::functions::utilities::configurationAvailable<delay_config::Mono, Configurations...>;
    static constexpr auto NUM_CHANNELS = hasMono ? 1 : 2;



    static constexpr auto hasOffset = sjf::helpers::functions::utilities::configurationAvailable<delay_config::Offset, Configurations...>;
    static constexpr auto hasFeedback = sjf::helpers::functions::utilities::configurationAvailable<delay_config::Feedback, Configurations...>;
    static constexpr auto hasPingPong = sjf::helpers::functions::utilities::configurationAvailable<delay_config::PingPong, Configurations...>;
    static constexpr auto hasFilter = sjf::helpers::functions::utilities::configurationAvailable<delay_config::Filter, Configurations...>;
    static constexpr auto hasDetune = sjf::helpers::functions::utilities::configurationAvailable<delay_config::Detune, Configurations...>;
    static constexpr auto hasLink = sjf::helpers::functions::utilities::configurationAvailable<delay_config::Link, Configurations...>;

	using SyncedRatesProvider = sjf::helpers::functions::utilities::find_instantiation_of_t<delay_config::SyncRates,
																							delay_config::SyncRates<helpers::DefaultSyncRatesProvider>,
																							Configurations...>;

	static constexpr auto hasTempoSync =   helpers::functions::utilities::has_any_instantiation<delay_config::SyncRates, Configurations...>
										|| helpers::functions::utilities::configurationAvailable<delay_config::TempoSync, Configurations...>;

    static constexpr auto hasModulation = sjf::helpers::functions::utilities::has_any_instantiation<sjf::dsp::oscillators::lfo::LFO, Configurations...>;
    using LFO = sjf::helpers::functions::utilities::find_instantiation_of_t<
                                                                                sjf::dsp::oscillators::lfo::LFO,
                                                                                helpers::functions::utilities::DummyStruct,
                                                                                Configurations...
                                                                            >;

    static constexpr auto hasSaturation = sjf::helpers::functions::utilities::has_any_instantiation<sjf::dsp::waveshaper::WaveshaperTypeProvider, Configurations...>;
    using Saturation = sjf::helpers::functions::utilities::find_instantiation_of_t <
                                                                                        sjf::dsp::waveshaper::WaveshaperTypeProvider,
                                                                                        sjf::dsp::waveshaper::WaveshaperTypeProvider<sjf::dsp::waveshaper::None>,
                                                                                        Configurations...
                                                                                    >;

    using Filter = sjf::helpers::BypassWrapper<sjf::dsp::SVF<FixedFilterType::LowPass, true>, helpers::bypass_wrapper_config::Bypass>;
    using DelayLine = std::conditional_t<hasDetune, sjf::helpers::PitchShiftDelayLine<>, sjf::helpers::DelayLine>;

    using DefaultTimes = delay_config::TimeValues<>;
    using DelayTimes = sjf::helpers::functions::utilities::find_value_instantiation_of_t<
                                                                                             delay_config::TimeValues,
                                                                                             DefaultTimes,
                                                                                             Configurations...
                                                                                         >;

    struct Parameters : public helpers::AudioParametersBase
    {
        using Duration = helpers::SyncedDurationParameter<SyncedRatesProvider>;
        std::array<FloatState, NUM_CHANNELS> times, detunes, offsets;
        FloatState feedback, drive;
        BoolState link, pingPong, saturation;
        std::array<BoolState, NUM_CHANNELS> tempoSyncs;
        std::array<ChoiceState, NUM_CHANNELS> syncedNumerators, syncedDenominators;
        ChoiceState saturationType;

        std::array<Duration, NUM_CHANNELS> delayTimes;

        Parameters() :
        delayTimes(Duration::template createArray<NUM_CHANNELS>(times, tempoSyncs, syncedNumerators, syncedDenominators,
                                                                DelayTimes::minTimeMS, DelayTimes::maxTimeMS, DelayTimes::defaultTimeMS, DelayTimes::skewForCentre))
        {}

        std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
        {
            static_assert(NUM_CHANNELS > 0, "Number of channels must be greater than 0!!!");
            auto factory = helpers::ParameterFactory::create (factoryID, factoryName, true, false);
            auto delayTimeStrings = [](){
                if constexpr(NUM_CHANNELS == 1)
                    return std::vector<String>{""};
                if constexpr (NUM_CHANNELS == 2)
                    return std::vector<String>{"Left", "Right"};
                return std::vector<String>{""};
            }();

            // Delay Times
            {
                auto createTrackedOffsetParameter = [&](helpers::ParameterFactory& factoryToUse, size_t channel){
                    auto offsetRange = NormalisableRange<float>{-33.0f, 33.0f, 0.001f};
                    offsetRange.setSkewForCentre(0.0f);
                    auto offsetMapping = [&](const float x) {
                        return std::pow(2.0f, x * 0.01f);
                    };
                    const auto offsetAttributes = juce::AudioParameterFloatAttributes{}.withLabel("%");
                	if constexpr (hasTempoSync)
                	{
                		createTrackedParameter(factoryToUse, offsets[channel], "Offset", "Offset", offsetRange, 0.0f, offsetMapping, offsetAttributes);
                	}
                	else
                	{
                		const auto& str = delayTimeStrings[channel];
                		createTrackedParameter(factoryToUse, offsets[channel], "Offset"+str.substring(0, 1), "Offset "+str, offsetRange, 0.0f, offsetMapping, offsetAttributes);
                	}
                };

                // when the channels are linked they all use the first channel's time (but still have their own offset)
                const auto addLinkCondition = [&](helpers::ParameterFactory& factoryToUse, const size_t channel, const juce::String& parameterID)
                {
                    if (hasLink && channel > 0)
                        helpers::conditional_parameters::addCondition(factoryToUse, parameterID, factoryID + "Link", false);
                };

                for (auto i = 0ul; i < NUM_CHANNELS; i++)
                {
                    auto& delayTime = delayTimes[i];
                    const auto& str = delayTimeStrings[i];

                    if constexpr (hasTempoSync)
                    {
                        auto delayFactory_ = delayTime.createParameters(factoryID+"Time" + str.substring(0, 1), factoryName + " Time " + str);
                        auto& delayFactory = *delayFactory_;

                        for (const auto p : delayFactory.getAudioProcessorParameterGroup()->getParameters(false))
                            addLinkCondition(delayFactory, i, dynamic_cast<juce::RangedAudioParameter*>(p)->getParameterID());

                    	if constexpr (hasOffset)
                    		createTrackedOffsetParameter(delayFactory, i);

                    	factory->addChildFactory(std::move(delayFactory_));

                        addTrackedChildParameters(delayTime);
                    }
                    else
                    {
                        const auto mapping = [this](const float x) { return  x * spec.sampleRate * 0.001f;};
                        const auto p = createTrackedParameter(*factory, delayTime.time, "Time" + str.substring(0, 1),  "Time " + str, delayTime.timeRange, delayTime.defaultTimeMS, mapping, Duration::getDurationAttributes());
                        addLinkCondition(*factory, i, p->getParameterID());
                        if constexpr (hasOffset)
                            createTrackedOffsetParameter(*factory, i);
                    }

                    // Detune
                    if constexpr (hasDetune)
                    {
                        auto& detune = detunes[i];
                        auto range = juce::NormalisableRange<float>{ -100.0f, 100.0f, 0.01f };
                        const auto attributes = juce::AudioParameterFloatAttributes{}   .withLabel("cents");
                        const auto mapping = [&](const float x){ return x * 0.01f;};
                        createTrackedParameter  (*factory, detune, "Detune" + str.substring(0, 1),  "Detune "+ str +" (cents)",  range, 0.0f, mapping, attributes);
                    }
                }
            }

            // Link
            if constexpr (hasLink)
            {
                if constexpr (NUM_CHANNELS > 1)
                    createTrackedParameter(*factory, link, "Link", "Link", false);
                else
                    link.currentValue = true;
            }

            // Ping Pong
            if constexpr (hasPingPong)
            {
                if constexpr (NUM_CHANNELS > 1)
                    createTrackedParameter(*factory, pingPong, "PingPong", "Ping Pong", false);
                else
                    pingPong.currentValue = false;
            }

            // Feedback
            if constexpr (hasFeedback)
            {
                const auto range = juce::NormalisableRange<float>{ 0.0f, 100.0f, 0.01f };
                const auto attributes = juce::AudioParameterFloatAttributes{}   .withLabel("%");
                const auto mapping = [&](const float x){ return x * 0.01f;};
                createTrackedParameter  (*factory, feedback, "Feedback",  "Feedback",  range, 0.0f, mapping, attributes);
            }

            // Saturation
            if constexpr (hasSaturation)
            {
                createTrackedParameter(*factory, saturation, "Saturation",  "Saturation",  false);

                createTrackedParameter(*factory, saturationType, "SaturationType", "Saturation Type", Saturation::getNames(), 0);
                const auto range = juce::NormalisableRange<float>{ 0.0f, 100.0f, 0.01f };
                const auto attributes = juce::AudioParameterFloatAttributes{}
                .withLabel("%");
                const auto mapping = [&](const float x){ return jmap(x * 0.01f, 0.01f, 1.0f);};
                createTrackedParameter  (*factory, drive, "Drive",  "Drive",  range, 0.0f, mapping, attributes);
            }

            return factory;
        }

        void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
        {
            for ( auto& dt : delayTimes)
                dt.setPositionInfo(positionInfo);
        }
    } parameters;

    Delay()
    {
        static_assert(NUM_CHANNELS > 1 || !hasPingPong, "Can't have PingPong with a mono delay");
        static_assert(NUM_CHANNELS > 1 || !hasLink, "Can't Link timings with a mono delay");
        static_assert((NUM_CHANNELS > 1 && hasLink) || hasTempoSync || !hasOffset, "Having offset when you only have time based values and one channel/no link doesn't make sense");
    }


    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
        spec = spec_;
        jassert(spec.numChannels == NUM_CHANNELS);

        parameters.prepare(spec);

        for (auto& dl : delayLine)
        {
            dl.prepare(spec);
            if constexpr (hasModulation)
                dl.setMaxDelayTimeMS((DelayTimes::maxTimeMS + DelayTimes::maxTimeMS * ModulationDepthScale + 2) * 1.5f);
        	else
        		dl.setMaxDelayTimeMS(DelayTimes::maxTimeMS + 2);
        }

        dcBlocker.prepare(spec);

        if constexpr (hasFilter)
            filter.prepare(spec);

        if constexpr (hasModulation)
            lfo.prepare(spec);

        if constexpr (hasSaturation)
            saturation.prepare(spec);


        reset();
    }

    void reset()
    {
        parameters.reset();
        for (auto& dl : delayLine)
            dl.reset();

        dcBlocker.reset();

        if constexpr (hasFilter)
            filter.reset();

        if constexpr (hasModulation)
            lfo.reset();

        if constexpr (hasSaturation)
        {
            lastSaturationType = static_cast<size_t>(parameters.saturationType.currentValue);
            saturation.reset();
        }
    }

    template <typename ProcessContext>
    void process (const ProcessContext& context) noexcept
    {
    	juce::ScopedNoDenormals noDenormals;

        parameters.checkForStateChange();

        if constexpr (hasSaturation)
        {
            const auto currentSaturationType = static_cast<size_t>(parameters.saturationType.currentValue);
            if (currentSaturationType != lastSaturationType)
                saturation.reset();
            lastSaturationType = currentSaturationType;

            if (parameters.saturation.currentValue)
                dispatchSaturation<true>(currentSaturationType, std::make_index_sequence<Saturation::numSaturators>{}, context);
            else
                dispatchSaturation<false>(currentSaturationType, std::make_index_sequence<Saturation::numSaturators>{}, context);
        }
        else
        {
			dispatchSaturation<false>(0, std::make_index_sequence<Saturation::numSaturators>{}, context);
        }


    	{
    		auto dcBlockContext = juce::dsp::ProcessContextReplacing<float>{context.getOutputBlock()};
    		dcBlocker.process(dcBlockContext);
    	}
    }

    std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
    {
        auto factory = parameters.createParameters (factoryID, factoryName);

        if constexpr (hasFilter)
            factory->addChildFactory(filter.createParameters(factoryID +"Filt", factoryName + " Filter"));

        if constexpr (hasModulation)
            factory->addChildFactory(lfo.createParameters(factoryID + "Mod", factoryName + " Modulation"));

        return factory;
    }

    void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
    {
        parameters.setPositionInfo(positionInfo);

    	if constexpr (hasModulation)
    		lfo.setPositionInfo(positionInfo);

    }

private:
	template <bool SaturationActive, std::size_t... Indices, typename ProcessContext>
	void dispatchSaturation(const size_t targetIndex, std::index_sequence<Indices...>, const ProcessContext& context) noexcept
	{
		(void)((targetIndex == static_cast<size_t>(Indices) ? (dispatchPingPong<Indices, SaturationActive>(context), true) : false) || ...);
	}

    template <size_t SaturationIndex, bool SaturationActive, typename ProcessContext>
    void dispatchPingPong (const ProcessContext& context) noexcept
    {
    	if (getPingPongActive())
			dispatchDetune<SaturationIndex, SaturationActive, true>(context);
    	else
    		dispatchDetune<SaturationIndex, SaturationActive, false>(context);
    }

	template <size_t SaturationIndex, bool SaturationActive, bool PingPong, typename ProcessContext>
	void dispatchDetune (const ProcessContext& context) noexcept
    {
    	if (getDetuneActive())
    		processInternal<SaturationIndex, SaturationActive, PingPong, true>(context);
    	else
    		processInternal<SaturationIndex, SaturationActive, PingPong, false>(context);
    }


    template <size_t SaturationIndex, bool SaturationActive, bool PingPong, bool Detune, typename ProcessContext>
    void processInternal (const ProcessContext& context) noexcept
    {
        const auto& inputBlock = context.getInputBlock();
        auto& outputBlock      = context.getOutputBlock();
        const auto numSamples  = outputBlock.getNumSamples();

        jassert (inputBlock.getNumChannels() == NUM_CHANNELS);
        jassert (outputBlock.getNumChannels() == NUM_CHANNELS);

        AudioBuffer<float> oneSampleBuffer(NUM_CHANNELS, 1);
        const auto wptrs = oneSampleBuffer.getArrayOfWritePointers();
        juce::dsp::AudioBlock<float> oneSampleBlock(oneSampleBuffer);
        const juce::dsp::ProcessContextReplacing<float> oneSampleContext(oneSampleBlock);

        const auto link = getLinkActive();

        const auto calculateInput = [&](const size_t channel, const size_t i)
        {
            if constexpr (PingPong)
            {
                const auto sumInputs = [&]()
                {
                    const auto scale = 1.0f / sqrtf(NUM_CHANNELS);
                    auto input = 0.0f;
                    for (auto c = 0; c < NUM_CHANNELS; ++c)
                        input += inputBlock.getSample(c, static_cast<int>(i));
                    input *= scale;
                    return input;
                };

                if (channel == 0)
                    return sumInputs();

                return 0.0f;
            }
            return inputBlock.getSample(static_cast<int>(channel), static_cast<int>(i));
        };

        const auto calculateWriteChannel = [&](const size_t channel)
        {
            if constexpr (PingPong)
                return channel+1 < NUM_CHANNELS ? channel+1 : 0;
            return channel;
        };

    	const auto calculateFeedback = [&](const size_t channel, const float feedback)
    	{
    		if constexpr (PingPong)
    			if(channel == 1)
					return  1.0f;
    		return feedback;
    	};

		auto lfoBlock = juce::dsp::AudioBlock<float>{};
		if constexpr(hasModulation)
		{
			lfoBlock = juce::dsp::AudioBlock<float>{lfoBuffer}.getSubBlock(0, numSamples);
			auto lfoContext = juce::dsp::ProcessContextReplacing<float>{lfoBlock};
			lfo.process(lfoContext);
		}


        for (size_t i = 0; i < numSamples; ++i)
        {
            parameters.tickSmoothers();

            const auto feedback = getFeedback();
            const auto drive = getDrive<SaturationActive>();
            const auto norm = drive > 0.0f ? saturation.template getCompensationGain<SaturationIndex, SaturationActive>(drive) : 1.0f;

            for (auto channel = 0ul; channel < NUM_CHANNELS; ++channel)
            {
                auto& sample = wptrs[channel][0];
                auto delayTime = link ? parameters.delayTimes[0].time.currentValue : parameters.delayTimes[channel].time.currentValue;
                delayTime *= getDelayTimeOffset(channel);

            	if constexpr (hasModulation)
            	{
            		delayTime += delayTime * getLFOSample(static_cast<int>(channel), static_cast<int>(i), lfoBlock);
            	}

                if constexpr (!hasDetune)
                {
	                sample = delayLine[channel].template readSample<sjf::interpolation::InterpolatorTypes::cubic>(delayTime);
                }
            	else if constexpr(!Detune)
            	{
            		sample = delayLine[channel].template readSampleNoPitchShift<sjf::interpolation::InterpolatorTypes::cubic>(delayTime);
            	}
            	else
            	{
		            const auto detune = parameters.detunes[channel].currentValue;
		            delayLine[channel].setPitchShift(detune);
			        sample = delayLine[channel].template readSample<sjf::interpolation::InterpolatorTypes::cubic>(delayTime);
	            }


            	sample = saturation.template processSample<SaturationIndex, SaturationActive>(sample * drive) * norm;

            	if constexpr (hasFeedback && !SaturationActive)
            		sample = juce::jlimit(-5.0f, 5.0f, sample);
            }

            if constexpr (hasFilter)
                filter.process(oneSampleContext);


            for (auto channel = 0ul; channel < NUM_CHANNELS; ++channel)
            {
                const auto& sample = wptrs[channel][0];
                const auto wc = calculateWriteChannel(channel);
                const auto input = calculateInput(channel, i);
                delayLine[wc].writeSample(input + calculateFeedback(channel, feedback) * sample);
                outputBlock.setSample(static_cast<int>(channel), static_cast<int>(i), sample);
            }
        }
    }

    template <typename ProcessContext>
    juce::dsp::AudioBlock<float> getLFOBlock(const ProcessContext& context)
    {
        if constexpr (hasModulation)
        {
            const auto numSamples = context.getOutputBlock().getNumSamples();
            lfo.process(context);
            return lfo.getLfoOutput().getSubBlock(0, numSamples).multiplyBy(ModulationDepthScale);
        }
        else
        {
            return juce::dsp::AudioBlock<float>{};
        }
    }

    float getLFOSample(const int channel, const int i, const juce::dsp::AudioBlock<float>& lfoBlock)
    {
        if constexpr (hasModulation)
        {
            if constexpr ( LFO::numChannels == 2)
                return lfoBlock.getSample(static_cast<int>(channel), static_cast<int>(i));
            else
                return lfoBlock.getSample(0, static_cast<int>(i));
        }
        else
        {
            return 0.0f;
        }
    }


    bool getPingPongActive()
    {
        if constexpr (hasPingPong)
            return parameters.pingPong.currentValue;
        else
            return false;
    }


	bool getDetuneActive()
    {
    	if constexpr (hasDetune)
    	{
    		for (auto& detune_ : parameters.detunes)
    			if (!approximatelyEqual(detune_.currentValue, 0.0f) || detune_.isSmoothing())
    				return true;

    		return false;
    	}
    	else
    	{
    		return false;
    	}
    }

    bool getLinkActive()
    {
        if constexpr (hasLink)
            return parameters.link.currentValue;
        else
            return false;
    }

    template<bool SaturationActive>
    float getDrive()
    {
        if constexpr (hasSaturation && SaturationActive)
            return parameters.drive.currentValue;
        else
            return 1.0f;
    }

    float getDelayTimeOffset(const size_t channel)
    {
        if constexpr (hasOffset)
            return parameters.offsets[channel].currentValue;
        else
            return 1.0f;
    }

    float getFeedback()
    {
        if constexpr (hasFeedback)
            return parameters.feedback.currentValue;
        else
            return 0.0f;
    }

    juce::dsp::ProcessSpec spec{};
    std::array<DelayLine, NUM_CHANNELS> delayLine;
	[[maybe_unused]] juce::AudioBuffer<float> lfoBuffer;
    [[maybe_unused]] LFO lfo{lfoBuffer};
    helpers::DCBlocker<NUM_CHANNELS> dcBlocker;
    [[maybe_unused]] Filter filter;
    [[maybe_unused]] Saturation saturation;
    size_t lastSaturationType = 0;
};

//================//================//================//================//================
//================//================//================//================//================
//================//================//================//================//================
//================//================//================//================//================
template< size_t MinTimeMs, size_t MaxTimeMs, size_t DefaultTimeMs, size_t SkewForCentreMs>
class SimpleDelay
{
public:
	struct Parameters : public helpers::AudioParametersBase
	{
		FloatState  time;

		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
		{
			auto factory = helpers::ParameterFactory::create (factoryID, factoryName);
			auto range = NormalisableRange<float>{MinTimeMs, MaxTimeMs, 0.01f};
			range.setSkewForCentre(SkewForCentreMs);
			createTrackedTimeParameter  (*factory, time, "Time",  "Time",  MinTimeMs, MaxTimeMs, SkewForCentreMs, DefaultTimeMs, [&](const float x){ return 1.0f + x * 0.001f * static_cast<float>(spec.sampleRate); });

			return factory;
		}
	} parameters;

	void prepare (const juce::dsp::ProcessSpec& spec_)
	{
		spec = spec_;
		parameters.prepare(spec);

		delayLine.resize(spec.numChannels, {});
		for (auto & dl : delayLine)
		{
			dl.prepare(spec);
			dl.setMaxDelayTimeMS(MaxTimeMs * 1.1f);
		}

		reset();
	}

	void reset()
	{
		parameters.reset();
		for (auto & dl : delayLine)
			dl.reset();
	}

	template <typename ProcessContext>
	void process (const ProcessContext& context) noexcept
	{
		[[maybe_unused]] const auto& inputBlock = context.getInputBlock();
		[[maybe_unused]] auto& outputBlock      = context.getOutputBlock();
		[[maybe_unused]] const auto numChannels = outputBlock.getNumChannels();
		[[maybe_unused]] const auto numSamples  = outputBlock.getNumSamples();

		jassert (inputBlock.getNumChannels() == numChannels);
		jassert (inputBlock.getNumSamples() == numSamples);

		if (parameters.checkForStateChange())
		{
			processSmoothedState(context);
		}
		else
		{
			if ( parameters.time.currentValue > 1)
				processStaticState<ProcessContext, false>(context);
			else
				processStaticState<ProcessContext, true>(context);
		}
	}

	std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
	{
		return parameters.createParameters (factoryID, factoryName);
	}

private:
	template <typename ProcessContext, bool SkipRead = false>
	void processStaticState (const ProcessContext& context) noexcept
	{
		const auto& inputBlock = context.getInputBlock();
		auto& outputBlock      = context.getOutputBlock();
		const auto numChannels = outputBlock.getNumChannels();
		const auto numSamples  = outputBlock.getNumSamples();

		jassert (inputBlock.getNumChannels() == numChannels);
		jassert (inputBlock.getNumSamples() == numSamples);

		const auto delayTime = parameters.time.currentValue;

		for (size_t channel = 0; channel < numChannels; ++channel)
		{
			auto* inputSamples  = inputBlock.getChannelPointer (channel);
			auto* outputSamples = outputBlock.getChannelPointer (channel);

			auto& dl = delayLine[channel];
			for (size_t i = 0; i < numSamples; ++i)
			{
				dl.writeSample(inputSamples[i]);
				if constexpr (SkipRead)
				{
					if constexpr (ProcessContext::usesSeparateInputAndOutputBlocks())
					{
						outputSamples[i] = inputSamples[i];
					}
				}
				else
				{
					outputSamples[i] = dl.template readSample<sjf::interpolation::InterpolatorTypes::linear>(delayTime);
				}
			}
		}
	}

	template <typename ProcessContext>
	void processSmoothedState (const ProcessContext& context) noexcept
	{
		const auto& inputBlock = context.getInputBlock();
		auto& outputBlock      = context.getOutputBlock();
		const auto numChannels = outputBlock.getNumChannels();
		const auto numSamples  = outputBlock.getNumSamples();

		jassert (inputBlock.getNumChannels() == numChannels);
		jassert (inputBlock.getNumSamples() == numSamples);

		for (size_t i = 0; i < numSamples; ++i)
		{
			parameters.tickSmoothers();
			const auto delayTime = parameters.time.currentValue;
			for (size_t channel = 0; channel < numChannels; ++channel)
			{
				auto& dl = delayLine[channel];
				dl.writeSample(inputBlock.getChannelPointer(channel)[i]);
				outputBlock.getChannelPointer(channel)[i] = dl.template readSample<sjf::interpolation::InterpolatorTypes::linear>(delayTime);
			}
		}
	}

	juce::dsp::ProcessSpec spec{};
	std::vector<sjf::helpers::DelayLine> delayLine;
};



	namespace modulation_effects
	{
		namespace internal
		{
			using ChorusLFO = sjf::dsp::oscillators::lfo::LFO<dsp::oscillators::lfo::LFOWaveformProvider<dsp::oscillators::lfo::Sine>,
															   dsp::oscillators::lfo::lfo_config::Invert,
															   dsp::oscillators::lfo::lfo_config::PhaseOffset,
															   dsp::oscillators::lfo::lfo_config::Smooth,
															   dsp::oscillators::lfo::lfo_config::Depth>;
		}

		using Chorus  = Delay<internal::ChorusLFO, delay_config::TimeValues<5.0f, 10.0f, 7.0f>, delay_config::Link, delay_config::Offset>;
		using Flanger = Delay<internal::ChorusLFO, delay_config::TimeValues<1.0f, 5.0f, 2.0f>, delay_config::Link, delay_config::Offset, delay_config::Feedback>;
	}

}
