/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 09/11/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>
#include <sjf/helpers/sjf_OptionalCalls.h>
#include <sjf/synth/sjf_ADSR.h>

namespace sjf::synth{

template<typename Oscillator, typename Envelope = ADSR>
class SynthVoice : public juce::MPESynthesiserVoice
{
public:
	struct Parameters : public helpers::AudioParametersBase
	{
		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
		{
			auto factory = helpers::ParameterFactory::create (factoryID, factoryName);

			return factory;
		}

	} parameters;


	void prepare (const juce::dsp::ProcessSpec& spec_)
	{
		spec = spec_;
		parameters.prepare(spec);
		oscillator.prepare(spec);

		oscBuffer.setSize(static_cast<int>(spec.numChannels), static_cast<int>(spec.maximumBlockSize));
		envelopeBuffer.setSize(1, static_cast<int>(spec.maximumBlockSize));
		auto monoSpec = spec;
		monoSpec.numChannels = 1;
		envelope.prepare(monoSpec);
		reset();
	}

	void reset()
	{
		parameters.reset();
		oscillator.reset();
		oscBuffer.clear();
		envelope.reset();
	}

	std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
	{
		auto factory = parameters.createParameters (factoryID, factoryName);

		factory->addChildFactory(envelope.createParameters(factoryID + "Env", factoryName + " Envelope"));
		factory->addChildFactory(oscillator.createParameters(factoryID + "Osc", factoryName + " Oscillator"));

		parameters.addChildParameters(&envelope.parameters);
		parameters.addChildParameters(&oscillator.parameters);

		return factory;
	}

	void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo)
	{
		sjf::optional_calls::setPositionInfo(oscillator, positionInfo);
		sjf::optional_calls::setPositionInfo(envelope, positionInfo);
	}


	void attachAPVTS(juce::AudioProcessorValueTreeState& apvts)
	{
		sjf::optional_calls::attachAPVTS(oscillator, apvts);
		sjf::optional_calls::attachAPVTS(envelope, apvts);
	}

	// MPE Synthesiser Voice methods
	void noteStarted() override
	{
		envelope.noteStarted();
		const auto f = getCurrentlyPlayingNote().getFrequencyInHertz();
		oscillator.setFrequency(static_cast<float>(f));
		oscillator.noteStarted();
	}

	void noteStopped (bool allowTailOff) override
	{
		envelope.noteStopped(allowTailOff);
	}

	void notePressureChanged() override {}

	void notePitchbendChanged() override
	{
		oscillator.setFrequency(static_cast<float>(currentlyPlayingNote.getFrequencyInHertz()));
	}

	void noteTimbreChanged() override {}

	void noteKeyStateChanged() override {}

	void renderNextBlock (AudioBuffer<float>& outputBuffer,
								  int startSample,
								  int numSamples) override
	{
		if (!isActive())
			return;

		oscBuffer.clear(0, numSamples);

		auto oscBlock = juce::dsp::AudioBlock<float> {oscBuffer}.getSubBlock(0, static_cast<size_t>(numSamples));
		auto envelopeBlock = juce::dsp::AudioBlock<float> {envelopeBuffer}.getSubBlock(0, static_cast<size_t>(numSamples));
		auto synthBlock = juce::dsp::AudioBlock<float> {outputBuffer}.getSubBlock(static_cast<size_t>(startSample), static_cast<size_t>(numSamples));

		jassert(synthBlock.getNumChannels() == oscBlock.getNumChannels());
		jassert(envelopeBlock.getNumChannels() == 1);
		jassert(synthBlock.getNumSamples() == oscBlock.getNumSamples());
		jassert(synthBlock.getNumSamples() == envelopeBlock.getNumSamples());

		auto oscContext = juce::dsp::ProcessContextReplacing<float>{oscBlock};
		oscillator.process(oscContext);

		auto envelopeContext = juce::dsp::ProcessContextReplacing<float>{envelopeBlock};
		envelope.process(envelopeContext);

		for ( auto channel = 0ul; channel < static_cast<size_t>(synthBlock.getNumChannels()); ++channel)
			oscBlock.getSingleChannelBlock(channel).multiplyBy(envelopeBlock);

		if (envelope.isFinished())
			clearCurrentNote();

		synthBlock.add(oscBlock);
	}

	[[nodiscard]] bool isActive() const override
	{
		return envelope.isActive();
	}
private:
	Oscillator oscillator;
	Envelope envelope;
    juce::dsp::ProcessSpec spec{};
	juce::AudioBuffer<float> oscBuffer, envelopeBuffer;
	bool canBeUsed{true};

};

}


