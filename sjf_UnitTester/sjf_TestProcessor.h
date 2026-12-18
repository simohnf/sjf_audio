//
// A do-nothing AudioProcessor which owns an APVTS, for tests that need one
//

#pragma once

#include <JuceHeader.h>

namespace sjf::tests
{

struct TestProcessor : juce::AudioProcessor
{
	TestProcessor(juce::AudioProcessorValueTreeState::ParameterLayout& layout)
	: apvts(*this, nullptr, "Params", std::move(layout))
	{}

	const juce::String getName() const override { return "Test"; }
	void prepareToPlay(double, int) override {}
	void releaseResources() override {}
	void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
	double getTailLengthSeconds() const override { return 0; }
	bool acceptsMidi() const override { return false; }
	bool producesMidi() const override { return false; }
	juce::AudioProcessorEditor* createEditor() override { return nullptr; }
	bool hasEditor() const override { return false; }
	int getNumPrograms() override { return 0; }
	int getCurrentProgram() override { return 0; }
	void setCurrentProgram(int) override {}
	const juce::String getProgramName(int) override { return ""; }
	void changeProgramName(int, const juce::String&) override {}
	void getStateInformation(juce::MemoryBlock&) override {}
	void setStateInformation(const void*, int) override {}

	juce::AudioProcessorValueTreeState apvts;
};

}
