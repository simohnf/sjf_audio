/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 22/07/2026.
//
#include <sjf/processors/sjf_Delay.h>
#include <sjf/processors/Waveshaper/sjf_Waveshaper.h>
#include "sjf_UnitTester/sjf_GenericTests.h"
#include <sjf/processors/Reverbs/sjf_KeithBarrReverb.h>
#include <sjf/processors/Reverbs/sjf_MultitapDiffuser.h>
#include <sjf/processors/Reverbs/sjf_RotateDelayDiffuser.h>
#include <sjf/processors/sjf_Filter_juce.h>
#include <sjf/processors/sjf_Compressor_juce.h>
#include <sjf/processors/sjf_Limiter_juce.h>
#include <sjf/processors/sjf_Redux.h>
#include <sjf/processors/sjf_Utility.h>
#include <sjf/processors/sjf_StereoSpread.h>
#include <sjf/processors/sjf_Tremolo.h>
#include <sjf/processors/sjf_SpectralProcessor.h>
#include <sjf/processors/sjf_Gate_juce.h>
#include <sjf/processors/sjf_Ladder_juce.h>
#include <sjf/processors/sjf_Phaser.h>
#include <sjf/processors/sjf_FrequencyShifter.h>
#include <sjf/processors/Granulation/sjf_GranularDelay.h>
#include <sjf/processors/Granulation/sjf_Stretch.h>

#include <sjf/processors/Reverbs/sjf_ReverbPlayground.h>

#include <sjf/processors/sjf_Resonator.h>

namespace
{
	using LFO = sjf::dsp::oscillators::lfo::LFO<sjf::dsp::oscillators::lfo::DefaultWaveformProvider,
												sjf::dsp::oscillators::lfo::lfo_config::TempoSync,
												sjf::dsp::oscillators::lfo::lfo_config::Invert,
												sjf::dsp::oscillators::lfo::lfo_config::PhaseOffset,
												sjf::dsp::oscillators::lfo::lfo_config::Smooth,
												sjf::dsp::oscillators::lfo::lfo_config::Depth
											   >;

	using Saturator = sjf::dsp::waveshaper::WaveshaperTypeProvider  <   sjf::dsp::waveshaper::SoftClip,
																		sjf::dsp::waveshaper::HardClip,
																		sjf::dsp::waveshaper::Overdrive,
																		sjf::dsp::waveshaper::BucketBrigade,
																		sjf::dsp::waveshaper::Tape
																	>;

	using Delay = sjf::dsp::Delay<  LFO,
									Saturator,
									// sjf::dsp::delay_config::Mono,
									sjf::dsp::delay_config::Feedback,
									sjf::dsp::delay_config::Offset,
									sjf::dsp::delay_config::TempoSync,
									sjf::dsp::delay_config::Filter,
									sjf::dsp::delay_config::Detune,
									sjf::dsp::delay_config::PingPong,
									sjf::dsp::delay_config::Link
								>;

}

namespace sjf::tests
{

	static GenericTests<Delay> delayTestMaximal("Maximal Delay");
	static GenericTests<sjf::dsp::Delay<>> delayTestMinimal("Minimal Delay");
	static GenericTests<sjf::dsp::modulation_effects::Chorus> chorus("Chorus");
	static GenericTests<sjf::dsp::modulation_effects::Flanger> flanger("Flanger");
	static GenericTests<sjf::dsp::modulation_effects::BasicPhaser> phaser("Phaser");

	static GenericTests<dsp::SimpleDelay<0, 100, 0, 50>> delay1("SimpleDelay");

	static GenericTests<sjf::dsp::SVF<>> filter{"SVF Filter"};
	static GenericTests<sjf::dsp::LadderFilter> ladder{"Ladder Filter"};
	static GenericTests<sjf::dsp::Compressor> compressor{"Compressor"};
	static GenericTests<sjf::dsp::Limiter> limiter{"Limiter"};
	static GenericTests<sjf::dsp::LiveUtility> utility{"Utility"};
	static GenericTests<sjf::dsp::Redux> redux{"Redux"};

	static GenericTests<dsp::waveshaper::FilteredWaveshaper<Saturator>> filteredSaturator("Filtered Saturator");
	static GenericTests<dsp::waveshaper::Waveshaper<Saturator>> saturator("Saturator");

	static GenericTests<dsp::keith_barr::reverb::Tank<>> rev1 ("KeithBarrReverb");
	static GenericTests<dsp::MultiTapDiffuser<>> diff1("MTDiffuser");
	static GenericTests<dsp::RotateDelayDiffuser<>> diff2("RotateDelayDiffuser");
	static GenericTests<dsp::Reverb> rev("ReverbPlayground");

	static GenericTests<dsp::StereoSpread> spread("StereoSpreader");
	static GenericTests<dsp::BasicTremolo> tremolo("Tremolo");
	static GenericTests<dsp::RingMod> ringMod("RingMod");
	static GenericTests<dsp::AmpMod> ampMod("AmpMod");
	static GenericTests<dsp::SpectralProcessor<>> spectralProcessor("SpectralProcessor");
	static GenericTests<dsp::Gate> gate("Gate");

	static GenericTests<dsp::FrequencyShifter> freqShifter("FrequencyShifter");
	static GenericTests<dsp::GranularDelay> gDelay("GranDelay");
	static GenericTests<dsp::Stretch> stretch("Stretch");

	static GenericTests<helpers::ProcessorDuplicator<dsp::Resonator<>>> resonatorGenericTests("Resonator");



}



//DUMMY_PLUGIN_TESTS_H
