/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 15/11/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>

namespace sjf::synth{
class ADSR
{
	struct Smoother
	{
		void reset()
		{
			smoother.setCurrentAndTargetValue(0.0f);
			count = 0ul;
		}

		void updateStepsAndTarget(const size_t stepsInRamp_, const float targetValue_)
		{
			if (smoother.isSmoothing())
			{
				const auto current = smoother.getCurrentValue();
				count = (stepsInRamp > 0ul) ?
							static_cast<size_t>(juce::jmap(static_cast<float>(count), 0.0f, static_cast<float>(stepsInRamp),
													   0.0f, static_cast<float>(stepsInRamp_))) :
							stepsInRamp_;
				count = juce::jmin(count, stepsInRamp_);
				smoother.reset(static_cast<int>(stepsInRamp_ - count));
				smoother.setCurrentAndTargetValue(current);
			}
			else
			{
				smoother.reset(static_cast<int>(stepsInRamp_));
				count = 0ul;
			}
			smoother.setTargetValue(targetValue_);
			stepsInRamp = stepsInRamp_;
		}

		void trigger(const size_t stepsInRamp_, const float targetValue_)
		{
			const auto current = smoother.getCurrentValue();
			count = 0ul;
			smoother.reset(static_cast<int>(stepsInRamp_));
			smoother.setCurrentAndTargetValue(current);
			smoother.setTargetValue(targetValue_);
			stepsInRamp = stepsInRamp_;
		}

		float getNextValue()
		{
			count++;
			return smoother.getNextValue();
		}

		void advance(const size_t sampsToAdvance)
		{
			count = juce::jmin(count + sampsToAdvance, stepsInRamp);
		}

		size_t getRemainingSamples() const
		{
			return count <= stepsInRamp ? stepsInRamp - count : 0;
		}

		bool isSmoothing() const
		{
			return smoother.isSmoothing();
		}

		size_t stepsInRamp{}, count{};
		juce::LinearSmoothedValue<float> smoother;
	};
public:
	enum class Stage{attack, decay, hold, release, idle} stage{Stage::idle};

	/**
	 * How the envelope reaches its release stage. Fixed at construction, because it decides which parameters exist.
	 * noteOff:	standard ADSR, the sustain level is held until noteStopped is called, which starts the release
	 * oneShot:	never receives a note off: after the decay stage reaches the sustain level it is held for the hold time, then released.
	 * 			A hold parameter is created. When it is at its maximum the hold is infinite: the envelope never releases (until the next noteStarted)
	 *
	 * In oneShot mode noteStopped(true) is ignored. noteStopped(false) still stops the envelope immediately.
	 */
	enum class ReleaseMode{noteOff, oneShot};

	explicit ADSR(const ReleaseMode releaseMode_ = ReleaseMode::noteOff)
	{
		parameters.releaseMode = releaseMode_;
	}

	struct Parameters : public helpers::AudioParametersBase
	{
		/** The hold time parameter (oneShot mode) is infinite at this value */
		static constexpr float maxHoldMs = 10000.0f;

		FloatState attackTime, decayTime, sustain, releaseTime, holdTime;
		ReleaseMode releaseMode{ReleaseMode::noteOff};

		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
		{
			auto factory = helpers::ParameterFactory::create (factoryID, factoryName, false, false);
			auto timeMapping = [&](const float x){ return juce::jmax(1.0f, x * 0.001f * static_cast<float>(spec.sampleRate)); };
			createTrackedTimeParameter(*factory, attackTime, "Att", "Attack", 0.0f, 2000.0f, 100.0f, 1.0f, timeMapping);
			createTrackedTimeParameter(*factory, decayTime, "Dec", "Decay", 0.0f, 2000.0f, 100.0f, 100.0f, timeMapping);
			createTrackedPercentParameter(*factory, sustain, "Sus", "Sustain");
			juce::RangedAudioParameter* hold = nullptr;
			if (releaseMode == ReleaseMode::oneShot)
				hold = createTrackedTimeParameter(*factory, holdTime, "Hold", "Hold", 0.0f, maxHoldMs, 500.0f, 0.0f, timeMapping,
										   helpers::ParameterHelpers::withInfinityAtMax(juce::AudioParameterFloatAttributes{}.withLabel("ms"), maxHoldMs));
			auto* release = createTrackedTimeParameter(*factory, releaseTime, "Rel", "Release", 0.0f, 2000.0f, 100.0f, 100.0f, timeMapping);
			if (hold != nullptr) // an infinite hold never reaches the release
				helpers::conditional_parameters::addCondition(*factory, release->getParameterID(), hold->getParameterID(), false, 0.999999f);

			return factory;
		}
	} parameters;

	void prepare (const juce::dsp::ProcessSpec& spec_)
	{
		spec = spec_;
		parameters.prepare(spec);
		reset();
	}

	void reset()
	{
		parameters.reset();
		stage = Stage::idle;
		smoother.reset();
	}

