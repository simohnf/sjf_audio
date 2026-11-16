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

#include <JuceHeader.h>
#include <sjf/synth/sjf_AnalogOscillator.h>
#include <sjf/synth/sjf_FMOscillator.h>
#include <sjf/synth/sjf_PhysicalModellingOscillator.h>
#include <sjf/synth/sjf_MultiOscillator.h>
#include <sjf/synth/sjf_SynthVoice.h>
#include <sjf/synth/sjf_Synth.h>

namespace sjf::tests
{
using MultiOsc = synth::MultiOscillator<4, synth::AnalogOscillator, synth::PhysicalModellingOscillator<>, synth::FMOscillator>;
using TestSynth = synth::Synth<synth::SynthVoice<MultiOsc>>;

// =============================================================================
// Synth-specific tests (generic tests are in Tests.cpp)
// =============================================================================
class SynthTests : public juce::UnitTest
{
public:
	SynthTests()
		: juce::UnitTest("Synth Specific", "sjf_audio Unit Tests") {}

	void runTest() override
	{
		testCase("Block size invariance with MIDI", [&](){
			for (const auto& config : getConfigs())
			{
				for (const auto sampleRate : { 44100.0, 96000.0 })
				{
					const auto totalSamples = static_cast<int>(sampleRate * 1.5);
					const auto midi = createMidiScript(sampleRate);

					const auto reference = render(config, sampleRate, midi, totalSamples, { 512 });
					const auto variable  = render(config, sampleRate, midi, totalSamples, { 7, 3, 1, 11, 17, 23, 5, 31, 256, 509 });

					const auto context = config.name + " @ " + juce::String(sampleRate) + " Hz";
					expect(isFiniteAndBounded(reference.output) && isFiniteAndBounded(variable.output), "Output is not finite or exceeds +/-" + juce::String(maxSafeLevel) + ": " + context);
					expect(rmsDb(reference.output) > -60.0f, "Output is silent, test would be vacuous: " + context);

					auto difference = juce::AudioBuffer<float>(reference.output);
					for (auto c = 0; c < difference.getNumChannels(); ++c)
						difference.addFrom(c, 0, variable.output, c, 0, totalSamples, -1.0f);

					const auto diffDb = rmsDb(difference);
					expect(diffDb < -80.0f, "Output depends on block size (difference RMS " + juce::String(diffDb, 1) + " dB, first at "
										 + juce::String(firstDifference(difference) / sampleRate, 4) + " s): " + context);
				}
			}
		});

		testCase("Release decays to silence", [&](){
			for (const auto& config : getConfigs())
			{
				for (const auto releaseMs : { 5.0f, 100.0f, 1000.0f })
				{
					constexpr auto sampleRate = 48000.0;
					const auto notesOffAt = static_cast<int>(sampleRate * 0.3);
					const auto tailSamples = static_cast<int>(sampleRate * (releaseMs * 0.001 + 0.2));
					const auto totalSamples = notesOffAt + tailSamples;

					juce::MidiBuffer midi;
					for (const auto note : { 48, 55, 60, 64 })
					{
						midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
						midi.addEvent(juce::MidiMessage::noteOff(1, note), notesOffAt);
					}

					auto settings = config;
					settings.values.push_back({ "EnvRel", releaseMs });
					const auto result = render(settings, sampleRate, midi, totalSamples, { 64, 13, 512 });

					const auto context = config.name + ", release " + juce::String(releaseMs) + " ms";
					expect(isFiniteAndBounded(result.output), "Output is not finite or exceeds +/-" + juce::String(maxSafeLevel) + ": " + context);
					expect(rmsDb(result.output, 0, notesOffAt) > -60.0f, "Output is silent while notes are held: " + context);
					expectEquals(result.activeVoicesAtEnd, 0, "Voices still active after release: " + context);

					const auto lastSamples = static_cast<int>(sampleRate * 0.05);
					expect(isExactlySilent(result.output, totalSamples - lastSamples, lastSamples), "Output not exactly silent after release: " + context);
					expect(!containsSubnormals(result.output), "Output contains subnormal floats: " + context);
				}
			}
		});

		testCase("No stuck notes with random MIDI", [&](){
			for (const auto& config : getConfigs())
			{
				for (const auto seed : { 1, 2, 3 })
				{
					constexpr auto sampleRate = 48000.0;
					const auto fuzzSamples = static_cast<int>(sampleRate * 3.0);
					const auto totalSamples = fuzzSamples + static_cast<int>(sampleRate * 0.5); // default release is 100 ms

					const auto midi = createRandomMidi(seed, fuzzSamples);
					const auto result = render(config, sampleRate, midi, totalSamples, { 7, 64, 1, 300, 32, 512 });

					const auto context = config.name + ", seed " + juce::String(seed);
					expect(isFiniteAndBounded(result.output), "Output is not finite or exceeds +/-" + juce::String(maxSafeLevel) + ": " + context);
					expect(rmsDb(result.output, 0, fuzzSamples) > -60.0f, "Output is silent during fuzzing: " + context);
					expectEquals(result.activeVoicesAtEnd, 0, "Voices still active after all notes released: " + context);

					const auto lastSamples = static_cast<int>(sampleRate * 0.05);
					expect(isExactlySilent(result.output, totalSamples - lastSamples, lastSamples), "Output not exactly silent after all notes released: " + context);
				}
			}
		});
	}

private:
	//==============================================================================
	struct Config
	{
		juce::String name;
		std::vector<std::pair<juce::String, float>> values; // parameter ID suffix (after the master voice prefix), plain value
	};

