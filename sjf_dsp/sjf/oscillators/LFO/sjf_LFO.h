/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */

//
// Created by Simon Fay on 15/07/2026.
//
#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>

#include "sjf/oscillators/sjf_Phasor.h"
#include <sjf/oscillators/LFO/sjf_LFOWaveformProvider.h>

namespace sjf::dsp::oscillators::lfo
{

/**
 * @brief Configuration tags used to customise the features of sjf::dsp::oscillators::lfo::LFO at compile time.
 *
 * Passing these tags into the LFO template parameter pack selectively enables parameters,
 * smoothing filters, phase offsets, and channel routing options with zero runtime overhead.
 */
namespace lfo_config
{
    /** @brief Configuration tag enabling a Phase Offset parameter (-180º to 180º) between LFO channels. */
    struct PhaseOffset{};

    /** @brief Configuration tag enabling an Invert choice parameter to invert the output phase of the left or right channel. */
    struct Invert{};

    /** @brief Configuration tag enabling an internal low-pass filter to smooth out sudden jumps or discontinuities in the LFO signal. */
    struct Smooth{};

    /** @brief Configuration tag enabling an adjustable Depth parameter (0% to 100%) to scale the LFO output amplitude. */
    struct Depth{};

	/** @brief Configuration tag enabling DAW tempo synchronization features for the LFO frequency. */
	struct TempoSync{};

	/** @brief Configuration tag enabling automatically scaling output into 0-->1 range (assumes original range was -1<-->1). */
	struct Unipolar{};

	/** @brief Configuration tag enabling configuration of synced rates used.
	 * NOTE: must adhere to layout as per DefaultSyncedRatesProvider
	 * NOTE: including this will automatically enable tempo syncing, without the need to include TempoSync tag
	 */
	template<typename SyncRatesProvider>
	struct SyncRates : public SyncRatesProvider{};
}

/**
 * @brief A highly configurable, compile-time optimized Low Frequency Oscillator (LFO) for audio processing.
 *
 * The `LFO` class utilizes C++ variadic templates to compile only the requested feature sets, parameters,
 * and internal variables specified via `lfo_config` tags. Unconfigured capabilities are completely
 * scrubbed from runtime execution.
 *
 * ### LFOWaveformProvider Integration
 * To functionalize, the `LFO` requires an instance of an `LFOWaveformProvider` (such as `DefaultWaveformProvider`)
 * inside its template arguments. The class automatically discovers this type using meta-programming.
 * * If only a single waveform is included in the provider, the selection UI parameter is compiled out entirely.
 * * If multiple waveforms are provided, an automated runtime selection parameter is exposed, executing optimized
 *   compile-time dispatch loops via `processSample<Index>()`.
 *
 * ### Example Configuration:
 * @code
 * // Configure a stereo LFO featuring variable depth and phase offsetting
 * using MyLFO = sjf::dsp::oscillators::lfo::LFO<
 *     sjf::dsp::oscillators::lfo::DefaultWaveformProvider,
 *     sjf::dsp::oscillators::lfo::lfo_config::Depth,
 *     sjf::dsp::oscillators::lfo::lfo_config::PhaseOffset
 * >;
 *
 * MyLFO lfo;
 * @endcode
 *
 * @tparam Configurations A variadic pack consisting of `lfo_config` tags and a single `LFOWaveformProvider` type.
 */
template<typename... Configurations>
class LFO
{
public:
    using WaveformProvider = sjf::helpers::functions::utilities::find_instantiation_of_t<
                                                                                sjf::dsp::oscillators::lfo::LFOWaveformProvider,
                                                                                helpers::functions::utilities::DummyStruct,
                                                                                Configurations...
                                                                            >;

    static constexpr auto hasDepth = helpers::functions::utilities::configurationAvailable<lfo_config::Depth, Configurations...>;
    static constexpr auto hasPhaseOffset = helpers::functions::utilities::configurationAvailable<lfo_config::PhaseOffset, Configurations...>;
    static constexpr auto hasInvert = helpers::functions::utilities::configurationAvailable<lfo_config::Invert, Configurations...>;
    static constexpr auto hasSmooth = helpers::functions::utilities::configurationAvailable<lfo_config::Smooth, Configurations...>;
    static constexpr auto hasUnipolar = helpers::functions::utilities::configurationAvailable<lfo_config::Unipolar, Configurations...>;

    static constexpr auto numChannels = hasPhaseOffset || hasInvert ? 2 : 1;
    static constexpr auto numWaveforms = WaveformProvider::numWaveforms;
    static constexpr auto hasWaveformChoice = numWaveforms > 1;

	using SyncedRatesProvider = sjf::helpers::functions::utilities::find_instantiation_of_t<lfo_config::SyncRates,
																							lfo_config::SyncRates<helpers::DefaultSyncRatesProvider>,
																							Configurations...>;

