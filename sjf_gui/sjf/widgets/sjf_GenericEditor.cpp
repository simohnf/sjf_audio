//
// Created by Simon Fay on 06/08/2026.
//
#include <JuceHeader.h>
#include "sjf_GenericEditor.h"
#include <sjf/helpers/sjf_DynamicProcessorSequence.h>

namespace sjf::generic_editor
{
	namespace
	{
		const juce::Identifier sliderStyleProperty{"sliderStyle"}; // in GroupMetadata::properties

		juce::Colour getUIColour(const Component* comp, const juce::LookAndFeel_V4::ColourScheme::UIColour colour)
		{
			const auto lnf4 = dynamic_cast<juce::LookAndFeel_V4*>(&comp->getLookAndFeel());
			jassert(lnf4 != nullptr);
			return lnf4->getCurrentColourScheme().getUIColour(colour);
		}

		const std::vector<juce::String>& getBypassWrapperParamNames()
		{
			static const std::vector<juce::String> names{
				"Bypass", "Mute", "On", "Mix", "Solo"
			};

			return names;
		}

		class AutoEditor : public juce::Component
		{
		public:
			static constexpr auto ComponentHeight = 25; // not sure about this yet...
			static constexpr auto VerticalSpacing = 5; // not sure about this yet... space above + below
			static constexpr auto HorizontalSpacing = 5;
			static constexpr auto PresetPanelHeight = 25;
			static constexpr auto ButtonWidth = 25;
			static constexpr auto ButtonLabelWidth = 65;
			static constexpr auto LabelInset = 5; // space between the left edge of a label and its text
			static constexpr auto KnobColumnWidth = 120; // enough for most parameter names, longer ones are cut short
			static constexpr auto KnobColumnSpacing = 3; // included in KnobColumnWidth
			static constexpr auto KnobWidth = 80; // the width of the text box
			static constexpr auto KnobHeight = 79; // including text box
			static constexpr auto KnobLabelHeight = 20;

			AutoEditor(juce::AudioProcessorValueTreeState& apvts_, const juce::AudioProcessorParameterGroup& group_,
					   const helpers::ParameterFactory::GroupMetadata& metadata_, UndoManager* undoManager_)
			: apvts(apvts_), parameterGroup(group_), metadata(metadata_), undoManager(undoManager_)
			{
				setComponentID(group_.getID());
				presetLabel.setText("Preset", juce::dontSendNotification);

				buildUIFromGroup();
				collapseButton.setComponentID(group_.getID()+"CollapseButton");

				collapseButton.onStateChange = [this](){
					collapseButton.setTooltip(juce::String{isExpanded() ? "Collapse" : "Expand"} + " editor (Right click for more options)");
					if (ModifierKeys::getCurrentModifiers().getNumMouseButtonsDown() == 0)
						return; // only act on mouse down
					modifierKeys = ModifierKeys::getCurrentModifiers();
				};

				collapseButton.onClick = [this](){
					if (modifierKeys.isPopupMenu())
					{
						auto safeThis = SafePointer(this);
						auto menu = PopupMenu{};
						menu.addItem((isExpanded() ? "Collapse" : "Expand"), true, false, [safeThis](){
							if (safeThis)
								safeThis->setExpanded(!safeThis->isExpanded());
						});
						auto parent = dynamic_cast<AutoEditor*>(getParentComponent());
						if (parent && parent->childEditors.size() > 1)
						{
							menu.addItem((isExpanded() ? "Collapse All" : "Expand All"), true, false, [safeThis, parent](){
								if (safeThis)
								{
									auto expand = !safeThis->isExpanded();
									for (const auto & child : parent->childEditors)
										child->setExpanded(expand);
								}
							});
						}

						menu.addSeparator();

						menu.addItem("Reset all parameters to default", [safeThis, this](){
							if (!safeThis)
								return;
							if (undoManager)
							{
								undoManager->beginNewTransaction();
							}
							if (auto genericEditor = findParentComponentOfClass<GenericEditor>())
								genericEditor->resetParameters(parameterGroup);

							if (undoManager)
							{
								undoManager->setCurrentTransactionName("Reset " + parameterGroup.getName() + " parameters to default");
							}
						});

						for (const auto param : parameterGroup.getParameters(false))
						{
							const auto ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
							if (!ranged)
							{
								jassertfalse;
								continue;
							}

							if (const auto paramName = helpers::ParameterFactory::getNameWithoutParentPrefix(*ranged, parameterGroup);
								!dynamic_cast<juce::AudioParameterFloat*>(ranged) &&
								std::ranges::find(getBypassWrapperParamNames(), paramName) != getBypassWrapperParamNames().end())
							{
								auto action = [ranged](){
									ranged->beginChangeGesture();
									ranged->setValueNotifyingHost(1.0f-(ranged->getValue()));
									ranged->endChangeGesture();
								};
								menu.addItem(paramName, true, ranged->getValue() > 0.0f, action);
							}
						}

						menu.showMenuAsync({});
					}
					else
					{
						setExpanded(!isExpanded());
					}
				};
			}

			void resized() override
			{
				collapseButton.setBounds(HorizontalSpacing, VerticalSpacing, ComponentHeight, ComponentHeight);
				const auto titleX = collapseButton.getRight() + HorizontalSpacing;
				titleLabel.setBounds(titleX, VerticalSpacing, getWidth() - HorizontalSpacing - titleX, ComponentHeight);
				auto y = titleLabel.getBottom() + VerticalSpacing;
				if (presetPanel)
				{
					auto presetBounds = juce::Rectangle<int>{HorizontalSpacing, y, getWidth() - 2 * HorizontalSpacing, PresetPanelHeight};
					presetLabel.setBounds(presetBounds.removeFromLeft(presetBounds.getWidth()/5));
					presetPanel->setBounds(presetBounds.withWidth(presetBounds.getWidth() - HorizontalSpacing));
					y = presetPanel->getBottom() + VerticalSpacing;
				}

				if (expanded)
				{
					jassert(paramComponents.size() == paramNames.size());
					y += forEachParameterCell(getWidth(), [&](const size_t i, juce::Rectangle<int> cell)
					{
						cell.translate(0, y);
						const auto c = paramComponents[i];
						const auto& l = paramNames[i];
						if (isKnob(c))
						{
							// names are centred above the knob, unless they are wider than it, then they start at its left edge
							const auto labelArea = cell.removeFromTop(KnobLabelHeight);
							l->setBounds(labelArea.withWidth(juce::jmin(juce::jmax(paramNameWidths[i], KnobWidth), labelArea.getWidth())));
							c->setBounds(cell.withWidth(juce::jmin(KnobWidth, cell.getWidth())));
						}
						else if (dynamic_cast<juce::Button*>(c))
						{
							// fixed sizes, so that buttons don't move when the editor is resized
							l->setBounds(cell.removeFromLeft(ButtonLabelWidth));
							c->setBounds(cell.removeFromLeft(ButtonWidth));
						}
						else
						{
							l->setBounds(cell.removeFromLeft(juce::jmax<int>(ComponentHeight * 2, getWidth() / 4)));
							c->setBounds(cell.withWidth(cell.getWidth() - HorizontalSpacing));
						}
					});

					for (auto& c : childEditors)
					{
						const auto childWidth = getChildEditorWidth(*c, getWidth());
						c->setBounds(HorizontalSpacing, y, childWidth, c->getRequiredHeight(childWidth));
						y = c->getBottom() + VerticalSpacing;
					}
				}
			}

			void paint(juce::Graphics& g) override
			{
				const auto fill = getUIColour(this, juce::LookAndFeel_V4::ColourScheme::UIColour::windowBackground);
				g.fillAll(fill.withAlpha(0.5f));

				const auto outline =getUIColour(this, juce::LookAndFeel_V4::ColourScheme::UIColour::outline);

				g.setColour(outline);
				g.drawRect(getLocalBounds());
			}

			[[nodiscard]] juce::Rectangle<int> getRequiredSize() const
			{
				return {getWidth(), getRequiredHeight(getWidth())};
			}

			/** The width given to a child editor when this editor is `width` wide. */
			[[nodiscard]] virtual int getChildEditorWidth(const AutoEditor&, const int width) const
			{
				const auto parent = getParentComponent();
				const auto grandParent = parent ? parent->getParentComponent() : nullptr;
				const auto narrow = dynamic_cast<const Viewport*>(parent) || dynamic_cast<const Viewport*>(grandParent);
				return width - ((narrow ? 3 : 2) * HorizontalSpacing);
			}

			/** The height needed to show everything when this editor is `width` wide.
			 *  This depends on the width because knobs wrap on to as many rows as they need. */
			[[nodiscard]] virtual int getRequiredHeight(const int width) const
			{
				auto heightOfChildren = [&]()
				{
					auto sum = 0;
					for (const auto& c : childEditors)
					{
						const auto ch = c->getRequiredHeight(getChildEditorWidth(*c, width));
						sum += ch + (ch > 0 ? VerticalSpacing : 0);
					}
					return sum;
				};


				return paramComponents.empty() && childEditors.empty() ? 0 :
								( (!expanded ? VerticalSpacing : getParametersHeight(width)) +
									VerticalSpacing // extra spacing at bottom
									+ (presetPanel ? PresetPanelHeight + VerticalSpacing : 0) +
									juce::jmax<int>(titleLabel.getHeight(), collapseButton.getHeight()) + VerticalSpacing +
									(expanded ? heightOfChildren() : VerticalSpacing));
			}


			virtual void onLayoutChanged()
			{
				if (const auto parent = findParentComponentOfClass<AutoEditor>())
				{
					parent->onLayoutChanged();
				}
				else
				{
					const auto viewport = findParentComponentOfClass<juce::Viewport>();
					const auto pos = viewport ? viewport->getViewPosition() : juce::Point<int>(0, 0);
					const auto b = getRequiredSize().withX(0).withY(0);
					if (getLocalBounds() == b)
						setBounds(b.reduced(10)); // force resize incase we switch between 2 processors of the same types/editors of same size
					setBounds(b);

					if (viewport)
						viewport->setViewPosition(pos); // force viewport not to jump all over the place
				}
				collapseButton.setButtonText((isExpanded() ? "-" : "+"));
			}


