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
#include <sjf/helpers/sjf_DelayLine.h>
#include <sjf/helpers/sjf_Allpass.h>

namespace sjf::synth{
template <size_t NumStiffnessFilters = 8>
class PhysicalModellingOscillator
{
	static constexpr float MinFrequencyMultiple = 4.0f;

	struct Impulse
	{
		static constexpr size_t maxLengthScale = 10000;
		struct Parameters : public helpers::AudioParametersBase
		{
			FloatState  length, attack, release, damping;

			std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
			{
				auto factory = helpers::ParameterFactory::create (factoryID, factoryName, false);

				createTrackedPercentParameter(*factory, length, "Length",  "Length", 0.0f, static_cast<float>(maxLengthScale), 100.0f, 100.0f, [](float x){
					x *= 0.01f;
					x += 0.0001f;
					return x;
				});
				createTrackedPercentParameter(*factory, attack, "Attack",  "Attack", 0.0f, 100.0f, 50.0f, 0.0f);
				createTrackedPercentParameter(*factory, release, "Release",  "Release", 0.0f, 100.0f, 50.0f, 0.0f);
				auto dampingMapping = [this](float x){
					x *= 0.01f;
					x = 1.0f - x;
					constexpr auto minF_ = 100.0f;
					const auto ny = spec.sampleRate * 0.5f;
					const auto maxF = ny*0.9f;
					if (maxF < minF_)
						return maxF;

					const auto nOctaves = std::log2(maxF/minF_);
					return minF_ * std::exp2(nOctaves * x);
				};
				createTrackedPercentParameter(*factory, damping, "Damping",  "Damping", 0.0f, 100.0f, 50.0f, 20.0f, dampingMapping);

				return factory;
			}
		} parameters;

		void prepare(const juce::dsp::ProcessSpec& spec_)
		{
			spec = spec_;
			parameters.prepare(spec);
			auto monoSpec = spec;
			monoSpec.numChannels = 1;
			damper.setType(juce::dsp::FirstOrderTPTFilterType::lowpass);
			damper.prepare(monoSpec);
			damper2.setType(juce::dsp::FirstOrderTPTFilterType::highpass);
			damper2.prepare(monoSpec);
			damper2.setCutoffFrequency(juce::jmin(50.0f, static_cast<float>(spec.sampleRate * 0.2)));
			impulse.resize(static_cast<size_t>(static_cast<float>(spec.sampleRate) * MinFrequencyMultiple / static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(0))));

			refillScale = 1.0f / std::sqrt(static_cast<float>(maxLengthScale) * 0.01f);

			reset();
		}

		void reset()
		{
			parameters.reset();
			readIndex = size_t{0}; // impulse may have shrunk
			if (needsClearing)
			{
				std::ranges::fill(impulse, 0.0f);
				needsClearing = false;
			}
			damper.setCutoffFrequency(parameters.damping.currentValue);
			damper.reset();
			damper2.reset();

		}

		template<bool RefillImpulseBuffer>
		float processSample()
		{
			if constexpr (RefillImpulseBuffer)
			{
				if (parameters.checkForStateChange())
				{
					parameters.tickSmoothers();
					damper.setCutoffFrequency(parameters.damping.currentValue);
				}
				const auto ret = refillScale * damper2.processSample(0, damper.processSample(0, juce::jmap(rng.nextFloat(), -1.0f, 1.0f)));
				jassert(std::isfinite(ret));
				return ret;
			}
			else
			{
				const auto ret = impulse[readIndex];
				impulse[readIndex] = 0.0f;
				readIndex = readIndex >= impulse.size()-1 ? 0 : readIndex+1;
				jassert(std::isfinite(ret));
				return ret;
			}

		}