	template<typename Context>
	void process(const Context& context)
	{
		if (context.getOutputBlock().getNumSamples() == 0)
		{
			return;
		}

		if (!smoother.isSmoothing())
		{
			updateStage();
		}

		if (stage == Stage::idle)
		{
			parameters.reset();
			context.getOutputBlock().fill(0.0f);
			return;
		}

		// four possible states
		// 1) nothing changes just apply ramp
		// 2) state changes (just do smaller blocks)
		// 3) parameters change (need to smooth)
		// 4) parameters AND stage changes
		if (parameters.checkForStateChange())
		{
			dispatchSmoothing<true>(context);
		}
		else
		{
			dispatchSmoothing<false>(context);
		}
	}

	[[nodiscard]] bool isFinished() const
	{
		return (stage == Stage::idle && !smoother.smoother.isSmoothing());
	}

	[[nodiscard]] bool isActive() const
	{
		return !isFinished();
	}

	void noteStarted()
	{
		stage = Stage::attack;
		smoother.trigger(static_cast<size_t>(parameters.attackTime.currentValue), 1.0f);
	}

	void noteStopped(const bool allowTailOff)
	{
		if (allowTailOff && parameters.releaseMode != ReleaseMode::noteOff)
		{
			return;
		}

		if (!(stage == Stage::release || stage == Stage::idle))
		{
			if (allowTailOff)
			{
				stage = Stage::release;
				smoother.trigger(static_cast<size_t>(parameters.releaseTime.currentValue), 0.0f);
			}
			else
			{
				stage = Stage::idle;
				smoother.reset();
			}
		}
	}

	std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
	{
		return parameters.createParameters (factoryID, factoryName);
	}
private:
	template<bool TickSmoothers, typename Context>
	void dispatchSmoothing(const Context& context)
	{
		auto getNumSamples = [this](const size_t samplesRemaining){
			// idle has no ramp, and a noteOff envelope holds the sustain level until its note off (note offs never fall inside a block):
			// those fill the rest of the block. Any other stage that has no next stage (an infinite hold) enters itself again in updateStage
			const auto stageIsOpenEnded = stage == Stage::idle
										|| (stage == Stage::decay && parameters.releaseMode == ReleaseMode::noteOff);
			return stageIsOpenEnded ? samplesRemaining : juce::jmin(samplesRemaining, smoother.getRemainingSamples());
		};

		auto samplesRemaining = context.getOutputBlock().getNumSamples();
		auto numSamples = getNumSamples(samplesRemaining);
		auto i = 0ul;
		while (i < context.getOutputBlock().getNumSamples() && numSamples > 0)
		{
			auto block = context.getOutputBlock().getSubBlock(i, numSamples);
			auto subContext = juce::dsp::ProcessContextReplacing<float>(block);

			switch (stage)
			{
				case Stage::idle:
					parameters.reset();
					subContext.getOutputBlock().fill(0.0f);
					break;
				case Stage::attack:
					processInternal<TickSmoothers, Stage::attack>(subContext);
					break;
				case Stage::decay:
					processInternal<TickSmoothers, Stage::decay>(subContext);
					break;
				case Stage::hold:
					processInternal<TickSmoothers, Stage::hold>(subContext);
					break;
				case Stage::release:
					processInternal<TickSmoothers, Stage::release>(subContext);
					break;
			}

			if (!smoother.isSmoothing())
			{
				updateStage();
			}

			i += numSamples;
			samplesRemaining -= numSamples;
			numSamples = getNumSamples(samplesRemaining);
		}
	}

	template<bool TickSmoothers, Stage stage_, typename Context>
	void processInternal(const Context& context)
	{
		auto block = context.getOutputBlock();
		block.fill(1.0f);
		if constexpr (TickSmoothers)
		{
			for (auto i = 0ul; i < block.getNumSamples(); i++)
			{
				parameters.tickSmoothers();
				updateSmoother<stage_>();
				block.setSample(0, static_cast<int>(i), smoother.getNextValue());
			}
		}
		else
		{
			block.multiplyBy(smoother.smoother);
			smoother.advance(block.getNumSamples());
		}
	}

	template<Stage stage_>
	void updateSmoother()
	{
		if constexpr (stage_ == Stage::attack)
		{
			smoother.updateStepsAndTarget(static_cast<size_t>(parameters.attackTime.currentValue), 1.0f);
		}
		else if constexpr (stage_ == Stage::decay)
		{
			smoother.updateStepsAndTarget(static_cast<size_t>(parameters.decayTime.currentValue), parameters.sustain.currentValue);
		}
		else if constexpr (stage_ == Stage::hold)
		{
			// a ramp from the sustain level to the sustain level: the level holds, and the smoother still counts the steps
			smoother.updateStepsAndTarget(static_cast<size_t>(parameters.holdTime.currentValue), parameters.sustain.currentValue);
		}
		else if constexpr (stage_ == Stage::release)
		{
			smoother.updateStepsAndTarget(static_cast<size_t>(parameters.releaseTime.currentValue), 0.0f);
		}
		else if constexpr (stage_ == Stage::idle)
		{
			smoother.reset();
			return;
		}
		else
		{
			static_assert(false, "Invalid stage");
		}
	}

