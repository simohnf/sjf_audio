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
#include <sjf/processors/sjf_Resonator.h>
#include <sjf/synth/sjf_ADSR.h>

namespace sjf::synth{
template <size_t NumStiffnessFilters = 8>
class PhysicalModellingOscillator
{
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
	PhysicalModellingOscillator()
	{
		resonator.setSoftClip(false);
	}

	static juce::String getId()
	{
		return juce::String{"Ph"};
	}

	static juce::String getName()
	{
		return juce::String{"Physical"};
	}

	using Resonator = sjf::dsp::Resonator<NumStiffnessFilters>;

	/** The oscillator has no parameters of its own: they are the resonator's (in its group) and the impulse's (in a child group) */
	struct Parameters : public helpers::AudioParametersBase
	{
		Parameters(Resonator& resonator_, Impulse& impulse_) : resonator(resonator_), impulse(impulse_) {}

		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
		{
			auto factory = resonator.createParameters(factoryID, factoryName);
			factory->addChildFactory(impulse.createParameters(factoryID+"Imp", factoryName+" Impulse"));
			addChildParameters(&resonator.parameters);
			addChildParameters(&impulse.parameters);
			return factory;
		}

	private:
		Resonator& resonator;
		Impulse& impulse;
	};

private:
	Resonator resonator{Resonator::FrequencySource::external};
	Impulse impulse;

public:
	Parameters parameters{resonator, impulse};

	void prepare (const juce::dsp::ProcessSpec& spec)
	{
		parameters.prepare(spec);
		impulseBuffer.resize(spec.maximumBlockSize);
		impulse.prepare(spec);
		resonator.prepare(spec);
	}

	void reset()
	{
		parameters.reset();
		resonator.reset();
		impulse.reset();
	}

	template <typename ProcessContext>
	void process (const ProcessContext& context) noexcept
	{
		auto& outputBlock = context.getOutputBlock();
		const auto numSamples = outputBlock.getNumSamples();

		impulse.process(impulseBuffer.data(), numSamples);

		auto* channel = impulseBuffer.data();
		const auto excitation = juce::dsp::AudioBlock<float>{&channel, 1, numSamples};
		resonator.process(juce::dsp::ProcessContextNonReplacing<float>{excitation, outputBlock});

		// a finite impulse is heard as well as the ringing it causes
		if (!impulse.isContinuous())
			for (size_t c = 0; c < outputBlock.getNumChannels(); ++c)
				juce::FloatVectorOperations::add(outputBlock.getChannelPointer(c), impulseBuffer.data(), static_cast<int>(numSamples));
	}

	std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
	{
		return parameters.createParameters(factoryID, factoryName);
	}

	void setFrequency(const float frequency)
	{
		resonator.setFrequency(frequency);
	}

	void noteStarted()
	{
		impulse.noteStarted(resonator.getFrequency());
		// a continuous impulse drives the loop for as long as the note is held
		resonator.setSoftClip(impulse.isContinuous());
		resonator.noteStarted();
	}

private:
	std::vector<float> impulseBuffer;
};

}
