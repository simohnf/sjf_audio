/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 24/08/2026.
//

#pragma once
#include <JuceHeader.h>

#include <sjf/helpers/sjf_HelperFunctions.h>

namespace sjf::gui{
namespace look_and_feel::ids
{
	namespace button
	{
		static const juce::Identifier drawText{"drawText"};
	}

	const static auto modulatedID = juce::Identifier ("modulated");

}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:

	static size_t getInitialPluginRandomSeed()
	{
		static const auto seed = static_cast<size_t>(juce::String(JucePlugin_Name).hashCode());
		return seed;
	}

	static juce::LookAndFeel_V4::ColourScheme getBaseColourScheme()
	{
		return juce::LookAndFeel_V4::getGreyColourScheme();
	}

	static juce::Colour createRandomisedColour(size_t& seed, juce::Colour colour)
	{
		seed = helpers::functions::utilities::XORShift(seed);
		const auto rotate = juce::MathConstants<float>::pi * static_cast<float>(seed) / static_cast<float>(std::numeric_limits<size_t>::max());

		seed = helpers::functions::utilities::XORShift(seed);
		const float alpha = static_cast<float>(seed % 256) / static_cast<float>(256);


		seed = helpers::functions::utilities::XORShift(seed);
		const float saturation = static_cast<float>(seed % 256) / static_cast<float>(256);


		seed = helpers::functions::utilities::XORShift(seed);
		const float brightness = static_cast<float>(seed % 256) / static_cast<float>(256);

		seed = helpers::functions::utilities::XORShift(seed);
		const float lightness = static_cast<float>(seed % 256) / static_cast<float>(256);


		return colour
						.withRotatedHue(rotate)
						.withMultipliedAlpha(juce::jmap(alpha, 0.5f, 1.5f))
						.withMultipliedSaturation(juce::jmap(saturation, 0.75f, 1.75f))
						.withMultipliedBrightness(juce::jmap(brightness, 0.75f, 1.75f))
						.withMultipliedLightness(juce::jmap(lightness, 0.75f, 1.25f));
	}

	static juce::Image createBackground()
	{
		auto bg = juce::Rectangle<float>{0, 0};
		for (auto display : juce::Desktop::getInstance().getDisplays().displays)
		{
			bg.setHeight(juce::jmax(display.logicalBounds.getHeight(), bg.getHeight()));
			bg.setWidth(juce::jmax(display.logicalBounds.getWidth(), bg.getWidth()));
		}

		juce::Image img{juce::Image::PixelFormat::ARGB, static_cast<int>(bg.getWidth()), static_cast<int>(bg.getHeight()), true};
		Graphics g (img);
		g.fillAll(juce::Colours::grey);


		auto seed = getInitialPluginRandomSeed();
		constexpr auto numRandomShapes = static_cast<size_t>(100);
		const static auto randomColours = [&](){
			std::vector<juce::Colour> colours;
			colours.reserve(numRandomShapes);
			auto colour = getBaseColourScheme().getUIColour(juce::LookAndFeel_V4::ColourScheme::defaultFill);
			for (auto i = 0ul; i < numRandomShapes; ++i)
			{
				colour = createRandomisedColour(seed, colour);
				colours.push_back(colour);
			}

			return colours;
		}();

		const static auto randomShapes = [&](){
			std::vector<std::array<float, 7>> shapes;
			shapes.reserve(numRandomShapes);
			for (auto i = 0ul; i < numRandomShapes; ++i)
			{
				seed = helpers::functions::utilities::XORShift(seed);
				const auto x = static_cast<float>(seed) / static_cast<float>(std::numeric_limits<size_t>::max());
				seed = helpers::functions::utilities::XORShift(seed);
				const auto y = static_cast<float>(seed) / static_cast<float>(std::numeric_limits<size_t>::max());
				seed = helpers::functions::utilities::XORShift(seed);
				const auto w = static_cast<float>(seed) / static_cast<float>(std::numeric_limits<size_t>::max());
				seed = helpers::functions::utilities::XORShift(seed);
				const auto h = static_cast<float>(seed) / static_cast<float>(std::numeric_limits<size_t>::max());
				seed = helpers::functions::utilities::XORShift(seed);
				const auto r = static_cast<float>(seed) / static_cast<float>(std::numeric_limits<size_t>::max());
				seed = helpers::functions::utilities::XORShift(seed);
				const auto sx = static_cast<float>(seed) / static_cast<float>(std::numeric_limits<size_t>::max());
				seed = helpers::functions::utilities::XORShift(seed);
				const auto sy = static_cast<float>(seed) / static_cast<float>(std::numeric_limits<size_t>::max());
				shapes.push_back({x, y, w, h, r, sx, sy});
			}
			return shapes;
		}();

		const auto w_ = static_cast<float>(bg.getWidth());
		const auto h_ = static_cast<float>(bg.getHeight());
		for (auto i = 0ul; i < numRandomShapes; ++i)
		{
			g.setColour(randomColours[i]);

			const auto& shape = randomShapes[i];
			const auto rect = juce::Rectangle<float>{shape[0]*w_*1.5f, shape[1]*h_*1.5f, shape[2]*w_, shape[3]*h_};
			const auto rotation = shape[4] * juce::MathConstants<float>::pi*2.0f;
			juce::Path p;
			p.addRectangle(rect);

			p.applyTransform(juce::AffineTransform::rotation(rotation, rect.getX(), rect.getY()));
			p.applyTransform(juce::AffineTransform::shear(shape[5], shape[6]));
			g.fillPath(p);
		}
		return img;
	}

