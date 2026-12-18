/*
███████╗     ██╗███████╗    █████╗ ██╗   ██╗██████╗ ██╗ ██████╗
██╔════╝     ██║██╔════╝   ██╔══██╗██║   ██║██╔══██╗██║██╔═══██╗
███████╗     ██║█████╗     ███████║██║   ██║██║  ██║██║██║   ██║
╚════██║██   ██║██╔══╝     ██╔══██║██║   ██║██║  ██║██║██║   ██║
███████║╚█████╔╝██║███████╗██║  ██║╚██████╔╝██████╔╝██║╚██████╔╝
╚══════╝ ╚════╝ ╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝ ╚═════╝ ╚═╝ ╚═════╝
 */

//
// Created by Simon Fay on 10/07/2026.
//

#pragma once

#include <JuceHeader.h>
#include <sjf/helpers/sjf_ParameterFactory.h>
#include <sjf/helpers/sjf_StateIds.h>
#include <sjf/helpers/sjf_SharedStrings.h>
namespace sjf::helpers
{
	namespace preset_manager::strings
    {
    	const static juce::String savePreset = "Save Preset";
    }

class PresetManager
{
    public:

    	struct APVTSProvider
    	{
    		APVTSProvider(juce::AudioProcessorValueTreeState& apvts_) : apvts(apvts_) {}
    		juce::AudioProcessorValueTreeState& getAPVTS() const { return apvts;}
    	private:
    		juce::AudioProcessorValueTreeState& apvts;
    	};

    	
    	using AfterSaveCallback = std::function<void(juce::ValueTree)>;
    	using AfterLoadCallback = std::function<void(juce::ValueTree)>;

    	static juce::String getDefaultExtension()
    	{
    		const static auto defaultExtension =  juce::String{".sjf"};
    		return defaultExtension;
    	}

        static juce::File getProjectWriteableRoot()
        {
            const static auto userMusicDir = juce::File::getSpecialLocation(juce::File::SpecialLocationType::userMusicDirectory);
            const static auto projectDir = userMusicDir.getChildFile("sjf").getChildFile(plugin::strings::name);
            ignoreUnused(projectDir.createDirectory());
            return projectDir;
        }

        static juce::ValueTree toValueTree(const juce::MemoryBlock& mb)
        {
            juce::MemoryInputStream stream (mb, false);
            return juce::ValueTree::readFromStream (stream);
        }

        static juce::ValueTree toValueTree(const void* data, const int sizeInBytes)
        {
            return toValueTree(juce::MemoryBlock(data, static_cast<size_t>(sizeInBytes)));
        }

        static juce::MemoryBlock toMemoryBlock(const juce::ValueTree& vt)
        {
            auto mb = juce::MemoryBlock();
            juce::MemoryOutputStream stream (mb, false);
            vt.writeToStream (stream);
            return mb;
        }



        static void savePreset(const juce::AudioProcessorParameterGroup& group, const juce::String& presetName, const juce::String& extension,const AfterSaveCallback& afterSave)
        {
            jassert(extension.startsWith ("."));

            const auto folderName = getGroupNameWithNoSpaces(group);
            auto targetDir = getProjectWriteableRoot().getChildFile(folderName);

            if (targetDir.createDirectory())
            {
                auto preset = saveToVT(group, true);

                // stored with the same separator on every platform, as the name is also used to find the file
                const auto name = presetName.replaceCharacter('\\', '/');
                preset.setProperty(preset_manager::ids::presetNameId, name, nullptr);

            	if (afterSave)
            		afterSave(preset);

                auto presetFile = targetDir.getChildFile(name + extension);
                if (presetFile.getParentDirectory().createDirectory()) // the name may include folders, e.g. "Bass/HardBass"
                    saveToFile(preset, presetFile);
                else
                    jassertfalse;
            }
            else
            {
                jassertfalse;
            }
        }

