//
// Tests for PresetManager
//

#include <JuceHeader.h>
#include "sjf_UnitTester/sjf_TestProcessor.h"
#include <sjf/helpers/sjf_Gain.h>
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
		testInitAPVTS();
		testLoadFromVT();
		testPresetChanged();
		testGroupPresets();
		testSimilarGroupIDs();
	}

private:
	void testInitAPVTS()
	{
		using namespace helpers;

		const auto factory = ParameterFactory::create("Test", "Test");
		factory->addChildFactory(ParameterFactory::create("TestChild", "TestChild"));
		factory->addChildFactory(ParameterFactory::createDynamicProcessorSequence("TestSeq", "TestSeq", 2));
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

		beginTest("initAPVTS keeps sequence and modulation connection trees");
		{
			auto withExtras = validState.createCopy();
			const auto addTree = [&](const juce::String& type)
			{
				juce::ValueTree tree{type};
				tree.setProperty("Data", 1, nullptr);
				withExtras.appendChild(tree, nullptr);
			};
			addTree("TestSeq" + dynamic_processor_sequence::ids::sequenceTreeId.toString());
			addTree("TestChild" + sjf::dsp::modulation::ids::modulationConnectionsID.toString());
			const auto expected = withExtras.createCopy();

			PresetManager::initAPVTS(withExtras, group, &metadata);
			expect(withExtras.isEquivalentTo(expected));
		}

		beginTest("initAPVTS removes nothing without metadata");
		{
			auto unknown = validState.createCopy();
			unknown.appendChild(juce::ValueTree{"Bogus"}, nullptr);

			PresetManager::initAPVTS(unknown, group, nullptr);
			expect(unknown.getChildWithName("Bogus").isValid());
		}
	}

	void testLoadFromVT()
	{
		using namespace helpers;

		Gain<> gainA, gainB;
		const auto factory = ParameterFactory::create("Test", "Test");
		factory->addChildFactory(gainA.createParameters("TestA", "TestA"));
		factory->addChildFactory(gainB.createParameters("TestB", "TestB"));

		juce::AudioProcessorValueTreeState::ParameterLayout layout;
		layout.add(std::move(factory->getAudioProcessorParameterGroup()));
		TestProcessor processor(layout);
		const auto& group = processor.getParameterTree();
		const auto* groupA = findGroup(group, "TestA");
		const auto* groupB = findGroup(group, "TestB");
		jassert(groupA != nullptr && groupB != nullptr);

		const auto parameters = group.getParameters(true);
		juce::Array<float> saved;
		for (const auto* parameter : parameters)
			saved.add(parameter->getValue());

		const auto changeAll = [&]()
		{
			for (auto i = 0; i < parameters.size(); ++i)
				parameters[i]->setValueNotifyingHost(saved[i] < 0.5f ? 1.0f : 0.0f);
		};
		const auto isSaved = [&](const juce::AudioProcessorParameter* parameter)
		{
			return std::abs(parameter->getValue() - saved[parameters.indexOf(const_cast<juce::AudioProcessorParameter*>(parameter))]) < 1.0e-5f;
		};

		const auto preset = PresetManager::saveToVT(group);
		const auto presetA = PresetManager::saveToVT(*groupA);

		beginTest("loadFromVT restores the saved values");
		{
			changeAll();
			PresetManager::loadFromVT(group, preset);
			for (const auto* parameter : parameters)
				expect(isSaved(parameter));
		}

		beginTest("loadFromVT for one group leaves the others alone");
		{
			changeAll();
			PresetManager::loadFromVT(*groupA, presetA);
			for (const auto* parameter : groupA->getParameters(true))
				expect(isSaved(parameter));
			for (const auto* parameter : groupB->getParameters(true))
				expect(!isSaved(parameter));
		}

		beginTest("loadFromVT keeps the value of a parameter which the preset doesn't have");
		{
			auto partial = presetA.createCopy();
			partial.removeChild(0, nullptr);
			changeAll();
			PresetManager::loadFromVT(*groupA, partial);

			const auto ofA = groupA->getParameters(true);
			for (auto i = 0; i < ofA.size(); ++i)
				expect(isSaved(ofA[i]) == (i != 0));
		}
	}

	void testPresetChanged()
	{
		using namespace helpers;

		Gain<> gainA, gainB;
		const auto factory = ParameterFactory::create("Test", "Test");
		factory->addChildFactory(gainA.createParameters("TestA", "TestA"));
		factory->addChildFactory(gainB.createParameters("TestB", "TestB"));
		const auto metadata = ParameterFactory::createMetadataTree(*factory);

		juce::AudioProcessorValueTreeState::ParameterLayout layout;
		layout.add(std::move(factory->getAudioProcessorParameterGroup()));
		TestProcessor processor(layout);
		auto& apvts = processor.apvts;
		const auto& group = processor.getParameterTree();
		PresetManager::initAPVTS(apvts.state, group, &metadata);

		// state which isn't from parameters, with more than one property and nested groups
		auto stateA = apvts.state.getChildWithName("TestA");
		stateA.setProperty(preset_manager::ids::presetNameId, "Name", nullptr);
		stateA.setProperty("Other", "A/B", nullptr);

		// what savePreset() writes: the parameters, plus each group's state properties
		auto preset = PresetManager::saveToVT(group);
		auto presetTest = preset.getChildWithName("Test");
		auto presetA = presetTest.getChildWithName("A");
		presetTest.copyPropertiesFrom(apvts.state.getChildWithName("Test"), nullptr);
		presetA.copyPropertiesFrom(stateA, nullptr);
		presetTest.getChildWithName("B").copyPropertiesFrom(apvts.state.getChildWithName("TestB"), nullptr);

		const auto originalState = apvts.state.createCopy();
		const auto changed = [&](const juce::ValueTree& vt){ return checkChanged(apvts, group, vt); };
		const auto restore = [&](){ apvts.replaceState(originalState.createCopy()); };

		beginTest("presetChanged: identical");
		expect(!changed(preset));

		beginTest("presetChanged: the preset survives conversion to and from memory");
		expect(!changed(PresetManager::toValueTree(PresetManager::toMemoryBlock(preset))));

		beginTest("presetChanged: shuffled preset");
		expect(!changed(reversed(preset)));

		beginTest("presetChanged: shuffled state");
		{
			apvts.replaceState(reversed(originalState));
			expect(!changed(preset));
			restore();
		}

		beginTest("presetChanged: different parameter value");
		{
			auto* parameter = group.getParameters(true).getFirst();
			const auto value = parameter->getValue();
			parameter->setValueNotifyingHost(value < 0.5f ? 1.0f : 0.0f);
			expect(changed(preset));
			parameter->setValueNotifyingHost(value);
			expect(!changed(preset));
		}

		beginTest("getPresetDifferences describes what is different");
		{
			apvts.state.getChildWithName("TestA").setProperty("Other", "B/A", nullptr);
			apvts.state.getChildWithName("TestB").setProperty("Extra", 1, nullptr);
			const auto differences = PresetManager::getPresetDifferences(apvts, group, preset);

			expectEquals(static_cast<int>(differences.size()), 2);
			expectEquals(PresetManager::describeDifferences(apvts, group, preset),
							juce::String{"TestA.Other: preset = A/B, state = B/A"} + juce::String{juce::NewLine::getDefault()}
						  + juce::String{"TestB.Extra: preset = <none>, state = 1"} + juce::String{juce::NewLine::getDefault()});
			restore();
		}

		beginTest("presetChanged: different state property");
		{
			apvts.state.getChildWithName("TestA").setProperty("Other", "B/A", nullptr);
			expect(changed(preset));
			restore();
		}

		beginTest("presetChanged: state has a property which the preset doesn't");
		{
			apvts.state.getChildWithName("TestB").setProperty("Extra", 1, nullptr);
			expect(changed(preset));
			restore();
		}

		beginTest("presetChanged: preset has a property which the state doesn't");
		{
			auto other = preset.createCopy();
			other.getChildWithName("Test").setProperty("Extra", 1, nullptr);
			expect(changed(other));
		}

		beginTest("presetChanged: preset has a parameter which doesn't exist");
		{
			auto other = preset.createCopy();
			juce::ValueTree parameter{"Extra"};
			parameter.setProperty(preset_manager::ids::value, 1.0f, nullptr);
			other.getChildWithName("Test").appendChild(parameter, nullptr);
			expect(changed(other));
		}

		beginTest("presetChanged: preset has an empty tree which the state doesn't");
		{
			auto other = preset.createCopy();
			other.getChildWithName("Test").appendChild(juce::ValueTree{"Extra"}, nullptr);
			expect(changed(other));
		}

		beginTest("presetChanged: preset has a tree with properties which the state doesn't");
		{
			auto other = preset.createCopy();
			juce::ValueTree extra{"Extra"};
			extra.setProperty("Mode", "warm", nullptr);
			other.getChildWithName("Test").appendChild(extra, nullptr);
			expect(changed(other));
		}

		beginTest("presetChanged: preset is missing a parameter");
		{
			auto other = preset.createCopy();
			auto otherB = other.getChildWithName("Test").getChildWithName("B");
			otherB.removeChild(0, nullptr);
			expect(changed(other));
		}
	}

	/** presetChanged(), also checking that getPresetDifferences() agrees with it. */
	bool checkChanged(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group, const juce::ValueTree& preset)
	{
		const auto changed = helpers::PresetManager::presetChanged(apvts, group, preset);
		expect(helpers::PresetManager::getPresetDifferences(apvts, group, preset).empty() != changed, "getPresetDifferences disagrees");
		return changed;
	}

	/** Presets for a single group, rather than for the whole plugin. */
	void testGroupPresets()
	{
		using namespace helpers;

		// Test
		//  |- P              a processor
		//  |- C              a chain
		//     |- S           a group within the chain
		//        |- C        a processor, whose ID ends the same way as an ancestor's
		Gain<> gainP, gainC;
		auto s = ParameterFactory::create("TestCS", "TestCS");
		s->addChildFactory(gainC.createParameters("TestCSC", "TestCSC"));
		auto c = ParameterFactory::create("TestC", "TestC");
		c->addChildFactory(std::move(s));
		const auto factory = ParameterFactory::create("Test", "Test");
		factory->addChildFactory(gainP.createParameters("TestP", "TestP"));
		factory->addChildFactory(std::move(c));
		const auto metadata = ParameterFactory::createMetadataTree(*factory);

		juce::AudioProcessorValueTreeState::ParameterLayout layout;
		layout.add(std::move(factory->getAudioProcessorParameterGroup()));
		TestProcessor processor(layout);
		auto& apvts = processor.apvts;
		PresetManager::initAPVTS(apvts.state, processor.getParameterTree(), &metadata);

		for (const juce::String id : {"TestP", "TestC", "TestCS", "TestCSC"})
		{
			const auto* group = findGroup(processor.getParameterTree(), id);
			jassert(group != nullptr);
			apvts.state.getChildWithName(id).setProperty(preset_manager::ids::presetNameId, "Name", nullptr);
			const auto preset = makePreset(apvts.state, *group);
			const auto originalState = apvts.state.createCopy();
			const auto changed = [&](const juce::ValueTree& vt){ return checkChanged(apvts, *group, vt); };

			beginTest("presetChanged for group " + id + ": identical");
			expect(!changed(preset));

			beginTest("presetChanged for group " + id + ": shuffled");
			expect(!changed(reversed(preset)));

			beginTest("presetChanged for group " + id + ": different parameter value");
			{
				auto* parameter = group->getParameters(true).getFirst();
				const auto value = parameter->getValue();
				parameter->setValueNotifyingHost(value < 0.5f ? 1.0f : 0.0f);
				expect(changed(preset));
				parameter->setValueNotifyingHost(value);
			}

			beginTest("presetChanged for group " + id + ": different state property");
			{
				apvts.state.getChildWithName(id).setProperty(preset_manager::ids::presetNameId, "Other", nullptr);
				expect(changed(preset));
				apvts.replaceState(originalState.createCopy());
			}
		}
	}

	/** A group whose ID is the start of another group's ID, e.g. B1 and B10. */
	void testSimilarGroupIDs()
	{
		using namespace helpers;

		Gain<> gainB1, gainB10;
		const auto factory = ParameterFactory::create("Test", "Test");
		factory->addChildFactory(gainB1.createParameters("TestB1", "TestB1"));
		factory->addChildFactory(gainB10.createParameters("TestB10", "TestB10"));
		const auto metadata = ParameterFactory::createMetadataTree(*factory);

		juce::AudioProcessorValueTreeState::ParameterLayout layout;
		layout.add(std::move(factory->getAudioProcessorParameterGroup()));
		TestProcessor processor(layout);
		auto& apvts = processor.apvts;
		PresetManager::initAPVTS(apvts.state, processor.getParameterTree(), &metadata);

		const auto* group = findGroup(processor.getParameterTree(), "TestB1");
		jassert(group != nullptr);
		const auto preset = makePreset(apvts.state, *group);

		beginTest("presetChanged for group TestB1 ignores the state of TestB10");
		expect(!checkChanged(apvts, *group, preset),
			   PresetManager::describeDifferences(apvts, *group, preset));
	}

	static const juce::AudioProcessorParameterGroup* findGroup(const juce::AudioProcessorParameterGroup& group, const juce::String& id)
	{
		for (const auto* child : group.getSubgroups(true))
			if (child->getID() == id)
				return child;
		return nullptr;
	}

	/** The tree which savePreset() would write for a group: its parameters, plus each group's state properties. */
	static juce::ValueTree makePreset(const juce::ValueTree& state, const juce::AudioProcessorParameterGroup& group)
	{
		auto preset = helpers::PresetManager::saveToVT(group);
		copyStateProperties(preset, state, group);
		return preset;
	}

	static void copyStateProperties(juce::ValueTree preset, const juce::ValueTree& state, const juce::AudioProcessorParameterGroup& group)
	{
		preset.copyPropertiesFrom(state.getChildWithName(group.getID()), nullptr);
		for (const auto* child : group.getSubgroups(false))
			copyStateProperties(preset.getChildWithName(helpers::ParameterFactory::getIDWithoutParentPrefix(*child)), state, *child);
	}

	/** A copy with the properties and children of every tree in the opposite order. */
	static juce::ValueTree reversed(const juce::ValueTree& vt)
	{
		juce::ValueTree ret{vt.getType()};
		for (auto i = vt.getNumProperties(); --i >= 0;)
			ret.setProperty(vt.getPropertyName(i), vt.getProperty(vt.getPropertyName(i)), nullptr);
		for (auto i = vt.getNumChildren(); --i >= 0;)
			ret.appendChild(reversed(vt.getChild(i)), nullptr);
		return ret;
	}
};

static PresetManagerTests presetManagerTests;

}
