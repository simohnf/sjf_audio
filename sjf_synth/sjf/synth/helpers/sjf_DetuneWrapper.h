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
#include <sjf/helpers/sjf_OptionalCalls.h>

namespace sjf::helpers{
/**
 * Adds octave, semitone and fine tuning to a pitched processor.
 *
 * The wrapped processor must provide setFrequency(float) and noteStarted().
 * The tuned frequency is passed on whenever the frequency is set, on each note start, and at the start of every block.
 * Tuning changes are not smoothed here: the wrapped processor is responsible for smoothing frequency changes.
 *
 * @tparam Processor	the pitched processor to wrap
 * @tparam MaxOctaves	the octave parameter's range is +/- MaxOctaves
 */
template <typename Processor, int MaxOctaves = 2>
class DetuneWrapper
{
public:
	struct Parameters : public sjf::helpers::AudioParametersBase
	{
		IntState octave, semitone;
		FloatState fine;

		std::unique_ptr<sjf::helpers::ParameterFactory> createParameters (const juce::String&, const juce::String&) override
		{
			if (targetFactory)
			{
				// the parameters are inserted into the wrapped processor's parameter tree
				createTrackedParameter(*targetFactory, octave, "Octave", "Octave", -MaxOctaves, MaxOctaves, 0);
				createTrackedParameter(*targetFactory, semitone, "Semitone", "Semitone", -12, 12, 0);
				createTrackedParameter(*targetFactory, fine, "Fine", "Fine",
									   sjf::helpers::ParameterHelpers::createNormalisableRange(-100.0f, 100.0f, 0.0f), 0.0f, {},
									   juce::AudioParameterFloatAttributes{}.withLabel("cents"));
			}
			else
			{
				jassertfalse;
			}

			targetFactory = nullptr;

			return std::unique_ptr<sjf::helpers::ParameterFactory>{nullptr};
		}

		void setParameterFactory(sjf::helpers::ParameterFactory* factoryToUse)
		{
			targetFactory = factoryToUse;
		}

		[[nodiscard]] float getFrequencyMultiplier() const
		{
			const auto semitones = static_cast<float>(octave.currentValue * 12 + semitone.currentValue) + fine.currentValue * 0.01f;
			return std::exp2(semitones / 12.0f);
		}
	private:
		sjf::helpers::ParameterFactory* targetFactory{nullptr};
	} parameters;

	//==============================================================================
	void prepare (const juce::dsp::ProcessSpec& spec_)
	{
		processor.prepare (spec_);
		parameters.prepare (spec_);
		reset();
	}

	void reset()
	{
		parameters.reset();
		updateMultiplier();
		// the wrapped processor resets to the current tuning, not whatever it was last given
		processor.setFrequency(frequency * multiplier);
		processor.reset();
	}

	//==============================================================================
	template <typename ProcessContext>
	void process (const ProcessContext& context) noexcept
	{
		if (parameters.checkForStateChange())
		{
			parameters.reset(); // the wrapped processor smooths frequency changes, so jump straight to the new values
			updateMultiplier();
		}

		processor.setFrequency(frequency * multiplier);
		processor.process(context);
	}

	//==============================================================================
	template <typename... Args>
	std::unique_ptr<sjf::helpers::ParameterFactory> createParameters (
		const juce::String& factoryID,
		const juce::String& factoryName,
		Args&&... configArgs)
	{
		auto factory = processor.createParameters (factoryID, factoryName, std::forward<Args> (configArgs)...);

		if (factory == nullptr)
		{
			jassertfalse;
			return nullptr;
		}

		parameters.setParameterFactory (factory.get());
		parameters.createParameters (factoryID, factoryName);
		parameters.addChildParameters(&processor.parameters);

		return factory;
	}

	//==============================================================================
	[[nodiscard]] Processor& getProcessor() noexcept { return processor; }
	[[nodiscard]] const Processor& getProcessor() const noexcept { return processor; }

	void setFrequency(const float frequency_)
	{
		frequency = frequency_;
		processor.setFrequency(frequency * multiplier);
	}

	void noteStarted()
	{
		// pick up any tuning change made since the last block, so the note starts at the right pitch
		if (parameters.checkForStateChange())
		{
			parameters.reset();
			updateMultiplier();
		}

		processor.setFrequency(frequency * multiplier);
		processor.noteStarted();
	}

	void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
	{
		sjf::optional_calls::setPositionInfo(processor, positionInfo);
	}

	int getLatencySamples() { return sjf::optional_calls::getLatencySamples(processor); }

	void attachToState(juce::ValueTree& parentTree) { sjf::optional_calls::attachToState(processor, parentTree); }
	void attachAPVTS(juce::AudioProcessorValueTreeState& apvts) { sjf::optional_calls::attachAPVTS(processor, apvts); }

private:
	void updateMultiplier()
	{
		multiplier = parameters.getFrequencyMultiplier();
	}

	Processor processor;
	float frequency{440.0f};
	float multiplier{1.0f};
};

}
