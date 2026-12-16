/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 16/12/2026.
//

#pragma once
#include <JuceHeader.h>

namespace sjf::gui
{
	/**
	 * @brief A two dimensional control for pairs of sliders: each of its handles sets the values of an x and a y slider.
	 *
	 * The pad doesn't replace the sliders, it controls them, so everything attached to them keeps working: a
	 * juce::SliderParameterAttachment passes the pad's changes on to its parameter, and its gestures, undo names and
	 * modulation all stay with the slider. The pad follows the sliders when they change for any other reason (the
	 * slider itself, the host, a preset...), and uses their ranges, so a skewed slider is skewed on the pad too. The
	 * values it shows are the sliders' text, and a double click resets a handle to the sliders' double click values.
	 *
	 * Clicking moves the nearest handle to the mouse, and dragging moves it with the mouse. With shift held down a drag
	 * moves the handle more slowly, from where it is, for fine adjustments. Each drag (including a double click) is a
	 * drag of both of the handle's sliders, so their listeners get sliderDragStarted() and sliderDragEnded().
	 *
	 * The sliders must outlive the pad, which stops listening to them when it is destroyed.
	 *
	 * The pad's colours can be set with its ColourIds. Any which aren't set, on the pad or its LookAndFeel, are taken
	 * from the equivalent combo box and slider colours, so that the pad matches the rest of the editor.
	 */
	class XYPad : public juce::Component, public juce::SettableTooltipClient, private juce::Slider::Listener
	{
	public:
		enum ColourIds
		{
			backgroundColourId	= 0x2a00100, ///< defaults to juce::ComboBox::backgroundColourId
			outlineColourId		= 0x2a00101, ///< defaults to juce::ComboBox::outlineColourId
			gridColourId		= 0x2a00102, ///< defaults to a faint outline colour
			handleColourId		= 0x2a00103, ///< defaults to juce::Slider::thumbColourId, other handles get other hues
			textColourId		= 0x2a00104  ///< defaults to juce::ComboBox::textColourId
		};

		/** The sliders controlled by one handle. */
		struct SliderPair
		{
			juce::Slider& x;
			juce::Slider& y;
		};

		static constexpr auto HandleRadius = 6.0f;
		static constexpr auto FineDragScale = 0.1f; ///< how far a handle moves, relative to the mouse, with shift held

		/** A pad with one handle. */
		XYPad(juce::Slider& xSlider, juce::Slider& ySlider)
		: XYPad(std::vector<SliderPair>{{xSlider, ySlider}})
		{}

		/** A pad with a handle for each pair of sliders. */
		explicit XYPad(const std::vector<SliderPair>& sliderPairs)
		{
			jassert(!sliderPairs.empty());
			handles.reserve(sliderPairs.size());
			for (const auto& pair : sliderPairs)
			{
				handles.push_back({pair.x, pair.y, nullptr, nullptr});
				pair.x.addListener(this);
				pair.y.addListener(this);
			}
			setMouseCursor(juce::MouseCursor::CrosshairCursor);
		}

		~XYPad() override
		{
			for (auto& handle : handles)
			{
				// end any drag while the sliders are still being listened to
				handle.xDrag.reset();
				handle.yDrag.reset();
				handle.x.removeListener(this);
				handle.y.removeListener(this);
			}
		}

		[[nodiscard]] size_t getNumHandles() const noexcept { return handles.size(); }

		void paint(juce::Graphics& g) override
		{
			constexpr auto cornerSize = 3.0f; // as combo boxes
			const auto bounds = getLocalBounds().toFloat();
			const auto area = getHandleArea();
			const auto outline = getColour(outlineColourId, juce::ComboBox::outlineColourId);

			if (!isEnabled())
				g.beginTransparencyLayer(0.5f);

			g.setColour(getColour(backgroundColourId, juce::ComboBox::backgroundColourId));
			g.fillRoundedRectangle(bounds, cornerSize);

			// centre lines
			const auto grid = isColourSet(gridColourId) ? findColour(gridColourId) : outline.withMultipliedAlpha(0.3f);
			g.setColour(grid);
			g.drawVerticalLine(juce::roundToInt(area.getCentreX()), area.getY(), area.getBottom());
			g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX(), area.getRight());

