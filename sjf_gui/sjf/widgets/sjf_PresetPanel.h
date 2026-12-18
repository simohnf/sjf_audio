/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 21/07/2026.
//

#pragma once
#include <sjf/helpers/sjf_PresetManager.h>
#include <sjf/helpers/sjf_AsyncCallbackInvoker.h>

namespace sjf::gui
{
class PresetPanel : public juce::ComboBox, public ValueTree::Listener
{
public:
	using AfterSave = helpers::PresetManager::AfterSaveCallback;
	using AfterLoad = helpers::PresetManager::AfterLoadCallback;

	PresetPanel(const juce::AudioProcessorParameterGroup& parameters_,
				const juce::String& extension_ = helpers::PresetManager::getDefaultExtension(),
				const AfterSave& afterSave_ = {},
				const AfterLoad& afterLoad_ = {},
				UndoManager* undoManager_ = nullptr)
	: parameters(parameters_)
	, extension(extension_.startsWith(".") ? extension_ : "."+extension_)
	, undoManager(undoManager_)
	, afterSave([this, afterSave_](ValueTree vt){
		if (afterSave_)
			afterSave_(vt);

		if (apvtsProvider)
		{
			const auto id = helpers::preset_manager::ids::presetNameId;
			getPresetTree().setProperty(id, vt.getProperty(id).toString(), nullptr);

			ValueTreeRecurser::afterSave(vt, apvtsProvider->getAPVTS().state, parameters, nullptr);

			MessageManager::callAsync([&, safeThis = SafePointer(this)](){
				if (safeThis)
					checkForPresetChange();
			});

		}
	})
	, afterLoad([this, afterLoad_](ValueTree vt){
		if (afterLoad_)
			afterLoad_(vt);


		if (apvtsProvider)
			ValueTreeRecurser::afterLoad(vt, apvtsProvider->getAPVTS().state, parameters, undoManager);

		if (undoManager)
		{
			auto name_ = vt.getPropertyPointer(helpers::preset_manager::ids::presetNameId);
			auto name = name_ ? name_->toString() : "";
			auto paramsName =  helpers::ParameterFactory::getNameWithoutParentPrefix(parameters);
			paramsName = paramsName.isEmpty() ? helpers::plugin::strings::name : paramsName;
			undoManager->setCurrentTransactionName("Load \"" + name + "\" preset for " + paramsName);
			// undoManager->beginNewTransaction();
		}

		checkForPresetChange();
	})
	{
		juce::MessageManager::callAsync([&, safeThis = SafePointer(this)]()
		{
			if (!safeThis)
				return;

			apvtsProvider = findParentComponentOfClass<helpers::PresetManager::APVTSProvider>();
			// listen to the APVTS's own tree, not a copy, so that we're told when the whole state is replaced
			if (apvtsProvider)
				apvtsProvider->getAPVTS().state.addListener(this);

			checkForPresetChange();


		});

		auto processorName = helpers::ParameterFactory::getNameWithoutParentPrefix(parameters);

		ComboBox::setTooltip("Load/Save preset for " + (processorName.isNotEmpty() ? processorName : helpers::plugin::strings::name));
	}

	~PresetPanel() override
	{
		if (apvtsProvider)
			apvtsProvider->getAPVTS().state.removeListener(this);
	}


	/** Shows the menu ourselves, as ComboBox::showPopup() would replace the menu's ticks with its own. */
	void showPopup() override
	{
		if (undoManager)
			undoManager->beginNewTransaction();

		const auto currentName = apvtsProvider ? getPresetTree().getProperty(helpers::preset_manager::ids::presetNameId).toString() : juce::String{};
		auto menu = helpers::PresetManager::getPresetPopupMenu(parameters, extension, SafePointer<ComboBox>(this), afterSave, afterLoad, currentName);
		menu.setLookAndFeel(&getLookAndFeel());
		menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this)
													 .withMinimumWidth(getWidth())
													 .withMaximumNumColumns(1)
													 .withStandardItemHeight(getHeight() - 2), // the height of the ComboBox's label
						   [safeThis = SafePointer(this)](int) { if (safeThis) safeThis->hidePopup(); }); // or it won't open again
	}

