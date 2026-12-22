/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 14/12/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>

#include <sjf/synth/sjf_ADSR.h>

namespace sjf::synth{
/**
 * Sine carrier with up to two sine modulators, each with its own one-shot envelope.
 *
 * Routing
 * 	parallel:	M1 + M2 -> carrier
 * 	series:		M2 -> M1 -> carrier (if M1 is off, M2 modulates the carrier directly)
 *
 * Modulation type
 * 	phase:		the modulator is added to the target's phase
 * 	frequency:	the modulator is added to the target's frequency, scaled by the modulator's frequency so that a given
 * 				index produces the same spectrum as in phase mode (for a single sine modulator)
 *
 * Index is the peak phase deviation in radians, scaled by the modulator's envelope.
 * Modulator envelopes are ADSR::ReleaseMode::oneShot: they never receive a note off, so they release on their own
 * once the decay stage reaches the sustain level and the hold time has passed (hold at its maximum: never).
 */
class FMOscillator
{
public:
	static constexpr size_t NumModulators = 2;

	enum class ModulationType {phase, frequency};
	enum class Routing {parallel, series};

	static constexpr float MaxIndex = 10.0f;
	/** wrapPhase only accepts phases >= 0, so phase modulated phases are offset by a whole number of cycles larger than
	 *  the deepest possible phase modulation (every modulator at full index) */
	static constexpr float PhaseModulationOffset = 4.0f;
	static_assert(PhaseModulationOffset * juce::MathConstants<float>::twoPi > static_cast<float>(NumModulators) * MaxIndex);

	static juce::String getId()
	{
		return juce::String{"FM"};
	}

	static juce::String getName()
	{
		return juce::String{"FM"};
	}

	static constexpr std::array<float, 12> coarseRatios{0.25f, 0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f};

	struct Parameters : public helpers::AudioParametersBase
	{
		ChoiceState modulationType, routing;

		std::array<BoolState, NumModulators> modOn;
		std::array<ChoiceState, NumModulators> modRatio;
		std::array<FloatState, NumModulators> modFine, modIndex;

		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
		{
			auto factory = helpers::ParameterFactory::create (factoryID, factoryName);
			{
				const auto p = createTrackedParameter(*factory, modulationType, "Type", "Modulation Type", {"Phase", "Frequency"}, 0);
				sjf::helpers::ParameterFactory::setTooltip(p, "Use phase modulation or frequency modulation.");
				if (const auto modulatable = dynamic_cast<sjf::helpers::parameters::ParameterBase*>(p))
					modulatable->setModulatable(false);
			}
			{
				const auto p = createTrackedParameter(*factory, routing, "Route", "Routing", {"Parallel", "Series"}, 0);
				sjf::helpers::ParameterFactory::setTooltip(p, "Parallel: both modulators drive the carrier. Series: one modulator drives the other.");
				if (const auto modulatable = dynamic_cast<sjf::helpers::parameters::ParameterBase*>(p))
					modulatable->setModulatable(false);
			}
			return factory;
		}

		/** Creates the parameters for one modulator on its own (child) factory, while tracking them here */
		void createModulatorParameters (helpers::ParameterFactory& factory, const size_t index)
		{
			const juce::StringArray ratioNames{"1/4", "1/2", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};
			jassert(static_cast<size_t>(ratioNames.size()) == coarseRatios.size());

			createTrackedParameter(factory, modOn[index], "On", "On", index == 0);
			sjf::helpers::ParameterFactory::setTooltip(createTrackedParameter(factory, modRatio[index], "Ratio", "Ratio", ratioNames, 2), "The modulator's frequency as a multiple of the carrier's.");
			sjf::helpers::ParameterFactory::setTooltip(createTrackedPercentParameter(factory, modFine[index], "Fine", "Fine", 0.0f, 100.0f, 50.0f, 0.0f), "Raises the ratio, up to double.");
			sjf::helpers::ParameterFactory::setTooltip(createTrackedParameter(factory, modIndex[index], "Index", "Index", helpers::ParameterHelpers::createNormalisableRange(0.0f, MaxIndex, 2.0f), 2.0f), "The modulation depth. Higher values add more harmonics.");
		}

		[[nodiscard]] float getRatio(const size_t index) const
		{
			const auto choice = static_cast<size_t>(juce::jlimit(0, static_cast<int>(coarseRatios.size()) - 1, modRatio[index].currentValue));
			return coarseRatios[choice] * (1.0f + modFine[index].currentValue);
		}
	} parameters;