	static std::vector<Config> getConfigs()
	{
		return {
			{ "Analog saw x3 copies", { { "OscOsc0On", 1.0f }, { "OscOsc0AnWave", 3.0f }, { "OscOsc0NCopies", 3.0f } } },
			{ "Analog saw, detuned", { { "OscOsc0On", 1.0f }, { "OscOsc0AnWave", 3.0f },
									   { "OscOsc0Octave", -1.0f }, { "OscOsc0Semitone", 7.0f }, { "OscOsc0Fine", 13.0f } } },
			{ "Physical model + analog noise", { { "OscOsc0On", 1.0f }, { "OscOsc0Type", 1.0f },
												 { "OscOsc1On", 1.0f }, { "OscOsc1AnWave", 4.0f } } },
			{ "Physical model (continuous impulse)", { { "OscOsc0On", 1.0f }, { "OscOsc0Type", 1.0f }, { "OscOsc0PhImpLength", 10000.0f } } },
			{ "FM phase, series, both modulators", { { "OscOsc0On", 1.0f }, { "OscOsc0Type", 2.0f }, { "OscOsc0FMRoute", 1.0f },
													{ "OscOsc0FMM2On", 1.0f }, { "OscOsc0FMM2Ratio", 4.0f }, { "OscOsc0FMM1Index", 5.0f },
													{ "OscOsc0FMM1EnvDec", 300.0f }, { "OscOsc0FMM1EnvSus", 50.0f } } },
			{ "FM frequency, parallel, x2 copies", { { "OscOsc0On", 1.0f }, { "OscOsc0Type", 2.0f }, { "OscOsc0FMType", 1.0f },
													{ "OscOsc0FMM2On", 1.0f }, { "OscOsc0FMM2Fine", 41.0f }, { "OscOsc0NCopies", 2.0f },
													{ "OscOsc0FMM2EnvSus", 100.0f } } },
		};
	}

	struct RenderResult
	{
		juce::AudioBuffer<float> output;
		int activeVoicesAtEnd = -1;
	};

