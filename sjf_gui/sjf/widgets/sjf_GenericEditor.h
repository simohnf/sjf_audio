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
#include <JuceHeader.h>
#include <sjf/widgets/sjf_PresetPanel.h>

#include <sjf/helpers/sjf_PresetManager.h>
#include <sjf/widgets/sjf_LookAndFeel.h>

namespace sjf::generic_editor
{
	/**
	 * @brief A generic, responsive audio processor editor that automatically generates complex
	 *        hierarchical user interfaces from parameter metadata.
	 *
	 * This editor acts as a high-level container that inspects parameter trees built via
	 * `ParameterFactory` and constructs an auto-layout UI driven by `GroupMetadata`. It wraps the
	 * internally constructed interface in a flexible `juce::Viewport` to handle arbitrary layout
	 * scaling, dynamic collapsible sub-panels, and reorderable sequence views safely.
	 *
	 * It automatically incorporates integrated top-level controls (such as an embedded `PresetPanel`)
	 * and delegates detailed parameter control generation, sub-group layout, and dynamic viewport
	 * sizing to internal view containers (`AutoEditor`).
	 *
	 * Float and int parameters are shown as linear sliders by default. To use rotary knobs instead, pass
	 * `SliderStyle::rotary` to the constructor, or call `setSliderStyle()` at any time. Individual groups can override
	 * the editor's style by calling `setGroupSliderStyle()` on their metadata before the editor is created. An override
	 * also applies to all nested subgroups, unless they have their own.
	 *
	 * Parameters with a condition (see `helpers::conditional_parameters`) are hidden while they aren't in use.
	 *
	 * @see ParameterFactory::GroupMetadata, juce::AudioProcessorValueTreeState
	 */
	class GenericEditor : public juce::AudioProcessorEditor, public helpers::PresetManager::APVTSProvider
	{
		public:
			/** How float/int parameters are displayed. */
			enum class SliderStyle
			{
				linear,		///< one horizontal slider per row
				rotary		///< rotary knobs, arranged in a grid
			};

			explicit GenericEditor(	juce::AudioProcessorValueTreeState&,
									juce::AudioProcessor&,
									const helpers::ParameterFactory::GroupMetadata&,
									UndoManager* undoManager = nullptr,
									helpers::PresetManager::AfterSaveCallback mainPresetPanelAfterSave = {},
									helpers::PresetManager::AfterLoadCallback mainPresetPanelAfterLoad = {},
									SliderStyle sliderStyle = SliderStyle::linear);
			~GenericEditor() override;
			void resized() override;

			void paint(juce::Graphics& g) override;

			/** Switches between linear sliders and rotary knobs, except in groups which override the style. */
			void setSliderStyle(SliderStyle newStyle);
			[[nodiscard]] SliderStyle getSliderStyle() const noexcept { return sliderStyle; }

			/** Overrides the editor's style for a group and its subgroups. Call this before creating the editor. */
			static void setGroupSliderStyle(helpers::ParameterFactory::GroupMetadata& group, SliderStyle style);

			virtual void resetParameters(const juce::AudioProcessorParameterGroup& parameterGroup);
		private:
			void timerCallback();
			void initialiseMainEditor(juce::AudioProcessorValueTreeState& apvts,
											const juce::AudioProcessorParameterGroup& parameterGroup,
											const helpers::ParameterFactory::GroupMetadata& metadata);

		protected:
			sjf::gui::LookAndFeel lookAndFeel;
			std::unique_ptr<Component> mainEditor;
			UndoManager* undoManager;
			juce::Viewport viewport;
			sjf::gui::PresetPanel presets;
			juce::Label label;
			juce::TextButton undo, redo;
			TooltipWindow tooltipWindow;
			const Displays::Display* currentDisplay{nullptr};
			SliderStyle sliderStyle{SliderStyle::linear};
			juce::VBlankAttachment vBlankAttachment{this, [&, safeThis = SafePointer(this)](){ if (safeThis) this->timerCallback();}};
	};
}


//DUMMY_PLUGIN_SJF_GENERICEDITOR_H