        static void loadPreset(const juce::AudioProcessorParameterGroup& group, const juce::String& presetName, const juce::String& extension, const AfterLoadCallback& afterLoad)
        {
            jassert(extension.startsWith ("."));

            const auto folderName = getGroupNameWithNoSpaces(group);
            auto presetFile = getProjectWriteableRoot().getChildFile(folderName).getChildFile(presetName + extension);

            if (presetFile.existsAsFile())
            {
                auto vt = loadFromFile(presetFile);
                if (vt.isValid())
                {
	                loadFromVT(group, vt, true);
                	if (afterLoad)
						afterLoad(vt);
                }
            }
            else
            {
                jassertfalse;
            }
        }
        
        
        static juce::PopupMenu getPresetPopupMenu(const juce::AudioProcessorParameterGroup& group, const juce::String& extension = getDefaultExtension(), juce::Component::SafePointer<juce::ComboBox> parent = nullptr, const AfterSaveCallback& afterSave = {}, const AfterLoadCallback& afterLoad = {}, const juce::String& currentName = {})
        {
            juce::PopupMenu m;

            auto itemId = populatePresetPopupMenu(1, m, group, getProjectWriteableRoot().getChildFile(getGroupNameWithNoSpaces(group)), {}, extension, afterLoad, currentName);
            m.addSeparator();
            auto save = juce::PopupMenu::Item();
            save.itemID = itemId;
            save.text = preset_manager::strings::savePreset;
            save.isEnabled = true;
            save.isTicked = false;
    		auto txt = parent ? parent->getText() : "";
            save.action = [&, ext = extension, parent, as = afterSave, txt]()
            {
            	if (parent)
            		parent->setText(txt);

                auto* alert = new juce::AlertWindow (preset_manager::strings::savePreset, "Please enter a name for your preset:", juce::MessageBoxIconType::NoIcon);

                alert->addTextEditor ("presetName", "My Preset", "Preset Name:");
                alert->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
                alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

                alert->enterModalState (true, juce::ModalCallbackFunction::create (
                    [alert, &group, e = ext, parent, as] (int result)
                    {
                        if (result == 1) // User clicked Save
                        {
                            auto presetName = alert->getTextEditorContents ("presetName");
                            PresetManager::savePreset(group, presetName, e, as);
                        }
                        delete alert;
                    }));
            };
            m.addItem(save);

            itemId ++;
            return m;
        }

    	static juce::ValueTree saveToVT(const juce::AudioProcessorParameterGroup& group, bool recursive = true)
        {
            const auto id = getGroupIDWithNoSpaces(group);
            auto vt = juce::ValueTree{id};

            for (const auto& param : group.getParameters(false))
            {
                if (const auto rangedParam = dynamic_cast<juce::RangedAudioParameter*>(param))
                {
                    auto paramVT = juce::ValueTree{ ParameterFactory::getIDWithoutParentPrefix(*rangedParam, group) };
                    paramVT.setProperty(preset_manager::ids::value, rangedParam->convertFrom0to1(rangedParam->getValue()), nullptr);
                    vt.addChild(paramVT, -1, nullptr);
                }
            }

            if (recursive)
            {
                for (const auto* child : group.getSubgroups(false))
                {
                    if (child != nullptr)
                        vt.addChild(saveToVT(*child, true), -1, nullptr);
                }
            }

            return vt;
        }