	void updateStage()
	{
		if (!smoother.smoother.isSmoothing())
		{
			if (stage == Stage::decay && parameters.releaseMode == ReleaseMode::oneShot)
			{
				// the ramp can be finished while samples remain when the sustain level equals the peak: hold for the decay time
				if (smoother.getRemainingSamples() > 0)
					return;
				stage = Stage::hold;
			}
			else if (stage == Stage::hold)
			{
				if (smoother.getRemainingSamples() > 0)
					return;
				// a hold time at its maximum (in samples here) is infinite: the hold is entered again
				const auto goToRelease = parameters.holdTime.currentValue < Parameters::maxHoldMs * 0.001f * static_cast<float>(spec.sampleRate) * 0.99999f;
				stage = goToRelease ? Stage::release : Stage::hold;
			}
			else
			{
				stage = (stage == Stage::attack) ? Stage::decay :
						(stage == Stage::release) ? Stage::idle :
						stage;
			}

			switch (stage)
			{
				case Stage::attack:
					updateSmoother<Stage::attack>();
					break;
				case Stage::decay:
					updateSmoother<Stage::decay>();
					break;
				case Stage::hold:
					updateSmoother<Stage::hold>();
					break;
				case Stage::release:
					updateSmoother<Stage::release>();
					break;
				case Stage::idle:
					updateSmoother<Stage::idle>();
					break;
			}
		}
	}

	juce::dsp::ProcessSpec spec{};
	Smoother smoother{};
};

}

#if JUCE_MODULE_AVAILABLE_sjf_modulation
#include <sjf/dsp/sjf_Modulation.h>

namespace sjf
{
	class ModulatorADSR : public sjf::dsp::modulation::ModulatorBase
	{
	public:
		enum class TriggerMode {legato, retrigger};

		struct Parameters : public sjf::helpers::AudioParametersBase
		{
			ChoiceState mode;

			std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String&, const juce::String&) override
			{
				if (targetFactory)
				{
					sjf::helpers::ParameterFactory::setTooltip(createTrackedParameter(*targetFactory, mode, "Mode", "Mode", {"Legato", "Retrigger"}, 0), "Retrigger restarts the envelope on every new note. Legato only restarts it when no other notes are held.");
				}
				else
				{
					jassertfalse;
				}

				targetFactory = nullptr;

				return std::unique_ptr<helpers::ParameterFactory>{nullptr};
			}


			void setTargetFactory(helpers::ParameterFactory* target_)
			{
				targetFactory = target_;
			}
		private:
			helpers::ParameterFactory* targetFactory{nullptr};
		} parameters;


		[[nodiscard]] juce::String getModulatorID() const override
		{
			return id;
		}

		float getModulationSample() const noexcept override
		{
			return output;
		}

		void prepare (const juce::dsp::ProcessSpec& spec_)
		{
			adsr.prepare(spec_);
			adsrBuffer.setSize(static_cast<int>(spec_.numChannels), static_cast<int>(spec_.maximumBlockSize));
		}

		void reset()
		{
			adsr.reset();
			adsrBuffer.clear();
			activeNotes = 0;
		}

		template <typename ProcessContext>
		void process (const ProcessContext& context) noexcept
		{
			auto numSamples = context.getOutputBlock().getNumSamples();
			auto lfoBlock = juce::dsp::AudioBlock<float>{adsrBuffer}.getSubBlock(0, numSamples);
			const auto lfoContext = juce::dsp::ProcessContextReplacing<float>{lfoBlock};


			parameters.checkForStateChange();
			parameters.reset();

			if (midiBuffer)
			{
				for (auto metadata : *midiBuffer)
				{
					const auto& message = metadata.getMessage();

					if (message.isNoteOn())
					{
						activeNotes++;
						if (activeNotes == 1 || static_cast<TriggerMode>(parameters.mode.currentValue) == TriggerMode::retrigger)
						{
							adsr.noteStarted();
						}
					}
					else if (message.isNoteOff())
					{
						activeNotes--;
						if (activeNotes == 0)
						{
							adsr.noteStopped(true);
						}
						else if (activeNotes < 0)
						{
							adsr.noteStopped(true);
							activeNotes = 0;
						}
					}
				}
			}

			adsr.process(lfoContext);

			output = juce::jmap(adsrBuffer.getSample(0, static_cast<int>(numSamples) - 1), 0.0f, 1.0f);
		}

		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
		{
			id = factoryID;
			auto factory = adsr.createParameters(factoryID, factoryName);

			parameters.setTargetFactory(factory.get());
			parameters.createParameters(factoryID, factoryName);

			return factory;
		}

		void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
		{
			sjf::optional_calls::setPositionInfo(adsr, positionInfo);
		}

		void pushMidiBuffer(const juce::MidiBuffer& midiBuffer_)
		{
			midiBuffer = &midiBuffer_;
		}

	private:
		juce::AudioBuffer<float> adsrBuffer;
		const MidiBuffer* midiBuffer{nullptr};
		juce::String id{};
		sjf::synth::ADSR adsr;
		float output{};
		int activeNotes{0};
	};
}
#endif