	FMOscillator() = default;

	void prepare (const juce::dsp::ProcessSpec& spec_)
	{
		spec = spec_;
		parameters.prepare(spec);

		auto monoSpec = spec;
		monoSpec.numChannels = 1;
		for (auto& env : envelopes)
			env.prepare(monoSpec);

		envelopeBuffer.setSize(static_cast<int>(NumModulators), static_cast<int>(spec.maximumBlockSize));
		oscOut.resize(spec.maximumBlockSize);
		frequencySmoother.reset(spec.sampleRate, 0.05);
		reset();
	}

	void reset()
	{
		parameters.reset();
		for (auto& env : envelopes)
			env.reset();
		envelopeBuffer.clear();
		frequencySmoother.setCurrentAndTargetValue(frequency);
		carrierPhase = 0.0f;
		std::ranges::fill(modPhases, 0.0f);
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

		if (numSamples == 0)
			return;

		// envelopes always run, so that switching a modulator on mid-note picks up where its envelope is
		for (auto m = 0ul; m < NumModulators; ++m)
		{
			auto envBlock = juce::dsp::AudioBlock<float>{envelopeBuffer}.getSingleChannelBlock(m).getSubBlock(0, numSamples);
			envelopes[m].process(juce::dsp::ProcessContextReplacing<float>{envBlock});
		}

		dispatchSmoothing(numSamples);

		juce::FloatVectorOperations::multiply(oscOut.data(), 0.25f, static_cast<int>(numSamples));

		for (size_t channel = 0; channel < numChannels; ++channel)
			juce::FloatVectorOperations::copy(outputBlock.getChannelPointer(channel), oscOut.data(), static_cast<int>(numSamples));
	}

	std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
	{
		auto factory = parameters.createParameters (factoryID, factoryName);

		// the modulators sit in their own selector group, so the editor shows one modulator at a time.
		// Its ID is a prefix of the modulator IDs ("M" -> "M1", "M2"), which keeps the modulators' parameter IDs unchanged.
		// The editor strips the parent's name from a group's name, so the modulators show as "Mod 1" and "Mod 2"
		const auto modulatorsID = factoryID + "M";
		const auto modulatorsName = factoryName + " Modulators";
		auto modulatorsFactory = helpers::ParameterFactory::create(modulatorsID, modulatorsName, false, false);
		modulatorsFactory->setIsSelectorGroup(true);

		for (auto m = 0ul; m < NumModulators; ++m)
		{
			const auto modID = modulatorsID + "M" + juce::String{m + 1};
			const auto modName = modulatorsName + " Mod " + juce::String{m + 1};

			// child factories are moved into their parent, so build each subtree before adding it
			auto modFactory = helpers::ParameterFactory::create(modID, modName, false, false);
			parameters.createModulatorParameters(*modFactory, m);
			modFactory->addChildFactory(envelopes[m].createParameters(modID + "Env", modName + " Envelope"));
			modulatorsFactory->addChildFactory(std::move(modFactory));

			parameters.addChildParameters(&envelopes[m].parameters);
		}

		factory->addChildFactory(std::move(modulatorsFactory));

		return factory;
	}

	void setFrequency(const float frequency_)
	{
		frequency = frequency_;
		frequencySmoother.setTargetValue(frequency);
	}

	void noteStarted()
	{
		frequencySmoother.setCurrentAndTargetValue(frequency);
		// the carrier free-runs (like AnalogOscillator) so a retriggered voice doesn't click, but the modulators restart
		// so every note's attack has the same timbre
		std::ranges::fill(modPhases, 0.0f);
		for (auto& env : envelopes)
			env.noteStarted();
	}

private:
	void dispatchSmoothing(const size_t numSamples) noexcept
	{
		if (parameters.checkForStateChange())
			dispatchModulationType<true>(numSamples);
		else
			dispatchModulationType<false>(numSamples);
	}

	template <bool TickSmoothers>
	void dispatchModulationType(const size_t numSamples) noexcept
	{
		if (static_cast<ModulationType>(parameters.modulationType.currentValue) == ModulationType::phase)
			dispatchRouting<TickSmoothers, ModulationType::phase>(numSamples);
		else
			dispatchRouting<TickSmoothers, ModulationType::frequency>(numSamples);
	}