			virtual void setExpanded(const bool shouldBeExpanded)
			{
				expanded = shouldBeExpanded;
				updateParameterVisibility();

				for (const auto& c : childEditors)
					c->setVisible(expanded);

				onLayoutChanged();
			}

			[[nodiscard]] bool isExpanded() const noexcept { return expanded; }

			void initialisePresetPanel(const bool forceHide = false)
			{
				for (auto& c : childEditors)
					c->initialisePresetPanel();

				const auto supportsSubPresets = [&](){
					if (forceHide)
						return false;
					for ( auto p = getParentComponent(); dynamic_cast<AutoEditor*>(p)!=nullptr; p = p->getParentComponent())
						if (!dynamic_cast<AutoEditor*>(p)->metadata.supportsChildSubPresets)
							return false;

					return metadata.supportsSubPresets;
				}();
				if (supportsSubPresets)
				{
					presetPanel = std::make_unique<sjf::gui::PresetPanel>(parameterGroup, helpers::PresetManager::getDefaultExtension(), afterSave, afterLoad, undoManager);
					addAndMakeVisible(*presetPanel);
					addAndMakeVisible(presetLabel);
				}

			}

			virtual void buildChildEditors();

			/** Sets the style for this editor and all of its children, except where a group's metadata overrides it.
			 *  Call onLayoutChanged() on the top level editor afterwards. */
			void setSliderStyle(const GenericEditor::SliderStyle inheritedStyle)
			{
				const auto style = static_cast<GenericEditor::SliderStyle>(static_cast<int>(
					metadata.properties.getWithDefault(sliderStyleProperty, static_cast<int>(inheritedStyle))));
				const auto rotary = style == GenericEditor::SliderStyle::rotary;
				const juce::Label defaultLabel;

				for (auto i = 0ul; i < paramComponents.size(); ++i)
				{
					const auto slider = dynamic_cast<juce::Slider*>(paramComponents[i]);
					if (!slider)
						continue;

					slider->setSliderStyle(rotary ? juce::Slider::RotaryHorizontalVerticalDrag : juce::Slider::LinearHorizontal);
					slider->setTextBoxStyle(rotary ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxRight, false,
											slider->getTextBoxWidth(), slider->getTextBoxHeight());

					auto& name = *paramNames[i];
					name.setJustificationType(rotary ? juce::Justification::centredBottom : defaultLabel.getJustificationType());
					name.setBorderSize(rotary ? juce::BorderSize<int>{1, 0, 1, 0} : defaultLabel.getBorderSize());
					// cut long names short, rather than squashing the text
					name.setMinimumHorizontalScale(rotary ? 1.0f : defaultLabel.getMinimumHorizontalScale());
				}

				for (const auto& child : childEditors)
					child->setSliderStyle(style);
			}


			void callAfterSave(ValueTree vt) const
			{
				if (afterSave)
					afterSave(vt);
				for (auto& childEditor : childEditors)
				{
					auto id = helpers::PresetManager::getGroupIDWithNoSpaces(childEditor->parameterGroup);
					if (auto childVT = vt.getChildWithName(id); childVT.isValid())
						childEditor->callAfterSave(childVT);
				}
			}


			void callAfterLoad(ValueTree vt) const
			{
				if (afterLoad)
					afterLoad(vt);
				for (auto& childEditor : childEditors)
				{
					auto id = helpers::PresetManager::getGroupIDWithNoSpaces(childEditor->parameterGroup);
					if (auto childVT = vt.getChildWithName(id); childVT.isValid())
						childEditor->callAfterLoad(childVT);
				}
			}

			const juce::AudioProcessorParameterGroup& getParameterGroup() const
			{
				return parameterGroup;
			}
		protected:
			juce::AudioProcessorValueTreeState& apvts;
			const juce::AudioProcessorParameterGroup& parameterGroup;
			const helpers::ParameterFactory::GroupMetadata metadata;

			helpers::PresetManager::AfterSaveCallback afterSave{};
			helpers::PresetManager::AfterLoadCallback afterLoad{};

			bool expanded{true};


			juce::TextButton collapseButton{"-"};
			juce::Label titleLabel;


			std::vector<std::unique_ptr<juce::Slider>> sliders;
			std::vector<std::unique_ptr<juce::Button>> buttons;
			std::vector<std::unique_ptr<juce::ComboBox>> comboBoxes;

			using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
			using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
			using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
			std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
			std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;
			std::vector<std::unique_ptr<ComboBoxAttachment>> comboBoxAttachments;

			std::vector<std::unique_ptr<AutoEditor>> childEditors;

			std::unique_ptr<sjf::gui::PresetPanel> presetPanel;
			juce::Label presetLabel;

			std::vector<Component*> paramComponents;
			size_t numBypassWrapperButtons{0}; // these are always the first paramComponents
			std::unordered_map<const juce::AudioProcessorParameter*, Component*> paramMap;
			std::vector<std::unique_ptr<juce::Label>> paramNames;
			std::vector<int> paramNameWidths; // measuring text is too slow to do it in resized()

			struct Condition
			{
				juce::String parameterID;
				juce::RangedAudioParameter* toggle;
				bool usedWhenOn;
			};
			std::vector<Condition> conditions;
			std::map<juce::RangedAudioParameter*, std::unique_ptr<juce::ParameterAttachment>> toggleAttachments;

			UndoManager* undoManager;

			ModifierKeys modifierKeys;

			/** False for parameters which aren't in use, e.g. the time in ms while sync is on. */
			[[nodiscard]] bool isParameterAvailable(const size_t index) const
			{
				return std::ranges::all_of(conditions, [&](const Condition& condition)
				{
					return condition.parameterID != paramComponents[index]->getComponentID() ||
						(condition.toggle->getValue() >= 0.5f) == condition.usedWhenOn;
				});
			}

			void updateParameterVisibility()
			{
				for (auto i = 0ul; i < paramComponents.size(); ++i)
				{
					const auto shouldBeVisible = expanded && isParameterAvailable(i);
					paramComponents[i]->setVisible(shouldBeVisible);
					paramNames[i]->setVisible(shouldBeVisible);
				}
			}

			/** The height of all of this group's own parameters, including the spacing below them. */
			[[nodiscard]] virtual int getParametersHeight(const int width) const
			{
				return forEachParameterCell(width, [](size_t, juce::Rectangle<int>){});
			}

		private:
			[[nodiscard]] static bool isKnob(const juce::Component* component)
			{
				const auto slider = dynamic_cast<const juce::Slider*>(component);
				return slider && slider->isRotary();
			}

			/**
			 * Calls `callback(index, cell)` with the area for each parameter (its label and its control), relative to
			 * the top of the parameter area, and returns the total height.
			 * BypassWrapper buttons come first and share a row, as long as there is enough space.
			 * Consecutive knobs share rows, everything else gets a full row, so parameters always stay in order.
			 * Knobs line up with the text of the other labels and fill each row from the left, but if they need more than one row then the final row is centred.
			 * Parameters which aren't available are skipped and don't take up any space.
			 */
			template <typename Callback>
			int forEachParameterCell(const int width, Callback&& callback) const
			{
				const auto rowWidth = width - HorizontalSpacing * 2;
				// knob columns have a fixed width, so that knobs only move when the number of columns changes
				const auto knobRowWidth = rowWidth - LabelInset;
				const auto maxColumns = juce::jmax(1, (knobRowWidth + KnobColumnSpacing) / KnobColumnWidth);
				const auto knobCellWidth = juce::jmin(KnobColumnWidth - KnobColumnSpacing, knobRowWidth);
				constexpr auto knobCellHeight = KnobLabelHeight + KnobHeight;

				std::vector<size_t> available; // indices of the parameters to lay out
				size_t numButtons = 0; // BypassWrapper buttons
				for (auto index = 0ul; index < paramComponents.size(); ++index)
				{
					if (!isParameterAvailable(index))
						continue;
					available.push_back(index);
					if (index < numBypassWrapperButtons)
						++numButtons;
				}

				auto y = 0;
				auto i = 0ul;

				constexpr auto buttonCellWidth = ButtonLabelWidth + ButtonWidth + HorizontalSpacing;
				const auto maxButtonsInRow = static_cast<size_t>(juce::jmax(1, rowWidth / buttonCellWidth));
				while (i < numButtons)
				{
					auto x = HorizontalSpacing;
					const auto endOfRow = juce::jmin(i + maxButtonsInRow, numButtons);
					for (; i < endOfRow; ++i, x += buttonCellWidth)
						callback(available[i], juce::Rectangle<int>{x, y, buttonCellWidth, ComponentHeight});

					y += ComponentHeight + VerticalSpacing;
				}

				while (i < available.size())
				{
					if (!isKnob(paramComponents[available[i]]))
					{
						callback(available[i], juce::Rectangle<int>{HorizontalSpacing, y, rowWidth, ComponentHeight});
						y += ComponentHeight + VerticalSpacing;
						++i;
						continue;
					}

					auto numKnobs = 0;
					for (auto j = i; j < available.size() && isKnob(paramComponents[available[j]]); ++j)
						++numKnobs;

					const auto numRows = (numKnobs + maxColumns - 1) / maxColumns;
					for (auto row = 0; row < numRows; ++row)
					{
						const auto numInRow = juce::jmin(maxColumns, numKnobs - row * maxColumns);
						const auto shouldCentre = numRows > 1 && row == numRows - 1;
						auto x = HorizontalSpacing + LabelInset + (shouldCentre ? (maxColumns - numInRow) * KnobColumnWidth / 2 : 0);
						for (auto column = 0; column < numInRow; ++column, ++i, x += KnobColumnWidth)
							callback(available[i], juce::Rectangle<int>{x, y, knobCellWidth, knobCellHeight});

						y += knobCellHeight + VerticalSpacing;
					}
				}
				return y;
			}

