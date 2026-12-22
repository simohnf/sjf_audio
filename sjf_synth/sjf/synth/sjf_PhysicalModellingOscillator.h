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
#include <sjf/synth/sjf_ADSR.h>

namespace sjf::synth{
template <size_t NumStiffnessFilters = 8>
class PhysicalModellingOscillator
{
	static constexpr float MinFrequencyMultiple = 4.0f;
	/** The most the feedback loop can be given (at DC the filters don't attenuate, so it must stay below 1) */
	static constexpr float MaxFeedback = 0.99999f;

	struct Impulse
	{
		static constexpr size_t maxLengthScale = 10000;
		struct Parameters : public helpers::AudioParametersBase
		{
			FloatState  length, attack, release, damping;

			std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
			{
				auto factory = helpers::ParameterFactory::create (factoryID, factoryName, false);

				auto* lengthParameter = createTrackedPercentParameter(*factory, length, "Length",  "Length", 0.0f, static_cast<float>(maxLengthScale), 100.0f, 100.0f, [](float x){
					x *= 0.01f;
					x += 0.0001f;
					return x;
				}, helpers::ParameterHelpers::withInfinityAtMax(juce::AudioParameterFloatAttributes{}.withLabel("%"), static_cast<float>(maxLengthScale)));
				createTrackedPercentParameter(*factory, attack, "Attack",  "Attack", 0.0f, 100.0f, 50.0f, 0.0f);
				auto* releaseParameter = createTrackedPercentParameter(*factory, release, "Release",  "Release", 0.0f, 100.0f, 50.0f, 0.0f);
				// an impulse at the maximum length is continuous: it never reaches its release
				helpers::conditional_parameters::addCondition(*factory, releaseParameter->getParameterID(), lengthParameter->getParameterID(), false, 0.999999f);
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
			envelope.prepare(monoSpec);
			reset();
		}

		void reset()
		{
			parameters.reset();
			envelope.reset();
			damper.setCutoffFrequency(parameters.damping.currentValue);
			damper.reset();
			damper2.reset();
		}

		/**
		 * Fills the output with the impulse: filtered noise, shaped by the envelope (attack, hold, release).
		 * The impulse is silent (and costs nothing) until the next noteStarted, unless it is continuous: then it holds until the next noteStarted
		 */
		void process(float* output, const size_t numSamples)
		{
			if (!envelope.isActive())
			{
				juce::FloatVectorOperations::clear(output, static_cast<int>(numSamples));
				return;
			}

			auto* channels = output;
			auto envelopeBlock = juce::dsp::AudioBlock<float>{&channels, 1, numSamples};
			envelope.process(juce::dsp::ProcessContextReplacing<float>{envelopeBlock});

			if (parameters.checkForStateChange())
			{
				for (size_t i = 0; i < numSamples; ++i)
				{
					parameters.tickSmoothers();
					damper.setCutoffFrequency(parameters.damping.currentValue);
					output[i] *= processNoise();
				}
			}
			else
			{
				for (size_t i = 0; i < numSamples; ++i)
					output[i] *= processNoise();
			}
		}

		/** Sets up the envelope for the length (in periods) of the note, from the parameters as they are now: they are fixed for the whole note */
		void noteStarted(const float f)
		{
			parameters.reset();
			damper.setCutoffFrequency(parameters.damping.currentValue);
			damper.reset();
			damper2.reset();

			const auto lengthInPeriods = parameters.length.currentValue;
			continuous = lengthInPeriods >= static_cast<float>(maxLengthScale) * 0.01f;

			// (a continuous impulse still takes its attack as a fraction of the longest length)
			const auto totalSamples = juce::jmax(1.0f, lengthInPeriods * static_cast<float>(spec.sampleRate) / f);
			const auto scale = 1.0f / juce::jmax(1.0f, parameters.attack.currentValue + parameters.release.currentValue);
			const auto attack = std::round(parameters.attack.currentValue * scale * totalSamples);
			const auto release = continuous ? 0.0f : std::round(parameters.release.currentValue * scale * totalSamples);
			const auto hold = juce::jmax(1.0f, totalSamples - attack - release);

			// the envelope is a ramp up, a plateau and a ramp down, so its energy is the plateau plus a third of the ramps
			// longer bursts are quieter: the noise of successive periods adds up incoherently in the delay line, so the level goes with the root of the number of periods
			const auto effectivePeriods = (hold + (attack + release) / 3.0f) * f / static_cast<float>(spec.sampleRate);
			// (the 1.2 puts a one period impulse at the level it had when it was normalised to a peak of 1)
			noiseScale = 1.2f / std::sqrt(juce::jmax(1.0f, effectivePeriods));

			// the envelope's parameters are hidden: set them for this note, then reset so they take effect immediately (no smoothing).
			// Resetting the envelope also drops it to zero, so every note has its whole attack: a continuous impulse never gets there by itself
			// (a continuous impulse has an infinite hold, at a sustain level below the peak so that the envelope has some shape)
			const auto toMs = [this](const float samples){ return 1000.0f * samples / static_cast<float>(spec.sampleRate); };
			const auto sustain = continuous ? 0.75f : 1.0f;
			noiseScale /= sustain;
			auto& envParams = envelope.parameters;
			envParams.attackTime.setParameterValue(toMs(attack));
			envParams.decayTime.setParameterValue(continuous ? toMs(attack) : toMs(1.0f));
			envParams.sustain.setParameterValue(sustain * 100.0f);
			envParams.holdTime.setParameterValue(continuous ? ADSR::Parameters::maxHoldMs : juce::jmin(toMs(hold), ADSR::Parameters::maxHoldMs - 10.0f));
			envParams.releaseTime.setParameterValue(toMs(release));
			envelope.reset();

			envelope.noteStarted();
		}