		void noteStarted(const float f)
		{
			needsClearing = true;
			parameters.reset();
			damper.setCutoffFrequency(parameters.damping.currentValue);
			const auto samples = juce::jlimit(size_t{1}, impulse.size(), static_cast<size_t>(parameters.length.currentValue * static_cast<float>(spec.sampleRate) / f));
			const auto norm = 1.0f / std::sqrt(parameters.length.currentValue);
			const auto scale = 1.0f / juce::jmax(1.0f, parameters.attack.currentValue + parameters.release.currentValue);

			const auto att = static_cast<size_t>(parameters.attack.currentValue * scale * static_cast<float>(samples - 1));
			const auto rel = static_cast<size_t>(parameters.release.currentValue * scale * static_cast<float>(samples - 1));
			auto maxVal = 0.0f;
			for ( auto i = size_t{0}; i < samples; i++ )
			{
				const auto a = att > size_t{0} ? static_cast<float>(juce::jmin(att, i))/static_cast<float>(att) : 1.0f;  // 0.0f --> 1.0f
				const auto r = [&](){
					const auto startOfRel = samples - 1 - rel;

					if (startOfRel > i || rel == 0)
						return 0.0f;

					const auto sampsIntoRel = i - startOfRel;
					return static_cast<float>(sampsIntoRel) / static_cast<float>(rel);
				}();
				impulse[i] = norm * (a - r) * juce::jmap(rng.nextFloat(), -1.0f, 1.0f);
				impulse[i] = damper2.processSample(0, damper.processSample(0, impulse[i]));
				maxVal = juce::jmax(maxVal, std::abs(impulse[i]));
				jassert(std::isfinite(impulse[i]) && std::isfinite(maxVal));
			}

			for (auto i = samples; i < impulse.size(); i++)
			{
				impulse[i] = 0.0f;
			}

			const auto ampScale = maxVal > 0.0f ? 1.0f / maxVal : 1.0f;
			juce::FloatVectorOperations::multiply(impulse.data(), ampScale, samples);
			readIndex = size_t{0};
		}

		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
		{
			return parameters.createParameters(factoryID, factoryName);
		}

		juce::dsp::FirstOrderTPTFilter<float> damper, damper2;
		juce::dsp::ProcessSpec spec{};
		std::vector<float> impulse{};
		size_t readIndex = 0;
#ifdef SJF_AUDIO_TESTS
		juce::Random rng{1234}; // deterministic in unit tests
#else
		juce::Random rng{};
#endif
		float refillScale{1};
		bool needsClearing{true}; // true whenever impulse may hold non-zero samples
	};

public:
	static juce::String getId()
	{
		return juce::String{"Ph"};
	}

	static juce::String getName()
	{
		return juce::String{"Physical"};
	}

    struct Parameters : public helpers::AudioParametersBase
    {
        FloatState  damping, stiffness, sustain;
		BoolState	invertFb;

        std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
        {
            auto factory = helpers::ParameterFactory::create (factoryID, factoryName);
        	sjf::helpers::ParameterFactory::setTooltip(createTrackedParameter(*factory, invertFb, "Invert", "Invert", false), "Inverts the feedback, so the tone has only odd harmonics.");

        	auto dampingMapping = [](float x){
        		x *= 0.01f;
        		return 0.95f*(1.0f - x);
        	};
        	sjf::helpers::ParameterFactory::setTooltip(createTrackedPercentParameter(*factory, damping, "Damping", "Damping", 0.0f, 100.0f, 50.0f, 20.0f, dampingMapping), "How quickly the high frequencies die away.");

        	if constexpr (NumStiffnessFilters > 0)
        	{
        		auto stiffnessMapping = [](float x){
        			x *= 0.01f;
        			x *= 0.9f;
        			return -x;
        		};
        		sjf::helpers::ParameterFactory::setTooltip(createTrackedPercentParameter(*factory, stiffness, "Stiffness",  "Stiffness", 0.0f, 100.0f, 50.0f, 0.0f, stiffnessMapping), "How inharmonic the tone is.");
        	}


        	auto sustainMapping = [this](float x){
        		x = juce::jmap(x, 0.0f, 100.0f, 0.95f, 0.99999f);
        		if (invertFb.getParameterValue())
        			x = -1.0f * std::sqrt(x);
        		return x;
        	};
        	createTrackedPercentParameter(*factory, sustain, "Sustain", "Sustain",0.0f, 100.0f, 50.0f, 50.0f, sustainMapping);


            return factory;
        }
    } parameters;


    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
        spec = spec_;
        parameters.prepare(spec);

    	delayLine.prepare(spec);
    	delayLine.setMaxDelayTimeMS(MinFrequencyMultiple * 1000.0f / minF);

