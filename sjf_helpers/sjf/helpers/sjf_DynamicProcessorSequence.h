/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */

#pragma once
#include <JuceHeader.h>

#include <sjf/helpers/sjf_ParameterFactory.h>
#include <sjf/helpers/sjf_HelperFunctions.h>
#include <sjf/helpers/sjf_OptionalCalls.h>
#include <sjf/helpers/sjf_SPSCTripleBuffer.h>
#include <sjf/helpers/sjf_ProcessorSequenceConfigs.h>

#include <sjf/helpers/sjf_AsyncCallbackInvoker.h>

namespace sjf::helpers
{
namespace dynamic_processor_sequence
{
	namespace ids
	{
		static const Identifier sequenceTreeId{"Sequence"};
		static const Identifier sequencePropertyId{"Seq"};
	}
	// Sentinel value indicating an unused/empty slot in the sequence
	static constexpr size_t InactiveSlot = std::numeric_limits<int>::max();
}

/**
 * @brief A dynamic, lock-free variadic chain container that sequences multiple execution
 *        processors into a runtime-reorderable DSP pipeline.
 *
 * Building upon compile-time variadic tuple storage, this class allows active processor
 * execution order, activation, and bypass state to be dynamically reordered at runtime.
 * Order mutations are managed via a thread-safe `juce::ValueTree` model on the control thread
 * and published to the audio thread using a lock-free triple buffer (`SPSCTripleBuffer`).
 *
 * Lifecycle functions (`prepare`, `reset`, `process`, and `setPositionInfo`) dynamically route
 * processing contexts through active processors according to the current sequence order array.
 * Processors transitioning out of the active lane are automatically flagged for state resets
 * upon reactivation to prevent audio artifacts.
 *
 * It provides a parameter reflection driver (`createParameters`) that recursively builds a
 * strict parameter tree hierarchy and integrates seamlessly with `juce::ValueTree` state listeners
 * for automated UI synchronization and host DAW state serialization.
 *
 * @tparam Processors Variadic list of class types to compose into the reorderable audio lane.
 *                    Each type must expose standard JUCE-style `prepare`, `reset`, `process`,
 *                    and `createParameters` interfaces.
 */
template <typename... Processors>
class DynamicProcessorSequence : private juce::ValueTree::Listener
{
public:
    static_assert(sizeof...(Processors) > 0,
                  "DynamicProcessorSequence must be instantiated with at least one Processor type!");

    static constexpr size_t NumProcessors = sizeof...(Processors);

	static constexpr auto InactiveSlot = dynamic_processor_sequence::InactiveSlot;

	static_assert(NumProcessors < InactiveSlot,
			  "DynamicProcessorSequence can not be instantiated with that many processors!");

    // Fixed-capacity sequence payload matching maximum available tuple elements
    using SequenceOrder = std::array<size_t, NumProcessors>;

	struct Parameters : public sjf::helpers::AudioParametersBase
	{
		std::unique_ptr<helpers::ParameterFactory> createParameters (const juce::String& factoryID, const juce::String& factoryName) override
		{
			return ParameterFactory::createDynamicProcessorSequence (factoryID, factoryName, NumProcessors);;
		}
	} parameters;

    ~DynamicProcessorSequence() override {}

    //==============================================================================
    // EXISTING PUBLIC INTERFACE (Preserved from ProcessorSequence)
    //==============================================================================

    /** Creates parameter factories for host DAW integration. */
    template <typename... Configs>
    std::unique_ptr<ParameterFactory> createParameters(const juce::String& factoryID,
                                                      const juce::String& factoryName,
                                                      Configs&&... subConfigs)
    {
	    factoryId = factoryID;

    	static_assert (sizeof...(Configs) == sizeof...(Processors),
			"The number of configuration parameters must match the number of processors!");

    	auto mainFactory = parameters.createParameters(factoryID, factoryName);

    	if (mainFactory == nullptr)
    	{
    		jassertfalse;
    		return nullptr;
    	}

    	auto configTuple = std::forward_as_tuple (std::forward<Configs> (subConfigs)...);

    	[&]<std::size_t... Is>(std::index_sequence<Is...>)
		{
			(processor_sequence::invokeCreateParameters (
				std::get<Is> (processors),
				mainFactory.get(),
				std::forward<std::tuple_element_t<Is, decltype(configTuple)>> (std::get<Is> (configTuple))
			 ), ...);
		}(std::make_index_sequence<sizeof...(Processors)>{});

	    {
		    auto i = 0ul;
	    	for (auto child : mainFactory->getSubgroups(false))
	    	{
	    		auto id = helpers::ParameterFactory::getIDWithoutParentPrefix(*child);
	    		idToTupleIndexMap[id] = i;
	    		indexToID[i] = id;
	    		i++;
	    	}
	    }

    	sjf::helpers::functions::utilities::forEach(processors, [&](auto& processor) { parameters.addChildParameters(&processor.parameters); });

    	return mainFactory;
    }

