/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// A tuned feedback delay line (a string/tube resonator), extracted from the PhysicalModellingOscillator
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>
#include <sjf/helpers/sjf_DelayLine.h>
#include <sjf/helpers/sjf_Allpass.h>

namespace sjf::dsp
{
/**
 * A mono resonator: the input excites it, and the output is the ringing only (no dry signal).
 * Wrap it in helpers::ProcessorDuplicator for more channels; given a multi channel block it processes the first input
 * channel and copies the result to every output channel.
 */
template <size_t NumStiffnessFilters = 8>
class Resonator
{
public:
	/** Where the frequency comes from, fixed at construction because it decides whether there is a Frequency parameter */
	enum class FrequencySource{parameter, external /* the owner calls setFrequency */};

	explicit Resonator(const FrequencySource frequencySource = FrequencySource::parameter)
	{
		parameters.frequencySource = frequencySource;
	}

	static juce::String getId() { return juce::String{"Res"}; }
	static juce::String getName() { return juce::String{"Resonator"}; }

	struct Parameters : public helpers::AudioParametersBase
	{
		FloatState  frequency, damping, stiffness, decay;
		BoolState	invertFb;
		FrequencySource frequencySource{FrequencySource::parameter};

		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
		{
			auto factory = helpers::ParameterFactory::create (factoryID, factoryName);

			if (frequencySource == FrequencySource::parameter)
				helpers::ParameterFactory::setTooltip(createTrackedFrequencyParameter(*factory, frequency, "Freq", "Frequency", 20.0f, 5000.0f, 440.0f, 220.0f, [](const float x){ return x; }), "The pitch of the resonator.");

			helpers::ParameterFactory::setTooltip(createTrackedParameter(*factory, invertFb, "Invert", "Invert", false), "Inverts the feedback, so the tone has only odd harmonics.");

			auto dampingMapping = [](float x){
				x *= 0.01f;
				return 0.95f*(1.0f - x);
			};
			helpers::ParameterFactory::setTooltip(createTrackedPercentParameter(*factory, damping, "Damping", "Damping", 0.0f, 100.0f, 50.0f, 20.0f, dampingMapping), "How quickly the high frequencies die away.");

			if constexpr (NumStiffnessFilters > 0)
			{
				auto stiffnessMapping = [](float x){
					x *= 0.01f;
					x *= 0.9f;
					return -x;
				};
				helpers::ParameterFactory::setTooltip(createTrackedPercentParameter(*factory, stiffness, "Stiffness",  "Stiffness", 0.0f, 100.0f, 50.0f, 0.0f, stiffnessMapping), "How inharmonic the tone is.");
			}

			helpers::ParameterFactory::setTooltip(
				createTrackedParameter(*factory, decay, "Decay", "Decay", helpers::ParameterHelpers::createNormalisableRange(0.1f, 30.0f, 2.0f), 1.0f, {}, juce::AudioParameterFloatAttributes{}.withLabel("s")),
				"The longest the note can take to die away (by 60 dB). Damping can make it shorter, especially for high notes.");

			return factory;
		}
	} parameters;

	std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
	{
		return parameters.createParameters (factoryID, factoryName);
	}

	void prepare (const juce::dsp::ProcessSpec& spec_)
	{
		spec = spec_;
		parameters.prepare(spec);

		delayLine.prepare(spec);
		delayLine.setMaxDelayTimeMS(MinFrequencyMultiple * 1000.0f / minF);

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

		setFrequency(requestedFrequency());
		// don't glide from the old delay time, after prepare it may be longer than the delay line
		dtSmoother.setCurrentAndTargetValue(delayTime);
		clearBuffersIfNeeded();
		damper.reset();

		updateStiffness();
		for (auto& ap : stiffnessFilters)
			ap.reset();
	}

	/** Frequencies below the lowest the delay line can hold are raised by octaves */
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

		dtSmoother.setTargetValue(delayTime = calculateDelayTime(calculateFilterDelaySamples(dampF)));
	}

	/** The frequency in use, which may not be the one that was asked for */
	[[nodiscard]] float getFrequency() const noexcept { return frequency; }