    	oscOut.resize(spec.maximumBlockSize);
    	impulse.prepare(spec);

    	auto monoSpec = spec;
    	monoSpec.numChannels = 1ul;
    	damper.prepare(monoSpec);
    	damper.setType(juce::dsp::FirstOrderTPTFilterType::lowpass);

    	piOverFs = juce::MathConstants<float>::pi / static_cast<float>(spec.sampleRate);

    	dtSmoother.reset(spec.sampleRate, 0.05f);

    	for (auto& ap : stiffnessFilters)
    		ap.prepare(monoSpec);

        reset();
    }

    void reset()
    {
        parameters.reset();

    	setFrequency(frequency > 0.0f ? frequency : 440.0f);
    	// don't glide from the old delay time, after prepare it may be longer than the delay line
    	dtSmoother.setCurrentAndTargetValue(delayTime);
    	clearBuffersIfNeeded();
    	damper.reset();
    	impulse.reset();

    	updateStiffness();
    	for (auto& ap : stiffnessFilters)
    		ap.reset();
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

    	needsClearing = true;

    	if (parameters.checkForStateChange())
    	{
    		dispatchRefillImpulseBuffer<true>(context);
    	}
    	else
    	{
    		dispatchRefillImpulseBuffer<false>(context);
    	}
    }

    std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
    {
        auto factory = parameters.createParameters (factoryID, factoryName);

    	factory->addChildFactory(impulse.createParameters(factoryID+"Imp", factoryName+" Impulse"));

    	parameters.addChildParameters(&impulse.parameters);
    	return factory;
    }

	void setFrequency(const float frequency_)
    {
    	const auto ny = static_cast<float>(spec.sampleRate * 0.499f);
    	frequency = juce::jlimit(1.0f, ny, [this](float f){
    		if (f <= 0.0f)
    			return minF;
    		while (f < minF)
    			f*= 2.0f;
    		return f;
    	}(frequency_));

    	const auto dampF = calculateDamperCutoff();
    	damper.setCutoffFrequency(dampF);

    	filterDelaySamples = calculateFilterDelaySamples(dampF);

    	delayTime = calculateDelayTime(filterDelaySamples);

    	dtSmoother.setTargetValue(delayTime);

    }

	void noteStarted()
    {

    	impulse.noteStarted(frequency);
    	clearBuffersIfNeeded();
    	dtSmoother.setCurrentAndTargetValue(delayTime);
    	for (auto& ap : stiffnessFilters)
    		ap.reset();
    }