    /** Prepares all underlying processors with the given DSP spec. */
    void prepare(const juce::dsp::ProcessSpec& spec_)
    {
    	spec = spec_;
    	sjf::helpers::functions::utilities::forEach (processors, [&](auto& proc) { proc.prepare (spec); });
    	reset();
    }

    /** Resets internal state across all underlying processors. */
    void reset()
    {
    	sjf::helpers::functions::utilities::forEach (processors, [](auto& proc) { proc.reset(); });
    }

    /** Processes context through processors matching the active sequence order. */
	template <typename ProcessContext>
	void process (const ProcessContext& context)
    {
    	if constexpr(ProcessContext::usesSeparateInputAndOutputBlocks())
    	{
    		context.getOutputBlock().copyFrom(context.getInputBlock());
    		const auto contextReplacing = juce::dsp::ProcessContextReplacing<float>{context.getOutputBlock()};
    		processInternal(contextReplacing);
    	}
    	else
    	{
    		processInternal (context);
    	}
    }

	/** Accesses an individual processor by compile-time index. */
	template <size_t Index> [[nodiscard]] decltype(auto) get() noexcept       { return std::get<Index> (processors); }
	template <size_t Index> [[nodiscard]] decltype(auto) get() const noexcept { return std::get<Index> (processors); }


    /** Updates playhead info across active/inactive processors. */
	void setPositionInfo(const juce::AudioPlayHead::PositionInfo& positionInfo_)
    {
    	positionInfo = positionInfo_;
    }

    /** Returns the sum of latency samples across all processors in the sequence. */
    int getLatencySamples() const
    {
    	return latency.load();
    }

    //==============================================================================
    // NEW PUBLIC SEQUENCE MANIPULATION INTERFACE (Control Thread)
    //==============================================================================

    /** Replaces the active sequence with a completely new order payload.
     *
     *		DO NOT CALL THIS FROM THE AUDIO THREAD
     */
    void setSequence(const SequenceOrder& newOrder)
    {
    	if (newOrder == activeControlSequence)
    		return;

    	if (MessageManager::existsAndIsCurrentThread())
    	{
    		if (apvts)
    		{
    			auto stateTree = apvts->state.getOrCreateChildWithName(factoryId+dynamic_processor_sequence::ids::sequenceTreeId, nullptr);
    			stateTree.setProperty(dynamic_processor_sequence::ids::sequencePropertyId, sequenceToVar(newOrder), nullptr);
    		}
    		else
    		{
    			jassertfalse; // you need to call attachToState()
    		}
    	}
    	else if ( auto mm = MessageManager::getInstanceWithoutCreating())
    	{
    		mm->callAsync([newOrder, this, g = std::weak_ptr(guard)](){
    			if (!g.expired() && apvts)
    			{
    				auto stateTree = apvts->state.getOrCreateChildWithName(factoryId+dynamic_processor_sequence::ids::sequenceTreeId, nullptr);
					stateTree.setProperty(dynamic_processor_sequence::ids::sequencePropertyId, sequenceToVar(newOrder), nullptr);
    			}
    		});
    	}
    }

    /** Returns the active sequence payload currently stored on the control thread. */
	[[nodiscard]] SequenceOrder getCurrentSequence() const noexcept
	{
		return activeControlSequence;
	}


	void attachToState (juce::ValueTree& parentTree)
    {
    	sjf::helpers::functions::utilities::forEach (processors,[&](auto& proc){
			   sjf::optional_calls::attachToState(proc, parentTree);
		   });
    }