	template <bool TickSmoothers, ModulationType Type>
	void dispatchRouting(const size_t numSamples) noexcept
	{
		if (static_cast<Routing>(parameters.routing.currentValue) == Routing::parallel)
			processInternal<TickSmoothers, Type, Routing::parallel>(numSamples);
		else
			processInternal<TickSmoothers, Type, Routing::series>(numSamples);
	}

	/**
	 * How much a modulator moves its target this sample.
	 * phase:		an offset to the target's phase, in cycles
	 * frequency:	an offset to the target's phase increment
	 */
	template <ModulationType Type>
	static float getModulationAmount(const float modulatorOutput, const float modulatorIncrement) noexcept
	{
		if constexpr (Type == ModulationType::phase)
		{
			juce::ignoreUnused(modulatorIncrement);
			return modulatorOutput * (1.0f / juce::MathConstants<float>::twoPi); // radians -> cycles
		}
		else
		{
			return modulatorOutput * modulatorIncrement;
		}
	}

	template <bool TickSmoothers, ModulationType Type, Routing Route>
	void processInternal(const size_t numSamples) noexcept
	{
		constexpr auto isPhaseMod = Type == ModulationType::phase;
		const auto sampleRate = static_cast<float>(spec.sampleRate);
		const auto* env1 = envelopeBuffer.getReadPointer(0);
		const auto* env2 = envelopeBuffer.getReadPointer(1);

		for (size_t i = 0; i < numSamples; ++i)
		{
			if constexpr (TickSmoothers)
				parameters.tickSmoothers();

			const auto on1 = parameters.modOn[0].currentValue;
			const auto on2 = parameters.modOn[1].currentValue;

			const auto carrierFrequency = frequencySmoother.isSmoothing() ? frequencySmoother.getNextValue() : frequencySmoother.getTargetValue();
			const auto carrierIncrement = carrierFrequency / sampleRate;

			auto carrierModulation = 0.0f;
			auto mod1Modulation = 0.0f;

			if (on2)
			{
				const auto increment = carrierIncrement * parameters.getRatio(1);
				const auto out = parameters.modIndex[1].currentValue * env2[i] * helpers::functions::waveforms::getSin(modPhases[1]);
				const auto amount = getModulationAmount<Type>(out, increment);

				if (Route == Routing::series && on1)
					mod1Modulation = amount;
				else
					carrierModulation += amount;

				modPhases[1] = helpers::functions::waveforms::wrapPhase(modPhases[1] + increment);
			}

			if (on1)
			{
				const auto increment = carrierIncrement * parameters.getRatio(0);
				const auto phase = isPhaseMod ? helpers::functions::waveforms::wrapPhase(PhaseModulationOffset + modPhases[0] + mod1Modulation) : modPhases[0];
				const auto out = parameters.modIndex[0].currentValue * env1[i] * helpers::functions::waveforms::getSin(phase);
				carrierModulation += getModulationAmount<Type>(out, increment);

				// through-zero FM can make the step negative: limit it to -Nyquist so that a single cycle of offset keeps wrapPhase's input >= 0
				const auto step = isPhaseMod ? increment : juce::jmax(-0.5f, increment + mod1Modulation);
				modPhases[0] = helpers::functions::waveforms::wrapPhase(step >= 0.0f ? modPhases[0] + step : 1.0f + modPhases[0] + step);
			}

			// getSin's fast floor truncates towards zero, so phase modulated phases must be wrapped back into 0 -> 1 first
			const auto phase = isPhaseMod ? helpers::functions::waveforms::wrapPhase(PhaseModulationOffset + carrierPhase + carrierModulation) : carrierPhase;
			oscOut[i] = helpers::functions::waveforms::getSin(phase);

			const auto step = isPhaseMod ? carrierIncrement : juce::jmax(-0.5f, carrierIncrement + carrierModulation);
			carrierPhase = helpers::functions::waveforms::wrapPhase(step >= 0.0f ? carrierPhase + step : 1.0f + carrierPhase + step);
		}
	}

	std::array<ADSR, NumModulators> envelopes{ADSR{ADSR::ReleaseMode::oneShot}, ADSR{ADSR::ReleaseMode::oneShot}};
	std::array<float, NumModulators> modPhases{};
	float carrierPhase{0.0f};

	juce::dsp::ProcessSpec spec{};
	juce::LinearSmoothedValue<float> frequencySmoother;
	float frequency{440.0f};
	juce::AudioBuffer<float> envelopeBuffer;
	std::vector<float> oscOut;
};

}
