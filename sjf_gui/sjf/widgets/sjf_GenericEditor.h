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
	 * Float and int parameters are shown as linear sliders by default. To use rotary knobs or number boxes instead, pass
	 * `SliderStyle::rotary` or `SliderStyle::numberBox` to the constructor, or call `setSliderStyle()` at any time. Individual groups can override
	 * the editor's style by calling `setGroupSliderStyle()` on their metadata before the editor is created. An override
	 * also applies to all nested subgroups, unless they have their own.
	 *
	 * Parameters with a condition (see `helpers::conditional_parameters`) are hidden while they aren't in use.
	 *
	 * Pairs of float/int parameters can also be shown with an XY pad (see `sjf::gui::XYPad`), as well as their sliders:
	 * call `setXYPads()` with the IDs of the pairs, relative to their group, e.g. {"Cutoff", "Q"}. Every group with
	 * both parameters gets a pad, so the processors don't need to know about it. To pick out particular groups, start
	 * the IDs with the end of the groups' IDs, e.g. {"RMFreq", "RMPhaseOffset"}.
	 *
	 * Selector groups show a combo box by default. Their style works in the same way as the slider style: pass
	 * `SelectorStyle::tabs` to the constructor or call `setSelectorStyle()` to show tabs instead, and override it for a
	 * group (and its subgroups) by calling `setGroupSelectorStyle()` on its metadata before the editor is created.
	 *
	 * The editor can also be split into pages, chosen from a tab bar above the editor: call `setGroupAsPage()` on the
	 * metadata of each group that should get its own page. Everything that isn't inside one of those groups is shown on
	 * every page (e.g. an output gain), including the parameters of the groups containing the pages, which stay in the
	 * tree. Pages can't be inside selector, multi-band or dynamic sequence groups. Without any pages there is a single
	 * "Main" page, which only shows in the tab bar if a subclass adds other pages.
	 * Subclasses can add pages which aren't parameter groups with `addExtraPage()`.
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
				rotary,		///< rotary knobs, arranged in a grid
				numberBox	///< compact number boxes, arranged in a grid. Drag vertically to change the value: the full
							///< range always takes the same drag distance, whatever the size of the box. Click to type a value.
				// add new styles at the end: group overrides store the style as an int
			};

			/** How selector groups let the user choose which subgroup is shown. */
			enum class SelectorStyle
			{
				comboBox,	///< a combo box
				tabs		///< a row of tabs
			};

			explicit GenericEditor(	juce::AudioProcessorValueTreeState&,
									juce::AudioProcessor&,
									const helpers::ParameterFactory::GroupMetadata&,
									UndoManager* undoManager = nullptr,
									helpers::PresetManager::AfterSaveCallback mainPresetPanelAfterSave = {},
									helpers::PresetManager::AfterLoadCallback mainPresetPanelAfterLoad = {},
									SliderStyle sliderStyle = SliderStyle::linear,
									SelectorStyle selectorStyle = SelectorStyle::comboBox);
			~GenericEditor() override;
			void resized() override;

			void paint(juce::Graphics& g) override;

			/** Switches between linear sliders, rotary knobs and number boxes, except in groups which override the style. */
			void setSliderStyle(SliderStyle newStyle);
			[[nodiscard]] SliderStyle getSliderStyle() const noexcept { return sliderStyle; }

			/** Overrides the editor's style for a group and its subgroups. Call this before creating the editor. */
			static void setGroupSliderStyle(helpers::ParameterFactory::GroupMetadata& group, SliderStyle style);

			/** Switches selector groups between combo boxes and tabs, except in groups which override the style. */
			void setSelectorStyle(SelectorStyle newStyle);
			[[nodiscard]] SelectorStyle getSelectorStyle() const noexcept { return selectorStyle; }

			/** Overrides the editor's selector style for a group and its subgroups. Call this before creating the editor. */
			static void setGroupSelectorStyle(helpers::ParameterFactory::GroupMetadata& group, SelectorStyle style);

			/** The IDs of two parameters to show with an XY pad. Each is the parameter's local ID (its ID without its group's ID,
			 *  e.g. "Cutoff"), matching it in every group, or the end of the group's ID followed by the local ID (e.g. "RMFreq"),
			 *  matching it only in groups whose IDs end that way. */
			struct XYPadRule
			{
				juce::String xParameterID, yParameterID;
			};

			/** Adds an XY pad, below the group's other parameters, to each group which has the parameters of a rule.
			 *  This replaces the pads from any earlier call. In debug builds, a rule which doesn't match any group asserts. */
			void setXYPads(const std::vector<XYPadRule>& rules);

			/** Gives the group its own page. Without a name the page is named after the group.
			 *  The page's group and its tab are drawn in `colour`, or by default a tint of the look and feel's fill colour,
			 *  so that they stand out from the groups shown on every page. Call this before creating the editor. */
			static void setGroupAsPage(helpers::ParameterFactory::GroupMetadata& group, const juce::String& pageName = {},
									   juce::Colour colour = {});

			/** Selects a page by its index in the page bar. */
			void setCurrentPage(int index);
			[[nodiscard]] int getCurrentPage() const noexcept;

			virtual void resetParameters(const juce::AudioProcessorParameterGroup& parameterGroup);

		protected:
			/** Adds a page, after the parameter pages, which shows `component` in the area below the page bar.
			 *  `onPopupMenu` is called when its tab is right clicked. The component must outlive the editor's use of it. */
			void addExtraPage(const juce::String& name, juce::Component& component, std::function<void()> onPopupMenu = {});

		private:
			struct Page
			{
				juce::String name;
				juce::String groupID; ///< the page's group, empty for the main page (when there are no pages) and extra pages
				const helpers::ParameterFactory::GroupMetadata* group{nullptr}; ///< the page's group's metadata, or nullptr
				juce::Component* extraComponent{nullptr};
				std::function<void()> onPopupMenu;
			};

			void timerCallback();
			void initialisePages(const helpers::ParameterFactory::GroupMetadata& metadata);
			void updatePageTabs();
			void applyStyles();
			void showPage(int index);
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
			SelectorStyle selectorStyle{SelectorStyle::comboBox};
			std::unique_ptr<juce::TabbedButtonBar> pageTabs; ///< hidden unless there is more than one page
			std::vector<Page> pages;
			juce::VBlankAttachment vBlankAttachment{this, [&, safeThis = SafePointer(this)](){ if (safeThis) this->timerCallback();}};
	};
}


//DUMMY_PLUGIN_SJF_GENERICEDITOR_H