	void attachAPVTS(juce::AudioProcessorValueTreeState& apvts_)
    {
    	if (apvts)
    		apvts->state.removeListener(this);

    	apvts = &apvts_;

    	auto stateTree = apvts->state.getOrCreateChildWithName(factoryId+dynamic_processor_sequence::ids::sequenceTreeId, nullptr);

    	if (!stateTree.hasProperty(dynamic_processor_sequence::ids::sequencePropertyId))
    		stateTree.setProperty(dynamic_processor_sequence::ids::sequencePropertyId, sequenceToVar(activeControlSequence), nullptr);

    	apvts->state.addListener(this);

    	if (MessageManager::existsAndIsCurrentThread())
    	{
    		publishSequenceUpdate();
    	}
    	else if (auto mm = MessageManager::getInstanceWithoutCreating())
    	{
    		mm->callAsync([this, g = std::weak_ptr(guard)](){
				if (!g.expired() && apvts)
					publishSequenceUpdate();
			});
    	}

    	helpers::functions::utilities::forEach(processors, [&apvts_](auto& proc){
    		optional_calls::attachAPVTS(proc, apvts_);
    	});
    }

	void pushMidiBuffer(const juce::MidiBuffer& midiBuffer)
    {
    	helpers::functions::utilities::forEach(processors, [&midiBuffer](auto& proc){
			optional_calls::pushMidiBuffer(proc, midiBuffer);
		});
    }

	// Helper functions to convert between SequenceOrder and juce::var (Array)
	juce::var sequenceToVar (const SequenceOrder& order)
    {
    	auto ret = StringArray{};
    	for (auto i : order)
    	{
    		if (i == InactiveSlot  || ret.contains(indexToID[i]))
    			break;

    		ret.add(indexToID[i]);
    	}

    	return ret.joinIntoString("/");
    }

	SequenceOrder varToSequence (const juce::var& v)
    {
	    jassert(!(v.isUndefined() || v.isVoid()));
    	if (v.isString())
    	{
    		return [&v, this](){
    			std::array<bool, NumProcessors> alreadyAdded;
    			alreadyAdded.fill(false);
    			SequenceOrder ret{};
    			ret.fill(InactiveSlot);
    			const auto strArr = StringArray::fromTokens(v.toString(), "/", "");

    			jassert(strArr.size() <= static_cast<int>(NumProcessors));

    			for ( auto i = 0ul; i < jmin(static_cast<size_t>(strArr.size()), NumProcessors); ++i)
    			{
    				const auto& token = strArr[static_cast<int>(i)];
    				auto processor = InactiveSlot;
    				if (idToTupleIndexMap.contains (token))
    				{
    					processor = idToTupleIndexMap[token];
    				}
    				else if (token.containsOnly("0123456789"))
    				{
    					if (!(strArr[static_cast<int>(i)].getIntValue() == InactiveSlot || strArr[static_cast<int>(i)].getIntValue() < static_cast<int>(NumProcessors)))
    					{
    						jassertfalse; // if you hit this you changed the number of processors
    						continue;
    					}
    					processor = static_cast<size_t>(strArr[static_cast<int>(i)].getIntValue());
    				}
    				else
    				{
    					jassertfalse; // if you hit this you changed the number of processors
    				}
    				if (processor == InactiveSlot)
    					break;

    				if (!alreadyAdded[processor])
    				{
    					ret[i] = processor;
    					alreadyAdded[processor] = true;
    				}
    			}
    			return ret;
    		}();
    	}
    	else
    	{
    		jassertfalse;
    		return {};
    	}
    }

private:
	template <typename ProcessContext>
	void processInternal(const ProcessContext& context)
	{
		#ifndef SJF_AUDIO_TESTS
		jassert(apvts); // not asserting in tests because generic tests don't pass in apvts
		#endif


		const auto& activeSequence = sequenceBuffer.getRead();
		if (activeSequence[0]==InactiveSlot)
		{
			// nothing in sequence, just bypass

			latency.store(0);
			return;
		}

		auto latency_ = 0;
		auto processDispatch = [&, chunkSize = context.getInputBlock().getNumSamples()](auto& proc, size_t index){

			const auto pos = sjf::helpers::functions::utilities::advancePositionInfo(positionInfo, -latency_, spec); // negative, as input is delayed by the previous processors' latency

			sjf::optional_calls::setPositionInfo(proc, pos);

			// Reset if processor was inactive in the previous audio block
			if (pendingResets[index].exchange(false))
				proc.reset();

			proc.process(context);
			latency_ += sjf::optional_calls::getLatencySamples(proc);
		};

		for (auto index : activeSequence)
		{
			if (index == InactiveSlot)
				break;

			dispatchIndex(index, processDispatch);
		}

		latency.store(latency_);
	}

