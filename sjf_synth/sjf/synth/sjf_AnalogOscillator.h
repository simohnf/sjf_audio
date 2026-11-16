/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 16/11/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>

#include <sjf/oscillators/sjf_Phasor.h>

#include "sjf_PolyBLEB.h"

namespace sjf::synth{
class AnalogOscillator
{
public:

	enum class WaveformType {sine, square, tri, saw, noise};

	static juce::String getId()
	{
		return juce::String{"An"};
	}

	static juce::String getName()
	{
		return juce::String{"Analog"};
	}

    struct Parameters : public helpers::AudioParametersBase
    {
		ChoiceState waveform;

        std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
        {
            auto factory = helpers::ParameterFactory::create (factoryID, factoryName);
        	createTrackedParameter(*factory, waveform, "Wave", "Waveform", {"Sine", "Square", "Triangle", "Saw", "Noise"}, 0);
            return factory;
        }
    } parameters;


    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
        spec = spec_;
        parameters.prepare(spec);
    	phasor.prepare(spec);
    	oscOut.resize(spec.maximumBlockSize);
    	frequencySmoother.reset(spec.sampleRate, 0.05f);
        reset();
    }

    void reset()
    {
        parameters.reset();
    	frequencySmoother.setCurrentAndTargetValue(frequency);
    	setFrequency(frequency);
    	phasor.reset();
    	std::ranges::fill(oscOut, 0.0f);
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

    	setFrequency(frequency);

    	dispatchWaveform(context);

    	for (auto c = 0ul; c < context.getOutputBlock().getNumChannels(); ++c)
    	{
    		for (auto i = 0ul; i < context.getOutputBlock().getNumSamples(); ++i)
    		{
    			if (!std::isfinite(context.getOutputBlock().getSample(static_cast<int>(c), static_cast<int>(i))))
    				jassertfalse;
    		}
    	}

    }

    std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
    {
        return parameters.createParameters (factoryID, factoryName);
    }

	void setFrequency(const float frequency_)
    {
    	frequency = frequency_;

    	if (!frequencySmoother.isSmoothing())
			frequencySmoother.setTargetValue(frequency);
    }

	void noteStarted()
    {
    	frequencySmoother.setCurrentAndTargetValue(frequency);
    	phasor.setFrequency(frequencySmoother.getNextValue());
    }
private:
	template <typename ProcessContext>
	void dispatchWaveform(const ProcessContext& context) noexcept
	{
		juce::ignoreUnused(parameters.checkForStateChange());

		auto type = static_cast<WaveformType>(parameters.waveform.currentValue);
		switch (type)
		{
		case WaveformType::sine:
			dispatchSmoothing<WaveformType::sine>(context);
			break;
		case WaveformType::square:
			dispatchSmoothing<WaveformType::square>(context);
			break;
		case WaveformType::tri:
			dispatchSmoothing<WaveformType::tri>(context);
			break;
		case WaveformType::saw:
			dispatchSmoothing<WaveformType::saw>(context);
			break;
		case WaveformType::noise:
			dispatchSmoothing<WaveformType::noise>(context);
			break;
		}
	}

	template <WaveformType Type, typename ProcessContext>
	void dispatchSmoothing (const ProcessContext& context) noexcept
	{
		if (parameters.checkForStateChange())
		{
			dispatchFrequencySmoothing<Type, true>(context);
		}
		else
		{
			dispatchFrequencySmoothing<Type, false>(context);
		}
	}



	template <WaveformType Type, bool TickSmoothers, typename ProcessContext>
	void dispatchFrequencySmoothing(const ProcessContext& context) noexcept
	{
		if (frequencySmoother.isSmoothing())
		{
			processInternal<Type, TickSmoothers, true>(context);
		}
		else
		{
			processInternal<Type, TickSmoothers, false>(context);
		}
	}