	/** Builds a fresh synth (random generators are fixed-seeded in test builds), applies the config, and renders the MIDI
		using the given block sizes in rotation. */
	RenderResult render(const Config& config, const double sampleRate, const juce::MidiBuffer& midi,
						const int totalSamples, const std::vector<int>& blockSizes)
	{
		auto synth = std::make_unique<TestSynth>(); // random generators are fixed-seeded in test builds (SJF_AUDIO_TESTS)
		auto factory = synth->createParameters("Test", "Test");
		auto& params = factory->getAudioProcessorParameterGroup();

		for (const auto& [suffix, value] : config.values)
		{
			auto* param = findMasterParameter(*params, suffix);
			expect(param != nullptr, "Parameter not found: " + suffix);
			if (param != nullptr)
				param->setValueNotifyingHost(param->convertTo0to1(value));
		}

		const auto maxBlockSize = *std::max_element(blockSizes.begin(), blockSizes.end());
		synth->prepare({ sampleRate, static_cast<juce::uint32>(maxBlockSize), 2 });

		RenderResult result;
		result.output.setSize(2, totalSamples);
		result.output.clear();

		juce::MidiBuffer blockMidi;
		auto blockIndex = 0ul;
		for (auto start = 0; start < totalSamples;)
		{
			const auto numSamples = juce::jmin(blockSizes[blockIndex++ % blockSizes.size()], totalSamples - start);

			blockMidi.clear();
			for (const auto metadata : midi)
				if (metadata.samplePosition >= start && metadata.samplePosition < start + numSamples)
					blockMidi.addEvent(metadata.getMessage(), metadata.samplePosition - start);

			auto block = juce::dsp::AudioBlock<float>(result.output).getSubBlock(static_cast<size_t>(start), static_cast<size_t>(numSamples));
			juce::dsp::ProcessContextReplacing<float> context(block);
			synth->pushMidiBuffer(blockMidi);
			synth->process(context);

			start += numSamples;
		}

		result.activeVoicesAtEnd = synth->getNumActiveVoices();
		return result;
	}