			void initialiseConditions()
			{
				const auto array = metadata.properties[helpers::conditional_parameters::conditionsID].getArray();
				if (!array)
					return;

				for (const auto& condition : *array)
				{
					const auto toggle = apvts.getParameter(condition[1].toString());
					jassert(toggle);
					if (!toggle)
						continue;

					conditions.push_back({condition[0].toString(), toggle, static_cast<bool>(condition[2])});

					// also called for changes from the host, presets and undo, always on the message thread
					if (auto& attachment = toggleAttachments[toggle]; !attachment)
						attachment = std::make_unique<juce::ParameterAttachment>(*toggle, [this](float)
						{
							updateParameterVisibility();
							onLayoutChanged();
						});
				}
			}

			void buildUIFromGroup()
			{
				auto paramName = [&](juce::AudioProcessorParameter* parameter_)
				{
					if (const auto ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter_))
						return helpers::ParameterFactory::getNameWithoutParentPrefix(*ranged, parameterGroup);

					jassertfalse;
					return juce::String{};
				};

				auto paramId = [&](juce::AudioProcessorParameter* parameter_)
				{
					if (const auto ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter_))
						return ranged->getParameterID();

					jassertfalse;
					return juce::String{};
				};

				addAndMakeVisible(collapseButton);

				addAndMakeVisible(titleLabel);
				titleLabel.setText(helpers::ParameterFactory::getNameWithoutParentPrefix(parameterGroup),
								   juce::sendNotification);

				auto addComponent = [&] (juce::AudioProcessorParameter* param_){
					const auto groupName = [this](){
						return helpers::ParameterFactory::getNameWithoutParentPrefix(parameterGroup);
					}();

					const auto tooltip = [&](){
						if (const auto ranged = dynamic_cast<RangedAudioParameter*>(param_))
						{
							if (auto p = dynamic_cast<juce::SettableTooltipClient*>(ranged))
							{
								if (const auto tt = p->getTooltip(); tt.isNotEmpty())
									return tt;
							}
							return juce::String{"Set the " + helpers::ParameterFactory::getNameWithoutParentPrefix(*ranged, parameterGroup) + " for " + groupName};
						}

						return juce::String{};
					}();

					auto addComboBox = [&](juce::AudioProcessorParameter* param, const juce::AudioParameterChoice* choice){

						comboBoxes.push_back(std::make_unique<juce::ComboBox>(paramName(param)));
						comboBoxAttachments.push_back(
							std::make_unique<ComboBoxAttachment>(apvts, paramId(param), *comboBoxes.back()));
						comboBoxes.back()->addItemList(choice->choices, 1);
						comboBoxes.back()->setText(choice->getCurrentValueAsText());

						if (undoManager)
						{
							comboBoxes.back()->onChange = [this, c_ = comboBoxes.back().get(), pName = paramName(param), groupName]{
								if (undoManager && !undoManager->isPerformingUndoRedo())
									undoManager->setCurrentTransactionName("Set " + groupName + " " + pName + " to " + c_->getText());
							};
						}

						comboBoxes.back()->setTooltip(tooltip);
						paramComponents.push_back(comboBoxes.back().get());
					};

					auto addButton = [&](juce::AudioProcessorParameter* param){
						buttons.push_back(std::make_unique<juce::ToggleButton>(paramName(param)));
						buttonAttachments.push_back(
							std::make_unique<ButtonAttachment>(apvts, paramId(param), *buttons.back()));
						if (undoManager)
						{
							buttons.back()->onClick = [this, b_ = buttons.back().get(), pName = paramName(param), groupName]{
								if (undoManager && !undoManager->isPerformingUndoRedo())
									undoManager->setCurrentTransactionName("Set " + groupName + " " + pName + " to " + (b_->getToggleState() ? "On" : "Off"));
							};
						}
						buttons.back()->setTooltip(tooltip);
						paramComponents.push_back(buttons.back().get());
					};

					auto addSlider = [&](juce::AudioProcessorParameter* param){
						jassert(dynamic_cast<juce::AudioParameterInt*>(param) ||
						dynamic_cast<juce::AudioParameterFloat*>(param));
						sliders.push_back(std::make_unique<Slider>(paramName(param)));
						const auto& s = sliders.back();
						sliderAttachments.push_back(std::make_unique<SliderAttachment>(apvts, paramId(param), *s));
						s->setTextValueSuffix(" " + dynamic_cast<juce::RangedAudioParameter*>(param)->getLabel());
						s->setTextBoxStyle(juce::Slider::TextBoxRight, false, s->getTextBoxWidth(),
										   s->getTextBoxHeight());

						if (undoManager)
						{
							s->onDragEnd = [this, s_ = s.get(), pName = paramName(param), groupName]{
								if (undoManager && !undoManager->isPerformingUndoRedo())
									undoManager->setCurrentTransactionName("Changed " + groupName + " " + pName + " to " + s_->getTextFromValue(s_->getValue()));
							};
						}
						sliders.back()->setTooltip(tooltip);
						paramComponents.push_back(s.get());
					};

					if (auto choice = dynamic_cast<juce::AudioParameterChoice*>(param_))
					{
						addComboBox(param_, choice);
					}
					else if (dynamic_cast<juce::AudioParameterBool*>(param_))
					{
						addButton(param_);
					}
					else
					{
						addSlider(param_);
					}
					paramNames.push_back(std::make_unique<juce::Label>(paramName(param_) + "Label"));
					paramNames.back()->setText(paramName(param_), juce::sendNotification);
					paramNameWidths.push_back(juce::GlyphArrangement::getStringWidthInt(paramNames.back()->getFont(), paramName(param_)) + 1);
					if (dynamic_cast<juce::Button*>(paramComponents.back()))
						paramNames.back()->setBorderSize({1, LabelInset, 1, 0}); // no right border, so that longer names fit in ButtonLabelWidth
					paramMap[param_] = paramComponents.back();
					if (const auto ranged = dynamic_cast<RangedAudioParameter*>(param_))
						paramComponents.back()->setComponentID(ranged->getParameterID());

				};

				const auto params = parameterGroup.getParameters(false);
				const auto isBypassWrapperParam = [&](juce::AudioProcessorParameter* param)
				{
					const auto& names = getBypassWrapperParamNames();
					return std::ranges::find(names, paramName(param)) != names.end();
				};
				const auto isBypassWrapperButton = [&](juce::AudioProcessorParameter* param)
				{
					return dynamic_cast<juce::AudioParameterBool*>(param) && isBypassWrapperParam(param);
				};

				// BypassWrapper buttons first (so that they can share a row), then its other parameters, then everything else
				for (const auto param : params)
					if (isBypassWrapperButton(param))
						addComponent(param);
				numBypassWrapperButtons = paramComponents.size();

				for (const auto param : params)
					if (isBypassWrapperParam(param) && !isBypassWrapperButton(param))
						addComponent(param);

				for (const auto param : params)
					if (!isBypassWrapperParam(param))
						addComponent(param);

				for (const auto c : paramComponents)
					addAndMakeVisible(*c);

				for (const auto& l : paramNames)
					addAndMakeVisible(*l);

				for (const auto& c : childEditors)
					addAndMakeVisible(*c);

				initialiseConditions();
				updateParameterVisibility();
			}

			JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AutoEditor)
		};

		class DeviceSelectorEditor : public AutoEditor
		{
		public:
			DeviceSelectorEditor(juce::AudioProcessorValueTreeState& apvts_,
								 const juce::AudioProcessorParameterGroup& group_,
								 const helpers::ParameterFactory::GroupMetadata& metadata_,
								 UndoManager* undoManager_)
			: AutoEditor(apvts_, group_, metadata_, undoManager_)
			{

				const auto selectorComboBox = [&](){
					if (metadata.selectorParameter)
						return dynamic_cast<juce::ComboBox*>(paramMap[dynamic_cast<const juce::AudioProcessorParameter*>(metadata.selectorParameter)]);

					comboBoxes.push_back(std::make_unique<juce::ComboBox>());
					comboBoxes.back()->setComponentID(parameterGroup.getID() + "Selector");
					addAndMakeVisible(comboBoxes.back().get());
					return comboBoxes.back().get();
				}();

				jassert(selectorComboBox);
				if (selectorComboBox)
				{
					auto oldOnChange = selectorComboBox->onChange;
					selectorComboBox->onChange = [&, oldOnChange]()
					{
						const auto selected = juce::jmin(static_cast<size_t>(getCurrentSelection()),
												   childEditors.size() - 1);
						for (auto i = 0ul; i < childEditors.size(); i++)
						{
							childEditors[i]->setVisible(i == selected && expanded);
							if (i == selected && expanded)
								childEditors[i]->setExpanded(expanded);
						}

						onLayoutChanged();
						if (oldOnChange)
							oldOnChange();
					};
					MessageManager::callAsync([safeBox = SafePointer(selectorComboBox)](){if (safeBox) safeBox->onChange();});
				}
			}

			void resized() override
			{
				AutoEditor::resized();
				if (!metadata.selectorParameter)
				{
					getSelectorComboBox()->setBounds(childEditors[0]->getBounds().withHeight(ComponentHeight));
					auto b = childEditors[0]->getBounds()
												.withTop(getSelectorComboBox()->getBottom() + VerticalSpacing)
												.withHeight(childEditors[0]->getRequiredSize().getHeight());
					childEditors[0]->setBounds(b);
				}

				for (auto i = 0ul; i < childEditors.size(); ++i)
					childEditors[i]->setBounds(childEditors[i]->getBounds().withY(childEditors[0]->getY()));
			}

			[[nodiscard]] int getRequiredHeight(const int width) const override
			{
				auto heightOfChildren = [&]()
				{
					const auto selected = juce::jmin(static_cast<size_t>(getCurrentSelection()), childEditors.size() - 1);

					const auto& child = *childEditors[selected];
					const auto ch = child.getRequiredHeight(getChildEditorWidth(child, width));
					return ch + (ch > 0 ? VerticalSpacing : 0);
				};


				return (!expanded ? 0 : getParametersHeight(width)) +
					VerticalSpacing // extra spacing at bottom
					+ (presetPanel ? PresetPanelHeight + VerticalSpacing : 0) +
					juce::jmax<int>(titleLabel.getHeight(), collapseButton.getHeight()) + VerticalSpacing +
					(expanded ? heightOfChildren() : 0);
			}

			void setExpanded(const bool shouldBeExpanded) override
			{
				expanded = shouldBeExpanded;
				updateParameterVisibility();

				getSelectorComboBox()->setVisible(shouldBeExpanded);

				jassert(childEditors.size() == static_cast<size_t>(getNumSelections()));
				auto selected = static_cast<size_t>(getCurrentSelection());
				for (auto i = 0ul; i < childEditors.size(); i++)
				{
					childEditors[i]->setVisible(i == selected && expanded);
				}

				onLayoutChanged();
			}

			void buildChildEditors() override
			{
				AutoEditor::buildChildEditors();
				if (!metadata.selectorParameter)
				{
					auto selectorComboBox = getSelectorComboBox();
					selectorComboBox->clear();
					auto i = 1;
					for (auto& c : childEditors)
					{
						selectorComboBox->addItem(sjf::helpers::ParameterFactory::getNameWithoutParentPrefix(c->getParameterGroup()), i);
						i++;
					}
					selectorComboBox->setSelectedItemIndex(0);
				}

			}

			[[nodiscard]] int getParametersHeight(const int width) const override
			{
				// without a selector parameter there is an extra combo box which isn't one of the paramComponents
				return AutoEditor::getParametersHeight(width) +
					(metadata.selectorParameter ? 0 : ComponentHeight + VerticalSpacing);
			}

			[[nodiscard]] int getCurrentSelection() const
			{
				if (metadata.selectorParameter)
					return metadata.selectorParameter->getIndex();
				else if (const auto selectorComboBox = getSelectorComboBox())
					return selectorComboBox->getSelectedItemIndex();

				jassertfalse;
				return 0;
			}

			int getNumSelections()
			{
				if (metadata.selectorParameter)
					return metadata.selectorParameter->choices.size();
				else if (const auto selectorComboBox = getSelectorComboBox())
					return selectorComboBox->getNumItems();

				jassertfalse;
				return 0;
			}

			[[nodiscard]] juce::ComboBox* getSelectorComboBox() const
			{
				for (auto i = 0ul; i < comboBoxes.size(); i++)
				{
					if (comboBoxes[comboBoxes.size() - 1 - i]->getComponentID() == parameterGroup.getID() + "Selector" ||
						comboBoxes[comboBoxes.size() - 1 - i]->getComponentID() == metadata.selectorParameter->getParameterID())
						return comboBoxes[comboBoxes.size() - 1 - i].get();
				}
				return nullptr;
			}

			JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeviceSelectorEditor)
		};


		class MultiBandEditor : public AutoEditor
		{
		public:
			MultiBandEditor(juce::AudioProcessorValueTreeState& apvts_,
								 const juce::AudioProcessorParameterGroup& group_,
								 const helpers::ParameterFactory::GroupMetadata& metadata_,
								 UndoManager* undoManager_)
			: AutoEditor(apvts_, group_, metadata_, undoManager_)
			{

			}

			void resized() override
			{
				AutoEditor::resized();

				auto y = childEditors[0]->getBounds().getY();

				{
					// first shift all other child editors up
					[[maybe_unused]] auto band = 0ul;
					auto other = 0ul;
					for (auto i = 0ul; i < childEditors.size(); i++)
					{
						if (!otherChildEditors.empty() && otherChildEditors[other] == childEditors[i].get())
						{
							jassert(otherChildEditors[other] == childEditors[i].get());
							otherChildEditors[other]->setVisible(true);
							otherChildEditors[other]->setBounds(otherChildEditors[other]->getBounds().withY(y));

							y += otherChildEditors[other]->getHeight() + VerticalSpacing;

							other++;
						}
						else
						{
							jassert(bandEditors[band] == childEditors[i].get());
							band++;
						}

					}
				}

				visibleBand.setBounds(visibleBand.getBounds().withY(y).withX(childEditors[0]->getX()).withWidth(childEditors[0]->getWidth()).withHeight(ComponentHeight));
				y += visibleBand.getHeight() + VerticalSpacing;

				const auto visibleBand_ = bandEditors[static_cast<size_t>(visibleBand.getSelectedId() - 1)];
				for (const auto band_ : bandEditors)
				{
					band_->setBounds(band_->getBounds().withY(y));
					band_->setVisible(visibleBand_ == band_);
				}
			}

			[[nodiscard]] int getRequiredHeight(const int width) const override
			{
				auto heightOfChildren = [&]()
				{
					auto ret = 0;
					for (auto child : otherChildEditors)
					{
						if (auto autoEditor = dynamic_cast<AutoEditor*>(child))
						{
							ret += autoEditor->getRequiredHeight(getChildEditorWidth(*autoEditor, width)) + VerticalSpacing;
						}
					}
					ret += visibleBand.getHeight() + VerticalSpacing;


					const auto band = dynamic_cast<AutoEditor*>(bandEditors[static_cast<size_t>(visibleBand.getSelectedId() - 1)]);
					const auto ch = band->getRequiredHeight(getChildEditorWidth(*band, width));
					return ret + ch + (ch > 0 ? VerticalSpacing : 0);
				};


				return (!expanded ? 0 : getParametersHeight(width)) +
					VerticalSpacing // extra spacing at bottom
					+ (presetPanel ? PresetPanelHeight + VerticalSpacing : 0) +
					juce::jmax<int>(titleLabel.getHeight(), collapseButton.getHeight()) + VerticalSpacing +
					(expanded ? heightOfChildren() : 0);
			}

			void setExpanded(const bool shouldBeExpanded) override
			{
				expanded = shouldBeExpanded;
				updateParameterVisibility();

				const auto selected = static_cast<size_t>(visibleBand.getSelectedId() - 1);
				for (auto i = 0ul; i < bandEditors.size(); i++)
					bandEditors[i]->setVisible(i == selected && expanded);

				for (const auto other : otherChildEditors)
					other->setVisible(expanded);

				onLayoutChanged();
			}

			void buildChildEditors() override
			{
				AutoEditor::buildChildEditors();
				for (auto& child : childEditors)
				{
					if (helpers::ParameterFactory::getNameWithoutParentPrefix(child->getParameterGroup()).trim().startsWith("Band"))
					{
						bandEditors.push_back(child.get());
					}
					else
					{
						otherChildEditors.push_back(child.get());
					}
				}

				addAndMakeVisible(visibleBand);
				for (auto i = 0ul; i < bandEditors.size(); i++)
					visibleBand.addItem( "Band "+ juce::String(i+1), static_cast<int>(i + 1));
				visibleBand.setSelectedId(1);
				visibleBand.onChange = [&](){
					for (auto i = 0ul; i < bandEditors.size(); i++)
					{
						const auto isVisibleBand = static_cast<int>(i + 1) == visibleBand.getSelectedId();
						bandEditors[i]->setVisible(isVisibleBand);
						if (isVisibleBand)
							dynamic_cast<AutoEditor*>(bandEditors[i])->setExpanded(true);
					}

				};
			}


			juce::ComboBox visibleBand;
			std::vector<juce::Component*> bandEditors{};
			std::vector<juce::Component*> otherChildEditors{};



			JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MultiBandEditor)
		};


		namespace
		{
			static const juce::Identifier labelTextColour{"labelTextColour"};
		}

		class SequenceItemComponent : public juce::Component, public juce::AudioProcessorParameter::Listener
		{

		public:
			struct Listener
			{
				virtual ~Listener() = default;
				virtual void onItemClicked(SequenceItemComponent* item) = 0;
				virtual void onItemRemoveRequested(size_t processorID_) = 0;
				virtual void onItemSwapRequested(size_t processorID_, size_t newProcessorID_) = 0;
				virtual std::vector<std::pair<size_t, juce::String>> getAvailableSwapTypes() = 0;
			};

			SequenceItemComponent(juce::AudioProcessorValueTreeState&, const juce::AudioProcessorParameterGroup& group_,
								  const helpers::ParameterFactory::GroupMetadata& metadata_, const size_t processorID_,
								  Listener& listener_, UndoManager* undoManager_) :
				group(group_), metadata(metadata_), processorID(processorID_), listener(listener_), undoManager(undoManager_)
			{
				label.setText(sjf::helpers::ParameterFactory::getNameWithoutParentPrefix(group), dontSendNotification);
				label.setJustificationType(juce::Justification::centred);
				addAndMakeVisible(label);
				label.setInterceptsMouseClicks(false, false);

				label.getProperties().set(labelTextColour, label.findColour(juce::Label::textColourId, true).toString());
				setMouseCursor(MouseCursor::UpDownResizeCursor);


				auto params = group.getParameters(false);
				for (const auto& name : getBypassWrapperParamNames())
				{
					if ( name == "Mix")
						continue;

					for (auto param : params)
					{
						if (const auto ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
						{
							if (helpers::ParameterFactory::getNameWithoutParentPrefix(*ranged, group) == name)
							{
								jassert(!popupMenuParams.contains(name));
								popupMenuParams[name] = ranged;
								ranged->addListener(this);
							}
						}
					}
				}
			}

			~SequenceItemComponent() override
			{
				for (const auto& [name, param] : popupMenuParams)
				{
					if (const auto ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
						ranged->removeListener(this);
				}
			}

			void setSelected(const bool shouldBeSelected)
			{
				isSelected = shouldBeSelected;
				repaint();
			}

			size_t getProcessorID() const noexcept { return processorID; }
			const juce::AudioProcessorParameterGroup& getGroup() const noexcept { return group; }

			void paint(Graphics& g) override
			{
				const auto fill = getUIColour(this, juce::LookAndFeel_V4::ColourScheme::widgetBackground);
				g.fillAll(isSelected ? fill.brighter() : fill);

				const auto outline = getUIColour(this, juce::LookAndFeel_V4::ColourScheme::outline);
				g.setColour(outline);
				g.drawRoundedRectangle(getLocalBounds().toFloat(), 2, 1.0f);

				for (const auto& [name, param] : popupMenuParams)
				{
					if (name == "Bypass")
					{
						label.setColour(juce::Label::textColourId, findColour(juce::Label::textColourId, true).withAlpha(param->getValue() > 0.5f ? 0.25f : 1.0f));
					}
					else if (name == "On")
					{
						label.setColour(juce::Label::textColourId, findColour(juce::Label::textColourId, true).withAlpha(param->getValue() > 0.5f ? 1.0f : 0.25f));
					}

					if (param->getValue() > 0.5f)
					{
						if (name == "Mute")
						{

						}
						else if (name == "Solo")
						{

						}
					}
				}

			}

			void mouseDown(const juce::MouseEvent& e) override
			{
				if (e.mods.isPopupMenu())
				{
					showContextMenu();
				}
				else
				{
					// Select on click
					listener.onItemClicked(this);
				}
			}

			void mouseDrag(const juce::MouseEvent& e) override
			{
				if (e.mods.isPopupMenu())
					return;

				// Only start drag if dragging past threshold and initiated over the grip/row
				if (e.getDistanceFromDragStart() > 5)
				{
					if (auto* dragContainer = juce::DragAndDropContainer::findParentDragContainerFor(this))
					{
						// Description passed to DragAndDropTarget identifies the source index
						const juce::var dragData(static_cast<int>(processorID));

						// Create snapshot image for dragging cursor
						const auto snapshot = createComponentSnapshot(this->getLocalBounds());

						dragContainer->startDragging(dragData, this, ScaledImage{snapshot});
					}
				}
			}

			void resized() override
			{
				label.setBounds(getLocalBounds().reduced(AutoEditor::HorizontalSpacing, AutoEditor::VerticalSpacing));
			}

			juce::String getProcessorName() const
			{
				return helpers::ParameterFactory::getNameWithoutParentPrefix(group);
			}

		private:
			void parameterValueChanged (int parameterIndex, float ) override
			{
				for (const auto& [name, param] : popupMenuParams)
					if (param->getParameterIndex() == parameterIndex)
					{
						if (MessageManager::existsAndIsCurrentThread())
							repaint();
						else
							asyncRepaint.triggerUpdate();
					}
			}

			void parameterGestureChanged (int, bool) override {}

			void showContextMenu()
			{
				juce::PopupMenu menu;

				for (const auto& [name, param] : popupMenuParams)
				{
					menu.addItem(name, true, param->getValue() > 0.5f,[safeThis = SafePointer{this}, undoManager_ = undoManager, param](){
						if (undoManager_)
							undoManager_->beginNewTransaction();
						param->beginChangeGesture();
						param->setValueNotifyingHost(param->getValue() < 0.5f);
						param->endChangeGesture();
						if (safeThis)
							safeThis->repaint();
					});
				}

				menu.addSeparator();


				const auto availableTypes = listener.getAvailableSwapTypes();


				// 1. Swap Submenu
				juce::PopupMenu swapMenu;
				if (availableTypes.empty())
				{
					swapMenu.addItem(
						juce::PopupMenu::Item("No Inactive Processors").setTicked(false).setEnabled(false));
				}
				else
				{
					for (const auto& [typeId, name] : availableTypes)
					{
						swapMenu.addItem(name, true, false,
										 [this, id = typeId, safeThis = SafePointer(this)]()
										 {
											 if (!safeThis)
												 return;
											 listener.onItemSwapRequested(processorID, id);
										 });
					}
				}

				menu.addSubMenu("Swap With", swapMenu, !availableTypes.empty());
				menu.addSeparator();

				// 2. Remove / Deactivate Option
				menu.addItem("Remove",
							 [this, safeThis = SafePointer(this)]()
							 {
								 if (!safeThis)
									 return;
								 listener.onItemRemoveRequested(processorID);
							 });

				menu.showMenuAsync(juce::PopupMenu::Options{});
			}

			const juce::AudioProcessorParameterGroup& group;
			const helpers::ParameterFactory::GroupMetadata metadata;
			const size_t processorID{0};
			bool isSelected{false};
			juce::Label label;
			Listener& listener;
			UndoManager* undoManager{nullptr};

			std::unordered_map<String, RangedAudioParameter*> popupMenuParams;

			using Callback = std::function<void()>;
			helpers::AsyncCallbackInvoker<Callback> asyncRepaint{[safeThis = SafePointer(this)](){
				if (safeThis)
					safeThis->repaint();
			}};

			JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequenceItemComponent)
		};


		class SequenceListView : public juce::Component,
								 public juce::DragAndDropTarget,
								 public SequenceItemComponent::Listener,
								 public juce::ValueTree::Listener

		{
		public:
			struct Listener
			{
				virtual ~Listener() = default;

				virtual void onItemSelectionChanged(size_t processorID) = 0;
			};

			SequenceListView(juce::AudioProcessorValueTreeState& apvts_,
							 const juce::AudioProcessorParameterGroup& group_,
							 const helpers::ParameterFactory::GroupMetadata& metadata_, Listener& listener_,
							 UndoManager* undoManager_)
			: listener(listener_)
			, apvts(apvts_)
			, group(group_)
			, metadata(metadata_)
			, state(apvts_.state)
			, sequenceID(group.getID() + sjf::helpers::dynamic_processor_sequence::ids::sequenceTreeId)
			, undoManager(undoManager_)
			{
				const auto& subgroups = group.getSubgroups(false);
				masterPool.reserve(static_cast<size_t>(subgroups.size()));

				for (auto i = 0ul;
					 i < jmin(static_cast<size_t>(subgroups.size()), metadata.numProcessorsInDynamicSequence); ++i)
				{
					if (auto* subgroup = subgroups[static_cast<int>(i)])
					{
						// Construct the item directly into the master pool
						auto item =
							std::make_unique<SequenceItemComponent>(apvts, *subgroup, metadata.children[i], i, *this, undoManager);

						addAndMakeVisible(*item);
						item->setVisible(false); // Initially hidden until setActiveSequence is called

						masterPool.push_back(std::move(item));
					}
				}

				activeStates.resize(metadata.numProcessorsInDynamicSequence, false);

				// Configure and reveal the Add Processor button
				addButton.onClick = [this]() { showAddProcessorMenu(); };
				addAndMakeVisible(addButton);

				if (state.isValid())
				{
					state.addListener(this);
					valueTreeUpdated();
				}
			}

			~SequenceListView() override
			{
				if (state.isValid())
					state.removeListener(this);
			}

			// Sets active order (updates item visibility & layout bounds)
			void setActiveSequence(const std::vector<size_t>& activeProcessorIDs)
			{
				activeSequence.clear();
				std::fill(activeStates.begin(), activeStates.end(), false);

				for (const auto& comp : masterPool)
					comp->setVisible(false);

				for (const auto activeProcessorID : activeProcessorIDs)
				{
					if (activeProcessorID < masterPool.size())
					{
						activeSequence.push_back(masterPool[activeProcessorID].get());
						activeSequence.back()->setVisible(true);
						activeStates[activeProcessorID] = true;
					}
					else
					{
						break;
					}
				}

				const auto viewport = dynamic_cast<Viewport*>(getParentComponent());
				const auto viewPos = viewport ? viewport->getViewPosition() : juce::Point<int>(0, 0);
				setSize(getWidth(), getCalculatedHeight());
				if (viewport)
					viewport->setViewPosition(viewPos);

				resized();
			}

			[[nodiscard]] int getCalculatedHeight() const noexcept
			{
				constexpr int itemHeight = AutoEditor::ComponentHeight; // or a fixed row height, e.g., 30
				constexpr int spacing = AutoEditor::VerticalSpacing; // e.g., 4
				const int numItems = static_cast<int>(activeSequence.size());

				// Height of all active items + addButton + spacing after each element + top/bottom padding
				const int totalItemRows = numItems + 1; // active items + 1 row for addButton
				return totalItemRows * itemHeight + (totalItemRows + 1) * spacing;
			}

			void resized() override
			{
				constexpr auto x = AutoEditor::HorizontalSpacing;

				auto y = AutoEditor::VerticalSpacing;
				const auto w = getWidth() - AutoEditor::HorizontalSpacing * 2;

				for (const auto& item : activeSequence)
				{
					item->setBounds(x, y, w, AutoEditor::ComponentHeight);
					y += AutoEditor::ComponentHeight + AutoEditor::VerticalSpacing;
				}
				addButton.setBounds(x, y, w, AutoEditor::ComponentHeight);


				if (!activeSequence.empty() && selectedId > masterPool.size())
				{
					// just make sure we open the first editor to begin with
					MessageManager::callAsync(
						[&, safeThis = SafePointer(this)]()
						{
							if (safeThis)
								onItemClicked(activeSequence[0]);
						});
				}
			}

			void paintOverChildren(juce::Graphics& g) override
			{
				const auto outline = getUIColour(this, juce::LookAndFeel_V4::ColourScheme::outline);

				if (!insertionIndex.has_value())
				{

					g.setColour(outline);
					g.drawRect(getLocalBounds());

					return;
				}

				const auto index = *insertionIndex;

				int lineY = 0;

				if (index < activeSequence.size())
				{
					lineY = activeSequence[index]->getY() - (AutoEditor::VerticalSpacing / 2);
				}
				else if (!activeSequence.empty())
				{
					lineY = activeSequence.back()->getBottom() + (AutoEditor::VerticalSpacing / 2);
				}
				else
				{
					lineY = addButton.getY() - (AutoEditor::VerticalSpacing / 2);
				}

				const auto insertionHighlight = getUIColour(this, juce::LookAndFeel_V4::ColourScheme::highlightedText).withAlpha(0.7f);
				g.setColour(insertionHighlight);
				g.fillRect(0, jmax<int>(0, lineY - 1), getWidth(), 3);

				g.setColour(outline);
				g.drawRect(getLocalBounds());
			}

			void paint(Graphics& g) override
			{
				const auto fill = getUIColour(this, juce::LookAndFeel_V4::ColourScheme::UIColour::windowBackground);
				g.fillAll(fill.withAlpha(0.5f));
			}

			// DragAndDropTarget Overrides
			void itemDragEnter(const SourceDetails& dragSourceDetails) override
			{
				if (dynamic_cast<SequenceItemComponent*>(dragSourceDetails.sourceComponent.get()))
					itemDragMove(dragSourceDetails);
			}

			void itemDragMove(const SourceDetails& dragSourceDetails) override
			{
				if (dynamic_cast<SequenceItemComponent*>(dragSourceDetails.sourceComponent.get()))
				{
					const auto newInsertionIndex = calculateDropIndex(dragSourceDetails.localPosition.y);

					if (insertionIndex != newInsertionIndex)
					{
						insertionIndex = newInsertionIndex;
						repaint();
					}
				}
			}

			void itemDragExit(const SourceDetails& dragSourceDetails) override
			{
				if (dynamic_cast<SequenceItemComponent*>(dragSourceDetails.sourceComponent.get()))
				{
					insertionIndex.reset();
					repaint();
				}
			}

			void itemDropped(const SourceDetails& dragSourceDetails) override
			{
				if (const auto* item = dynamic_cast<SequenceItemComponent*>(dragSourceDetails.sourceComponent.get()))
				{
					const auto targetIndex =
						insertionIndex.value_or(calculateDropIndex(dragSourceDetails.localPosition.y));
					insertionIndex.reset();
					repaint();

					onItemMoveRequested(item->getProcessorID(), targetIndex);
				}
			}

			bool isInterestedInDragSource(const SourceDetails& dragSourceDetails) override
			{
				return dynamic_cast<SequenceItemComponent*>(dragSourceDetails.sourceComponent.get()) != nullptr;
			}

			void setSelectItem(const size_t itemId) const
			{
				for (const auto& item : masterPool)
					item->setSelected(itemId == item->getProcessorID());
			}

			void updateValueTree(const juce::var& updatedSequence) const
			{
				if (auto seq = state.getChildWithName(sequenceID); seq.isValid())
				{
					seq.setProperty(sjf::helpers::dynamic_processor_sequence::ids::sequencePropertyId,
									updatedSequence, undoManager);
				}
			}

			juce::var getActiveSequenceVar() const
			{
				juce::StringArray ret{};
				for (auto item : activeSequence)
					ret.add(helpers::ParameterFactory::getIDWithoutParentPrefix(item->getGroup()));
				return ret.joinIntoString("/");
			}

		private:

			// void updateValueTree(const std::vector<size_t>& updatedSequence) const
			// {
			// 	auto ret = juce::Array<juce::var>();
			// 	for (const auto i : updatedSequence)
			// 	{
			// 		auto item = masterPool[i].get();
			// 		ret.add(sjf::helpers::ParameterFactory::getIDWithoutParentPrefix(item->getGroup()));
			// 	}
			// 	updateValueTree(ret);
			// }

			void valueTreePropertyChanged(ValueTree& treeWhosePropertyHasChanged, const Identifier& property) override
			{
				if (treeWhosePropertyHasChanged.hasType(sequenceID) &&
					property == sjf::helpers::dynamic_processor_sequence::ids::sequencePropertyId)
				{
					if (MessageManager::existsAndIsCurrentThread())
					{
						valueTreeUpdated();
					}
					else
					{
						asyncUpdater.triggerUpdate();
					}
				}
			}

			void valueTreeRedirected(ValueTree& treeWhichHasBeenChanged) override
			{
				if (treeWhichHasBeenChanged == state)
				{
					state.removeListener(this);
					state = apvts.state;
					if (state.isValid())
					{
						state.addListener(this);
						valueTreeUpdated();
					}
				}
			}

			void valueTreeUpdated()
			{

				if (const auto vt = state.getChildWithName(sequenceID); vt.isValid())
				{
					if (const auto propPointer =
							vt.getPropertyPointer(sjf::helpers::dynamic_processor_sequence::ids::sequencePropertyId))
					{
						if (propPointer->isString())
						{
							const auto seq_ = juce::StringArray::fromTokens(propPointer->toString(), "/", "");
							std::vector<size_t> updatedSequence;
							updatedSequence.reserve(masterPool.size());
							for (const auto& i : seq_)
							{
								if (i.containsOnly("0123456789"))
								{
									updatedSequence.push_back(static_cast<size_t>(i.getIntValue()));
								}
								else
								{
									auto pos = std::find_if(masterPool.begin(), masterPool.end(), [&](auto& x){
										return helpers::ParameterFactory::getIDWithoutParentPrefix(x->getGroup()) == i;
									});
									if (pos != masterPool.end())
									{
										updatedSequence.push_back (static_cast<size_t> (std::distance (masterPool.begin(), pos)));
									}
									else
									{
										jassertfalse;
									}
								}

							}
							setActiveSequence(updatedSequence);
						}
						else
						{
							jassertfalse;
						}
					}
				}

				auto selectedStillActive = false;
				for (auto item : activeSequence)
				{
					if (item->getProcessorID() == selectedId)
					{
						selectedStillActive = true;
						break;
					}
				}

				if (!selectedStillActive)
					onItemClicked(activeSequence.empty() ? nullptr : activeSequence[0]);

				addButton.setEnabled(activeSequence.size() < masterPool.size());
			}



			// SequenceItemComponent::Listener Overrides
			void onItemClicked(SequenceItemComponent* item) override
			{
				if (item != nullptr)
					selectedId = item->getProcessorID();
				else
					selectedId = sjf::helpers::dynamic_processor_sequence::InactiveSlot;

				listener.onItemSelectionChanged(selectedId);
			}

			void onItemRemoveRequested(const size_t processorID) override
			{
				if (undoManager)
					undoManager->beginNewTransaction();

				juce::StringArray updatedSequence{};
				for (const auto& i : activeSequence)
				{
					if (i->getProcessorID() != processorID)
					{
						updatedSequence.add(sjf::helpers::ParameterFactory::getIDWithoutParentPrefix(i->getGroup()));
					}
				}

				updateValueTree(updatedSequence.joinIntoString("/"));

				if (undoManager)
				{
					undoManager->setCurrentTransactionName("Removed " + masterPool[processorID]->getProcessorName());
					undoManager->beginNewTransaction();
				}
			}

			void onItemSwapRequested(const size_t targetProcessorID, const size_t newProcessorTypeID) override
			{
				if (undoManager)
					undoManager->beginNewTransaction();

				juce::StringArray updatedSequence{};
				for (const auto& i : activeSequence)
				{
					if (i->getProcessorID() == targetProcessorID)
					{
						auto newItem = masterPool[newProcessorTypeID].get();
						updatedSequence.add(sjf::helpers::ParameterFactory::getIDWithoutParentPrefix(newItem->getGroup()));
					}
					else
					{
						updatedSequence.add(sjf::helpers::ParameterFactory::getIDWithoutParentPrefix(i->getGroup()));
					}
				}

				onItemClicked(masterPool[newProcessorTypeID].get());
				updateValueTree(updatedSequence.joinIntoString("/"));

				if (undoManager)
				{
					undoManager->setCurrentTransactionName("Swapped " + masterPool[targetProcessorID]->getProcessorName() + " for " + masterPool[newProcessorTypeID]->getProcessorName());
					undoManager->beginNewTransaction();
				}
			}


			void onItemAddRequested(const size_t newProcessorTypeID)
			{
				if (undoManager)
					undoManager->beginNewTransaction();

				juce::StringArray updatedSequence{};
				for (const auto& i : activeSequence)
				{
					updatedSequence.add(sjf::helpers::ParameterFactory::getIDWithoutParentPrefix(i->getGroup()));
				}
				{
					auto newItem = masterPool[newProcessorTypeID].get();
					updatedSequence.add(sjf::helpers::ParameterFactory::getIDWithoutParentPrefix(newItem->getGroup()));
				}
				onItemClicked(masterPool[newProcessorTypeID].get());
				updateValueTree(updatedSequence.joinIntoString("/"));

				if (undoManager)
				{
					undoManager->setCurrentTransactionName("Add " + masterPool[newProcessorTypeID]->getProcessorName());
					undoManager->beginNewTransaction();
				}
			}

			void onItemMoveRequested(const size_t processorID, const size_t newIndex) const
			{
				const auto currentIndex = std::find_if(activeSequence.begin(), activeSequence.end(),
																					[&](auto* ed){ return ed->getProcessorID() == processorID; });

				if ( currentIndex == activeSequence.end() || static_cast<size_t>(std::distance(activeSequence.begin(), currentIndex)) == newIndex)
					return; // dropping back to original position, bail early

				if (undoManager)
					undoManager->beginNewTransaction();

				std::vector<size_t> updatedSequence{};
				updatedSequence.reserve(masterPool.size());
				for (auto i = 0ul; i < activeSequence.size(); ++i)
					if (activeSequence[i]->getProcessorID() != processorID)
						updatedSequence.push_back(activeSequence[i]->getProcessorID());

				const auto targetPos =
					static_cast<std::vector<size_t>::difference_type>(juce::jmin(updatedSequence.size(), newIndex));
				updatedSequence.insert(updatedSequence.begin() + targetPos, processorID);
				juce::StringArray newSequence{};
				for (auto& i : updatedSequence)
				{
					auto item = masterPool[i].get();
					newSequence.add(helpers::ParameterFactory::getIDWithoutParentPrefix(item->getGroup()));
				}

				updateValueTree(newSequence.joinIntoString("/"));

				if (undoManager)
				{
					undoManager->setCurrentTransactionName("Move " + masterPool[processorID]->getProcessorName() + " to position " + juce::String(targetPos));
					undoManager->beginNewTransaction();
				}
			}

			std::vector<std::pair<size_t, juce::String>> getAvailableSwapTypes() override
			{
				const auto& subgroups = group.getSubgroups(false);
				jassert(masterPool.size() == activeStates.size());
				jassert(masterPool.size() <= static_cast<size_t>(subgroups.size()));

				std::vector<std::pair<size_t, juce::String>> ret{};
				juce::StringArray added{};
				ret.reserve(masterPool.size());

				for (auto i = 0ul; i < masterPool.size(); ++i)
				{
					const auto name =
						sjf::helpers::ParameterFactory::getNameWithoutParentPrefix(*subgroups[static_cast<int>(i)]);
					if (!activeStates[i] && !added.contains(name))
					{
						ret.emplace_back(i, name);
						added.add(name);
					}
				}

				return ret;
			}

			// Internal Helpers
			[[nodiscard]] size_t calculateDropIndex(const int dropY) const noexcept
			{
				if (activeSequence.empty())
					return 0;

				for (size_t i = 0; i < activeSequence.size(); ++i)
				{
					const auto itemBounds = activeSequence[i]->getBounds();
					const auto itemMidY = itemBounds.getY() + (itemBounds.getHeight() / 2);

					if (dropY < itemMidY)
						return i;
				}

				return activeSequence.size();
			}


			void showAddProcessorMenu()
			{
				const auto subGroups = group.getSubgroups(false);
				jassert(subGroups.size() >= static_cast<int>(masterPool.size()));
				PopupMenu menu;
				const auto availableSwapTypes = getAvailableSwapTypes();
				for (const auto& [typeID, name] : availableSwapTypes)
				{
					menu.addItem(name,
								 [&, typeID, safeThis = SafePointer(this)]()
								 {
									 if (!safeThis)
										 return;

									 if (juce::MessageManager::existsAndIsCurrentThread())
									 {
										 onItemAddRequested(typeID);
									 }
									 else
									 {
										 juce::MessageManager::callAsync(
											 [this, typeID, safeThis]()
											 {
												 if (safeThis)
													 onItemAddRequested(typeID);
											 });
									 }
								 });
				}
				if (!activeSequence.empty())
				{
					menu.addSeparator();
					menu.addItem("Clear Sequence", [safeThis = SafePointer(this), this](){
						if (!safeThis)
							return;

						if (auto seqVT = apvts.state.getChildWithName(sequenceID); seqVT.isValid())
						{
							if (undoManager)
							{
								undoManager->beginNewTransaction();
							}
							seqVT.setProperty(sjf::helpers::dynamic_processor_sequence::ids::sequencePropertyId, "", undoManager);
							if (undoManager)
							{
								undoManager->setCurrentTransactionName("Cleared " + group.getName() + " sequence");
								undoManager->beginNewTransaction();
							}
						}

					});
				}
				menu.showMenuAsync({});
			}

			Listener& listener;

			// OWNERSHIP: Built once directly in constructor by iterating group.getSubgroups()
			std::vector<std::unique_ptr<SequenceItemComponent>> masterPool;

			// VIEW: Active items currently visible in the sequence
			std::vector<SequenceItemComponent*> activeSequence;
			std::vector<bool> activeStates;

			juce::TextButton addButton{"Add Processor"};
			std::optional<size_t> insertionIndex;
			juce::AudioProcessorValueTreeState& apvts;
			const juce::AudioProcessorParameterGroup& group;
			const helpers::ParameterFactory::GroupMetadata& metadata;

			ValueTree state;

			using Callback = std::function<void()>;
			sjf::helpers::AsyncCallbackInvoker<Callback> asyncUpdater{[this]() { valueTreeUpdated(); }};

			size_t selectedId = sjf::helpers::dynamic_processor_sequence::InactiveSlot;

			const Identifier sequenceID;
			UndoManager* undoManager;

			JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequenceListView)
		};


		class DynamicProcessorSequenceEditor : public AutoEditor,
											   public SequenceListView::Listener,
											   public juce::DragAndDropContainer
		{
		public:
			DynamicProcessorSequenceEditor(juce::AudioProcessorValueTreeState& apvts_,
										   const juce::AudioProcessorParameterGroup& group_,
										   const helpers::ParameterFactory::GroupMetadata& metadata_,
										   UndoManager* undoManager_)
			: AutoEditor(apvts_, group_, metadata_, undoManager_)
			, sequenceListView(apvts, parameterGroup, metadata, *this, undoManager)
			{
				viewport.setViewedComponent(&sequenceListView, false);
				addAndMakeVisible(viewport);

				afterSave = [this, safeThis = SafePointer(this)](ValueTree vt){
					if (!safeThis)
						return;
					if (vt.isValid())
					{

						auto sequenceVT = ValueTree(sjf::helpers::dynamic_processor_sequence::ids::sequenceTreeId);
						sequenceVT.setProperty(sjf::helpers::dynamic_processor_sequence::ids::sequencePropertyId, sequenceListView.getActiveSequenceVar(), nullptr);
						vt.addChild(sequenceVT, -1, nullptr);
					}
				};

				afterLoad = [this, safeThis = SafePointer(this)](ValueTree vt)
				{
					if (!safeThis)
						return;

					if (vt.isValid())
					{
						if (auto seqTree = vt.getChildWithName(sjf::helpers::dynamic_processor_sequence::ids::sequenceTreeId); seqTree.isValid())
						{
							auto seq = seqTree.getPropertyPointer(sjf::helpers::dynamic_processor_sequence::ids::sequencePropertyId);
							if (seq)
							{
								sequenceListView.updateValueTree(*seq);
							}
							else
							{
								jassertfalse;
							}
						}
					}
				};
			}

			void resized() override
			{
				AutoEditor::resized();
				if (childEditors.empty())
					return;

				if (childSequenceEditors.size() + extraChildEditors.size() < childEditors.size())
				{
					for (auto i = 0ul; i < jmin(metadata.numProcessorsInDynamicSequence, childEditors.size()); i++)
						childSequenceEditors.push_back(childEditors[i].get());
					for (auto i = metadata.numProcessorsInDynamicSequence; i < childEditors.size(); i++)
						extraChildEditors.push_back(childEditors[i].get());

					onLayoutChanged();
				}


				auto y = childEditors[0]->getBounds().getY();
				for (auto ce : extraChildEditors)
				{
					ce->setVisible(true);
					ce->setBounds(ce->getBounds().withY(y).withHeight(ce->getRequiredSize().getHeight()));
					y += ce->getHeight() + AutoEditor::VerticalSpacing;
				}

				if (mainEditor)
				{
					const auto x = childEditors[0]->getBounds().getX();
					mainEditor->setBounds(mainEditor->getBounds().withX(x).withY(y));

					viewport.setBounds(mainEditor->getRight() + AutoEditor::HorizontalSpacing, mainEditor->getY(),
									   getWidth() - mainEditor->getWidth() - 2 * HorizontalSpacing,
									   mainEditor->getHeight());

					y += mainEditor->getHeight() + AutoEditor::VerticalSpacing;
				}
				else
				{
					viewport.setBounds(
							getLocalBounds()
							.withHeight(sequenceListView.getCalculatedHeight() + AutoEditor::VerticalSpacing)
							.withY(y)
							.withX(childEditors[0]->getBounds().getX()));
					y += viewport.getHeight() + AutoEditor::VerticalSpacing;
				}

				sequenceListView.setBounds(juce::Rectangle<int>{}
											   .withHeight(sequenceListView.getCalculatedHeight())
											   .withWidth(viewport.getWidth())
											   .reduced(AutoEditor::HorizontalSpacing, 0));

				for (const auto ce : childSequenceEditors)
					ce->setVisible(expanded && ce == mainEditor);
			}

			void paintOverChildren(Graphics& g) override
			{
				g.setColour(getUIColour(this, juce::LookAndFeel_V4::ColourScheme::UIColour::outline));
				const auto h = juce::jmin(viewport.getBoundsInParent().getHeight(), sequenceListView.getCalculatedHeight());
				g.drawRect(viewport.getBoundsInParent().withHeight(h).withWidth(sequenceListView.getWidth()));
			}

			[[nodiscard]] int getChildEditorWidth(const AutoEditor& child, const int width) const override
			{
				// the selected processor shares its row with the sequence list
				return &child == mainEditor ? 3 * width / 4 - AutoEditor::HorizontalSpacing
											: AutoEditor::getChildEditorWidth(child, width);
			}

			[[nodiscard]] int getRequiredHeight(const int width) const override
			{
				auto heightOfSequenceChildren = [&]()
				{
					if (mainEditor)
					{
						const auto mh = mainEditor->getRequiredHeight(getChildEditorWidth(*mainEditor, width));
						return mh + (mh > 0 ? 2*VerticalSpacing : 0);
					}
					else
					{
						return sequenceListView.getCalculatedHeight() + 2*AutoEditor::VerticalSpacing;
					}
				};

				auto heightOfChildren = [&, heightOfSequenceChildren]()
				{
					auto sum = 0;
					for (auto ce : extraChildEditors)
						sum += ce->getRequiredHeight(getChildEditorWidth(*ce, width));
					return sum + heightOfSequenceChildren();
				};

				auto heightOfListComponents = [&]() { return 0; }();


				return (!expanded ? 0 : getParametersHeight(width)) +
					VerticalSpacing // extra spacing at bottom
					+ (presetPanel ? PresetPanelHeight + VerticalSpacing : 0) +
					juce::jmax<int>(titleLabel.getHeight(), collapseButton.getHeight()) + VerticalSpacing +
					juce::jmax<int>((expanded ? heightOfChildren() : 0), heightOfListComponents);
			}

			void setExpanded(const bool shouldBeExpanded) override
			{
				expanded = shouldBeExpanded;
				updateParameterVisibility();


				for (const auto& childEditor : childEditors)
					childEditor->setVisible(childEditor.get() == mainEditor && expanded);


				onLayoutChanged();
			}

			void onItemSelectionChanged(const size_t processorID) override
			{
				if (processorID < childEditors.size())
				{
					mainEditor = childEditors[processorID].get();
					mainEditor->setExpanded(true);
				}
				else
				{
					mainEditor = nullptr;
				}

				sequenceListView.setSelectItem(processorID);
				onLayoutChanged();
			}

		private:
			AutoEditor* mainEditor{nullptr}; // non owning, points to selected child from child editors
			Viewport viewport;
			std::vector<AutoEditor*> childSequenceEditors;
			std::vector<AutoEditor*> extraChildEditors;
			SequenceListView sequenceListView;
		};

		void AutoEditor::buildChildEditors()
		{
			for (auto& child : parameterGroup.getSubgroups(false))
			{
				jassert(child);
				auto childMetaData = [&]()
				{
					for (auto& c : metadata.children)
						if (c.groupID == child->getID())
							return c;

					jassertfalse;
					return helpers::ParameterFactory::GroupMetadata{};
				}();
				if (childMetaData.isSelectorGroup())
				{
					childEditors.push_back(std::make_unique<DeviceSelectorEditor>(apvts, *child, childMetaData, undoManager));
				}
				else if (childMetaData.isDynamicProcessorSequenceGroup())
				{
					childEditors.push_back(
						std::make_unique<DynamicProcessorSequenceEditor>(apvts, *child, childMetaData, undoManager));
				}
				else if (childMetaData.isMultiBandProcessor())
				{
					childEditors.push_back(
						std::make_unique<MultiBandEditor>(apvts, *child, childMetaData, undoManager));
				}
				else
				{
					childEditors.push_back(std::make_unique<AutoEditor>(apvts, *child, childMetaData, undoManager));
				}

				addAndMakeVisible(childEditors.back().get());
				childEditors.back()->buildChildEditors();
			}
			juce::MessageManager::callAsync([safeThis = SafePointer(this)](){
				if (safeThis)
					safeThis->onLayoutChanged();
			});
		}


		const juce::AudioProcessorParameterGroup* getTopLevelParameterGroup(const juce::AudioProcessorParameterGroup& tree,
																			const helpers::ParameterFactory::GroupMetadata& metadata_)
		{
			auto id = metadata_.groupID;
			if (tree.getID() == id)
				return &tree;
			for (const auto child : tree.getSubgroups(false))
			{
				auto t = getTopLevelParameterGroup(*child, metadata_);
				if (t)
					return t;
			}
			jassertfalse;
			return nullptr;
		}
	} // namespace

	GenericEditor::GenericEditor(juce::AudioProcessorValueTreeState& apvts_, juce::AudioProcessor& processor_,
								 const helpers::ParameterFactory::GroupMetadata& metadata_,
								 UndoManager* undoManager_,
								helpers::PresetManager::AfterSaveCallback mainPresetPanelAfterSave,
								helpers::PresetManager::AfterLoadCallback mainPresetPanelAfterLoad,
								const SliderStyle sliderStyle_)
	: AudioProcessorEditor(processor_)
	, helpers::PresetManager::APVTSProvider(apvts_)
	, undoManager(undoManager_)
	, presets(processor.getParameterTree(), helpers::PresetManager::getDefaultExtension(),
					[this, id = metadata_.groupID, safeThis = SafePointer(this), mainPresetPanelAfterSave](ValueTree vt){
								if (safeThis && mainEditor && vt.getChildWithName(id).isValid())
								{
									dynamic_cast<AutoEditor*>(mainEditor.get())->callAfterSave(vt.getChildWithName(id));
									if (mainPresetPanelAfterSave)
										mainPresetPanelAfterSave(vt);
								}

						},
						[this, id = metadata_.groupID, safeThis = SafePointer(this), mainPresetPanelAfterLoad](ValueTree vt){
								if (safeThis && mainEditor && vt.getChildWithName(id).isValid())
								{
									dynamic_cast<AutoEditor*>(mainEditor.get())->callAfterLoad(vt.getChildWithName(id));
									if (mainPresetPanelAfterLoad)
										mainPresetPanelAfterLoad(vt);
								}
						},
						undoManager)
	, tooltipWindow(this)
	, sliderStyle(sliderStyle_)
	{
		LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);
		// if (auto lnf4 = dynamic_cast<juce::LookAndFeel_V4*>(&getLookAndFeel()))
		// 	lnf4->setColourScheme(LookAndFeel_V4::getMidnightColourScheme());

		addAndMakeVisible(presets);
		addAndMakeVisible(label);
		label.setText(JucePlugin_Name, dontSendNotification);
		label.setJustificationType(juce::Justification::centred);

		if (undoManager)
		{
			addAndMakeVisible(undo);
			undo.setButtonText("<");
			undo.onClick = [this](){
				undoManager->undo();
			};

			addAndMakeVisible(redo);
			redo.setButtonText(">");
			redo.onClick = [this](){
				undoManager->redo();
			};
		}

		initialiseMainEditor(apvts_, *getTopLevelParameterGroup(processor.getParameterTree(), metadata_), metadata_);
		jassert(mainEditor != nullptr);
		const auto autoEditor = dynamic_cast<AutoEditor*>(mainEditor.get());
		jassert(autoEditor != nullptr);

		// 2. Configure Viewport
		viewport.setViewedComponent(mainEditor.get(), false);
		viewport.setScrollBarsShown(true, false, true, false);
		addAndMakeVisible(viewport);

		setResizable(true, true);

		autoEditor->buildChildEditors();
		autoEditor->initialisePresetPanel(true);
		autoEditor->setSliderStyle(sliderStyle);


		addAndMakeVisible(tooltipWindow);
		setSize(600, 600);
	}

	GenericEditor::~GenericEditor()
	{
		LookAndFeel::setDefaultLookAndFeel(nullptr);
	}

	void GenericEditor::initialiseMainEditor(juce::AudioProcessorValueTreeState& apvts_,
											 const juce::AudioProcessorParameterGroup& parameterGroup,
											 const helpers::ParameterFactory::GroupMetadata& metadata)
	{
		if (metadata.isSelectorGroup())
		{
			mainEditor = std::make_unique<DeviceSelectorEditor>(apvts_, parameterGroup, metadata, undoManager);
		}
		else if (metadata.isDynamicProcessorSequenceGroup())
		{
			mainEditor = std::make_unique<DynamicProcessorSequenceEditor>(apvts_, parameterGroup, metadata, undoManager);
		}
		else
		{
			mainEditor = std::make_unique<AutoEditor>(apvts_, parameterGroup, metadata, undoManager);
		}
	}

	void GenericEditor::setSliderStyle(const SliderStyle newStyle)
	{
		if (sliderStyle == newStyle)
			return;

		sliderStyle = newStyle;
		if (const auto autoEditor = dynamic_cast<AutoEditor*>(mainEditor.get()))
		{
			autoEditor->setSliderStyle(sliderStyle);
			autoEditor->onLayoutChanged();
		}
	}

	void GenericEditor::setGroupSliderStyle(helpers::ParameterFactory::GroupMetadata& group, const SliderStyle style)
	{
		group.properties.set(sliderStyleProperty, static_cast<int>(style));
	}

	void GenericEditor::resized()
	{
		auto bounds = getLocalBounds();
		label.setBounds(bounds.removeFromTop(AutoEditor::ComponentHeight));
		bounds.removeFromTop(AutoEditor::VerticalSpacing);

		if (undoManager)
		{
			auto undoBounds = bounds.removeFromTop(AutoEditor::ComponentHeight);
			undo.setBounds(undoBounds.getCentreX() - AutoEditor::HorizontalSpacing - AutoEditor::ComponentHeight, undoBounds.getY(), AutoEditor::ComponentHeight, AutoEditor::ComponentHeight);
			redo.setBounds(undoBounds.getCentreX() + AutoEditor::HorizontalSpacing, undoBounds.getY(), AutoEditor::ComponentHeight, AutoEditor::ComponentHeight);
			bounds.removeFromTop(AutoEditor::VerticalSpacing);
		}
		presets.setBounds(bounds.removeFromTop(AutoEditor::ComponentHeight).reduced(viewport.getScrollBarThickness()*2, 0));
		bounds.removeFromTop(AutoEditor::VerticalSpacing);
		bounds.removeFromLeft(AutoEditor::HorizontalSpacing);
		bounds.removeFromRight(AutoEditor::HorizontalSpacing);

		const auto pos = viewport.getViewPosition();
		viewport.setBounds(bounds);

		const auto editorWidth = getWidth() - AutoEditor::HorizontalSpacing * 2;
		mainEditor->setBounds(0, 0, editorWidth,
							  dynamic_cast<AutoEditor*>(mainEditor.get())->getRequiredHeight(editorWidth));

		viewport.setViewPosition(pos);
	}




	void GenericEditor::paint(juce::Graphics& g)
	{
		undo.setTooltip(undoManager ? (undoManager->getUndoDescriptions().size() > 0 ? "Undo: " + undoManager->getUndoDescription() : "[Nothing to undo]") : "");
		redo.setTooltip(undoManager ? (undoManager->getRedoDescriptions().size() > 0 ? "Redo: " + undoManager->getRedoDescription() : "[Nothing to redo]") : "");
		static const auto bg = sjf::gui::LookAndFeel::createBackground();

		g.drawImageTransformed(bg, juce::AffineTransform{});
	}

	void GenericEditor::timerCallback()
	{
		if (const auto desktop = juce::Desktop::getInstanceWithoutCreating())
		{
			if (const auto display = desktop->getDisplays().getDisplayForPoint(getScreenBounds().getCentre().toFloat()); display != currentDisplay)
			{
				currentDisplay = display;
				juce::MessageManager::callAsync([&, safeThis = SafePointer(this)](){
					if (!safeThis)
						return;
					const auto displayBounds = (currentDisplay->userBounds * 0.95f).toNearestInt();
					setResizeLimits(juce::jmin(400, displayBounds.getWidth()), juce::jmin(displayBounds.getHeight(), 400), displayBounds.getWidth(), displayBounds.getHeight());
					auto p = getParentComponent();
					while (p)
					{
						if (auto ae = dynamic_cast<juce::AudioProcessorEditor*>(p))
							ae->setResizeLimits(juce::jmin(400, displayBounds.getWidth()), juce::jmin(displayBounds.getHeight(), 400), displayBounds.getWidth(), displayBounds.getHeight());
						p = p->getParentComponent();
					}
				});
			}

			// forces repaint if tooltip was previously visible
			//	--> if components were transparent this was causing some weirdness
			static const auto tooltipVisibileId = juce::Identifier("tooltipVisibile");
			if (tooltipWindow.isVisible())
			{
				getProperties().set(tooltipVisibileId, true);
			}
			else if ( getProperties().getWithDefault(tooltipVisibileId, false))
			{
				getProperties().remove(tooltipVisibileId);
				repaint();
			}

		}
	}

	void GenericEditor::resetParameters(const juce::AudioProcessorParameterGroup& parameterGroup)
	{
		for ( auto p : parameterGroup.getParameters(true))
		{
			p->beginChangeGesture();
			p->setValueNotifyingHost(p->getDefaultValue());
			p->endChangeGesture();
		}
	}
} // namespace sjf::generic_editor