		/** True if the impulse holds until the next note (length at its maximum) */
		[[nodiscard]] bool isContinuous() const noexcept { return continuous; }

		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
		{
			// The envelope is driven by the impulse parameters (length, attack and release are relative to the pitch),
			// so its own parameters are hidden: they are never added to the tree (nor registered as children, so voices and
			// copies that follow another do not share them). They still need to exist, and their factory has to stay alive: it owns them
			envelopeFactory = envelope.createParameters(factoryID + "Env", factoryName + " Envelope");
			return parameters.createParameters(factoryID, factoryName);
		}

		[[nodiscard]] float processNoise()
		{
			const auto ret = noiseScale * damper2.processSample(0, damper.processSample(0, juce::jmap(rng.nextFloat(), -1.0f, 1.0f)));
			jassert(std::isfinite(ret));
			return ret;
		}

		juce::dsp::FirstOrderTPTFilter<float> damper, damper2;
		juce::dsp::ProcessSpec spec{};
		ADSR envelope{ADSR::ReleaseMode::oneShot};
		std::unique_ptr<helpers::ParameterFactory> envelopeFactory;
#ifdef SJF_AUDIO_TESTS
		juce::Random rng{1234}; // deterministic in unit tests
#else
		juce::Random rng{};
#endif
		float noiseScale{1};
		bool continuous{false};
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
        FloatState  damping, stiffness, decay;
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


        	sjf::helpers::ParameterFactory::setTooltip(
        		createTrackedParameter(*factory, decay, "Decay", "Decay", sjf::helpers::ParameterHelpers::createNormalisableRange(0.1f, 30.0f, 2.0f), 1.0f, {}, juce::AudioParameterFloatAttributes{}.withLabel("s")),
        		"The longest the note can take to die away (by 60 dB). Damping can make it shorter, especially for high notes.");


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
    	impulseBuffer.resize(spec.maximumBlockSize);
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
    		dispatchContinuous<true>(context);
    	}
    	else
    	{
    		dispatchContinuous<false>(context);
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
    	updateFeedback(dampF);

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

	/** The loop gain for which the fundamental dies away by 60 dB in the decay time */
	void updateFeedback(const float dampF)
	{
		const auto gainPerPeriod = std::pow(0.001f, 1.0f / (frequency * parameters.decay.currentValue));

		// an inverted loop is half a period long, so goes around twice in each period
		const auto inverted = parameters.invertFb.currentValue;
		const auto gainPerLoop = inverted ? std::sqrt(gainPerPeriod) : gainPerPeriod;

		// the damper takes some of the fundamental away on every loop: make up for it (as far as stability allows)
		const auto ratio = std::tan(piOverFs * frequency) / std::tan(piOverFs * dampF);
		const auto damperGain = 1.0f / std::sqrt(1.0f + ratio * ratio);
		const auto magnitude = juce::jmin(MaxFeedback, gainPerLoop / damperGain);

		feedback = inverted ? -magnitude : magnitude;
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
	void dispatchContinuous(const ProcessContext& context)
	{
		if (impulse.isContinuous())
		{
			processInternal<TickSmoothers, true>(context);
		}
		else
		{
			processInternal<TickSmoothers, false>(context);
		}
	}

	template <bool TickSmoothers, bool Continuous, typename ProcessContext>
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

		impulse.process(impulseBuffer.data(), numSamples);

		for (size_t i = 0; i < numSamples; ++i)
		{
			if constexpr(TickSmoothers)
			{
				parameters.tickSmoothers();
				const auto dampF = calculateDamperCutoff();
				damper.setCutoffFrequency(dampF);
				updateFeedback(dampF);
				updateStiffness();
			}


			const auto imp = impulseBuffer[i];

			auto delayed = delayLine.readSample<sjf::interpolation::InterpolatorTypes::cubic>(dtSmoother.getNextValue());

			for (auto& ap : stiffnessFilters)
				delayed = ap.processSample(delayed, 0);

			delayed = damper.processSample(0, delayed);

			if constexpr (Continuous)
			{
				delayLine.writeSample(sjf::helpers::Waveshapers::Clippers::tanh(imp + delayed * feedback) );
				oscOut[i] = delayed;
			}
			else
			{
				delayLine.writeSample(imp + delayed * feedback);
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
			filterDelaySamples{calculateDamperCutoff()},
			feedback{0.0f};

	const float minF = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(15));
	std::vector<float> oscOut, impulseBuffer;
	Impulse impulse;
	bool needsClearing{true}; // true whenever delayLine / oscOut may hold non-zero samples
};

}