	static juce::RangedAudioParameter* findMasterParameter(const juce::AudioProcessorParameterGroup& group, const juce::String& suffix)
	{
		// voices 1..15 follow the master voice's ("TestV...") parameters
		for (auto* p : group.getParameters(true))
			if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p))
				if (ranged->paramID == "TestV" + suffix)
					return ranged;
		return nullptr;
	}

	//==============================================================================
	/** Overlapping notes, a chord, a re-triggered note and a mid-block note-off, at fixed times in seconds.
		Every note-on comes before any voice has fully finished (default release is 100 ms): a voice that has finished
		keeps rendering to the end of its block, so a note reusing it would start from a block-size-dependent (free-running)
		oscillator phase. That is intended behaviour, not a timing bug, so the script avoids it.
		Events at different times are at least 1 ms apart: juce::MPESynthesiserBase doesn't split a block for an event
		less than 32 samples (minimumSubBlockSize) after the previous split, it handles it early instead, so closer
		events land at block-size-dependent times. Events at the same sample are fine. */
	static juce::MidiBuffer createMidiScript(const double sampleRate)
	{
		auto at = [sampleRate](double seconds){ return static_cast<int>(seconds * sampleRate); };
		juce::MidiBuffer midi;
		midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), at(0.0021));
		midi.addEvent(juce::MidiMessage::noteOn(1, 67, 0.6f), at(0.1003));
		midi.addEvent(juce::MidiMessage::noteOff(1, 60), at(0.3007)); // finishes ~0.4007
		midi.addEvent(juce::MidiMessage::noteOff(1, 67), at(0.3505));
		midi.addEvent(juce::MidiMessage::noteOn(1, 67, 0.9f), at(0.3803)); // re-trigger while still releasing
		midi.addEvent(juce::MidiMessage::noteOn(1, 48, 1.0f), at(0.3901));
		midi.addEvent(juce::MidiMessage::noteOn(1, 52, 0.7f), at(0.3901));
		midi.addEvent(juce::MidiMessage::noteOn(1, 55, 0.5f), at(0.3912)); // last note-on: before any voice has finished
		midi.addEvent(juce::MidiMessage::noteOff(1, 48), at(0.9001));
		midi.addEvent(juce::MidiMessage::noteOff(1, 52), at(0.9011));
		midi.addEvent(juce::MidiMessage::noteOff(1, 55), at(0.9021));
		midi.addEvent(juce::MidiMessage::noteOff(1, 67), at(1.1017));
		return midi;
	}

	/** Random note-ons/offs over all 16 channels, up to 24 held notes (so voices get stolen), stray note-offs,
		and duplicate note-ons. Every note-on gets a matching note-off by the end. */
	static juce::MidiBuffer createRandomMidi(const int seed, const int numSamples)
	{
		juce::Random rng(seed);
		juce::MidiBuffer midi;
		std::vector<std::pair<int, int>> held; // channel, note (duplicates allowed)

		constexpr auto numEvents = 400;
		for (auto i = 0; i < numEvents; ++i)
		{
			const auto position = static_cast<int>(static_cast<juce::int64>(numSamples - 1) * i / numEvents) + rng.nextInt(50);
			const auto choice = rng.nextInt(10);

			if (choice < 5 && held.size() < 24)
			{
				const auto channel = 1 + rng.nextInt(16);
				const auto note = 24 + rng.nextInt(85);
				midi.addEvent(juce::MidiMessage::noteOn(channel, note, 0.1f + 0.9f * rng.nextFloat()), position);
				held.emplace_back(channel, note);

				if (rng.nextInt(10) == 0) // duplicate note-on
				{
					midi.addEvent(juce::MidiMessage::noteOn(channel, note, 0.5f), position + 1);
					held.emplace_back(channel, note);
				}
			}
			else if (choice < 9 && !held.empty())
			{
				const auto index = static_cast<size_t>(rng.nextInt(static_cast<int>(held.size())));
				midi.addEvent(juce::MidiMessage::noteOff(held[index].first, held[index].second), position);
				held.erase(held.begin() + static_cast<long>(index));
			}
			else
			{
				midi.addEvent(juce::MidiMessage::noteOff(1 + rng.nextInt(16), rng.nextInt(128)), position); // stray note-off
			}
		}

		for (const auto& [channel, note] : held)
			midi.addEvent(juce::MidiMessage::noteOff(channel, note), numSamples - 1);

		return midi;
	}

	//==============================================================================
	static float rmsDb(const juce::AudioBuffer<float>& buffer, int start = 0, int numSamples = -1)
	{
		if (numSamples < 0)
			numSamples = buffer.getNumSamples() - start;

		auto sumSquares = 0.0;
		for (auto c = 0; c < buffer.getNumChannels(); ++c)
		{
			const auto* data = buffer.getReadPointer(c, start);
			for (auto i = 0; i < numSamples; ++i)
				sumSquares += static_cast<double>(data[i]) * data[i];
		}

		const auto rms = std::sqrt(sumSquares / juce::jmax(1, numSamples * buffer.getNumChannels()));
		return juce::Decibels::gainToDecibels(static_cast<float>(rms), -160.0f);
	}

	static int firstDifference(const juce::AudioBuffer<float>& difference)
	{
		auto first = difference.getNumSamples();
		for (auto c = 0; c < difference.getNumChannels(); ++c)
		{
			const auto* data = difference.getReadPointer(c);
			for (auto i = 0; i < first; ++i)
				if (data[i] != 0.0f)
				{
					first = i;
					break;
				}
		}
		return first;
	}

	static constexpr auto maxSafeLevel = 16.0f; // generous: 16 voices summed, but anything beyond this is a blow-up

	static bool isFiniteAndBounded(const juce::AudioBuffer<float>& buffer)
	{
		for (auto c = 0; c < buffer.getNumChannels(); ++c)
		{
			const auto* data = buffer.getReadPointer(c);
			for (auto i = 0; i < buffer.getNumSamples(); ++i)
				if (!std::isfinite(data[i]) || std::abs(data[i]) > maxSafeLevel)
					return false;
		}
		return true;
	}

	static bool isExactlySilent(const juce::AudioBuffer<float>& buffer, const int start, const int numSamples)
	{
		for (auto c = 0; c < buffer.getNumChannels(); ++c)
		{
			const auto* data = buffer.getReadPointer(c, start);
			for (auto i = 0; i < numSamples; ++i)
				if (data[i] != 0.0f)
					return false;
		}
		return true;
	}

	static bool containsSubnormals(const juce::AudioBuffer<float>& buffer)
	{
		for (auto c = 0; c < buffer.getNumChannels(); ++c)
		{
			const auto* data = buffer.getReadPointer(c);
			for (auto i = 0; i < buffer.getNumSamples(); ++i)
				if (std::fpclassify(data[i]) == FP_SUBNORMAL)
					return true;
		}
		return false;
	}
};

static SynthTests synthSpecificTests;

} // namespace sjf::tests
