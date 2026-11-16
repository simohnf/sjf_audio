/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */
//
// Created by Simon Fay on 13/12/2026.
//
#include "sjf_UnitTester/sjf_GenericTests.h"
#include <sjf/synth/sjf_AnalogOscillator.h>
#include <sjf/synth/sjf_PhysicalModellingOscillator.h>
#include <sjf/synth/sjf_FMOscillator.h>
#include <sjf/synth/sjf_MultiOscillator.h>
#include <sjf/synth/sjf_SynthVoice.h>
#include <sjf/synth/sjf_Synth.h>

// NB: GenericTests are designed for effects (input -> output). The sources here ignore their input,
// and nothing triggers a note, so for the PhysicalModellingOscillator and Synth most cases only check
// that silence stays silent. The Analog and FM oscillators free-run, as does the MultiOscillator (its first
// slot defaults to On, with the Analog oscillator selected), so the comparison tests (steady state,
// block sizes, in-place) are meaningful for them. Synth tests with MIDI live in SynthTests.cpp.

namespace
{
	using MultiOsc = sjf::synth::MultiOscillator<4, sjf::synth::AnalogOscillator, sjf::synth::PhysicalModellingOscillator<>, sjf::synth::FMOscillator>;
	using Synth = sjf::synth::Synth<sjf::synth::SynthVoice<MultiOsc>>;
}

namespace sjf::tests
{
	static GenericTests<synth::AnalogOscillator> analogOscillator("Analog Oscillator");
	static GenericTests<synth::PhysicalModellingOscillator<>> physicalModellingOscillator("Physical Modelling Oscillator");
	static GenericTests<synth::FMOscillator> fmOscillator("FM Oscillator");
	static GenericTests<MultiOsc> multiOscillator("Multi Oscillator");
	static GenericTests<Synth> synthGeneric("Synth");
}
