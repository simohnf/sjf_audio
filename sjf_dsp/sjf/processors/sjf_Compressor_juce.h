/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 12/08/2026.
//

#pragma once
#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>

namespace sjf::dsp
{
	/// just a wrapper around the juce::dsp::Compressor class
	class Compressor
	{
	public:
		struct Parameters : public helpers::AudioParametersBase
		{
			FloatState  threshold, ratio, attack, release;


			std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
			{
				auto factory = helpers::ParameterFactory::create (factoryID, factoryName);
				createTrackedDecibelParameter(*factory, threshold, "Thr", "Threshold", -60.0f, 0.0f, -6.0f, 0.0f, {});
				createTrackedRatioParameter(*factory, ratio, "Rat", "Ratio", 1.0f, 30.0f, 2.0f, 1.1f);
				createTrackedTimeParameter(*factory, attack, "Att", "Attack", 0.0f, 200.0f, 100.0f, 10.0f, {});
				createTrackedTimeParameter(*factory, release, "Rel", "Release", 0.0f, 5000.0f, 10.0f, 100.0f, {});

				return factory;
			}
		} parameters;




		void prepare (const juce::dsp::ProcessSpec& spec_)
		{
			spec = spec_;
			parameters.prepare(spec);
			compressor.prepare(spec);
			reset();
		}

		void reset()
		{
			parameters.reset();
			updateCompressorParams();
			compressor.reset();
		}

		template <typename ProcessContext>
		void process (const ProcessContext& context) noexcept
		{
			if (parameters.checkForStateChange())
			{
			   processSmoothedState(context);
			}
			else
			{
				compressor.process(context);
			}
		}


		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName)
		{
			return parameters.createParameters (factoryID, factoryName);
		}

	private:
		template <typename ProcessContext>
		void processSmoothedState(const ProcessContext& context) noexcept
		{
			const auto& inputBlock = context.getInputBlock();
			auto& outputBlock      = context.getOutputBlock();
			const auto numChannels = outputBlock.getNumChannels();
			const auto numSamples  = outputBlock.getNumSamples();

			jassert (inputBlock.getNumChannels() == numChannels);
			jassert (inputBlock.getNumSamples()  == numSamples);

			for (auto i = 0ul; i < numSamples; i++)
			{
				parameters.tickSmoothers();
				updateCompressorParams();
				for (auto j = 0ul; j < numChannels; j++)
					outputBlock.getChannelPointer(j)[i] = compressor.processSample(static_cast<int>(j), inputBlock.getChannelPointer(j)[i]);
			}
		}

		void updateCompressorParams()
		{
			compressor.setRatio(parameters.ratio.currentValue);
			compressor.setAttack(parameters.attack.currentValue);
			compressor.setRelease(parameters.release.currentValue);
			compressor.setThreshold(parameters.threshold.currentValue);
		}

		juce::dsp::Compressor<float> compressor;
		juce::dsp::ProcessSpec spec{};
	};
}



//DUMMY_PLUGIN_SJF_COMPRESSOR_JUCE_H