	/** Stops any ringing and starts at the current frequency, without gliding to it */
	void noteStarted()
	{
		clearBuffersIfNeeded();
		dtSmoother.setCurrentAndTargetValue(delayTime);
		for (auto& ap : stiffnessFilters)
			ap.reset();
	}

	/** Soft clips the feedback loop, which bounds it however hard it is driven. On by default */
	void setSoftClip(const bool shouldSoftClip) noexcept { softClip = shouldSoftClip; }

	template <typename ProcessContext>
	void process (const ProcessContext& context) noexcept
	{
		juce::ScopedNoDenormals noDenormals;
		needsClearing = true;

		const auto tickSmoothers = parameters.checkForStateChange();

		// (an external frequency is applied again too, for changes of the other parameters)
		if (parameters.frequencySource == FrequencySource::parameter || !dtSmoother.isSmoothing())
			setFrequency(requestedFrequency());

		if (tickSmoothers)
			softClip ? processInternal<true, true>(context) : processInternal<true, false>(context);
		else
			softClip ? processInternal<false, true>(context) : processInternal<false, false>(context);
	}

private:
	[[nodiscard]] float requestedFrequency() const noexcept
	{
		return parameters.frequencySource == FrequencySource::parameter ? parameters.frequency.currentValue : frequency;
	}

	void clearBuffersIfNeeded()
	{
		if (needsClearing)
		{
			delayLine.reset();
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
		dt -= filterDelay; // (reading before writing makes the delay line exactly dt samples long)
		// cubic interpolation reads ahead of the write head below 2 samples, which makes the loop unstable
		// (notes this high are already out of tune: the loop filters use up the whole period)
		return juce::jlimit(2.0f, static_cast<float>(delayLine.getMaxDelayTimeSamps()) - 1.0f, dt);
	}

	template <bool TickSmoothers, bool SoftClip, typename ProcessContext>
	void processInternal (const ProcessContext& context) noexcept
	{
		const auto& inputBlock = context.getInputBlock();
		auto& outputBlock      = context.getOutputBlock();
		const auto numSamples  = outputBlock.getNumSamples();

		jassert (inputBlock.getNumSamples() == numSamples);

		const auto* input = inputBlock.getChannelPointer(0);
		auto* output = outputBlock.getChannelPointer(0);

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

			auto delayed = delayLine.readSample<sjf::interpolation::InterpolatorTypes::cubic>(dtSmoother.getNextValue());

			for (auto& ap : stiffnessFilters)
				delayed = ap.processSample(delayed, 0);

			delayed = damper.processSample(0, delayed);

			const auto next = input[i] + delayed * feedback; // read the input before writing the output: they may be the same
			if constexpr (SoftClip)
				delayLine.writeSample(sjf::helpers::Waveshapers::Clippers::tanh(next));
			else
				delayLine.writeSample(next);

			jassert(std::isfinite(delayed));
			output[i] = delayed;
		}

		for (size_t channel = 1; channel < outputBlock.getNumChannels(); ++channel)
			juce::FloatVectorOperations::copy(outputBlock.getChannelPointer(channel), output, static_cast<int>(numSamples));
	}

	static constexpr float MinFrequencyMultiple = 4.0f;
	/** The most the feedback loop can be given (at DC the filters don't attenuate, so it must stay below 1) */
	static constexpr float MaxFeedback = 0.99999f;

	sjf::helpers::DelayLine delayLine;
	juce::dsp::FirstOrderTPTFilter<float> damper;
	std::array<sjf::helpers::Allpass, NumStiffnessFilters> stiffnessFilters;

	juce::dsp::ProcessSpec spec{44100.0f, 32, 2};
	juce::LinearSmoothedValue<float> dtSmoother;
	float	frequency{440.0f},
			delayTime{static_cast<float>(spec.sampleRate) /frequency},
			piOverFs{juce::MathConstants<float>::pi / static_cast<float>(spec.sampleRate)},
			feedback{0.0f};

	const float minF = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(15));
	bool softClip{true};
	bool needsClearing{true}; // true whenever delayLine may hold non-zero samples
};
}