	/** The most common hue (0 to 1) in createBackground()'s image, so that other colours can be matched to it.
	 *  Each pixel counts by how colourful it is, so the grey behind the shapes doesn't count. Like the background,
	 *  it depends on the plugin's name. */
	static float getBackgroundHue()
	{
		static const auto hue = [](){
			const auto img = createBackground();
			constexpr auto numBins = 36;
			std::array<float, numBins> weights{};
			const juce::Image::BitmapData data{img, juce::Image::BitmapData::readOnly};
			constexpr auto step = 4; // plenty for large shapes
			for (auto y = 0; y < data.height; y += step)
			{
				for (auto x = 0; x < data.width; x += step)
				{
					const auto c = data.getPixelColour(x, y);
					const auto bin = juce::jlimit(0, numBins - 1, static_cast<int>(c.getHue() * numBins));
					weights[static_cast<size_t>(bin)] += c.getSaturation() * c.getFloatAlpha();
				}
			}

			const auto peak = std::ranges::max_element(weights);
			if (*peak <= 0.0f)
				return getBaseColourScheme().getUIColour(juce::LookAndFeel_V4::ColourScheme::defaultFill).getHue();
			return (static_cast<float>(std::distance(weights.begin(), peak)) + 0.5f) / static_cast<float>(numBins);
		}();
		return hue;
	}

	LookAndFeel(): juce::LookAndFeel_V4(getBaseColourScheme()){}

	~LookAndFeel() override {}
private:
	int getSliderThumbRadius (Slider& slider) override
	{
		return jmin (6, slider.isHorizontal() ? static_cast<int> (static_cast<float>(slider.getHeight()) * 0.25f)
										   : static_cast<int> (static_cast<float>(slider.getWidth())  * 0.25f));
	}