private:
	struct ValueTreeRecurser
	{
		void static afterLoad(const ValueTree& presetTree,  ValueTree& apvts_, const juce::AudioProcessorParameterGroup& parameters_, UndoManager* undoManager_)
		{
			auto name_ = presetTree.getPropertyPointer(helpers::preset_manager::ids::presetNameId);
			auto name = name_ ? name_->toString() : "";
			if (parameters_.getID().isEmpty())
			{
				apvts_.setProperty(helpers::preset_manager::ids::presetNameId, name, undoManager_);
			}
			else
			{
				if (auto child = apvts_.getChildWithName(parameters_.getID()); child.isValid())
				{
					child.setProperty(helpers::preset_manager::ids::presetNameId, name, undoManager_);
				}
				else
				{
					jassertfalse;
				}
			}
			for (auto& child : parameters_.getSubgroups(false))
			{
				auto childId = helpers::ParameterFactory::getIDWithoutParentPrefix(*child);
				if (auto childVT = presetTree.getChildWithName(childId); childVT.isValid())
					afterLoad(childVT, apvts_, *child, undoManager_);
				else
					jassertfalse;
			}
		}

		void static afterSave(ValueTree& presetTree, const ValueTree& apvts_, const juce::AudioProcessorParameterGroup& parameters_, UndoManager* undoManager_)
		{
			const auto name = [&]() -> const var* {
				if (parameters_.getID().isEmpty())
				{
					return apvts_.getPropertyPointer( helpers::preset_manager::ids::presetNameId);
				}
				else
				{
					if (const auto child = apvts_.getChildWithName(parameters_.getID()); child.isValid())
						return child.getPropertyPointer( helpers::preset_manager::ids::presetNameId);
					jassertfalse;
				}
				return nullptr;
			}();

			presetTree.setProperty(helpers::preset_manager::ids::presetNameId, name ? name->toString() : "", undoManager_);
			for (auto& child : parameters_.getSubgroups(false))
			{
				auto childId = helpers::ParameterFactory::getIDWithoutParentPrefix(*child);
				if (auto childVT = presetTree.getChildWithName(childId); childVT.isValid())
					afterSave(childVT, apvts_, *child, undoManager_);
				else
					jassertfalse;
			}
		}
	};

	/** The tree which holds the name of this group's preset. Needs apvtsProvider. */
	juce::ValueTree getPresetTree() const
	{
		const auto state = apvtsProvider->getAPVTS().state;
		return parameters.getID().isEmpty() ? state : state.getChildWithName(parameters.getID());
	}

	void valueTreePropertyChanged (ValueTree& vt, const Identifier&) override
	{
		auto forThisGroup = vt.getType().toString().startsWith(parameters.getID());
		forThisGroup = forThisGroup | (vt.hasProperty(helpers::preset_manager::ids::idId) && vt.getProperty(helpers::preset_manager::ids::idId).toString().startsWith(parameters.getID()));
		if (!forThisGroup)
			return;

		// ensure all params are properly updated before trying to trigger
		// also means we only update once per batch updat of parameters (e.g. changing preset)
		asyncUpdate.triggerUpdate();
	}

	void valueTreeRedirected(ValueTree&) override
	{
		asyncUpdate.triggerUpdate();
	}


	void checkForPresetChange()
	{
		if (!apvtsProvider)
			return;

		static constexpr auto changedMarker = "*"; // shown after the name of a preset which has been changed
		auto name = getPresetTree().getProperty(helpers::preset_manager::ids::presetNameId).toString();
		if (name.isEmpty())
		{
			setText({});
			return;
		}

		if (helpers::PresetManager::presetChanged(apvtsProvider->getAPVTS(), parameters, name))
		{
			if (!getText().endsWith(changedMarker)) // only when the marker first appears, DBG does nothing in release builds
				DBG(helpers::PresetManager::describeDifferences(apvtsProvider->getAPVTS(), parameters, name));

			name += changedMarker;
		}

		if (getText() != name)
			setText(name);
	}

	const juce::AudioProcessorParameterGroup& parameters;
	const juce::String extension;
	UndoManager* undoManager = nullptr;
	const AfterSave afterSave = {};
	const AfterLoad afterLoad = {};
	helpers::PresetManager::APVTSProvider* apvtsProvider{nullptr};
	using Callback = std::function<void()>;
	helpers::AsyncCallbackInvoker<Callback> asyncUpdate{ [safeThis = SafePointer(this), this](){
		if (!safeThis) return;

		checkForPresetChange();
	}};
};
}