	//==============================================================================
	// VALUETREE LISTENER OVERRIDES
	//==============================================================================
	void valueTreePropertyChanged (juce::ValueTree& treeWhosePropertyHasChanged,
								   const juce::Identifier& propertyId) override
	{
		if (!apvts)
		{
			return;
		}
		auto stateTree = apvts->state.getOrCreateChildWithName(factoryId+dynamic_processor_sequence::ids::sequenceTreeId, nullptr);
		if ((treeWhosePropertyHasChanged == apvts->state || treeWhosePropertyHasChanged == stateTree) && propertyId == dynamic_processor_sequence::ids::sequencePropertyId)
		{
			if (MessageManager::existsAndIsCurrentThread())
				publishSequenceUpdate();
			else
				asyncUpdater.triggerUpdate();
		}
	}

	void valueTreeRedirected(ValueTree& treeWhichHasBeenChanged) override
	{
		if (!apvts)
		{
			return;
		}

		attachAPVTS(*apvts);
		auto stateTree = apvts->state.getOrCreateChildWithName(factoryId+dynamic_processor_sequence::ids::sequenceTreeId, nullptr);

		if (treeWhichHasBeenChanged == stateTree || treeWhichHasBeenChanged == apvts->state)
		{
			if (MessageManager::existsAndIsCurrentThread())
				publishSequenceUpdate();
			else
				asyncUpdater.triggerUpdate();
		}
	}

    //==============================================================================
    // INTERNAL DISPATCH AND HELPERS
    //==============================================================================

    /** Compile-time loop helper to bridge runtime uint8_t index to std::get<I>(processors). */
	template <size_t I = 0, typename Func>
	void dispatchIndex(size_t runtimeIndex, Func&& func)
	{
		if constexpr (I < NumProcessors)
		{
			if (runtimeIndex == I)
			{
				func(std::get<I>(processors), I);
				return;
			}

			dispatchIndex<I + 1>(runtimeIndex, std::forward<Func>(func));
		}
	}


    void publishSequenceUpdate()
    {
    	jassert(MessageManager::existsAndIsCurrentThread());
		if (!apvts)
		{
			return;
		}
		auto stateTree = apvts->state.getChildWithName(factoryId+dynamic_processor_sequence::ids::sequenceTreeId);

    	if (stateTree.isValid())
    	{
    		if (const auto prop = stateTree.getPropertyPointer(dynamic_processor_sequence::ids::sequencePropertyId))
    		{
    			if (prop->isUndefined() || prop->isVoid())
    				return;

    			std::array<bool, NumProcessors> needsReset;
    			needsReset.fill(true);

    			for (auto i = 0ul; i < NumProcessors; ++i)
    			{
    				if (activeControlSequence[i]==InactiveSlot)
    					break;

    				needsReset[activeControlSequence[i]] = false;
    			}

    			for (auto i = 0ul; i < NumProcessors; ++i)
    				if (needsReset[i])
						pendingResets[i].store(true);

    			activeControlSequence = varToSequence(*prop);
    			sequenceBuffer.editData([this](SequenceOrder& seq){seq = activeControlSequence;});
    		}
    		else
    		{
    			jassertfalse;
    		}
    	}
    }

    //==============================================================================
    // STORAGE & LOCK-FREE BUFFER
    //==============================================================================

    // All processors stored contiguously in memory
    std::tuple<Processors...> processors;

    // Control-thread shadow copy of the active sequence order
    SequenceOrder activeControlSequence = [&](){
	    SequenceOrder tmp{};
    	std::fill(tmp.begin(), tmp.end(), InactiveSlot);
    	return tmp;
    }();

    // Lock-free triple buffer used to safely publish sequence updates to the audio thread
    SPSCTripleBuffer<SequenceOrder> sequenceBuffer{activeControlSequence};
	std::array<std::atomic<bool>, NumProcessors> pendingResets{};

	juce::AudioProcessorValueTreeState* apvts{nullptr};

	String factoryId{};



	std::shared_ptr<int> guard = std::make_shared<int>(42);
	using Callback = std::function<void()>;
	AsyncCallbackInvoker<Callback> asyncUpdater{[this, g = std::weak_ptr(guard)](){
		if (!g.expired())
			publishSequenceUpdate();
	}};

	juce::dsp::ProcessSpec spec{};
	juce::AudioPlayHead::PositionInfo positionInfo{};
	std::atomic<int> latency{0};
	std::unordered_map<juce::String, size_t> idToTupleIndexMap;
	std::array<juce::String, sizeof...(Processors)> indexToID;
};
}