	static constexpr auto hasTempoSync =   helpers::functions::utilities::has_any_instantiation<lfo_config::SyncRates, Configurations...>
										|| helpers::functions::utilities::configurationAvailable<lfo_config::TempoSync, Configurations...>;
    using Filters = std::array<juce::dsp::IIR::Filter<float>, numChannels>;

	using Phasor = TempoSyncedPhasor<SyncedRatesProvider>;

    struct Parameters : public helpers::AudioParametersBase
    {

        using FrequencyParam = helpers::SyncedFrequencyParameter<SyncedRatesProvider>;
        FloatState freq;
        [[maybe_unused]] FloatState depth;
        [[maybe_unused]] FloatState phaseOffset;

        BoolState sync;

        [[maybe_unused]] ChoiceState waveform;
        [[maybe_unused]] ChoiceState invert;
        [[maybe_unused]] ChoiceState syncedNumerator;
        [[maybe_unused]] ChoiceState syncedDenominator;

        FrequencyParam frequency;



        explicit Parameters(const float minFrequency_ = 0.001f, const float maxFrequency_ = 20.0f, const float defaultFrequency_ = 1.0f, const float centreF = 1.0f )
        : frequency(freq, sync, syncedNumerator, syncedDenominator, FrequencyParam::makeFrequencyRange(minFrequency_, maxFrequency_, centreF), defaultFrequency_)
        {}

        std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
        {
            static_assert(numWaveforms > 0, "There must be at least one waveform!!!");

            auto factory = helpers::ParameterFactory::create (factoryID, factoryName, true, false);

            if constexpr (hasTempoSync)
            {
                factory->addChildFactory(frequency.createParameters(factoryID+"Freq" , factoryName + " Frequency"));
                addTrackedChildParameters(frequency);
            }
            else
            {
                createTrackedParameter(*factory, frequency.frequency, "Freq", "Frequency", frequency.frequencyRange, frequency.defaultFrequency, nullptr, FrequencyParam::getFrequencyAttributes());
            }

            if constexpr (hasWaveformChoice)
                createTrackedParameter(*factory, waveform, "Waveform", "Waveform", WaveformProvider::getNames(), 0);

            if constexpr (hasDepth)
            {
            	createTrackedPercentParameter(*factory, depth, "Depth", "Depth", 0.0f, 100.0f, 50.0f, 0.0f);
            }
            if constexpr (hasPhaseOffset)
            {
            	sjf::helpers::ParameterFactory::setTooltip(createTrackedDegreeParameter(*factory, phaseOffset, "PhaseOffset", "Phase Offset", -180.0f, 180.0f, 0.0f, 0.0f), "Offsets the phase between the two channels.");
            }
            if constexpr (hasInvert)
            {
                sjf::helpers::ParameterFactory::setTooltip(createTrackedParameter(*factory, invert, "Invert", "Invert", {"None", "Left", "Right"}, 0), "Flips the LFO on one channel, for stereo movement.");
            }

            return factory;
        }

    	void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
        {
	        frequency.setPositionInfo(positionInfo);
        }
    } parameters;


    explicit LFO(juce::AudioBuffer<float>& lfoBuffer_, const float minFrequency_ = 0.001f, const float maxFrequency_ = 20.0f, const float defaultFrequency_ = 1.0f, const float centreF_ = 1.0f)
    : parameters(minFrequency_, maxFrequency_, defaultFrequency_, centreF_)
	, phasor(parameters.frequency)
    , lfoBuffer(lfoBuffer_)
    {
        static_assert(!std::is_same_v<helpers::functions::utilities::DummyStruct, LFO>, "You have not included an instance of LFOWaveformProvider in the template arguments");
    }

    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
        spec = spec_;
        spec.numChannels = static_cast<size_t>(numChannels);
        parameters.prepare(spec);
        waveformProvider.prepare(spec);
        phasor.prepare(spec);

        if constexpr (hasSmooth)
        {
            for (auto& filter : smoothingFilter)
            {
                filter.prepare(spec);
                filter.coefficients = juce::dsp::IIR::Coefficients<float>::makeFirstOrderLowPass(spec.sampleRate, jmin(static_cast<float>(spec.sampleRate * 0.4999), parameters.frequency.frequencyRange.end * 2.5f));
            }
        }

        lfoBuffer.setSize(static_cast<int>(spec.numChannels), static_cast<int>(spec.maximumBlockSize));

        reset();
    }

    void reset()
    {
        parameters.reset();
        waveformProvider.reset();
        lastWaveform = static_cast<size_t>(parameters.waveform.currentValue);
        phasor.updateFrequency();
        phasor.reset();
        if constexpr (hasSmooth)
            for (auto& filter : smoothingFilter)
                filter.reset();
    }