	void drawToggleButton (Graphics& g, ToggleButton& button,
									   bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
	{
		const auto fontSize = jmin (15.0f, static_cast<float>(button.getHeight()) * 0.75f);
		const auto tickWidth = fontSize * 1.1f;

		drawTickBox (g, button, 4.0f, (static_cast<float>(button.getHeight()) - tickWidth) * 0.5f,
					 tickWidth, tickWidth,
					 button.getToggleState(),
					 button.isEnabled(),
					 shouldDrawButtonAsHighlighted,
					 shouldDrawButtonAsDown);

		g.setColour (button.findColour (ToggleButton::textColourId));
		g.setFont (fontSize);

		if (! button.isEnabled())
			g.setOpacity (0.5f);

		if (button.getProperties().getWithDefault(look_and_feel::ids::button::drawText, false))
		{
			g.drawFittedText (button.getButtonText(),
							 button.getLocalBounds().withTrimmedLeft (roundToInt (tickWidth) + 10)
													.withTrimmedRight (2),
							 Justification::centredLeft, 10);
		}
	}

	void drawTickBox (Graphics& g, Component& component,
									  float x, float y, float w, float h,
									  const bool ticked,
									  [[maybe_unused]] const bool isEnabled,
									  [[maybe_unused]] const bool shouldDrawButtonAsHighlighted,
									  [[maybe_unused]] const bool shouldDrawButtonAsDown) override
	{
		const Rectangle<float> tickBounds (x, y, w, h);

		auto col = [&]()
		{
			if (component.getProperties().getWithDefault(look_and_feel::ids::modulatedID, false))
			{
				return getCurrentColourScheme().getUIColour(juce::LookAndFeel_V4::ColourScheme::defaultFill).contrasting(0.5f);
			}

			return component.findColour (ToggleButton::tickDisabledColourId);
		}();

		g.setColour(col);

		g.drawRoundedRectangle (tickBounds, 4.0f, 1.0f);

		if (ticked)
		{
			g.fillRoundedRectangle (tickBounds.reduced(2), 2.0f);
		}
	}

	void drawLinearSlider (Graphics& g, int x, int y, int width, int height,
									   float sliderPos,
									   float minSliderPos,
									   float maxSliderPos,
									   const Slider::SliderStyle style, Slider& slider) override
	{
		if (auto parent = slider.getParentComponent())
		{
			if (slider.getProperties().getWithDefault(look_and_feel::ids::modulatedID, false))
			{
				auto colour = getCurrentColourScheme().getUIColour(juce::LookAndFeel_V4::ColourScheme::defaultFill);
				auto colour2 = colour.contrasting(0.5f);
				slider.setColour(juce::Slider::trackColourId, colour2);
				slider.setColour(juce::Slider::backgroundColourId, parent->findColour (juce::Slider::backgroundColourId).darker());
			}
			else
			{
				slider.setColour(juce::Slider::trackColourId, parent->findColour (juce::Slider::trackColourId));
				slider.setColour(juce::Slider::backgroundColourId, parent->findColour (juce::Slider::backgroundColourId));
			}
		}

		if (style == Slider::LinearBarVertical)
		{
			// a number box, drawn like a combo box (see drawComboBox()), its text box shows the value
			const auto modulated = static_cast<bool>(slider.getProperties().getWithDefault(look_and_feel::ids::modulatedID, false));
			const auto background = modulated
				? getCurrentColourScheme().getUIColour(juce::LookAndFeel_V4::ColourScheme::defaultFill).contrasting(0.5f)
				: slider.findColour(juce::ComboBox::backgroundColourId);
			const auto bounds = slider.getLocalBounds().toFloat();
			constexpr auto cornerSize = 3.0f;
			g.setColour(background);
			g.fillRoundedRectangle(bounds, cornerSize);
			g.setColour(slider.findColour(juce::ComboBox::outlineColourId));
			g.drawRoundedRectangle(bounds.reduced(0.5f), cornerSize, 1.0f);
			return;
		}

		LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
	}

	void drawRotarySlider (Graphics& g, int x, int y, int width, int height, float sliderPos,
						   const float rotaryStartAngle, const float rotaryEndAngle, Slider& slider) override
	{
		if (auto parent = slider.getParentComponent())
		{
			const auto outline = parent->findColour (juce::Slider::rotarySliderOutlineColourId);
			if (slider.getProperties().getWithDefault(look_and_feel::ids::modulatedID, false))
			{
				const auto colour = getCurrentColourScheme().getUIColour(juce::LookAndFeel_V4::ColourScheme::defaultFill);
				slider.setColour(juce::Slider::rotarySliderFillColourId, colour.contrasting(0.5f));
				slider.setColour(juce::Slider::rotarySliderOutlineColourId, outline.darker());
			}
			else
			{
				slider.setColour(juce::Slider::rotarySliderFillColourId, parent->findColour (juce::Slider::rotarySliderFillColourId));
				slider.setColour(juce::Slider::rotarySliderOutlineColourId, outline);
			}
		}

		// LookAndFeel_V4 scales the track and thumb with the size of the knob, here they match the linear sliders
		const auto bounds = juce::Rectangle<int>{x, y, width, height}.toFloat().reduced(2.0f);
		const auto diameter = juce::jmin(bounds.getWidth(), bounds.getHeight());
		const auto trackWidth = juce::jmin(6.0f, diameter * 0.25f);
		const auto thumbWidth = static_cast<float>(getSliderThumbRadius(slider)); // LookAndFeel_V4 also uses this as the width
		const auto arcRadius = (diameter - trackWidth) * 0.5f;
		const auto centre = bounds.getCentre();
		const auto angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

		const auto drawArc = [&](const float endAngle, const juce::Colour colour)
		{
			juce::Path arc;
			arc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, endAngle, true);
			g.setColour(colour);
			g.strokePath(arc, {trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded});
		};

		drawArc(rotaryEndAngle, slider.findColour(juce::Slider::rotarySliderOutlineColourId));
		if (slider.isEnabled())
			drawArc(angle, slider.findColour(juce::Slider::rotarySliderFillColourId));

		g.setColour(slider.findColour(juce::Slider::thumbColourId));
		g.fillEllipse(juce::Rectangle<float>{thumbWidth, thumbWidth}.withCentre(centre.getPointOnCircumference(arcRadius, angle)));
	}