private:
	void clearBuffersIfNeeded()
	{
		if (needsClearing)
		{
			delayLine.reset();
			std::ranges::fill(oscOut, 0.0f);
			needsClearing = false;
		}
	}

	void updateStiffness()
	{
		for (auto& ap : stiffnessFilters)
			ap.setCoefficient(parameters.stiffness.currentValue);
	}

	[[nodiscard]] float calculateFilterDelaySamples(const float dampF) const
	{
		const float w0 = 2.0f * piOverFs * frequency;

		const float tanW0 = std::tan(piOverFs * frequency);
		const float tanWc = std::tan(piOverFs * dampF);

		const auto damperDelay = std::atan2(tanW0, tanWc) / w0;

		const auto alpha = parameters.stiffness.currentValue;
		const auto alpha2 = alpha*alpha;
		const auto stiffnessDelay = -std::atan2((alpha2 - 1.0f) * std::sin(w0), 2.0f * alpha + (alpha2 + 1.0f) * std::cos(w0)) / w0;

		return damperDelay + static_cast<float>(NumStiffnessFilters)*stiffnessDelay;
	}

	[[nodiscard]] float calculateDamperCutoff() const
	{
		const auto ny = static_cast<float>(spec.sampleRate * 0.499f);
		auto dampF = juce::jmin(10000.0f, ny * 0.8f);

		if (frequency < dampF)
		{
			const auto nOctaves = std::log2(dampF/frequency);
			dampF = frequency * std::exp2(nOctaves * parameters.damping.currentValue);
		}

		return dampF;
	}

	[[nodiscard]] float calculateDelayTime(const float filterDelay) const
	{
		auto dt = static_cast<float>(spec.sampleRate) / (frequency * (parameters.invertFb.currentValue ? 2.0f : 1.0f));
		dt -= (filterDelay + 1.0f);
		// cubic interpolation reads ahead of the write head below 2 samples, which makes the loop unstable
		// (notes this high are already out of tune: the loop filters use up the whole period)
		return juce::jlimit(2.0f, static_cast<float>(delayLine.getMaxDelayTimeSamps()) - 1.0f, dt);
	}


	template <bool TickSmoothers, typename ProcessContext>
	void dispatchRefillImpulseBuffer(const ProcessContext& context)
	{
		if (impulse.parameters.length.currentValue >= static_cast<float>(Impulse::maxLengthScale) * 0.01f)
		{
			processInternal<TickSmoothers, true>(context);
		}
		else
		{
			processInternal<TickSmoothers, false>(context);
		}
	}

	template <bool TickSmoothers, bool RefillImpulseBuffer, typename ProcessContext>
	void processInternal (const ProcessContext& context) noexcept
	{
		[[maybe_unused]] const auto& inputBlock = context.getInputBlock();
		[[maybe_unused]] auto& outputBlock      = context.getOutputBlock();
		[[maybe_unused]] const auto numChannels = outputBlock.getNumChannels();
		[[maybe_unused]] const auto numSamples  = outputBlock.getNumSamples();

		jassert (inputBlock.getNumChannels() == numChannels);
		jassert (inputBlock.getNumSamples() == numSamples);

		if (!dtSmoother.isSmoothing())
			setFrequency(frequency);

		for (size_t i = 0; i < numSamples; ++i)
		{
			if constexpr(TickSmoothers)
			{
				parameters.tickSmoothers();
				const auto dampF = calculateDamperCutoff();
				damper.setCutoffFrequency(dampF);
				updateStiffness();
			}


			const auto imp = impulse.template processSample<RefillImpulseBuffer>();

			auto delayed = delayLine.readSample<sjf::interpolation::InterpolatorTypes::cubic>(dtSmoother.getNextValue());

			for (auto& ap : stiffnessFilters)
				delayed = ap.processSample(delayed, 0);

			delayed = damper.processSample(0, delayed);

			if constexpr (RefillImpulseBuffer)
			{
				delayLine.writeSample(sjf::helpers::Waveshapers::Clippers::tanh(imp + delayed * parameters.sustain.currentValue) );
				oscOut[i] = delayed;
			}
			else
			{
				delayLine.writeSample(imp + delayed * parameters.sustain.currentValue);
				oscOut[i] = imp + delayed;
			}


		}

		for (size_t channel = 0; channel < numChannels; ++channel)
		{
			auto* outputSamples = outputBlock.getChannelPointer (channel);

			juce::FloatVectorOperations::copy(outputSamples, oscOut.data(), numSamples);
		}

		for (auto c = size_t{0}; c < context.getOutputBlock().getNumChannels(); ++c)
		{
			for (auto i = size_t{0}; i < context.getOutputBlock().getNumSamples(); ++i)
			{
				if (!std::isfinite(context.getOutputBlock().getSample(static_cast<int>(c), static_cast<int>(i))))
					jassertfalse;
			}
		}
	}

	sjf::helpers::DelayLine delayLine;
	juce::dsp::FirstOrderTPTFilter<float> damper;
	std::array<sjf::helpers::Allpass, NumStiffnessFilters> stiffnessFilters;

    juce::dsp::ProcessSpec spec{44100.0f, 32, 2};
	juce::LinearSmoothedValue<float> dtSmoother;
	float	frequency{440.0f},
			delayTime{static_cast<float>(spec.sampleRate) /frequency},
			piOverFs{juce::MathConstants<float>::pi / static_cast<float>(spec.sampleRate)},
			filterDelaySamples{calculateDamperCutoff()};

	const float minF = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(15));
	std::vector<float> oscOut;
	Impulse impulse;
#ifdef SJF_AUDIO_TESTS
	juce::Random rng{1234}; // deterministic in unit tests
#else
	juce::Random rng;
#endif
	bool needsClearing{true}; // true whenever delayLine / oscOut may hold non-zero samples
};

}