        static void loadFromVT(const juce::AudioProcessorParameterGroup& group, const juce::ValueTree& vt, bool recursive = true)
        {
            for (auto* node : group)
            {
                if (auto* parameter = node->getParameter())
                {
                    if (const auto ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
                        if (auto pVT = vt.getChildWithName(ParameterFactory::getIDWithoutParentPrefix(*ranged, group)); pVT.isValid())
                            if (pVT.hasProperty(preset_manager::ids::value))
	                            ranged->setValueNotifyingHost(ranged->convertTo0to1(pVT.getProperty(preset_manager::ids::value)));
                }
                else if (recursive)
                {
                    if (const auto childGroup = node->getGroup())
                        if (auto childVT = vt.getChildWithName(getGroupIDWithNoSpaces(*childGroup)); childVT.isValid())
                            loadFromVT(*childGroup, childVT, true);
                }
            }
        }

		// Helper to guarantee savePreset and loadPreset resolve the directory identically
        static juce::String getGroupNameWithNoSpaces(const juce::AudioProcessorParameterGroup& group)
        {
            auto id = ParameterFactory::getNameWithoutParentPrefix(group).replace(" ", "");
            if (id.isEmpty())
                id = plugin::strings::nameNoSpaces;
            return id;
        }

    	static juce::String getGroupIDWithNoSpaces(const juce::AudioProcessorParameterGroup& group)
        {
        	auto id = ParameterFactory::getIDWithoutParentPrefix(group).replace(" ", "");
        	if (id.isEmpty())
        		id = plugin::strings::nameNoSpaces;
        	return id;
        }


		static void initAPVTS(juce::ValueTree apvtsState, const juce::AudioProcessorParameterGroup& group, const sjf::helpers::ParameterFactory::GroupMetadata* groupMetaData)
    	{
    		if (!apvtsState.isValid())
    			return;
			removeUnknownStateTrees(apvtsState, groupMetaData);

    		struct FindTopLevelGroup
    		{
    			static const juce::AudioProcessorParameterGroup* find(const juce::AudioProcessorParameterGroup& grp, const juce::String& id)
    			{
    				if (grp.getID() == id)
    				{
    					return &grp;
    				}
    				for (const auto & child : grp.getSubgroups(false))
    				{
    					if (const auto child_ = find(*child, id))
    						return child_;
    				}
    				return nullptr;

    			}
    		};

    		if (groupMetaData)
    		{
    			if (auto grp_ = FindTopLevelGroup::find(group, groupMetaData->groupID))
    			{
    				if (grp_ != &group && !apvtsState.hasProperty(preset_manager::ids::presetNameId))
    					apvtsState.setProperty(preset_manager::ids::presetNameId, "", nullptr);
    				initAPVTSInternal(apvtsState, *grp_);
    				return;
    			}
    		}

    		initAPVTSInternal(apvtsState, group);
    	}


		/** Loads the preset from file, see the overload below. */
		static bool presetChanged(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group, const juce::String& presetName, const juce::String& extension = getDefaultExtension())
		{
			jassert(extension.startsWith ("."));

			const auto presetFile = getPresetFile(group, presetName, extension);

			if (presetFile.existsAsFile())
				return presetChanged(apvts, group, loadFromFile(presetFile));

			jassertfalse;
			return false;
		}

		/** Whether the current state differs from the preset. Returns false if the preset isn't valid. */
		static bool presetChanged(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group, const juce::ValueTree& preset)
		{
			return !findDifferences(apvts, group, preset, true).empty();
		}

		/** Something which the preset and the current state don't agree on. A value is void if that side doesn't have it. */
		struct PresetDifference
		{
			juce::String path;         ///< the ID of the parameter or group
			juce::Identifier property; ///< null if the difference is the parameter or group itself
			juce::var presetValue, stateValue;
		};

		/** Everything which makes presetChanged() return true. Meant for debugging. */
		static std::vector<PresetDifference> getPresetDifferences(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group, const juce::ValueTree& preset)
		{
			return findDifferences(apvts, group, preset, false);
		}

		/** Loads the preset from file, see the overload above. */
		static std::vector<PresetDifference> getPresetDifferences(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group, const juce::String& presetName, const juce::String& extension = getDefaultExtension())
		{
			return getPresetDifferences(apvts, group, loadFromFile(getPresetFile(group, presetName, extension)));
		}

		/** The differences from getPresetDifferences(), one per line. */
		static juce::String describeDifferences(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group, const juce::ValueTree& preset)
		{
			const auto describe = [](const juce::var& v){ return v.isVoid() ? juce::String{"<none>"} : v.toString(); };

			juce::String ret;
			for (const auto& d : getPresetDifferences(apvts, group, preset))
			{
				ret << d.path;
				if (d.property.isValid())
					ret << "." << d.property.toString();
				ret << ": preset = " << describe(d.presetValue) << ", state = " << describe(d.stateValue) << juce::newLine;
			}
			return ret;
		}

		/** Loads the preset from file, see the overload above. */
		static juce::String describeDifferences(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group, const juce::String& presetName, const juce::String& extension = getDefaultExtension())
		{
			return describeDifferences(apvts, group, loadFromFile(getPresetFile(group, presetName, extension)));
		}

    private:
		static juce::File getPresetFile(const juce::AudioProcessorParameterGroup& group, const juce::String& presetName, const juce::String& extension)
		{
			return getProjectWriteableRoot().getChildFile(getGroupNameWithNoSpaces(group)).getChildFile(presetName + extension);
		}

		struct Comparison
		{
			const juce::AudioProcessorValueTreeState& apvts;
			const bool returnOnFirstDifference;
			std::vector<PresetDifference> differences{};
			juce::StringArray matched{}; ///< everything found on both sides, whether or not the values agree

			[[nodiscard]] bool done() const { return returnOnFirstDifference && !differences.empty(); }
		};

		static std::vector<PresetDifference> findDifferences(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group, const juce::ValueTree& preset, const bool returnOnFirstDifference)
		{
			jassert(juce::MessageManager::existsAndIsLockedByCurrentThread());

			if (!preset.isValid())
			{
				jassertfalse;
				return {};
			}

			Comparison comparison{apvts, returnOnFirstDifference};

			// 1. walk the preset: finds different values, and things which only the preset has
			const auto parentID = group.getParent() != nullptr ? group.getParent()->getID() : juce::String{};
			comparePresetTree(comparison, preset, parentID, true);
			if (comparison.done())
				return comparison.differences;

			// 2. does the state have anything which the preset didn't?
			const auto stateItems = getStateItems(apvts, group);
			if (comparison.matched.size() == static_cast<int>(stateItems.size()))
				return comparison.differences;

			// 3. only now work out what those things are
			if (!returnOnFirstDifference)
			{
				for (const auto& item : stateItems)
				{
					if (!comparison.matched.contains(getKey(item.path, item.property)))
						comparison.differences.push_back(item);
				}
			}

			if (comparison.differences.empty()) // the counts differ, so there must be a difference
				comparison.differences.push_back({group.getID(), {}, {}, {}});

			return comparison.differences;
		}

		static juce::String getKey(const juce::String& path, const juce::Identifier& property)
		{
			return property.isValid() ? path + "." + property.toString() : path;
		}

		static void comparePresetTree(Comparison& comparison, const juce::ValueTree& vt, const juce::String& parentId, const bool isTopLevel)
		{
			const auto groupId = (parentId == plugin::strings::nameNoSpaces ? "" : parentId) + vt.getType().toString();

			if (vt.hasProperty(preset_manager::ids::value))
			{
				const auto presetValue = vt.getProperty(preset_manager::ids::value);
				if (const auto param = comparison.apvts.getParameter(groupId))
				{
					comparison.matched.add(getKey(groupId, {}));
					const auto value = param->convertFrom0to1(param->getValue());
					if (!juce::approximatelyEqual(value, static_cast<float>(presetValue)))
						comparison.differences.push_back({groupId, {}, presetValue, value});
				}
				else
				{
					comparison.differences.push_back({groupId, {}, presetValue, {}});
				}
			}
			else
			{
				const auto stateTree = comparison.apvts.state.getChildWithName(groupId);

				// the top level tree of a whole plugin preset has no matching state tree
				if (!isTopLevel && !stateTree.isValid())
					comparison.differences.push_back({groupId, {}, "group", {}});

				for (auto i = 0; i < vt.getNumProperties() && stateTree.isValid() && !comparison.done(); ++i)
				{
					const auto name = vt.getPropertyName(i);
					if (const auto current = stateTree.getPropertyPointer(name))
					{
						comparison.matched.add(getKey(groupId, name));
						if (*current != vt.getProperty(name))
							comparison.differences.push_back({groupId, name, vt.getProperty(name), *current});
					}
					else
					{
						comparison.differences.push_back({groupId, name, vt.getProperty(name), {}});
					}
				}
			}

			for (auto i = 0; i < vt.getNumChildren() && !comparison.done(); ++i)
				comparePresetTree(comparison, vt.getChild(i), groupId, false);
		}

		/** Everything in the current state which a preset for this group should contain. */
		static std::vector<PresetDifference> getStateItems(const juce::AudioProcessorValueTreeState& apvts, const juce::AudioProcessorParameterGroup& group)
		{
			std::vector<PresetDifference> items;

			for (auto* parameter : group.getParameters(true))
			{
				if (const auto ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
					items.push_back({ranged->getParameterID(), {}, {}, ranged->convertFrom0to1(ranged->getValue())});
			}

			// matched by exact name, as a prefix of a group's ID can also be another group, e.g. B1 and B10
			juce::StringArray types;
			addStateTypes(group.getID(), true, types); // a parameter group doesn't say whether it is a sequence
			for (const auto* child : group.getSubgroups(true))
				addStateTypes(child->getID(), true, types);
			const auto isWholePlugin = group.getParent() == nullptr; // which should contain every state tree

			for (const auto& child : apvts.state)
			{
				const auto type = child.getType().toString();
				if (child.getType() != preset_manager::ids::param && (isWholePlugin || types.contains(type)))
					addStateProperties(items, child, type);
			}

			return items;
		}

		static void addStateProperties(std::vector<PresetDifference>& items, const juce::ValueTree& vt, const juce::String& path)
		{
			for (auto i = 0; i < vt.getNumProperties(); ++i)
				items.push_back({path, vt.getPropertyName(i), {}, vt.getProperty(vt.getPropertyName(i))});

			for (const auto& child : vt)
				addStateProperties(items, child, path + "/" + child.getType().toString());
		}

		/** Removes the children of a saved state which the current layout doesn't use, e.g. those left over from an older
		 *  version of the plugin. They can't be saved in a preset, so presetChanged() would always report a change.
		 *  Does nothing without metadata. Any new type of state tree needs adding to collectStateTypes(). */
		static void removeUnknownStateTrees(juce::ValueTree state, const ParameterFactory::GroupMetadata* metadata)
		{
			if (!metadata)
				return;

			juce::StringArray types{preset_manager::ids::param.toString()};
			collectStateTypes(*metadata, types);

			for (auto i = state.getNumChildren(); --i >= 0;)
			{
				if (!types.contains(state.getChild(i).getType().toString()))
					state.removeChild(i, nullptr);
			}
		}

		/** The names of the state trees which a group may have. */
		static void addStateTypes(const juce::String& groupID, const bool isSequence, juce::StringArray& types)
		{
			types.add(groupID);

			if (isSequence)
				types.add(groupID + dynamic_processor_sequence::ids::sequenceTreeId.toString());

			// nothing says which group has the modulation system, so allow this for any of them
			types.add(groupID + sjf::dsp::modulation::ids::modulationConnectionsID.toString());
		}

		static void collectStateTypes(const ParameterFactory::GroupMetadata& node, juce::StringArray& types)
		{
			addStateTypes(node.groupID, node.isDynamicProcessorSequenceGroup(), types);

			for (const auto& child : node.children)
				collectStateTypes(child, types);
		}

		static void initAPVTSInternal(juce::ValueTree apvtsState, const juce::AudioProcessorParameterGroup& group)
		{
			auto vt_ = apvtsState.getOrCreateChildWithName(group.getID(), nullptr);
			if (!vt_.hasProperty(preset_manager::ids::presetNameId))
				vt_.setProperty(preset_manager::ids::presetNameId, "", nullptr);
			for (auto child : group.getSubgroups(false))
				initAPVTSInternal(apvtsState, *child);
		}


        static void saveToFile(const juce::ValueTree& vt, const juce::File& targetFile)
        {
            auto mb = toMemoryBlock(vt);
            targetFile.replaceWithData(mb.getData(), mb.getSize());
        }

        static juce::ValueTree loadFromFile(const juce::File& fileToLoad)
        {
            if (fileToLoad.existsAsFile())
            {
                juce::MemoryBlock mb;
                if (fileToLoad.loadFileAsData(mb))
                    return toValueTree(mb);
            }

            return {};
        }


        /** Adds the presets in dir, with a submenu for each folder. relativePath is that of dir within the group's folder.
         *  The preset called currentName is ticked, as are the folders which it is in. */
        static int populatePresetPopupMenu(int startId, juce::PopupMenu& m, const juce::AudioProcessorParameterGroup& group, const juce::File& dir, const juce::String& relativePath, const juce::String& extension, const AfterLoadCallback& afterLoad, const juce::String& currentName)
        {
            if (!dir.isDirectory())
                return startId;

            const auto findFiles = juce::File::TypesOfFileToFind::findFiles | juce::File::TypesOfFileToFind::ignoreHiddenFiles;
            for (const auto& file : dir.findChildFiles(findFiles, false, "*"+extension, juce::File::FollowSymlinks::noCycles))
            {
                // the path is part of the name, as the ComboBox takes its text from the item
                const auto name = relativePath + file.getFileNameWithoutExtension();

                auto item = juce::PopupMenu::Item();
                item.action = [&, name, e = extension, al = afterLoad](){
                    loadPreset(group, name, e, al);
                };
                item.itemID = startId;
                item.text = file.getFileNameWithoutExtension(); // the folders are shown by the submenus
                item.isTicked = name == currentName;
                item.isEnabled = true;
                m.addItem(item);

                startId++;
            }

            const auto findFolders = juce::File::TypesOfFileToFind::findDirectories | juce::File::TypesOfFileToFind::ignoreHiddenFiles;
            for (const auto& subDir : dir.findChildFiles(findFolders, false, "*", juce::File::FollowSymlinks::noCycles))
            {
                juce::PopupMenu subMenu;
                const auto folderPath = relativePath + subDir.getFileName() + "/";
                startId = populatePresetPopupMenu(startId, subMenu, group, subDir, folderPath, extension, afterLoad, currentName);
                if (subMenu.getNumItems() > 0)
                    m.addSubMenu(subDir.getFileName(), subMenu, true, std::unique_ptr<juce::Drawable>{}, currentName.startsWith(folderPath));
            }

            return startId;
        }
    };
}