    template <typename ProcessContext>
    void process (const ProcessContext& context) noexcept
    {
        auto& outputBlock      = context.getOutputBlock();

        if constexpr (hasWaveformChoice)
        {
            const auto currentWaveform = static_cast<size_t>(parameters.waveform.currentValue);
            if (currentWaveform != lastWaveform)
                waveformProvider.reset();
            lastWaveform = currentWaveform;

            dispatch(currentWaveform, std::make_index_sequence<numWaveforms>{}, context);
        }
        else
        {
            dispatch(0, std::make_index_sequence<numWaveforms>{}, context);
        }

        if constexpr (hasInvert)
        {
            if (parameters.invert.currentValue > 0)
                lfoBuffer.applyGain(parameters.invert.currentValue-1, 0, static_cast<int>(context.getOutputBlock().getNumSamples()), -1.0f);
        }

        if constexpr(hasSmooth)
        {
            for ( auto i = 0ul; i < smoothingFilter.size(); ++i)
            {
                auto& filter = smoothingFilter[i];
                auto channelBlock = outputBlock.getSingleChannelBlock(i);
                const juce::dsp::ProcessContextReplacing<float> filterContext{channelBlock};
                filter.process(filterContext);
            }
        }
    }

    std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
    {
        return parameters.createParameters (factoryID, factoryName);
    }

	void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
    {
        if constexpr(hasTempoSync)
            phasor.setPositionInfo(positionInfo);
    }

private:
    forcedinline float getPhaseOffsetValue() const noexcept
    {
        if constexpr (hasPhaseOffset)
            return parameters.phaseOffset.currentValue;
        else
            return 0.0f;
    }

    forcedinline float getDepthValue() const noexcept
    {
        if constexpr (hasDepth)
            return parameters.depth.currentValue;
        else
            return 1.0f;
    }



    template <std::size_t... Indices, typename ProcessContext>
    void dispatch (const size_t targetIndex, std::index_sequence<Indices...>, const ProcessContext& context) noexcept
    {
        (void)((targetIndex == static_cast<size_t>(Indices) ? (executeProcessWithIndex<Indices>(context), true) : false) || ...);
    }

    template<size_t WaveformIndex, typename ProcessContext>
    void executeProcessWithIndex(const ProcessContext& context) noexcept
    {
        if (parameters.checkForStateChange())
        {
            processSmoothedState<WaveformIndex>(context);
        }
        else
        {
            processStaticState<WaveformIndex>(context);
        }
    }

    template <size_t WaveformIndex, typename ProcessContext>
    void processStaticState (const ProcessContext& context) noexcept
    {
        auto& outputBlock      = context.getOutputBlock();
        const auto numSamples  = outputBlock.getNumSamples();


        auto getOffsetPhase = [phaseOffset = getPhaseOffsetValue()](const size_t channel, const float phase){
            if constexpr (hasPhaseOffset)
                return sjf::helpers::functions::waveforms::wrapPhase(phase, static_cast<float>(channel) * phaseOffset );
            else
                return phase;
        };

        phasor.updateFrequency();


        for (size_t i = 0; i < numSamples; ++i)
        {
            const auto phase = phasor.template process<false>();
            for ( auto channel = 0ul; channel < numChannels; ++channel)
            {
                // per channel changes if necessary
                const auto offsetPhase = getOffsetPhase(channel, phase);
                outputBlock.getChannelPointer(channel)[i] = waveformProvider.template processSample<WaveformIndex>(offsetPhase);
            }
        }

    	if constexpr (hasUnipolar)
    	{
    		outputBlock.add(1.0f);
    		outputBlock.multiplyBy(0.5f);
    	}

        if constexpr(hasDepth)
            outputBlock.multiplyBy(getDepthValue());

    }

    template <size_t WaveformIndex, typename ProcessContext>
    void processSmoothedState (const ProcessContext& context) noexcept
    {

        auto& outputBlock      = context.getOutputBlock();
        const auto numSamples  = outputBlock.getNumSamples();


        auto getOffsetPhase = [](const size_t channel, const float phase, const float phaseOffset){
            if constexpr (hasPhaseOffset)
                return sjf::helpers::functions::waveforms::wrapPhase(phase, static_cast<float>(channel) * phaseOffset );
            else
                return phase;
        };

    	auto makeUnipolar = [](float x)
    	{
    		if constexpr (hasUnipolar)
    		{
    			x += 1.0f;
    			x *= 0.5f;
    		}

    		return x;
    	};

        for (size_t i = 0; i < numSamples; ++i)
        {
            // Remember to tick the smoothers!!! for every sample
            parameters.tickSmoothers();

            const auto phase = phasor.template process<true>();
            const auto phaseOffset = getPhaseOffsetValue();
            const auto depth = getDepthValue();
            for ( auto channel = 0ul; channel < numChannels; ++channel)
            {
                // per channel changes if necessary
                const auto offsetPhase = getOffsetPhase(channel, phase, phaseOffset);
                outputBlock.getChannelPointer(channel)[i] = depth * makeUnipolar(waveformProvider.template processSample<WaveformIndex>(offsetPhase));
            }
        }
    }

    juce::dsp::ProcessSpec spec{};
    WaveformProvider waveformProvider;
    Phasor phasor;
    Filters smoothingFilter;
    size_t lastWaveform = 0;
    juce::AudioBuffer<float>& lfoBuffer;
};

}