			// crosshairs through the handles, then the handles on top of them
			g.setColour(grid.withMultipliedAlpha(2.0f));
			for (const auto& handle : handles)
			{
				const auto centre = toLocal(getPosition(handle));
				g.drawVerticalLine(juce::roundToInt(centre.x), area.getY(), area.getBottom());
				g.drawHorizontalLine(juce::roundToInt(centre.y), area.getX(), area.getRight());
			}

			const auto handleColour = getColour(handleColourId, juce::Slider::thumbColourId);
			for (auto i = 0ul; i < handles.size(); ++i)
			{
				const auto highlighted = draggedHandle == i || (!draggedHandle && hoveredHandle == i);
				const auto radius = highlighted ? HandleRadius * 1.25f : HandleRadius;
				g.setColour(handleColour.withRotatedHue(static_cast<float>(i) / static_cast<float>(handles.size())));
				g.fillEllipse(juce::Rectangle<float>{radius * 2.0f, radius * 2.0f}.withCentre(toLocal(getPosition(handles[i]))));
			}

			drawValueText(g, area);

			g.setColour(outline);
			g.drawRoundedRectangle(bounds.reduced(0.5f), cornerSize, 1.0f);

			if (!isEnabled())
				g.endTransparencyLayer();
		}

		void mouseDown(const juce::MouseEvent& e) override
		{
			if (!isEnabled() || e.mods.isPopupMenu())
				return;

			const auto index = getNearestHandle(e.position);
			auto& handle = handles[index];
			draggedHandle = index;
			lastMousePosition = e.position;
			handle.xDrag = std::make_unique<juce::Slider::ScopedDragNotification>(handle.x);
			handle.yDrag = std::make_unique<juce::Slider::ScopedDragNotification>(handle.y);

			// a fine drag moves the handle from where it is, rather than jumping to the mouse
			if (!e.mods.isShiftDown())
				setPosition(handle, toNormalised(e.position));
			repaint();
		}

		void mouseDrag(const juce::MouseEvent& e) override
		{
			if (!draggedHandle)
				return;

			auto& handle = handles[*draggedHandle];
			if (e.mods.isShiftDown())
			{
				const auto area = getHandleArea();
				const auto delta = e.position - lastMousePosition;
				const auto normalisedDelta = juce::Point<float>{delta.x / area.getWidth(), -delta.y / area.getHeight()};
				setPosition(handle, getPosition(handle) + normalisedDelta * FineDragScale);
			}
			else
			{
				setPosition(handle, toNormalised(e.position));
			}
			lastMousePosition = e.position;
		}

		void mouseUp(const juce::MouseEvent& e) override
		{
			if (!draggedHandle)
				return;

			auto& handle = handles[*draggedHandle];
			// JUCE calls mouseDoubleClick() after mouseUp(), so the reset is done here, as part of the second click's drag
			if (e.getNumberOfClicks() >= 2 && !e.mouseWasDraggedSinceMouseDown())
			{
				resetToDefault(handle.x);
				resetToDefault(handle.y);
			}
			draggedHandle.reset();
			hoveredHandle = getNearestHandle(e.position);
			handle.xDrag.reset(); // ends the sliders' drags
			handle.yDrag.reset();
			repaint();
		}

		void mouseMove(const juce::MouseEvent& e) override
		{
			setHoveredHandle(getNearestHandle(e.position));
		}

		void mouseExit(const juce::MouseEvent&) override
		{
			setHoveredHandle(std::nullopt);
		}

	private:
		struct Handle
		{
			juce::Slider& x;
			juce::Slider& y;
			// held while the handle is dragged, see mouseDown()
			std::unique_ptr<juce::Slider::ScopedDragNotification> xDrag, yDrag;
		};

		std::vector<Handle> handles;
		std::optional<size_t> draggedHandle, hoveredHandle;
		juce::Point<float> lastMousePosition;

		void sliderValueChanged(juce::Slider*) override
		{
			repaint();
		}

		/** The handle's position, normalised in the same way as its sliders, with y increasing upwards. */
		[[nodiscard]] static juce::Point<float> getPosition(const Handle& handle)
		{
			return {static_cast<float>(handle.x.valueToProportionOfLength(handle.x.getValue())),
					static_cast<float>(handle.y.valueToProportionOfLength(handle.y.getValue()))};
		}