	template <WaveformType Type, bool TickSmoothers, bool smoothFrequency, typename ProcessContext>
	void processInternal (const ProcessContext& context) noexcept
	{
		[[maybe_unused]] const auto& inputBlock = context.getInputBlock();
		[[maybe_unused]] auto& outputBlock      = context.getOutputBlock();
		[[maybe_unused]] const auto numChannels = outputBlock.getNumChannels();
		[[maybe_unused]] const auto numSamples  = outputBlock.getNumSamples();

		jassert (inputBlock.getNumChannels() == numChannels);
		jassert (inputBlock.getNumSamples() == numSamples);

		if constexpr (!smoothFrequency)
		{
			phasor.setFrequency(frequencySmoother.getNextValue());
		}

		for (size_t i = 0; i < numSamples; ++i)
		{
			if constexpr(TickSmoothers)
			{
				parameters.tickSmoothers();
				setFrequency(frequency);
			}
			if constexpr (smoothFrequency)
			{
				phasor.setFrequency(frequencySmoother.getNextValue());
			}
			oscOut[i] = getSample<Type>(phasor.process());
		}

		// match every waveform's RMS to the quietest (saw, triangle and uniform noise: 1/sqrt(3) at full scale),
		// so no waveform's peak goes above full scale
		constexpr auto rmsMatch = [](){
			if constexpr (Type == WaveformType::square)
				return 0.57735027f;	// 1/sqrt(3): RMS 1
			else if constexpr (Type == WaveformType::sine)
				return 0.81649658f;	// sqrt(2/3): RMS 1/sqrt(2)
			else
				return 1.0f;
		}();

		juce::FloatVectorOperations::multiply(oscOut.data(), 0.25f * rmsMatch, numSamples);

		for (size_t channel = 0; channel < numChannels; ++channel)
		{
			auto* outputSamples = outputBlock.getChannelPointer (channel);
			juce::FloatVectorOperations::copy(outputSamples, oscOut.data(), numSamples);
		}
	}

	template<WaveformType Type>
	float getSample(const float phase)
	{
		if constexpr (Type == WaveformType::sine)
		{
			return sjf::helpers::functions::waveforms::getSin(phase);
		}
		else if constexpr (Type == WaveformType::square)
		{
			return -sjf::helpers::functions::waveforms::getSquare(phase) +
					sjf::synth::PolyBLEP::fourSamp(phase, phasor.m_increment) -
						sjf::synth::PolyBLEP::fourSamp(sjf::helpers::functions::waveforms::wrapPhase(phase - 0.5f + 1.0f), phasor.m_increment);
		}
		else if constexpr (Type == WaveformType::tri)
		{
			const auto dt = phasor.m_increment;
			const auto scale = 8.0f * dt;
			const auto p1 = sjf::helpers::functions::waveforms::wrapPhase(phase, 0.25f);
			const auto p2 = sjf::helpers::functions::waveforms::wrapPhase(phase, 0.75f);
			return sjf::helpers::functions::waveforms::getTriangle(phase) + (scale * PolyBLAMP::fourSamp(p1, dt) - (scale * PolyBLAMP::fourSamp(p2, dt)));
		}
		else if constexpr (Type == WaveformType::saw)
		{
			const auto p_ = phase + 0.5f;
			const auto p = p_ - sjf::helpers::functions::utilities::floor(p_);
			return sjf::helpers::functions::waveforms::getSaw(p, 0.0f) - sjf::synth::PolyBLEP::fourSamp(p, phasor.m_increment);
		}
		else if constexpr (Type == WaveformType::noise)
		{
			ignoreUnused(phase);
			return juce::jmap(rng.nextFloat(), -1.0f, 1.0f);
		}
		else
		{
			static_assert(false, "Unsupported waveform type");
			return 0.0f;
		}
	}

	sjf::dsp::oscillators::Phasor phasor;
    juce::dsp::ProcessSpec spec{};
	juce::LinearSmoothedValue<float> frequencySmoother;
	float frequency{440.0f};
	std::vector<float> oscOut;
#ifdef SJF_AUDIO_TESTS
	juce::Random rng{1234}; // deterministic in unit tests
#else
	juce::Random rng;
#endif
};

}