	Label* createSliderTextBox (Slider& slider) override
	{
		auto l = LookAndFeel_V4::createSliderTextBox(slider);
		if (slider.getSliderStyle() == Slider::LinearBarVertical)
		{
			// a number box, drawn like a combo box: the background is drawn by drawLinearSlider()
			const auto text = slider.findColour(ComboBox::textColourId);
			const auto outline = slider.findColour(ComboBox::outlineColourId);
			l->setColour(Label::textColourId, text);
			l->setColour(TextEditor::textColourId, text);
			l->setColour(TextEditor::backgroundColourId, slider.findColour(ComboBox::backgroundColourId));
			l->setColour(TextEditor::outlineColourId, outline);
			l->setColour(TextEditor::focusedOutlineColourId, outline);
		}
		return l;
	}

	void drawComboBox (Graphics& g, int width, int height, bool isButtonDown,
					   int buttonX, int buttonY, int buttonW, int buttonH, ComboBox& box) override
	{
		if (auto parent = box.getParentComponent())
		{
			if (box.getProperties().getWithDefault(look_and_feel::ids::modulatedID, false))
			{
				auto colour = getCurrentColourScheme().getUIColour(juce::LookAndFeel_V4::ColourScheme::defaultFill).contrasting(0.5f);
				box.setColour(juce::ComboBox::backgroundColourId, colour);
			}
			else
			{
				box.setColour(juce::ComboBox::backgroundColourId, parent->findColour(juce::ComboBox::backgroundColourId));
			}
		}
		juce::LookAndFeel_V4::drawComboBox(g, width, height, isButtonDown, buttonX, buttonY, buttonW, buttonH, box);
	}

	/// borrowed from juce::LookandFeelHelpers.h just so I could tweak the corner size of the window...
	struct LookAndFeelHelpers
	{
		static juce::TextLayout layoutTooltipText (TypefaceMetricsKind metrics, const String& text, Colour colour) noexcept
		{
			constexpr float tooltipFontSize = 13.0f;
			constexpr int maxToolTipWidth = 400;

			juce::AttributedString s;
			s.setWordWrap (juce::AttributedString::WordWrap::byChar);
			s.setJustification (juce::Justification::centred);
			s.append (text, juce::FontOptions (tooltipFontSize, juce::Font::bold).withMetricsKind (metrics), colour);

			juce::TextLayout tl;
			tl.createLayoutWithBalancedLineLengths (s, static_cast<float>(maxToolTipWidth));
			return tl;
		}
	};

	void drawTooltip (Graphics& g, const String& text, int width, int height) override
	{
		const Rectangle<int> bounds (width, height);
		constexpr auto cornerSize = 1.0f;

		g.setColour (findColour (TooltipWindow::backgroundColourId));
		g.fillRoundedRectangle (bounds.toFloat(), cornerSize);

		g.setColour (findColour (TooltipWindow::outlineColourId));
		g.drawRoundedRectangle (bounds.toFloat().reduced (0.5f, 0.5f), cornerSize, 1.0f);

		LookAndFeelHelpers::layoutTooltipText (getDefaultMetricsKind(), text, findColour (TooltipWindow::textColourId))
			.draw (g, { static_cast<float> (width), static_cast<float> (height) });
	}
};

}


