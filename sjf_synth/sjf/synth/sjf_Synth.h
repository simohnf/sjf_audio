/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 06/11/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>
#include <sjf/helpers/sjf_OptionalCalls.h>

namespace sjf::synth{
template <typename VoiceType, size_t MaxVoices = 16>
class Synth
{
public:
    struct Parameters : public helpers::AudioParametersBase
    {
    	IntState numVoices {};

        std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
        {
            auto factory = helpers::ParameterFactory::create (factoryID, factoryName, true, false);
        	// if constexpr(MaxVoices > 1)
        	// {
        	// 	const auto att = juce::AudioParameterChoiceAttributes{}.withAutomatable(false);
        	// 	auto p = createTrackedParameter(*factory, numVoices, "NVoices", "NumVoices", 1, MaxVoices, MaxVoices);
        	// 	if (const auto modulatable = dynamic_cast<sjf::helpers::parameters::ParameterBase*>(p))
        	// 		modulatable->setModulatable(false);
        	// }
            return factory;
        }

    } parameters;


	Synth()
	{
		for (size_t i = 0; i < MaxVoices; ++i)
			mpeSynth.addVoice(new VoiceType());

		// asyncVoiceUpdater.triggerUpdate();

		mpeSynth.enableLegacyMode(24);
	}

    void prepare (const juce::dsp::ProcessSpec& spec_)
    {
        spec = spec_;
        parameters.prepare(spec);
		mpeSynth.setCurrentPlaybackSampleRate(spec.sampleRate);
		synthOutputBuffer.setSize(static_cast<int>(spec.numChannels),
								  static_cast<int>(spec.maximumBlockSize),
								  false, false, true);

		for (int i = 0; i < mpeSynth.getNumVoices(); ++i)
		{
			if (auto* v = dynamic_cast<VoiceType*>(mpeSynth.getVoice(i)))
 				v->prepare(spec);
		}



        reset();
    }

    void reset()
    {
        parameters.reset();
		mpeSynth.turnOffAllVoices(false);
		for ( auto i = 0; i < mpeSynth.getNumVoices(); ++i )
		{
			if (auto voice = dynamic_cast<VoiceType*>(mpeSynth.getVoice(i)))
			{
				voice->reset();
			}
		}
		synthOutputBuffer.clear();
    }

	void pushMidiBuffer(const juce::MidiBuffer& midiBuffer)
	{
		incomingMidi = &midiBuffer;
	}

    template <typename Context>
    void process (const Context& context) noexcept
    {
		auto& outBlock = context.getOutputBlock();
		const auto numSamples = static_cast<int>(outBlock.getNumSamples());
		[[maybe_unused]] const auto numChannels = static_cast<int>(outBlock.getNumChannels());

		parameters.checkForStateChange();
		parameters.reset();

		// if (parameters.numVoices.currentValue != mpeSynth.getNumVoices())
		// 	asyncVoiceUpdater.triggerUpdate();

		synthOutputBuffer.clear(0, numSamples);

		mpeSynth.renderNextBlock(synthOutputBuffer, (incomingMidi ? *incomingMidi : dummyMidiBuffer), 0, numSamples);

		auto synthBlock = juce::dsp::AudioBlock<float> {synthOutputBuffer}.getSubBlock(0, static_cast<size_t>(numSamples));

		outBlock.copyFrom(synthBlock);

		incomingMidi = nullptr;
    }

    std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
    {
        auto factory = parameters.createParameters (factoryID, factoryName);

		auto masterVoice = dynamic_cast<VoiceType*>(mpeSynth.getVoice(0));
		jassert(masterVoice);

		factory->addChildFactory(masterVoice->createParameters(factoryID+"V", factoryName+" Voice"));

		for ( auto i = 1ul; i < MaxVoices; ++i )
		{
			if (auto voice = dynamic_cast<VoiceType*>(mpeSynth.getVoice(static_cast<int>(i))))
			{
				auto dummy = voice->createParameters("V" + String(i), "Voice " + String(i));
				voice->parameters.setMasterAudioParameters(&(masterVoice->parameters));
			}
			else
			{
				jassertfalse;
			}
		}

		return factory;

    }

    void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
    {
		for ( auto i = 0; i < mpeSynth.getNumVoices(); ++i )
		{
			if (auto voice = dynamic_cast<VoiceType*>(mpeSynth.getVoice(static_cast<int>(i))))
			{
				sjf::optional_calls::setPositionInfo(*voice, positionInfo);
			}
			else
			{
				jassertfalse;
			}
		}
    }

	[[nodiscard]] int getNumActiveVoices() const
	{
		auto numActive = 0;
		for (auto i = 0; i < mpeSynth.getNumVoices(); ++i)
			if (const auto* voice = mpeSynth.getVoice(i); voice != nullptr && voice->isActive())
				++numActive;
		return numActive;
	}

	void attachAPVTS (juce::ValueTree& apvts)
    {
		for ( auto i = 0; i < mpeSynth.getNumVoices(); ++i )
		{
			if (auto voice = dynamic_cast<VoiceType*>(mpeSynth.getVoice(static_cast<int>(i))))
			{
				sjf::optional_calls::attachAPVTS(*voice, apvts);
			}
			else
			{
				jassertfalse;
			}
		}
    }

private:

    juce::dsp::ProcessSpec spec{};
	juce::MPESynthesiser    mpeSynth;
	juce::AudioBuffer<float> synthOutputBuffer; // Pre-allocated member buffer
	const juce::MidiBuffer*        incomingMidi{nullptr};
	juce::MidiBuffer        dummyMidiBuffer;

	using Callback = std::function<void()>;
	std::shared_ptr<int> guard = std::make_shared<int>(42);
	sjf::helpers::AsyncCallbackInvoker<Callback> asyncVoiceUpdater{[this, safeThis = std::weak_ptr(guard)](){
		if (!safeThis.expired())
		{
			if (mpeSynth.getNumVoices() >= parameters.numVoices.currentValue)
			{
				mpeSynth.reduceNumVoices(parameters.numVoices.currentValue);
			}
			else
			{
				for (auto i = mpeSynth.getNumVoices(); i < parameters.numVoices.currentValue; ++i)
				{
					mpeSynth.addVoice(new VoiceType());
				}

				prepare(spec);
			}

			jassert(mpeSynth.getNumVoices() == parameters.numVoices.currentValue);
		}
	}};
};

}


