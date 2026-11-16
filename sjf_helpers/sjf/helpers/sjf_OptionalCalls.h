/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */

//
// Created by Simon Fay on 15/07/2026.
//
#pragma once
#include <JuceHeader.h>

#include "sjf_SoloSet.h"
namespace sjf::optional_calls
{

/**
 * @brief Internal SFINAE implementation details for compile-time method checking.
 *
 * @warning The contents of this namespace are architectural implementation details
 *          and are **not intended for direct use by user code**. These functions
 *          rely on specific template overload priorities that are safely managed by
 *          the public API wrappers below.
 */
namespace internal
{
    /** @brief Compiles and executes the member function call if the target processor supports it. */
    template <typename T>
    auto setPositionInfo(T& processor, const juce::AudioPlayHead::PositionInfo& info, int)
    -> decltype(processor.setPositionInfo(info), void())
    {
        processor.setPositionInfo(info);
    }

    /** @brief Fallback pass-through that silences compilation errors if the target processor lacks the method. */
    template <typename T>
    void setPositionInfo(T&, const juce::AudioPlayHead::PositionInfo&, long)
    {
        // Do nothing
    }

	template <typename T>
	auto getLatencySamples(T& processor, int)
	-> decltype(processor.getLatencySamples())
    {
    	return processor.getLatencySamples();
    }

	template <typename T>
    int getLatencySamples(T&, long)
    {
        return 0;
    }

	template <typename T>
	auto attachToState(T& processor, juce::ValueTree& apvtsState, int)
	-> decltype(processor.attachToState(apvtsState), void())
    {
    	processor.attachToState(apvtsState);
    	return;
    }

	template <typename T>
    void attachToState(T&, juce::ValueTree&, long)
    {}


	template <typename T>
	auto attachAPVTS(T& processor, juce::AudioProcessorValueTreeState& apvts, int)
	-> decltype(processor.attachAPVTS(apvts), void())
    {
    	processor.attachAPVTS(apvts);
    	return;
    }

	template <typename T>
    void attachAPVTS(T&, juce::AudioProcessorValueTreeState&, long)
    {}

	template <typename T>
	auto attachToSoloSet(T& processor, helpers::SoloSet* soloSet_, int)
	-> decltype(processor.attachToSoloSet(soloSet_), void())
    {
    	processor.attachToSoloSet(soloSet_);
    	return;
    }

	template <typename T>
    void attachToSoloSet(T&, helpers::SoloSet*, long)
    {}


	template <typename T>
	auto pushMidiBuffer(T& processor, const juce::MidiBuffer& midiBuffer, int)
	-> decltype(processor.pushMidiBuffer(midiBuffer), void())
    {
    	processor.pushMidiBuffer(midiBuffer);
    	return;
    }

	template <typename T>
	auto pushMidiBuffer(T&, const juce::MidiBuffer&, long)
    {}
}

/**
 * @brief Template utility that conditionally routes host timing metadata into a target
 *        processor without causing compile errors if the method is missing.
 *
 * This wrapper acts as a compile-time safety boundary. It allows a container class
 * (like `ProcessorSequence`) to push playhead changes down its child nodes
 * even if some of those nodes are simple, static components (like filters or gain utilities)
 * that have no need for timeline positions or BPM sync.
 *
 * @note To opt-in to receiving playhead data, the child processor `T` must implement
 *       the following exact public member function signature:
 *       @code
 *       void setPositionInfo (const juce::AudioPlayHead::PositionInfo& positionInfo);
 *       @endcode
 *
 * @tparam T The type of the audio processor.
 * @param processor The active processor block instance.
 * @param info An optional layout containing the host's playhead state details.
 */
template <typename T>
auto setPositionInfo(T& processor, const juce::AudioPlayHead::PositionInfo& info)
{
    optional_calls::internal::setPositionInfo(processor, info, 0);
}



/**
 * @brief Template utility that conditionally queries whether a processor reports any latency.
 *
 * This wrapper acts as a compile-time safety boundary. It allows a container class
 * (like `ProcessorSequence`) to query all child nodes
 * even if some of those nodes are simple, static components (like filters or gain utilities)
 * that do not introduce latency.
 *
 * @note To report latency, the child processor `T` must implement
 *       the following exact public member function signature:
 *       @code
 *       int getLatencySamples ();
 *       @endcode
 *
 * @tparam T The type of the audio processor.
 * @param processor The active processor block instance.
 */
template <typename T>
auto getLatencySamples(T& processor)
{
	return optional_calls::internal::getLatencySamples(processor, 0);
}


/**
 * \brief Template utility that conditionally attaches a processor to a JUCE ValueTree state.
 *
 * This wrapper acts as a compile-time safety boundary. It allows a container class
 * (like `ProcessorSequence`) to safely propagate state tree references to all child nodes
 * without requiring every node to implement state binding or inherit from a shared base class.
 *
 * If the target processor implements `attachToState`, this function invokes it.
 * If the processor does not implement the method, the call safely falls back to a no-op at compile time.
 *
 * \note To bind to state, the child processor `T` must implement
 *       the following public member function signature:
 *       \code
 *       void attachToState (juce::ValueTree& apvtsState);
 *       \endcode
 *
 * \tparam T The type of the audio processor.
 * \param processor The active processor block instance.
 * \param apvtsState The JUCE ValueTree node to attach to.
 */
template <typename T>
void attachToState(T& processor, juce::ValueTree& apvtsState)
{
	optional_calls::internal::attachToState(processor, apvtsState, 0);
}

template <typename T>
void attachAPVTS(T& processor, juce::AudioProcessorValueTreeState& apvts)
{
	optional_calls::internal::attachAPVTS(processor, apvts, 0);
}


template<typename T>
void attachToSoloSet (T& processor, helpers::SoloSet* soloSet_)
{
	optional_calls::internal::attachToSoloSet(processor, soloSet_, 0);
}

template<typename T>
void pushMidiBuffer(T& processor, const juce::MidiBuffer& midiBuffer)
{
	optional_calls::internal::pushMidiBuffer(processor, midiBuffer, 0);
}
}