		/** Sets the handle's sliders, which notify their listeners, and repaint the pad through sliderValueChanged(). */
		static void resetToDefault(juce::Slider& slider)
		{
			if (slider.isDoubleClickReturnEnabled())
				slider.setValue(slider.getDoubleClickReturnValue(), juce::sendNotificationSync);
		}

		static void setPosition(Handle& handle, const juce::Point<float> normalisedPosition)
		{
			const auto position = clampNormalised(normalisedPosition);
			handle.x.setValue(handle.x.proportionOfLengthToValue(position.x), juce::sendNotificationSync);
			handle.y.setValue(handle.y.proportionOfLengthToValue(position.y), juce::sendNotificationSync);
		}

		/** Inset by the handles' radius, so that a handle at the edge of the range is drawn inside the pad. */
		[[nodiscard]] juce::Rectangle<float> getHandleArea() const
		{
			return getLocalBounds().toFloat().reduced(HandleRadius);
		}

		[[nodiscard]] static juce::Point<float> clampNormalised(const juce::Point<float> position)
		{
			return {juce::jlimit(0.0f, 1.0f, position.x), juce::jlimit(0.0f, 1.0f, position.y)};
		}

		[[nodiscard]] juce::Point<float> toNormalised(const juce::Point<float> localPosition) const
		{
			const auto area = getHandleArea();
			return clampNormalised({(localPosition.x - area.getX()) / area.getWidth(),
									1.0f - (localPosition.y - area.getY()) / area.getHeight()});
		}

		[[nodiscard]] juce::Point<float> toLocal(const juce::Point<float> normalisedPosition) const
		{
			const auto area = getHandleArea();
			return {area.getX() + normalisedPosition.x * area.getWidth(),
					area.getY() + (1.0f - normalisedPosition.y) * area.getHeight()};
		}

		[[nodiscard]] size_t getNearestHandle(const juce::Point<float> localPosition) const
		{
			auto nearest = size_t{0};
			auto nearestDistance = std::numeric_limits<float>::max();
			for (auto i = 0ul; i < handles.size(); ++i)
			{
				if (const auto distance = toLocal(getPosition(handles[i])).getDistanceSquaredFrom(localPosition);
					distance < nearestDistance)
				{
					nearest = i;
					nearestDistance = distance;
				}
			}
			return nearest;
		}

		void setHoveredHandle(const std::optional<size_t> handle)
		{
			if (hoveredHandle == handle)
				return;
			hoveredHandle = handle;
			repaint();
		}

		/** Shows the sliders' names and values for the dragged handle, otherwise the hovered one, otherwise the first
		 *  one: the y slider in the top left corner and the x slider in the bottom right. */
		void drawValueText(juce::Graphics& g, const juce::Rectangle<float> area) const
		{
			const auto& handle = handles[draggedHandle.value_or(hoveredHandle.value_or(0))];
			const auto describe = [](juce::Slider& slider){
				const auto text = slider.getTextFromValue(slider.getValue());
				return slider.getName().isEmpty() ? text : slider.getName() + ": " + text;
			};

			const auto font = juce::Font{juce::FontOptions{12.0f}};
			const auto lineHeight = font.getHeight();
			g.setFont(font);
			g.setColour(getColour(textColourId, juce::ComboBox::textColourId));
			g.drawText(describe(handle.y), area.withHeight(lineHeight), juce::Justification::topLeft, true);
			g.drawText(describe(handle.x), area.withTrimmedTop(area.getHeight() - lineHeight), juce::Justification::bottomRight, true);
		}

		[[nodiscard]] bool isColourSet(const int colourId) const
		{
			return isColourSpecified(colourId) || getLookAndFeel().isColourSpecified(colourId);
		}

		/** The pad's colour if it has been set, otherwise the equivalent colour from another widget. */
		[[nodiscard]] juce::Colour getColour(const int colourId, const int fallbackColourId) const
		{
			return findColour(isColourSet(colourId) ? colourId : fallbackColourId);
		}

		JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(XYPad)
	};
}
