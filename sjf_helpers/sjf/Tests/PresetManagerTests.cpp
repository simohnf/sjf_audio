//
// Tests for PresetManager
//

#include <JuceHeader.h>
#include <sjf/helpers/sjf_PresetManager.h>

namespace sjf::tests
{

class PresetManagerTests : public juce::UnitTest
{
public:
	PresetManagerTests()
		: juce::UnitTest("PresetManager", "sjf_audio Unit Tests") {}

	void runTest() override
	{
		using namespace helpers;

		const auto factory = ParameterFactory::create("Test", "Test");
		factory->addChildFactory(ParameterFactory::create("TestChild", "TestChild"));
		const auto metadata = ParameterFactory::createMetadataTree(*factory);
		const auto& group = *factory->getAudioProcessorParameterGroup();

		juce::ValueTree state{"Params"};
		PresetManager::initAPVTS(state, group, &metadata);
		// so that a group which is removed and then recreated empty can be detected
		state.getChildWithName("TestChild").setProperty(preset_manager::ids::presetNameId, "Kept", nullptr);
		const auto validState = state.createCopy();

		beginTest("initAPVTS leaves a valid state unchanged");
		{
			PresetManager::initAPVTS(state, group, &metadata);
			expect(state.isEquivalentTo(validState));
		}

		beginTest("initAPVTS removes an unknown state tree");
		{
			juce::ValueTree bogus{"Bogus"};
			bogus.appendChild(juce::ValueTree{"BogusChild"}, nullptr);
			state.appendChild(bogus, nullptr);

			PresetManager::initAPVTS(state, group, &metadata);
			expect(state.isEquivalentTo(validState));
		}
	}
};

static PresetManagerTests presetManagerTests;

}
