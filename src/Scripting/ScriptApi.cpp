#include "Scripting/ScriptApi.hpp"

#include "Core/Log.hpp"
#include "Core/NamedFiles.hpp"
#include "Core/Runtime.hpp"
#include "Core/SafeMemory.hpp"
#include "Game/AnimGraphHook.hpp"
#include "Game/EngineLayout.hpp"
#include "Game/PhotoModeMenuGuard.hpp"
#include "Game/PhotoModeTracker.hpp"
#include "Game/ObjectGuard.hpp"
#include "Game/ObjectTest.hpp"
#include "Game/SceneProps.hpp"
#include "Game/VanillaRecords.hpp"
#include "Pose/PhysicsBones.hpp"
#include "Pose/Characters.hpp"
#include "Pose/FacePoses.hpp"
#include "Pose/GizmoState.hpp"
#include "Pose/LookAtCamera.hpp"
#include "Pose/PoseOverrides.hpp"
#include "Pose/PoseProcessor.hpp"
#include "Pose/TargetRegistry.hpp"
#include "Ui/BoneCatalog.hpp"
#include "Ui/PhotoModeUi.hpp"
#include "Ui/TextEntry.hpp"

#include <RED4ext/RED4ext.hpp>

#include <Windows.h>
#include <shellapi.h>
#include <RED4ext/TweakDB.hpp>
#include <RED4ext/Scripting/Natives/gamedataTweakDBRecord.hpp>
#include <RED4ext/Scripting/Natives/Vector4.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <new>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Global native functions exposed to redscript (and to CET through the RTTI).
// Declarations for redscript live in scripts/AdvancedPoseMod/Natives.reds.
namespace
{
using RED4ext::CName;
using RED4ext::CStackFrame;
using RED4ext::CString;
using RED4ext::IScriptable;

template<typename T>
void Return(void* aOut, const T& aValue)
{
    if (aOut)
    {
        *static_cast<T*>(aOut) = aValue;
    }
}

// Assigned, not constructed in place: a script variable set again (in a loop, every frame) still holds the previous
// handle, which would never be released (the object stays alive after Photo Mode).
void ReturnHandle(void* aOut, RED4ext::Handle<RED4ext::ISerializable> aHandle)
{
    if (aOut)
    {
        *static_cast<RED4ext::Handle<RED4ext::ISerializable>*>(aOut) = std::move(aHandle);
    }
}

std::string ToString(CName aName)
{
    const char* text = aName.ToString();
    return text ? std::string(text) : std::string();
}

// Cached list of saved pose names, refreshed by APM_GetPoseCount().
std::vector<std::string> g_poseNames;
std::vector<std::string> g_handPoseNames;

// --- Photo Mode / skeleton ---------------------------------------------------------------------------------------

void IsPhotoModeActive(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::PhotoModeTracker::IsActive());
}

// --- Characters (0 = V, 1-3 = added human characters) ----------------------------------------------------------

void CharacterIsPresent(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t character = 0;
    RED4ext::GetParameter(aFrame, &character);
    aFrame->code++;
    Return(aOut, character >= 0 && APM::PhotoModeTracker::GetCharacterPuppet(static_cast<uint32_t>(character)) != 0);
}

void CharacterGetSelected(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(APM::Pose::Characters::Selected()));
}

void CharacterSelect(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t character = 0;
    RED4ext::GetParameter(aFrame, &character);
    aFrame->code++;
    if (character < 0 || APM::PhotoModeTracker::GetCharacterPuppet(static_cast<uint32_t>(character)) == 0 ||
        static_cast<uint32_t>(character) == APM::Pose::Characters::Selected())
    {
        return;
    }
    APM::Pose::PoseOverrides::SelectCharacter(static_cast<uint32_t>(character));
    APM::Pose::GizmoState::Clear(); // the markers show the newly selected character from its next frame
    APM::Ui::PhotoModeUi::RequestRefresh();
    APM::Log::Verbose("Characters: character %d selected", character);
    APM::AnimGraphHook::LogCharacterSkeletons(static_cast<uint32_t>(character));
}

void CharacterGetEntity(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t character = 0;
    RED4ext::GetParameter(aFrame, &character);
    aFrame->code++;
    RED4ext::Handle<RED4ext::ISerializable> handle;
    if (character >= 0)
    {
        handle = APM::Pose::TargetRegistry::LockObject(
            static_cast<uintptr_t>(APM::PhotoModeTracker::GetCharacterPuppet(static_cast<uint32_t>(character))));
    }
    ReturnHandle(aOut, std::move(handle));
}

void SetPlayerEntity(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    RED4ext::Handle<RED4ext::ISerializable> entity;
    RED4ext::GetParameter(aFrame, &entity);
    aFrame->code++;
    APM::PhotoModeTracker::SetPlayerEntity(reinterpret_cast<uint64_t>(entity.instance));
}

// Main skeleton ("root") animated component of a character: its GetLocalToWorld() maps that character's model space.
void CharacterGetComponent(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t character = 0;
    RED4ext::GetParameter(aFrame, &character);
    aFrame->code++;
    RED4ext::Handle<RED4ext::ISerializable> handle;
    if (character >= 0)
    {
        handle = APM::Pose::TargetRegistry::LockMainComponent(static_cast<uint32_t>(character));
    }
    ReturnHandle(aOut, std::move(handle));
}

void CharacterHasEdits(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t character = 0;
    RED4ext::GetParameter(aFrame, &character);
    aFrame->code++;
    Return(aOut, character >= 0 && APM::Pose::PoseOverrides::HasEdits(static_cast<uint32_t>(character)));
}

// The Photo Mode NPC page switched to another added character (its look-at options belong to that one).
void OnPhotoModeExit(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::PhotoModeTracker::OnExitRequested();
}

void GetBoneCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(APM::Pose::TargetRegistry::GetMainSkeletonBones().size()));
}

void GetBoneName(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;

    const auto bones = APM::Pose::TargetRegistry::GetMainSkeletonBones();
    Return(aOut, (index >= 0 && index < static_cast<int32_t>(bones.size())) ? CName(bones[index]) : CName());
}

// --- Bone overrides ----------------------------------------------------------------------------------------------

void SetBoneRotation(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CName bone;
    float x = 0.f, y = 0.f, z = 0.f;
    RED4ext::GetParameter(aFrame, &bone);
    RED4ext::GetParameter(aFrame, &x);
    RED4ext::GetParameter(aFrame, &y);
    RED4ext::GetParameter(aFrame, &z);
    aFrame->code++;

    const auto name = ToString(bone);
    if (!name.empty())
    {
        APM::Pose::PoseOverrides::SetRotation(name, x, y, z);
    }
    Return(aOut, !name.empty());
}

void SetBoneTranslation(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CName bone;
    float x = 0.f, y = 0.f, z = 0.f;
    RED4ext::GetParameter(aFrame, &bone);
    RED4ext::GetParameter(aFrame, &x);
    RED4ext::GetParameter(aFrame, &y);
    RED4ext::GetParameter(aFrame, &z);
    aFrame->code++;

    const auto name = ToString(bone);
    if (!name.empty())
    {
        APM::Pose::PoseOverrides::SetTranslation(name, x, y, z);
    }
    Return(aOut, !name.empty());
}

// Returns (x, y, z, w): xyz = value, w = 1 if the bone has this override, 0 otherwise.
void GetBoneRotation(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CName bone;
    RED4ext::GetParameter(aFrame, &bone);
    aFrame->code++;

    std::array<float, 3> value{};
    const bool has = APM::Pose::PoseOverrides::GetRotation(ToString(bone), value);
    Return(aOut, RED4ext::Vector4{value[0], value[1], value[2], has ? 1.f : 0.f});
}

void GetBoneTranslation(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CName bone;
    RED4ext::GetParameter(aFrame, &bone);
    aFrame->code++;

    std::array<float, 3> value{};
    const bool has = APM::Pose::PoseOverrides::GetTranslation(ToString(bone), value);
    Return(aOut, RED4ext::Vector4{value[0], value[1], value[2], has ? 1.f : 0.f});
}

void ResetBone(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    CName bone;
    RED4ext::GetParameter(aFrame, &bone);
    aFrame->code++;
    APM::Pose::PoseOverrides::ResetBone(ToString(bone));
}

void ResetAll(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::Pose::PoseOverrides::ResetAll();
}

void ResetBody(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::Pose::PoseOverrides::ResetAll(true);
}

// --- IK chains: "LeftHand", "RightHand", "LeftFoot", "RightFoot" ------------------------------------------------

void SetIkChain(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CName chainName;
    bool enabled = false;
    float x = 0.f, y = 0.f, z = 0.f, swivel = 0.f;
    RED4ext::GetParameter(aFrame, &chainName);
    RED4ext::GetParameter(aFrame, &enabled);
    RED4ext::GetParameter(aFrame, &x);
    RED4ext::GetParameter(aFrame, &y);
    RED4ext::GetParameter(aFrame, &z);
    RED4ext::GetParameter(aFrame, &swivel);
    aFrame->code++;

    APM::Pose::IkChain chain;
    if (!APM::Pose::ParseIkChain(ToString(chainName), chain))
    {
        Return(aOut, false);
        return;
    }
    APM::Pose::IkChainSettings settings;
    settings.enabled = enabled;
    settings.offset = {x, y, z};
    settings.swivel = swivel;
    APM::Pose::PoseOverrides::SetIkChain(chain, settings);
    Return(aOut, true);
}

// Returns (offsetX, offsetY, offsetZ, swivel). Use APM_IsIkChainEnabled for the switch.
void GetIkChain(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CName chainName;
    RED4ext::GetParameter(aFrame, &chainName);
    aFrame->code++;

    APM::Pose::IkChain chain;
    APM::Pose::IkChainSettings settings;
    if (APM::Pose::ParseIkChain(ToString(chainName), chain))
    {
        settings = APM::Pose::PoseOverrides::GetIkChain(chain);
    }
    Return(aOut, RED4ext::Vector4{settings.offset[0], settings.offset[1], settings.offset[2], settings.swivel});
}

void IsIkChainEnabled(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CName chainName;
    RED4ext::GetParameter(aFrame, &chainName);
    aFrame->code++;

    APM::Pose::IkChain chain;
    Return(aOut, APM::Pose::ParseIkChain(ToString(chainName), chain) && APM::Pose::PoseOverrides::GetIkChain(chain).enabled);
}

void SetEnabled(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    bool enabled = false;
    RED4ext::GetParameter(aFrame, &enabled);
    aFrame->code++;
    APM::Pose::PoseOverrides::SetEnabled(enabled);
}

void IsEnabled(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Pose::PoseOverrides::IsEnabled());
}

// --- Pose files --------------------------------------------------------------------------------------------------

void SavePose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    RED4ext::GetParameter(aFrame, &name);
    aFrame->code++;
    Return(aOut, APM::Pose::PoseOverrides::Save(name.c_str()));
}

void LoadPose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    RED4ext::GetParameter(aFrame, &name);
    aFrame->code++;
    Return(aOut, APM::Pose::PoseOverrides::Load(name.c_str()));
}

void LoadPoseSection(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    int32_t section = APM::Pose::PoseOverrides::SectionBody;
    RED4ext::GetParameter(aFrame, &name);
    RED4ext::GetParameter(aFrame, &section);
    aFrame->code++;
    const int32_t shown = std::clamp(section, APM::Pose::PoseOverrides::SectionBody, 2);
    Return(aOut, static_cast<int32_t>(APM::Pose::PoseOverrides::LoadSection(name.c_str(), shown)));
}

void GetPoseCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    g_poseNames = APM::Pose::PoseOverrides::ListSaved();
    Return(aOut, static_cast<int32_t>(g_poseNames.size()));
}

void GetPoseName(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    const bool valid = index >= 0 && index < static_cast<int32_t>(g_poseNames.size());
    Return(aOut, CString(valid ? g_poseNames[index].c_str() : ""));
}

void DeletePose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    RED4ext::GetParameter(aFrame, &name);
    aFrame->code++;
    Return(aOut, APM::Pose::PoseOverrides::Delete(name.c_str()));
}

void RenamePose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString from;
    CString to;
    RED4ext::GetParameter(aFrame, &from);
    RED4ext::GetParameter(aFrame, &to);
    aFrame->code++;
    Return(aOut, CString(APM::Pose::PoseOverrides::Rename(from.c_str(), to.c_str()).c_str()));
}

// --- Saved hand poses ---------------------------------------------------------------------------------------------

void GetHandPoseCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    g_handPoseNames = APM::Ui::PhotoModeUi::ListHandPoses();
    Return(aOut, static_cast<int32_t>(g_handPoseNames.size()));
}

void GetHandPoseName(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    const bool valid = index >= 0 && index < static_cast<int32_t>(g_handPoseNames.size());
    Return(aOut, CString(valid ? g_handPoseNames[index].c_str() : ""));
}

void SaveHandPose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    bool right = false;
    RED4ext::GetParameter(aFrame, &name);
    RED4ext::GetParameter(aFrame, &right);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::SaveHandPose(name.c_str(), right));
}

void SaveNewHandPose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString folder;
    bool right = false;
    RED4ext::GetParameter(aFrame, &folder);
    RED4ext::GetParameter(aFrame, &right);
    aFrame->code++;
    Return(aOut, CString(APM::Ui::PhotoModeUi::SaveNewHandPose(folder.c_str(), right).c_str()));
}

void LoadHandPose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    bool right = false;
    RED4ext::GetParameter(aFrame, &name);
    RED4ext::GetParameter(aFrame, &right);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::LoadHandPose(name.c_str(), right));
}

void DeleteHandPose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    RED4ext::GetParameter(aFrame, &name);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::DeleteHandPose(name.c_str()));
}

void RenameHandPose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString from;
    CString to;
    RED4ext::GetParameter(aFrame, &from);
    RED4ext::GetParameter(aFrame, &to);
    aFrame->code++;
    Return(aOut, CString(APM::Ui::PhotoModeUi::RenameHandPose(from.c_str(), to.c_str()).c_str()));
}

void GetBasePoseName(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, CString(APM::Pose::PoseOverrides::GetBasePoseName().c_str()));
}

// Item records the prop picker offers: 0 weapons, 1 consumables, 2 other items, 3 gadgets and grenades (records of
// each exact type only, so the subtypes are listed on their own). Cached on first use.
const std::vector<uint64_t>& PropRecords(int32_t aKind)
{
    constexpr int32_t kinds = 4;
    static std::array<std::vector<uint64_t>, kinds> lists;
    static std::array<bool, kinds> loaded{};
    if (aKind < 0 || aKind >= kinds)
    {
        static const std::vector<uint64_t> empty;
        return empty;
    }
    if (!loaded[aKind])
    {
        constexpr const char* types[kinds][2] = {{"gamedataWeaponItem_Record", nullptr},
                                                 {"gamedataConsumableItem_Record", nullptr},
                                                 {"gamedataItem_Record", nullptr},
                                                 {"gamedataGadget_Record", "gamedataGrenade_Record"}};
        auto* tweakDb = RED4ext::TweakDB::Get();
        if (tweakDb)
        {
            for (const char* name : types[aKind])
            {
                auto* type = name ? RED4ext::CRTTISystem::Get()->GetType(name) : nullptr;
                if (!type)
                {
                    continue;
                }
                const size_t before = lists[aKind].size();
                for (const auto& handle : tweakDb->GetRecordsByType(type))
                {
                    if (const auto* record =
                            reinterpret_cast<const RED4ext::game::data::TweakDBRecord*>(handle.GetPtr()))
                    {
                        lists[aKind].push_back(record->recordID.value);
                    }
                }
                APM::Log::Verbose("Props: %zu records of %s", lists[aKind].size() - before, name);
            }
            loaded[aKind] = true;
        }
    }
    return lists[aKind];
}

void PropRecordCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t kind = 0;
    RED4ext::GetParameter(aFrame, &kind);
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(PropRecords(kind).size()));
}

// --- Scene props (.ent from World Builder's lists) -------------------------------------------------------------------

std::vector<int32_t> g_scenePropResults;

void ScenePropsAvailable(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::SceneProps::Available());
}

// Searches the scene props (every word of the query in the path, case-insensitive); returns how many were found
// (at most max), read with APM_ScenePropResult.
void ScenePropSearch(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString query;
    int32_t max = 0;
    bool modsOnly = false;
    RED4ext::GetParameter(aFrame, &query);
    RED4ext::GetParameter(aFrame, &max);
    RED4ext::GetParameter(aFrame, &modsOnly);
    aFrame->code++;
    g_scenePropResults = APM::SceneProps::Search(query.c_str(), static_cast<size_t>(std::max(0, max)), modsOnly);
    Return(aOut, static_cast<int32_t>(g_scenePropResults.size()));
}

void ScenePropResult(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    Return(aOut, index >= 0 && index < static_cast<int32_t>(g_scenePropResults.size()) ? g_scenePropResults[index] : -1);
}

// False for templates that must not be created (the player's own: a second player crashes the game).
void ScenePropAllowed(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString path;
    RED4ext::GetParameter(aFrame, &path);
    aFrame->code++;
    Return(aOut, APM::SceneProps::IsAllowed(path.c_str()));
}

// A template that turned out to be a character when created: never offered again.
void ScenePropExclude(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    CString path;
    RED4ext::GetParameter(aFrame, &path);
    aFrame->code++;
    APM::SceneProps::Exclude(path.c_str());
}

void ScenePropPath(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t prop = 0;
    RED4ext::GetParameter(aFrame, &prop);
    aFrame->code++;
    Return(aOut, CString(prop >= 0 ? APM::SceneProps::Path(static_cast<size_t>(prop)).c_str() : ""));
}

void ScenePropIsMod(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t prop = 0;
    RED4ext::GetParameter(aFrame, &prop);
    aFrame->code++;
    Return(aOut, prop >= 0 && APM::SceneProps::IsFromMod(static_cast<size_t>(prop)));
}

// --- Objects that close the game (Game/ObjectGuard) and the test of all of them (Game/ObjectTest) --------------------
// An object: an item (its record number, the name only for the messages) or a scene prop (record 0, its path).

template<typename F>
void WithObject(CStackFrame* aFrame, F&& aBody)
{
    uint64_t record = 0;
    CString name;
    RED4ext::GetParameter(aFrame, &record);
    RED4ext::GetParameter(aFrame, &name);
    aFrame->code++;
    aBody(record, std::string(name.c_str()));
}

void ObjectCrashed(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    WithObject(aFrame, [&](uint64_t aRecord, const std::string& aName)
               { Return(aOut, APM::ObjectGuard::Crashed(aRecord, aName)); });
}

void ObjectTryBegin(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    WithObject(aFrame, [&](uint64_t aRecord, const std::string& aName)
               { Return(aOut, APM::ObjectGuard::TryBegin(aRecord, aName)); });
}

void ObjectSeen(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    uint64_t record = 0;
    CString name;
    bool created = true;
    RED4ext::GetParameter(aFrame, &record);
    RED4ext::GetParameter(aFrame, &name);
    RED4ext::GetParameter(aFrame, &created);
    aFrame->code++;
    APM::ObjectGuard::Seen(record, name.c_str(), created);
}

void ObjectGuardUpdate(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::ObjectGuard::Update();
}

void ObjectGuardClear(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::ObjectGuard::Clear();
}

void ObjectCrashNotice(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, CString(APM::ObjectGuard::TakeNotice().c_str()));
}

void ObjectTestEnabled(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::ObjectTest::Enabled());
}

void ObjectTestNextGroup(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t max = 0;
    RED4ext::GetParameter(aFrame, &max);
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(APM::ObjectTest::NextGroup(static_cast<size_t>(std::max(1, max))).size()));
}

void ObjectTestPath(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    const auto& group = APM::ObjectTest::Group();
    Return(aOut, CString(index >= 0 && index < static_cast<int32_t>(group.size()) ? group[index].c_str() : ""));
}

void ObjectTestBeginItem(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    WithObject(aFrame, [&](uint64_t aRecord, const std::string& aName)
               { Return(aOut, APM::ObjectTest::BeginItem(aRecord, aName)); });
}

void ObjectTestResult(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t index = 0;
    CString result;
    RED4ext::GetParameter(aFrame, &index);
    RED4ext::GetParameter(aFrame, &result);
    aFrame->code++;
    if (index >= 0)
    {
        APM::ObjectTest::Result(static_cast<size_t>(index), result.c_str());
    }
}

void ObjectTestCancel(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::ObjectTest::Cancel();
}

void ObjectTestProgress(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, CString(APM::ObjectTest::Progress().c_str()));
}

// Scene prop (.ent path, "" = none) in a hand of a character: part of the pose (saved, undo).
void SetSceneProp(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t character = 0;
    bool right = true;
    CString path;
    RED4ext::GetParameter(aFrame, &character);
    RED4ext::GetParameter(aFrame, &right);
    RED4ext::GetParameter(aFrame, &path);
    aFrame->code++;
    APM::Pose::PoseOverrides::SetSceneProp(static_cast<uint32_t>(std::max(0, character)), right, path.c_str());
}

void GetSceneProp(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t character = 0;
    bool right = true;
    RED4ext::GetParameter(aFrame, &character);
    RED4ext::GetParameter(aFrame, &right);
    aFrame->code++;
    Return(aOut, CString(APM::Pose::PoseOverrides::GetSceneProp(static_cast<uint32_t>(std::max(0, character)), right).c_str()));
}

// Item slot of a character's hand (WeaponLeft / WeaponRight) in the model space of its main skeleton (to the world
// with APM_CharacterGetComponent(character).GetLocalToWorld()); w = 1 when known.
void CharacterHandSlotPosition(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t character = 0;
    bool right = true;
    RED4ext::GetParameter(aFrame, &character);
    RED4ext::GetParameter(aFrame, &right);
    aFrame->code++;
    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    APM::Math::Vec3 position{};
    APM::Math::Quat rotation{};
    if (character >= 0 && APM::Pose::GizmoState::GetHandSlot(static_cast<uint32_t>(character), right, position, rotation))
    {
        result = {position.x, position.y, position.z, 1.f};
    }
    Return(aOut, result);
}

void CharacterHandSlotRotation(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t character = 0;
    bool right = true;
    RED4ext::GetParameter(aFrame, &character);
    RED4ext::GetParameter(aFrame, &right);
    aFrame->code++;
    RED4ext::Quaternion result{0.f, 0.f, 0.f, 1.f};
    APM::Math::Vec3 position{};
    APM::Math::Quat rotation{};
    if (character >= 0 && APM::Pose::GizmoState::GetHandSlot(static_cast<uint32_t>(character), right, position, rotation))
    {
        result = {rotation.i, rotation.j, rotation.k, rotation.r};
    }
    Return(aOut, result);
}

// Item records added by mods (not in the base game's tweakdb.bin / tweakdb_ep1.bin).
void PropRecordIsMod(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint64_t record = 0;
    RED4ext::GetParameter(aFrame, &record);
    aFrame->code++;
    Return(aOut, APM::VanillaRecords::IsFromMod(record));
}

void ModRecordsAvailable(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::VanillaRecords::Available());
}

void PropRecordAt(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t kind = 0;
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &kind);
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    const auto& list = PropRecords(kind);
    Return(aOut, index >= 0 && index < static_cast<int32_t>(list.size()) ? list[index] : uint64_t{0});
}

// Items found without a model to show once held (red4ext\plugins\AdvancedPoseMod\items_without_model.txt, one record
// number per line): left out of the picker in later sessions too. Deleting the file offers them again (not the ones of
// ItemsNeverHeld.inc).
std::filesystem::path NoModelFile()
{
    return APM::GetRuntime().pluginDir / L"items_without_model.txt";
}

#include "ItemsNeverHeld.inc"

std::unordered_set<uint64_t>& NoModelRecords()
{
    static std::unordered_set<uint64_t> records;
    static bool loaded = false;
    if (!loaded)
    {
        loaded = true;
        std::ifstream file(NoModelFile());
        std::string line;
        while (std::getline(file, line))
        {
            const uint64_t value = std::strtoull(line.c_str(), nullptr, 10);
            if (value > 1)
            {
                records.insert(value);
            }
        }
        APM::Log::Verbose("Props: %zu items without a model remembered", records.size());
        records.insert(std::begin(ItemsNeverHeld), std::end(ItemsNeverHeld));
    }
    return records;
}

void ItemKnownWithoutModel(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint64_t record = 0;
    RED4ext::GetParameter(aFrame, &record);
    aFrame->code++;
    Return(aOut, NoModelRecords().contains(record));
}

void ItemMarkWithoutModel(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    uint64_t record = 0;
    RED4ext::GetParameter(aFrame, &record);
    aFrame->code++;
    if (record > 1 && NoModelRecords().insert(record).second)
    {
        std::ofstream file(NoModelFile(), std::ios::app);
        file << record << '\n';
    }
}

// --- Favorites (item picker) -----------------------------------------------------------------------------------------
// Items (record numbers) and scene props (.ent paths) starred in the picker, in the order they were starred:
// red4ext\plugins\AdvancedPoseMod\favorites.txt, lines "item <record>" or "scene <path>".
struct Favorite
{
    uint64_t record = 0; // 0 for a scene prop
    std::string path;    // lower case, backslashes; empty for an item
    std::string shown;   // the path as given
};

std::filesystem::path FavoritesFile()
{
    return APM::GetRuntime().pluginDir / L"favorites.txt";
}

std::string FavoriteKey(const std::string& aPath)
{
    std::string key = aPath;
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char c) { return static_cast<char>(c == '/' ? '\\' : std::tolower(c)); });
    return key;
}

std::vector<Favorite>& Favorites()
{
    static std::vector<Favorite> favorites;
    static bool loaded = false;
    if (!loaded)
    {
        loaded = true;
        std::ifstream file(FavoritesFile());
        std::string line;
        while (std::getline(file, line))
        {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            {
                line.pop_back();
            }
            if (line.rfind("item ", 0) == 0)
            {
                const uint64_t record = std::strtoull(line.c_str() + 5, nullptr, 10);
                if (record > 1)
                {
                    favorites.push_back({record, {}, {}});
                }
            }
            else if (line.rfind("scene ", 0) == 0 && line.size() > 6)
            {
                favorites.push_back({0, FavoriteKey(line.substr(6)), line.substr(6)});
            }
        }
        APM::Log::Verbose("Favorites: %zu", favorites.size());
    }
    return favorites;
}

void SaveFavorites()
{
    std::ofstream file(FavoritesFile(), std::ios::trunc);
    for (const auto& favorite : Favorites())
    {
        if (favorite.record)
        {
            file << "item " << favorite.record << '\n';
        }
        else
        {
            file << "scene " << favorite.shown << '\n';
        }
    }
}

// Index of a favorite (record, or path when record is 0), -1 if not starred.
int32_t FindFavorite(uint64_t aRecord, const std::string& aPath)
{
    const auto& favorites = Favorites();
    const std::string key = aRecord ? std::string{} : FavoriteKey(aPath);
    for (size_t i = 0; i < favorites.size(); ++i)
    {
        if (aRecord ? favorites[i].record == aRecord : (!favorites[i].record && favorites[i].path == key))
        {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void SetFavorite(uint64_t aRecord, const std::string& aPath, bool aOn)
{
    if (aRecord <= 1 && aPath.empty())
    {
        return;
    }
    const int32_t index = FindFavorite(aRecord, aPath);
    if (aOn == (index >= 0))
    {
        return;
    }
    auto& favorites = Favorites();
    if (aOn)
    {
        favorites.push_back(aRecord > 1 ? Favorite{aRecord, {}, {}} : Favorite{0, FavoriteKey(aPath), aPath});
    }
    else
    {
        favorites.erase(favorites.begin() + index);
    }
    SaveFavorites();
}

void FavoriteCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(Favorites().size()));
}

void FavoriteRecord(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    const auto& favorites = Favorites();
    Return(aOut, index >= 0 && index < static_cast<int32_t>(favorites.size()) ? favorites[index].record : uint64_t{0});
}

void FavoritePath(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    const auto& favorites = Favorites();
    Return(aOut, CString(index >= 0 && index < static_cast<int32_t>(favorites.size()) ? favorites[index].shown.c_str() : ""));
}

void FavoriteHasRecord(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint64_t record = 0;
    RED4ext::GetParameter(aFrame, &record);
    aFrame->code++;
    Return(aOut, record > 1 && FindFavorite(record, {}) >= 0);
}

void FavoriteHasPath(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString path;
    RED4ext::GetParameter(aFrame, &path);
    aFrame->code++;
    Return(aOut, path.Length() > 0 && FindFavorite(0, path.c_str()) >= 0);
}

void FavoriteSetRecord(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    uint64_t record = 0;
    bool on = false;
    RED4ext::GetParameter(aFrame, &record);
    RED4ext::GetParameter(aFrame, &on);
    aFrame->code++;
    SetFavorite(record, {}, on);
}

void FavoriteSetPath(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    CString path;
    bool on = false;
    RED4ext::GetParameter(aFrame, &path);
    RED4ext::GetParameter(aFrame, &on);
    aFrame->code++;
    SetFavorite(0, path.c_str(), on);
}

// Mesh components of an item in hand that can show something: a mesh resource, enabled, some chunk shown, a visual
// scale above zero. -1 if the entity cannot be read. With the detailed log, every mesh component is described.
void ItemVisibleMeshes(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    RED4ext::Handle<RED4ext::ISerializable> item;
    RED4ext::GetParameter(aFrame, &item);
    aFrame->code++;
    int32_t visible = -1;
    const auto entity = reinterpret_cast<uintptr_t>(item.instance);
    APM::EngineLayout::ComponentList components;
    if (entity && APM::EngineLayout::LooksAlive(entity) && APM::EngineLayout::GetComponents(entity, components))
    {
        visible = 0;
        const bool log = APM::Log::g_verbose.load(std::memory_order_relaxed);
        for (uint32_t c = 0; c < components.size; ++c)
        {
            const uintptr_t component = APM::EngineLayout::GetComponent(components, c);
            auto* cls = component && APM::EngineLayout::LooksAlive(component)
                            ? reinterpret_cast<RED4ext::ISerializable*>(component)->GetType()
                            : nullptr;
            auto* meshProp = cls ? cls->GetProperty("mesh") : nullptr;
            if (!meshProp)
            {
                continue;
            }
            uint64_t mesh = 0;
            APM::SafeMemory::ReadU64(component + meshProp->valueOffset, mesh);
            uint64_t chunkMask = ~0ull;
            if (auto* prop = cls->GetProperty("chunkMask"))
            {
                APM::SafeMemory::ReadU64(component + prop->valueOffset, chunkMask);
            }
            bool enabled = true;
            if (auto* prop = cls->GetProperty("isEnabled"))
            {
                uint8_t value = 1;
                APM::SafeMemory::ReadBytes(component + prop->valueOffset, &value, 1);
                enabled = value != 0;
            }
            float scale = 1.f;
            if (auto* prop = cls->GetProperty("visualScale"))
            {
                float xyz[3]{1.f, 1.f, 1.f};
                if (APM::SafeMemory::ReadBytes(component + prop->valueOffset, xyz, sizeof(xyz)))
                {
                    scale = std::max({std::fabs(xyz[0]), std::fabs(xyz[1]), std::fabs(xyz[2])});
                }
            }
            uint8_t layers = 0xFF;
            if (auto* prop = cls->GetProperty("renderSceneLayerMask"))
            {
                APM::SafeMemory::ReadBytes(component + prop->valueOffset, &layers, 1);
            }
            const bool shows = mesh != 0 && enabled && chunkMask != 0 && scale > 1e-4f;
            if (shows)
            {
                ++visible;
            }
            if (log)
            {
                const char* clsName = cls->GetName().ToString();
                const char* name = APM::EngineLayout::GetComponentName(component).ToString();
                APM::Log::Verbose("Items:   %s %s mesh=%016llx enabled=%d chunks=%016llx scale=%.3f layers=0x%02X -> %s",
                                  clsName ? clsName : "?", name ? name : "?", static_cast<unsigned long long>(mesh),
                                  enabled ? 1 : 0, static_cast<unsigned long long>(chunkMask), scale, layers,
                                  shows ? "shows" : "hidden");
            }
        }
    }
    Return(aOut, visible);
}

void RecordFromNumber(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint64_t number = 0;
    RED4ext::GetParameter(aFrame, &number);
    aFrame->code++;
    RED4ext::TweakDBID id;
    id.value = number;
    Return(aOut, id);
}

void SetHandProp(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    bool right = true;
    uint64_t record = 0;
    RED4ext::GetParameter(aFrame, &right);
    RED4ext::GetParameter(aFrame, &record);
    aFrame->code++;
    APM::Pose::PoseOverrides::SetHandProp(right, record);
}

void GetHandProp(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    bool right = true;
    RED4ext::GetParameter(aFrame, &right);
    aFrame->code++;
    Return(aOut, APM::Pose::PoseOverrides::GetHandProp(right));
}

void HistoryCheckpoint(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::Pose::PoseOverrides::Checkpoint();
}

void HistoryUndo(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    const bool done = APM::Pose::PoseOverrides::Undo();
    APM::Ui::PhotoModeUi::RequestRefresh();
    Return(aOut, done);
}

void HistoryRedo(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    const bool done = APM::Pose::PoseOverrides::Redo();
    APM::Ui::PhotoModeUi::RequestRefresh();
    Return(aOut, done);
}

void HistoryCanUndo(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Pose::PoseOverrides::CanUndo());
}

void HistoryCanRedo(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Pose::PoseOverrides::CanRedo());
}

void PollHotkey(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Ui::TextEntry::ConsumeHotkey());
}

// Alt held (free trackball rotation while dragging a gizmo).
void IsAltDown(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, (GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
}

// Shift, Ctrl or Alt held right now.
void IsModifierDown(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, ((GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU)) & 0x8000) != 0);
}

void IsRightMouseDown(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    // GetAsyncKeyState reads the physical buttons: with swapped buttons the "right" one is VK_LBUTTON.
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    const int key = swapped ? VK_LBUTTON : VK_RBUTTON;
    Return(aOut, (GetAsyncKeyState(key) & 0x8000) != 0 || APM::Ui::TextEntry::IsRawMouseButtonDown(swapped ? 0 : 1));
}

// Left (primary) button held: Photo Mode moves the camera while it is down.
void IsLeftMouseDown(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    const int key = swapped ? VK_RBUTTON : VK_LBUTTON;
    Return(aOut, (GetAsyncKeyState(key) & 0x8000) != 0 || APM::Ui::TextEntry::IsRawMouseButtonDown(swapped ? 1 : 0));
}

void ApplyHandPreset(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    bool right = true;
    int32_t preset = 0;
    RED4ext::GetParameter(aFrame, &right);
    RED4ext::GetParameter(aFrame, &preset);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::ApplyHandPreset(right, preset));
}

void MirrorParts(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    bool fromLeft = true;
    CString group;
    RED4ext::GetParameter(aFrame, &fromLeft);
    RED4ext::GetParameter(aFrame, &group);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::MirrorParts(fromLeft, group.c_str()));
}

void SetMirror(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    bool mirror = false;
    RED4ext::GetParameter(aFrame, &mirror);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetMirror(mirror);
}

void SetLimits(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    bool limits = true;
    RED4ext::GetParameter(aFrame, &limits);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetLimits(limits);
}

void AreLimitsOn(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::AreLimitsOn());
}

void IsMirror(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::IsMirror());
}

void SetNeutralPose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    bool armsDown = false;
    bool bodyOnly = false;
    RED4ext::GetParameter(aFrame, &armsDown);
    RED4ext::GetParameter(aFrame, &bodyOnly);
    aFrame->code++;
    const bool done = APM::Pose::PoseOverrides::SetNeutralPose(armsDown, bodyOnly);
    APM::Ui::PhotoModeUi::RequestRefresh();
    Return(aOut, done);
}

void GizmoAimPart(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::Vector4 target{};
    RED4ext::GetParameter(aFrame, &part);
    RED4ext::GetParameter(aFrame, &target);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::AimPart(part, {target.X, target.Y, target.Z}));
}

void SetCameraModel(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t character = 0;
    RED4ext::GetParameter(aFrame, &character);
    RED4ext::Vector4 position{};
    RED4ext::Vector4 forward{};
    RED4ext::Vector4 up{};
    RED4ext::GetParameter(aFrame, &position);
    RED4ext::GetParameter(aFrame, &forward);
    RED4ext::GetParameter(aFrame, &up);
    aFrame->code++;
    APM::Pose::LookAtCamera::SetCamera(static_cast<uint32_t>(std::max(character, 0)), {position.X, position.Y, position.Z},
                                       {forward.X, forward.Y, forward.Z},
                                       {up.X, up.Y, up.Z});
    APM::PhotoModeMenuGuard::UpdateGameLookAt(); // sent every frame from the game thread
}

// --- Face ------------------------------------------------------------------------------------------------------
std::vector<std::string> g_expressionNames;

void FaceAvailable(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Pose::FacePoses::IsAvailable());
}

void FacePoseCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(APM::Pose::FacePoses::Count()));
}

void FacePoseName(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t pose = 0;
    RED4ext::GetParameter(aFrame, &pose);
    aFrame->code++;
    Return(aOut, CString(pose >= 0 ? APM::Pose::FacePoses::Name(static_cast<size_t>(pose)) : ""));
}

void FacePoseZone(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t pose = 0;
    RED4ext::GetParameter(aFrame, &pose);
    aFrame->code++;
    Return(aOut, CString(pose >= 0 ? APM::Pose::FacePoses::Zone(static_cast<size_t>(pose)) : ""));
}

void FacePoseSide(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t pose = 0;
    RED4ext::GetParameter(aFrame, &pose);
    aFrame->code++;
    Return(aOut, CString(pose >= 0 ? APM::Pose::FacePoses::Side(static_cast<size_t>(pose)) : ""));
}

void FacePoseMirror(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t pose = 0;
    RED4ext::GetParameter(aFrame, &pose);
    aFrame->code++;
    Return(aOut, pose >= 0 ? APM::Pose::FacePoses::Mirror(static_cast<size_t>(pose)) : -1);
}

void FaceSetLinked(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    bool linked = true;
    RED4ext::GetParameter(aFrame, &linked);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetFaceLinked(linked);
}

void FaceSetUnlocked(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    bool unlocked = false;
    RED4ext::GetParameter(aFrame, &unlocked);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetFaceUnlocked(unlocked);
}

void FaceIsLinked(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::IsFaceLinked());
}

void UiIsPartEdited(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::IsPartEdited(part));
}

void FaceIsEdited(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t pose = 0;
    RED4ext::GetParameter(aFrame, &pose);
    aFrame->code++;
    Return(aOut, pose >= 0 && APM::Pose::FacePoses::IsEdited(static_cast<size_t>(pose)));
}

// Back to the Photo Mode value (the mirror pose too with L+R).
void FaceResetPose(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t pose = 0;
    RED4ext::GetParameter(aFrame, &pose);
    aFrame->code++;
    if (pose < 0)
    {
        return;
    }
    APM::Pose::PoseOverrides::SetFaceWeight(static_cast<size_t>(pose), APM::Pose::FaceUnset);
    const int32_t mirror = APM::Pose::FacePoses::Mirror(static_cast<size_t>(pose));
    if (APM::Ui::PhotoModeUi::IsFaceLinked() && mirror >= 0)
    {
        APM::Pose::PoseOverrides::SetFaceWeight(static_cast<size_t>(mirror), APM::Pose::FaceUnset);
    }
}

void FaceReset(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::Pose::PoseOverrides::ResetFace();
}

void FaceGetLoadedName(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, CString(APM::Pose::PoseOverrides::GetFaceName().c_str()));
}

void FaceReloadList(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    g_expressionNames = APM::Pose::FacePoses::ListSaved();
}

void FaceListCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(g_expressionNames.size()));
}

void FaceListName(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    const bool valid = index >= 0 && index < static_cast<int32_t>(g_expressionNames.size());
    Return(aOut, CString(valid ? g_expressionNames[index].c_str() : ""));
}

void FaceSave(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    RED4ext::GetParameter(aFrame, &name);
    aFrame->code++;
    Return(aOut, APM::Pose::FacePoses::Save(name.c_str()));
}

void FaceSaveNew(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString folder;
    RED4ext::GetParameter(aFrame, &folder);
    aFrame->code++;
    Return(aOut, CString(APM::Pose::FacePoses::SaveNew(folder.c_str()).c_str()));
}

void FaceLoad(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    RED4ext::GetParameter(aFrame, &name);
    aFrame->code++;
    Return(aOut, APM::Pose::FacePoses::Load(name.c_str()));
}

void FaceDelete(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString name;
    RED4ext::GetParameter(aFrame, &name);
    aFrame->code++;
    Return(aOut, APM::Pose::FacePoses::Delete(name.c_str()));
}

void FaceRename(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString from;
    CString to;
    RED4ext::GetParameter(aFrame, &from);
    RED4ext::GetParameter(aFrame, &to);
    aFrame->code++;
    Return(aOut, CString(APM::Pose::FacePoses::Rename(from.c_str(), to.c_str()).c_str()));
}

// False when the game was updated and the hooks could not be installed (the panel says so).
// V is the player itself (Photo Mode in a vehicle).
void IsPlayerPosed(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::PhotoModeTracker::IsPlayerPosed());
}

void IsReady(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    const auto& rt = APM::GetRuntime();
    Return(aOut, rt.trackerReady && rt.animationReady);
}

// Opens the folder of saved poses (0), saved expressions (1) or saved hand poses (2) in Explorer: the subfolder open
// in the list ("Some mod/") when it exists, otherwise the library's own folder.
void OpenFolder(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t kind = 0;
    CString folder;
    RED4ext::GetParameter(aFrame, &kind);
    RED4ext::GetParameter(aFrame, &folder);
    aFrame->code++;
    const auto root = kind == 1   ? APM::Pose::FacePoses::GetDirectory()
                      : kind == 2 ? APM::Ui::PhotoModeUi::GetHandPoseDirectory()
                                  : APM::Pose::PoseOverrides::GetPoseDirectory();
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    std::filesystem::path path;
    if (!APM::NamedFiles::ResolveFolder(root, folder.c_str(), path) || !std::filesystem::is_directory(path, ec))
    {
        path = root;
    }
    const auto result = reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    Return(aOut, result > 32);
}

void SetWheelCapture(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    bool capture = false;
    RED4ext::GetParameter(aFrame, &capture);
    aFrame->code++;
    APM::Ui::TextEntry::SetWheelCapture(capture);
}

// Game window size in pixels: x = width, y = height, w = 1 when known.
void GetViewportSize(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    int32_t width = 0;
    int32_t height = 0;
    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    if (APM::Ui::TextEntry::GetViewportSize(width, height))
    {
        result = {static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
    }
    Return(aOut, result);
}

void ConsumeWheel(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Ui::TextEntry::ConsumeWheel());
}

void TextEntryBegin(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString text;
    RED4ext::GetParameter(aFrame, &text);
    aFrame->code++;
    Return(aOut, APM::Ui::TextEntry::Begin(text.c_str()));
}

// Same, for a resource path (scene props: backslashes, dots, up to 260 characters).
void TextEntryBeginPath(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString text;
    RED4ext::GetParameter(aFrame, &text);
    aFrame->code++;
    Return(aOut, APM::Ui::TextEntry::Begin(text.c_str(), true));
}

void TextEntryEnd(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::Ui::TextEntry::End();
}

void TextEntryGetState(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(APM::Ui::TextEntry::GetState()));
}

void TextEntryGetText(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, CString(APM::Ui::TextEntry::GetText().c_str()));
}

void SaveNewPose(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString folder;
    RED4ext::GetParameter(aFrame, &folder);
    aFrame->code++;
    Return(aOut, CString(APM::Pose::PoseOverrides::SaveNew(folder.c_str()).c_str()));
}

void PrefGet(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString key;
    float fallback = 0.f;
    RED4ext::GetParameter(aFrame, &key);
    RED4ext::GetParameter(aFrame, &fallback);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::GetPreference(key.c_str(), fallback));
}

void PrefSet(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString key;
    float value = 0.f;
    RED4ext::GetParameter(aFrame, &key);
    RED4ext::GetParameter(aFrame, &value);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetPreference(key.c_str(), value);
    Return(aOut, true);
}

// Panel values kept for this game session only.
std::unordered_map<std::string, float>& SessionValues()
{
    static std::unordered_map<std::string, float> values;
    return values;
}

void SessionGet(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString key;
    float fallback = 0.f;
    RED4ext::GetParameter(aFrame, &key);
    RED4ext::GetParameter(aFrame, &fallback);
    aFrame->code++;
    const auto it = SessionValues().find(key.c_str());
    Return(aOut, it == SessionValues().end() ? fallback : it->second);
}

void SessionSet(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    CString key;
    float value = 0.f;
    RED4ext::GetParameter(aFrame, &key);
    RED4ext::GetParameter(aFrame, &value);
    aFrame->code++;
    SessionValues()[key.c_str()] = value;
}

// Writes a line from the scripts to the plugin log (diagnostics).
void LogInfo(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    CString text;
    RED4ext::GetParameter(aFrame, &text);
    aFrame->code++;
    APM::Log::Verbose("Script: %s", text.c_str());
    Return(aOut, true);
}

// True when the detailed log is on ([Debug] Log=1): the scripts skip building lines that would not be written.
void LogEnabled(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Log::g_verbose.load(std::memory_order_relaxed));
}

// --- Gizmos ------------------------------------------------------------------------------------------------------

// Model-space position (relative to V's entity: X right, Y forward, Z up) of the main bone of a body part
// (index in the body part list); w = 1 when valid.
void GizmoGetPartPosition(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    const auto& catalog = APM::Ui::GetBoneCatalog();
    APM::Math::Vec3 position{};
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()) &&
        APM::Pose::GizmoState::GetBoneModelPosition(RED4ext::CName(catalog[part].bones.front()).hash, position))
    {
        result = {position.x, position.y, position.z, 1.f};
    }
    Return(aOut, result);
}

// Model-space rotation of the main bone of a body part (relative to the animated component); w of the quaternion is 1
// with x = y = z = 0 when unknown. Used to keep a scene prop (an entity) in a hand.
void GizmoGetPartRotation(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    RED4ext::Quaternion result{0.f, 0.f, 0.f, 1.f};
    const auto& catalog = APM::Ui::GetBoneCatalog();
    APM::Math::Quat rotation{};
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()) &&
        APM::Pose::GizmoState::GetBoneModelRotation(RED4ext::CName(catalog[part].bones.front()).hash, rotation))
    {
        result = {rotation.i, rotation.j, rotation.k, rotation.r};
    }
    Return(aOut, result);
}

// Model-space point where a part's gizmo is drawn: the joint, or halfway to the tip for palm bones; w = 1 when valid.
void GizmoGetPartMarker(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    const auto& catalog = APM::Ui::GetBoneCatalog();
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()))
    {
        const auto hash = RED4ext::CName(catalog[part].bones.front()).hash;
        APM::Math::Vec3 joint{};
        APM::Math::Vec3 tip{};
        if (APM::Pose::GizmoState::GetBoneModelPosition(hash, joint))
        {
            if (catalog[part].markerAtMiddle && APM::Pose::GizmoState::GetBoneTipModelPosition(hash, tip))
            {
                joint = (joint + tip) * 0.5f;
            }
            result = {joint.x, joint.y, joint.z, 1.f};
        }
    }
    Return(aOut, result);
}

// Model-space point the main bone of a body part points at (w = 1 when valid); the gizmos rotate parts so that this
// point follows the cursor.
void GizmoGetPartTip(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    const auto& catalog = APM::Ui::GetBoneCatalog();
    APM::Math::Vec3 position{};
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()) &&
        APM::Pose::GizmoState::GetBoneTipModelPosition(RED4ext::CName(catalog[part].bones.front()).hash, position))
    {
        result = {position.x, position.y, position.z, 1.f};
    }
    Return(aOut, result);
}

// V's Photo Mode puppet, so scripts can read its world transform. Null when unknown.
void GizmoGetEntity(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;

    RED4ext::Handle<RED4ext::ISerializable> handle;
    // Through the registry's weak reference: empty once the game has destroyed the puppet.
    handle = APM::Pose::TargetRegistry::LockObject(APM::Pose::GizmoState::GetEntity());
    ReturnHandle(aOut, std::move(handle));
}

// Animated component of V's main skeleton: its GetLocalToWorld() maps bone model space to the world.
void GizmoGetComponent(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;

    RED4ext::Handle<RED4ext::ISerializable> handle;
    handle = APM::Pose::TargetRegistry::LockObject(APM::Pose::GizmoState::GetComponent());
    ReturnHandle(aOut, std::move(handle));
}

// Rotates a body part around a model-space axis (degrees) - used by the gizmos for view-relative rotation.
void GizmoRotatePart(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::Vector4 axis{};
    float degrees = 0.f;
    RED4ext::GetParameter(aFrame, &part);
    RED4ext::GetParameter(aFrame, &axis);
    RED4ext::GetParameter(aFrame, &degrees);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::RotatePart(part, {axis.X, axis.Y, axis.Z}, degrees));
}

// Moves a part that allows it (hips, held props) by a model-space vector (meters).
void GizmoMovePart(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::Vector4 delta{};
    RED4ext::GetParameter(aFrame, &part);
    RED4ext::GetParameter(aFrame, &delta);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::MovePart(part, {delta.X, delta.Y, delta.Z}));
}

// --- Physics bones (hair, clothes, breasts) -------------------------------------------------------------------------

// Rebuilds the list of the selected character's physics bones when it changed; returns its revision (call each frame).
void PhysicsRevision(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, static_cast<int32_t>(APM::Ui::PhotoModeUi::RefreshPhysicsParts()));
}

const APM::Ui::CatalogEntry* PhysicsEntry(int32_t aPart)
{
    const auto& catalog = APM::Ui::GetBoneCatalog();
    return aPart >= 0 && aPart < static_cast<int32_t>(catalog.size()) && catalog[aPart].skeleton ? &catalog[aPart] : nullptr;
}

// Panel name of the physics skeleton of a part ("" for body parts).
void PartSkeleton(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    const auto* entry = PhysicsEntry(part);
    Return(aOut, CString(entry ? entry->skeleton : ""));
}

// Panel name of the chain of a physics part ("" for body parts).
void PartChain(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    const auto* entry = PhysicsEntry(part);
    Return(aOut, CString(entry && entry->chain ? entry->chain : ""));
}

// 1-based place of a physics part in its chain (0 for groups and body parts).
void PartChainIndex(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    const auto* entry = PhysicsEntry(part);
    Return(aOut, entry ? entry->chainIndex : 0);
}

// Physics section of a part: 0 hair, 1 breasts, 2 clothes; -1 for body parts.
void PartCategory(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    const auto* entry = PhysicsEntry(part);
    Return(aOut, entry ? entry->category : -1);
}

// A breast bone around the main one (C_top): drawn smaller.
void PartIsSupport(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    const auto* entry = PhysicsEntry(part);
    Return(aOut, entry && entry->support);
}

void PartPin(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::PartPin(part));
}

void PartSetPin(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t part = 0;
    int32_t pin = 0;
    RED4ext::GetParameter(aFrame, &part);
    RED4ext::GetParameter(aFrame, &pin);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetPartPin(part, pin);
}

void ResetPhysics(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t category = 0;
    RED4ext::GetParameter(aFrame, &category);
    aFrame->code++;
    APM::Ui::PhotoModeUi::ResetPhysicsSection(category);
}

void PartKeepsPhysics(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::PartKeepsPhysics(part));
}

void PartSetKeepsPhysics(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t part = 0;
    bool keep = false;
    RED4ext::GetParameter(aFrame, &part);
    RED4ext::GetParameter(aFrame, &keep);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetPartKeepsPhysics(part, keep);
}

void ChainSetMode(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    int32_t mode = 0;
    RED4ext::GetParameter(aFrame, &mode);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetChainMode(mode);
}

void PartHasLinkedChains(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::HasLinkedChains(part));
}

void PartFollowWeight(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    int32_t other = 0;
    RED4ext::GetParameter(aFrame, &part);
    RED4ext::GetParameter(aFrame, &other);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::PartFollowWeight(part, other));
}

void PartGroupEdited(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::IsPartGroupEdited(part));
}

void GizmoCanMovePart(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::CanMovePart(part));
}

// IK chain driven by a body part (0..3), or -1.
void GizmoGetPartIkChain(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    int32_t chain = -1;
    const auto& catalog = APM::Ui::GetBoneCatalog();
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()) && catalog[part].bones.size() == 1)
    {
        const std::string bone = catalog[part].bones.front();
        constexpr const char* ends[] = {"LeftHand", "RightHand", "LeftFoot", "RightFoot"};
        for (int32_t i = 0; i < 4; ++i)
        {
            if (bone == ends[i])
            {
                chain = i;
            }
        }
    }
    Return(aOut, chain);
}

// Bones of the IK chains, in APM::Pose::IkChain order: upper, middle, end.
constexpr const char* IkChainBones[4][3] = {
    {"LeftArm", "LeftForeArm", "LeftHand"},
    {"RightArm", "RightForeArm", "RightHand"},
    {"LeftUpLeg", "LeftLeg", "LeftFoot"},
    {"RightUpLeg", "RightLeg", "RightFoot"},
};

// IK chain whose upper or middle bone (upper arm / forearm, thigh / shin) is a body part, or -1.
void GizmoGetPartSwivelChain(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    int32_t chain = -1;
    const auto& catalog = APM::Ui::GetBoneCatalog();
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()) && catalog[part].bones.size() == 1)
    {
        const std::string bone = catalog[part].bones.front();
        for (int32_t i = 0; i < 4; ++i)
        {
            if (bone == IkChainBones[i][0] || bone == IkChainBones[i][1])
            {
                chain = i;
            }
        }
    }
    Return(aOut, chain);
}

// True when the custom pose is on and the IK chain pins its hand / foot.
void GizmoIsIkActive(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t chain = 0;
    RED4ext::GetParameter(aFrame, &chain);
    aFrame->code++;

    bool active = false;
    if (chain >= 0 && chain < static_cast<int32_t>(APM::Pose::IkChainCount))
    {
        active = APM::Pose::PoseOverrides::IsEnabled() &&
                 APM::Pose::PoseOverrides::GetIkChain(static_cast<APM::Pose::IkChain>(chain)).enabled;
    }
    Return(aOut, active);
}

// Model-space position of a joint of an IK chain (0 shoulder / hip, 1 elbow / knee, 2 hand / foot); w = 1 when valid.
void GizmoGetChainJoint(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t chain = 0;
    int32_t joint = 0;
    RED4ext::GetParameter(aFrame, &chain);
    RED4ext::GetParameter(aFrame, &joint);
    aFrame->code++;

    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    APM::Math::Vec3 position{};
    if (chain >= 0 && chain < 4 && joint >= 0 && joint < 3 &&
        APM::Pose::GizmoState::GetBoneModelPosition(RED4ext::CName(IkChainBones[chain][joint]).hash, position))
    {
        result = {position.x, position.y, position.z, 1.f};
    }
    Return(aOut, result);
}

// True for body parts that only the close-up gizmos edit (outer finger segments).
void GizmoIsPartLocked(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::IsPartLookAtLocked(part));
}

void GizmoIsPartDetail(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    const auto& catalog = APM::Ui::GetBoneCatalog();
    Return(aOut, part >= 0 && part < static_cast<int32_t>(catalog.size()) &&
                     (catalog[part].mode == APM::Ui::EntryMode::FingerSegment || catalog[part].detail));
}

// Model-space direction of one of the panel's rotation axes of a body part's main bone, as it is posed now
// (axis 0 = bend forward / back, 1 = bend sideways, 2 = twist; the classic gizmo's rings); w = 1 when valid.
void GizmoGetPartAxis(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    int32_t axis = 0;
    RED4ext::GetParameter(aFrame, &part);
    RED4ext::GetParameter(aFrame, &axis);
    aFrame->code++;

    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    const auto& catalog = APM::Ui::GetBoneCatalog();
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()) && axis >= 0 && axis < 3)
    {
        const auto& entry = catalog[part];
        const uint64_t bone = RED4ext::CName(entry.bones.front()).hash;
        APM::Math::Vec3 bend1{};
        APM::Math::Vec3 bend2{};
        APM::Math::Vec3 twist{};
        APM::Math::Quat rotation{};
        // A group (a breast) turns on the axes of the chest, the bone its members hang from.
        const uint64_t axesBone =
            APM::Pose::PhysicsBones::IsGroupBone(entry.bones.front()) ? RED4ext::CName("Spine3").hash : bone;
        if (APM::Pose::TargetRegistry::GetBoneAxes(axesBone, bend1, bend2, twist) &&
            APM::Pose::GizmoState::GetBoneModelRotation(bone, rotation))
        {
            // Fingers use their bends swapped (curl first), as the panel does.
            const bool swap = entry.mode == APM::Ui::EntryMode::Curl || entry.mode == APM::Ui::EntryMode::FingerSegment;
            const APM::Math::Vec3 local = axis == 2 ? twist : ((axis == 0) != swap ? bend1 : bend2);
            const APM::Math::Vec3 model = APM::Math::Rotate(rotation, local);
            result = {model.x, model.y, model.z, 1.f};
        }
    }
    Return(aOut, result);
}

// Model-space direction the main bone of a body part looks along (the bone axis that pointed forward in the
// reference pose, e.g. an eye's gaze); w = 1 when valid.
void GizmoGetPartForward(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    const auto& catalog = APM::Ui::GetBoneCatalog();
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()))
    {
        const auto hash = RED4ext::CName(catalog[part].bones.front()).hash;
        APM::Math::Vec3 localForward{};
        APM::Math::Quat rotation{};
        if (APM::Pose::TargetRegistry::GetBoneReferenceForward(hash, localForward) &&
            APM::Pose::GizmoState::GetBoneModelRotation(hash, rotation))
        {
            const auto forward = APM::Math::Rotate(rotation, localForward);
            result = {forward.x, forward.y, forward.z, 1.f};
        }
    }
    Return(aOut, result);
}

// Model-space position of the closest ancestor bone that has a gizmo of its own (thigh -> hips); w = 1 when valid.
void GizmoGetPartParent(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t part = 0;
    RED4ext::GetParameter(aFrame, &part);
    aFrame->code++;

    static const std::vector<uint64_t> gizmoBones = []
    {
        std::vector<uint64_t> bones;
        for (const auto& entry : APM::Ui::GetBoneCatalog())
        {
            if (entry.bones.size() == 1 || entry.mode == APM::Ui::EntryMode::Curl)
            {
                bones.push_back(RED4ext::CName(entry.bones.front()).hash);
            }
        }
        return bones;
    }();

    RED4ext::Vector4 result{0.f, 0.f, 0.f, 0.f};
    const auto& catalog = APM::Ui::GetBoneCatalog();
    APM::Math::Vec3 position{};
    if (part >= 0 && part < static_cast<int32_t>(catalog.size()) &&
        APM::Pose::GizmoState::GetAncestorModelPosition(RED4ext::CName(catalog[part].bones.front()).hash, gizmoBones,
                                                        position))
    {
        result = {position.x, position.y, position.z, 1.f};
    }
    Return(aOut, result);
}

// Model-space movement of an IK pin -> change of its offset (the same, unless the chain is pinned to the body).
void GizmoIkModelToOffset(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t chain = 0;
    RED4ext::Vector4 model{};
    RED4ext::GetParameter(aFrame, &chain);
    RED4ext::GetParameter(aFrame, &model);
    aFrame->code++;

    APM::Math::Vec3 result{model.X, model.Y, model.Z};
    const auto settings = chain >= 0 && chain < static_cast<int32_t>(APM::Pose::IkChainCount)
                              ? APM::Pose::PoseOverrides::GetIkChain(static_cast<APM::Pose::IkChain>(chain))
                              : APM::Pose::IkChainSettings{};
    if (settings.followBody || settings.followHand) // offset in the shoulder / hips frame, or the other hand's
    {
        const auto body = APM::Pose::PoseProcessor::GetIkBodyRotation(static_cast<size_t>(chain));
        result = APM::Math::Rotate(APM::Math::Conjugate(body), result);
    }
    Return(aOut, RED4ext::Vector4{result.x, result.y, result.z, 0.f});
}

// Moves the IK target of a chain by a model-space vector (meters, X right, Y forward, Z up) and pins the chain.
void GizmoMoveIk(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t chain = 0;
    RED4ext::Vector4 delta{};
    RED4ext::GetParameter(aFrame, &chain);
    RED4ext::GetParameter(aFrame, &delta);
    aFrame->code++;

    if (chain >= 0 && chain < static_cast<int32_t>(APM::Pose::IkChainCount))
    {
        const APM::Math::Vec3 model{delta.X, delta.Y, delta.Z};
        auto settings = APM::Pose::PoseOverrides::GetIkChain(static_cast<APM::Pose::IkChain>(chain));
        settings.enabled = true;
        // Following the other hand, the offset is the distance between the hands (moving the hand keeps the link).
        const float limit = settings.followHand ? 1.6f : 0.8f;
        settings.offset[0] = std::clamp(settings.offset[0] + model.x, -limit, limit);
        settings.offset[1] = std::clamp(settings.offset[1] + model.y, -limit, limit);
        settings.offset[2] = std::clamp(settings.offset[2] + model.z, -limit, limit);
        APM::Pose::PoseOverrides::SetIkChain(static_cast<APM::Pose::IkChain>(chain), settings);
        APM::Ui::PhotoModeUi::RequestRefresh();
    }
    Return(aOut, true);
}

// --- Photo Mode menu (see scripts/AdvancedPoseMod/PhotoModeUi.reds) ----------------------------------------------

void UiIsOwnAttribute(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint32_t attribute = 0;
    RED4ext::GetParameter(aFrame, &attribute);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::IsOwnAttribute(attribute));
}

void UiSetValue(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    uint32_t attribute = 0;
    float value = 0.f;
    RED4ext::GetParameter(aFrame, &attribute);
    RED4ext::GetParameter(aFrame, &value);
    aFrame->code++;
    APM::Ui::PhotoModeUi::SetValue(attribute, value);
}

void UiGetValue(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint32_t attribute = 0;
    RED4ext::GetParameter(aFrame, &attribute);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::GetValue(attribute));
}

void UiIsAttributeEnabled(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint32_t attribute = 0;
    RED4ext::GetParameter(aFrame, &attribute);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::IsAttributeEnabled(attribute));
}

void UiConsumeRefresh(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::ConsumeRefresh());
}

void UiRequestRefresh(IScriptable*, CStackFrame* aFrame, void*, int64_t)
{
    aFrame->code++;
    APM::Ui::PhotoModeUi::RequestRefresh();
}

void UiGetOptionCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint32_t attribute = 0;
    RED4ext::GetParameter(aFrame, &attribute);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::GetOptionCount(attribute));
}

void UiGetOptionLabel(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint32_t attribute = 0;
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &attribute);
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    Return(aOut, CString(APM::Ui::PhotoModeUi::GetOptionLabel(attribute, index).c_str()));
}

void UiGetOptionGroup(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    uint32_t attribute = 0;
    int32_t index = 0;
    RED4ext::GetParameter(aFrame, &attribute);
    RED4ext::GetParameter(aFrame, &index);
    aFrame->code++;
    Return(aOut, CString(APM::Ui::PhotoModeUi::GetOptionGroup(attribute, index).c_str()));
}

void UiGetSlotCount(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::GetSlotCount());
}

void UiIsSlotSaved(IScriptable*, CStackFrame* aFrame, void* aOut, int64_t)
{
    int32_t slot = 0;
    RED4ext::GetParameter(aFrame, &slot);
    aFrame->code++;
    Return(aOut, APM::Ui::PhotoModeUi::IsSlotSaved(slot));
}

// --- Registration ------------------------------------------------------------------------------------------------

struct Param
{
    const char* type;
    const char* name;
};

using Native_t = void (*)(IScriptable*, CStackFrame*, void*, int64_t);

void Register(const char* aName, Native_t aFunc, const char* aReturnType, std::initializer_list<Param> aParams)
{
    auto* rtti = RED4ext::CRTTISystem::Get();
#ifdef APM_GAME_251
    // The SDK for 2.51 declares the last argument (the return type, not used here) as a pointer: same calling convention.
    auto* func = RED4ext::CGlobalFunction::Create(aName, aName, reinterpret_cast<RED4ext::NativeFunction<void*>>(aFunc));
#else
    auto* func = RED4ext::CGlobalFunction::Create(aName, aName, aFunc);
#endif
    RED4ext::CBaseFunction::Flags flags{};
    flags.isNative = true;
    flags.isStatic = true;
    func->flags = flags;
    for (const auto& param : aParams)
    {
        func->AddParam(param.type, param.name);
    }
    if (aReturnType)
    {
        func->SetReturnType(aReturnType);
    }
    rtti->RegisterFunction(func);
}
} // namespace

namespace APM::ScriptApi
{
bool CanRegister()
{
    namespace Hashes = RED4ext::Detail::AddressHashes;
#ifdef APM_GAME_251
    constexpr uint32_t Needed[] = {Hashes::CBaseFunction_ctor, Hashes::CGlobalFunction_vtbl,
                                   Hashes::CScriptNativeFunctionMap_NextFunctionIndex,
                                   Hashes::CScriptNativeFunctionMap_NativeGlobals, Hashes::CRTTISystem_Get,
                                   Hashes::CNamePool_AddCstr, Hashes::Memory_Vault, Hashes::Memory_Vault_AllocAligned};
#else
    constexpr uint32_t Needed[] = {Hashes::CGlobalFunction_ctor, Hashes::CRTTISystem_Get, Hashes::CNamePool_AddCstr,
                                   Hashes::Memory_Vault, Hashes::Memory_Vault_AllocAligned};
#endif
    for (const uint32_t hash : Needed)
    {
        if (!SafeMemory::FindAddress(hash))
        {
            Log::Error("Address not found in this game version: hash %u", hash);
            return false;
        }
    }
    return true;
}

void Register()
{
    ::Register("APM_IsPhotoModeActive", &IsPhotoModeActive, "Bool", {});
    ::Register("APM_OnPhotoModeExit", &OnPhotoModeExit, nullptr, {});
    ::Register("APM_CharacterIsPresent", &CharacterIsPresent, "Bool", {{"Int32", "character"}});
    ::Register("APM_CharacterGetSelected", &CharacterGetSelected, "Int32", {});
    ::Register("APM_CharacterSelect", &CharacterSelect, nullptr, {{"Int32", "character"}});
    ::Register("APM_CharacterGetEntity", &CharacterGetEntity, "handle:entEntity", {{"Int32", "character"}});
    ::Register("APM_SetPlayerEntity", &SetPlayerEntity, nullptr, {{"handle:entEntity", "entity"}});
    ::Register("APM_CharacterHasEdits", &CharacterHasEdits, "Bool", {{"Int32", "character"}});
    ::Register("APM_GetBoneCount", &GetBoneCount, "Int32", {});
    ::Register("APM_GetBoneName", &GetBoneName, "CName", {{"Int32", "index"}});

    ::Register("APM_SetBoneRotation", &SetBoneRotation, "Bool",
               {{"CName", "bone"}, {"Float", "x"}, {"Float", "y"}, {"Float", "z"}});
    ::Register("APM_SetBoneTranslation", &SetBoneTranslation, "Bool",
               {{"CName", "bone"}, {"Float", "x"}, {"Float", "y"}, {"Float", "z"}});
    ::Register("APM_GetBoneRotation", &GetBoneRotation, "Vector4", {{"CName", "bone"}});
    ::Register("APM_GetBoneTranslation", &GetBoneTranslation, "Vector4", {{"CName", "bone"}});
    ::Register("APM_ResetBone", &ResetBone, nullptr, {{"CName", "bone"}});
    ::Register("APM_ResetAll", &ResetAll, nullptr, {});
    ::Register("APM_ResetBody", &ResetBody, nullptr, {});

    ::Register("APM_SetIkChain", &SetIkChain, "Bool",
               {{"CName", "chain"}, {"Bool", "enabled"}, {"Float", "x"}, {"Float", "y"}, {"Float", "z"}, {"Float", "swivel"}});
    ::Register("APM_GetIkChain", &GetIkChain, "Vector4", {{"CName", "chain"}});
    ::Register("APM_IsIkChainEnabled", &IsIkChainEnabled, "Bool", {{"CName", "chain"}});

    ::Register("APM_SetEnabled", &SetEnabled, nullptr, {{"Bool", "enabled"}});
    ::Register("APM_IsEnabled", &IsEnabled, "Bool", {});

    ::Register("APM_SavePose", &SavePose, "Bool", {{"String", "name"}});
    ::Register("APM_LoadPose", &LoadPose, "Bool", {{"String", "name"}});
    ::Register("APM_LoadPoseSection", &LoadPoseSection, "Int32", {{"String", "name"}, {"Int32", "section"}});
    ::Register("APM_GetPoseCount", &GetPoseCount, "Int32", {});
    ::Register("APM_GetPoseName", &GetPoseName, "String", {{"Int32", "index"}});
    ::Register("APM_DeletePose", &DeletePose, "Bool", {{"String", "name"}});
    ::Register("APM_SaveNewPose", &SaveNewPose, "String", {{"String", "folder"}});
    ::Register("APM_RenamePose", &RenamePose, "String", {{"String", "oldName"}, {"String", "newName"}});
    ::Register("APM_GetHandPoseCount", &GetHandPoseCount, "Int32", {});
    ::Register("APM_GetHandPoseName", &GetHandPoseName, "String", {{"Int32", "index"}});
    ::Register("APM_SaveHandPose", &SaveHandPose, "Bool", {{"String", "name"}, {"Bool", "rightHand"}});
    ::Register("APM_SaveNewHandPose", &SaveNewHandPose, "String", {{"String", "folder"}, {"Bool", "rightHand"}});
    ::Register("APM_LoadHandPose", &LoadHandPose, "Bool", {{"String", "name"}, {"Bool", "rightHand"}});
    ::Register("APM_DeleteHandPose", &DeleteHandPose, "Bool", {{"String", "name"}});
    ::Register("APM_RenameHandPose", &RenameHandPose, "String", {{"String", "oldName"}, {"String", "newName"}});
    ::Register("APM_GetBasePoseName", &GetBasePoseName, "String", {});
    ::Register("APM_PropRecordCount", &PropRecordCount, "Int32", {{"Int32", "kind"}});
    ::Register("APM_PropRecordAt", &PropRecordAt, "Uint64", {{"Int32", "kind"}, {"Int32", "index"}});
    ::Register("APM_PropRecordIsMod", &PropRecordIsMod, "Bool", {{"Uint64", "record"}});
    ::Register("APM_ModRecordsAvailable", &ModRecordsAvailable, "Bool", {});
    ::Register("APM_ScenePropsAvailable", &ScenePropsAvailable, "Bool", {});
    ::Register("APM_ScenePropSearch", &ScenePropSearch, "Int32", {{"String", "query"}, {"Int32", "max"}, {"Bool", "modsOnly"}});
    ::Register("APM_ScenePropResult", &ScenePropResult, "Int32", {{"Int32", "index"}});
    ::Register("APM_ScenePropPath", &ScenePropPath, "String", {{"Int32", "prop"}});
    ::Register("APM_ScenePropIsMod", &ScenePropIsMod, "Bool", {{"Int32", "prop"}});
    ::Register("APM_ScenePropAllowed", &ScenePropAllowed, "Bool", {{"String", "path"}});
    ::Register("APM_ScenePropExclude", &ScenePropExclude, nullptr, {{"String", "path"}});
    ::Register("APM_ObjectCrashed", &ObjectCrashed, "Bool", {{"Uint64", "record"}, {"String", "name"}});
    ::Register("APM_ObjectTryBegin", &ObjectTryBegin, "Bool", {{"Uint64", "record"}, {"String", "name"}});
    ::Register("APM_ObjectSeen", &ObjectSeen, nullptr, {{"Uint64", "record"}, {"String", "name"}, {"Bool", "created"}});
    ::Register("APM_ObjectGuardUpdate", &ObjectGuardUpdate, nullptr, {});
    ::Register("APM_ObjectGuardClear", &ObjectGuardClear, nullptr, {});
    ::Register("APM_ObjectCrashNotice", &ObjectCrashNotice, "String", {});
    ::Register("APM_ObjectTestEnabled", &ObjectTestEnabled, "Bool", {});
    ::Register("APM_ObjectTestNextGroup", &ObjectTestNextGroup, "Int32", {{"Int32", "max"}});
    ::Register("APM_ObjectTestPath", &ObjectTestPath, "String", {{"Int32", "index"}});
    ::Register("APM_ObjectTestBeginItem", &ObjectTestBeginItem, "Bool", {{"Uint64", "record"}, {"String", "name"}});
    ::Register("APM_ObjectTestResult", &ObjectTestResult, nullptr, {{"Int32", "index"}, {"String", "result"}});
    ::Register("APM_ObjectTestCancel", &ObjectTestCancel, nullptr, {});
    ::Register("APM_ObjectTestProgress", &ObjectTestProgress, "String", {});
    ::Register("APM_FavoriteCount", &FavoriteCount, "Int32", {});
    ::Register("APM_FavoriteRecord", &FavoriteRecord, "Uint64", {{"Int32", "index"}});
    ::Register("APM_FavoritePath", &FavoritePath, "String", {{"Int32", "index"}});
    ::Register("APM_FavoriteHasRecord", &FavoriteHasRecord, "Bool", {{"Uint64", "record"}});
    ::Register("APM_FavoriteHasPath", &FavoriteHasPath, "Bool", {{"String", "path"}});
    ::Register("APM_FavoriteSetRecord", &FavoriteSetRecord, nullptr, {{"Uint64", "record"}, {"Bool", "on"}});
    ::Register("APM_FavoriteSetPath", &FavoriteSetPath, nullptr, {{"String", "path"}, {"Bool", "on"}});
    ::Register("APM_SetSceneProp", &SetSceneProp, nullptr, {{"Int32", "character"}, {"Bool", "rightHand"}, {"String", "path"}});
    ::Register("APM_GetSceneProp", &GetSceneProp, "String", {{"Int32", "character"}, {"Bool", "rightHand"}});
    ::Register("APM_CharacterHandSlotPosition", &CharacterHandSlotPosition, "Vector4", {{"Int32", "character"}, {"Bool", "rightHand"}});
    ::Register("APM_CharacterHandSlotRotation", &CharacterHandSlotRotation, "Quaternion", {{"Int32", "character"}, {"Bool", "rightHand"}});
    ::Register("APM_RecordFromNumber", &RecordFromNumber, "TweakDBID", {{"Uint64", "number"}});
    ::Register("APM_ItemKnownWithoutModel", &ItemKnownWithoutModel, "Bool", {{"Uint64", "record"}});
    ::Register("APM_ItemMarkWithoutModel", &ItemMarkWithoutModel, nullptr, {{"Uint64", "record"}});
    ::Register("APM_ItemVisibleMeshes", &ItemVisibleMeshes, "Int32", {{"handle:entEntity", "item"}});
    ::Register("APM_SetHandProp", &SetHandProp, nullptr, {{"Bool", "rightHand"}, {"Uint64", "record"}});
    ::Register("APM_GetHandProp", &GetHandProp, "Uint64", {{"Bool", "rightHand"}});
    ::Register("APM_HistoryCheckpoint", &HistoryCheckpoint, nullptr, {});
    ::Register("APM_Undo", &HistoryUndo, "Bool", {});
    ::Register("APM_Redo", &HistoryRedo, "Bool", {});
    ::Register("APM_CanUndo", &HistoryCanUndo, "Bool", {});
    ::Register("APM_CanRedo", &HistoryCanRedo, "Bool", {});
    ::Register("APM_PollHotkey", &PollHotkey, "Int32", {});
    ::Register("APM_SessionGet", &SessionGet, "Float", {{"String", "key"}, {"Float", "fallback"}});
    ::Register("APM_SessionSet", &SessionSet, nullptr, {{"String", "key"}, {"Float", "value"}});
    ::Register("APM_IsAltDown", &IsAltDown, "Bool", {});
    ::Register("APM_IsModifierDown", &IsModifierDown, "Bool", {});
    ::Register("APM_IsRightMouseDown", &IsRightMouseDown, "Bool", {});
    ::Register("APM_IsLeftMouseDown", &IsLeftMouseDown, "Bool", {});
    ::Register("APM_MirrorParts", &MirrorParts, "Int32", {{"Bool", "fromLeft"}, {"String", "group"}});
    ::Register("APM_ApplyHandPreset", &ApplyHandPreset, "Bool", {{"Bool", "rightHand"}, {"Int32", "preset"}});
    ::Register("APM_SetMirror", &SetMirror, nullptr, {{"Bool", "mirror"}});
    ::Register("APM_IsMirror", &IsMirror, "Bool", {});
    ::Register("APM_SetLimits", &SetLimits, nullptr, {{"Bool", "limits"}});
    ::Register("APM_AreLimitsOn", &AreLimitsOn, "Bool", {});
    ::Register("APM_SetNeutralPose", &SetNeutralPose, "Bool", {{"Bool", "armsDown"}, {"Bool", "bodyOnly"}});
    ::Register("APM_GizmoAimPart", &GizmoAimPart, "Bool", {{"Int32", "part"}, {"Vector4", "modelTarget"}});
    ::Register("APM_SetCameraModel", &SetCameraModel, nullptr,
               {{"Int32", "character"}, {"Vector4", "position"}, {"Vector4", "forward"}, {"Vector4", "up"}});
    ::Register("APM_CharacterGetComponent", &CharacterGetComponent, "handle:entIPlacedComponent", {{"Int32", "character"}});
    ::Register("APM_FaceAvailable", &FaceAvailable, "Bool", {});
    ::Register("APM_FacePoseCount", &FacePoseCount, "Int32", {});
    ::Register("APM_FacePoseName", &FacePoseName, "String", {{"Int32", "pose"}});
    ::Register("APM_FacePoseZone", &FacePoseZone, "String", {{"Int32", "pose"}});
    ::Register("APM_FacePoseSide", &FacePoseSide, "String", {{"Int32", "pose"}});
    ::Register("APM_FacePoseMirror", &FacePoseMirror, "Int32", {{"Int32", "pose"}});
    ::Register("APM_FaceSetLinked", &FaceSetLinked, nullptr, {{"Bool", "linked"}});
    ::Register("APM_FaceIsLinked", &FaceIsLinked, "Bool", {});
    ::Register("APM_FaceSetUnlocked", &FaceSetUnlocked, nullptr, {{"Bool", "unlocked"}});
    ::Register("APM_FaceIsEdited", &FaceIsEdited, "Bool", {{"Int32", "pose"}});
    ::Register("APM_FaceResetPose", &FaceResetPose, nullptr, {{"Int32", "pose"}});
    ::Register("APM_FaceReset", &FaceReset, nullptr, {});
    ::Register("APM_FaceGetLoadedName", &FaceGetLoadedName, "String", {});
    ::Register("APM_FaceReloadList", &FaceReloadList, nullptr, {});
    ::Register("APM_FaceListCount", &FaceListCount, "Int32", {});
    ::Register("APM_FaceListName", &FaceListName, "String", {{"Int32", "index"}});
    ::Register("APM_FaceSave", &FaceSave, "Bool", {{"String", "name"}});
    ::Register("APM_FaceSaveNew", &FaceSaveNew, "String", {{"String", "folder"}});
    ::Register("APM_FaceLoad", &FaceLoad, "Bool", {{"String", "name"}});
    ::Register("APM_FaceDelete", &FaceDelete, "Bool", {{"String", "name"}});
    ::Register("APM_FaceRename", &FaceRename, "String", {{"String", "oldName"}, {"String", "newName"}});
    ::Register("APM_IsReady", &IsReady, "Bool", {});
    ::Register("APM_IsPlayerPosed", &IsPlayerPosed, "Bool", {});
    ::Register("APM_OpenFolder", &OpenFolder, "Bool", {{"Int32", "kind"}, {"String", "folder"}});
    ::Register("APM_SetWheelCapture", &SetWheelCapture, nullptr, {{"Bool", "capture"}});
    ::Register("APM_ConsumeWheel", &ConsumeWheel, "Int32", {});
    ::Register("APM_GetViewportSize", &GetViewportSize, "Vector4", {});
    ::Register("APM_TextEntryBegin", &TextEntryBegin, "Bool", {{"String", "text"}});
    ::Register("APM_TextEntryBeginPath", &TextEntryBeginPath, "Bool", {{"String", "text"}});
    ::Register("APM_TextEntryEnd", &TextEntryEnd, nullptr, {});
    ::Register("APM_TextEntryGetState", &TextEntryGetState, "Int32", {});
    ::Register("APM_TextEntryGetText", &TextEntryGetText, "String", {});

    ::Register("APM_LogInfo", &LogInfo, "Bool", {{"String", "text"}});
    ::Register("APM_LogEnabled", &LogEnabled, "Bool", {});
    ::Register("APM_PrefGet", &PrefGet, "Float", {{"String", "key"}, {"Float", "fallback"}});
    ::Register("APM_PrefSet", &PrefSet, "Bool", {{"String", "key"}, {"Float", "value"}});

    ::Register("APM_GizmoGetPartPosition", &GizmoGetPartPosition, "Vector4", {{"Int32", "part"}});
    ::Register("APM_GizmoGetPartMarker", &GizmoGetPartMarker, "Vector4", {{"Int32", "part"}});
    ::Register("APM_GizmoGetPartTip", &GizmoGetPartTip, "Vector4", {{"Int32", "part"}});
    ::Register("APM_GizmoGetPartIkChain", &GizmoGetPartIkChain, "Int32", {{"Int32", "part"}});
    ::Register("APM_GizmoGetPartSwivelChain", &GizmoGetPartSwivelChain, "Int32", {{"Int32", "part"}});
    ::Register("APM_GizmoIsIkActive", &GizmoIsIkActive, "Bool", {{"Int32", "chain"}});
    ::Register("APM_GizmoGetChainJoint", &GizmoGetChainJoint, "Vector4", {{"Int32", "chain"}, {"Int32", "joint"}});
    ::Register("APM_GizmoIsPartLocked", &GizmoIsPartLocked, "Bool", {{"Int32", "part"}});
    ::Register("APM_GizmoIsPartDetail", &GizmoIsPartDetail, "Bool", {{"Int32", "part"}});
    ::Register("APM_GizmoGetPartAxis", &GizmoGetPartAxis, "Vector4", {{"Int32", "part"}, {"Int32", "axis"}});
    ::Register("APM_GizmoGetPartForward", &GizmoGetPartForward, "Vector4", {{"Int32", "part"}});
    ::Register("APM_GizmoGetPartParent", &GizmoGetPartParent, "Vector4", {{"Int32", "part"}});
    ::Register("APM_GizmoIkModelToOffset", &GizmoIkModelToOffset, "Vector4", {{"Int32", "chain"}, {"Vector4", "modelDelta"}});
    ::Register("APM_GizmoMovePart", &GizmoMovePart, "Bool", {{"Int32", "part"}, {"Vector4", "modelDelta"}});
    ::Register("APM_GizmoCanMovePart", &GizmoCanMovePart, "Bool", {{"Int32", "part"}});
    ::Register("APM_GizmoGetPartRotation", &GizmoGetPartRotation, "Quaternion", {{"Int32", "part"}});
    ::Register("APM_PhysicsRevision", &PhysicsRevision, "Int32", {});
    ::Register("APM_PartSkeleton", &PartSkeleton, "String", {{"Int32", "part"}});
    ::Register("APM_PartChain", &PartChain, "String", {{"Int32", "part"}});
    ::Register("APM_PartChainIndex", &PartChainIndex, "Int32", {{"Int32", "part"}});
    ::Register("APM_PartKeepsPhysics", &PartKeepsPhysics, "Bool", {{"Int32", "part"}});
    ::Register("APM_PartSetKeepsPhysics", &PartSetKeepsPhysics, nullptr, {{"Int32", "part"}, {"Bool", "keep"}});
    ::Register("APM_PartCategory", &PartCategory, "Int32", {{"Int32", "part"}});
    ::Register("APM_PartIsSupport", &PartIsSupport, "Bool", {{"Int32", "part"}});
    ::Register("APM_PartPin", &PartPin, "Int32", {{"Int32", "part"}});
    ::Register("APM_PartSetPin", &PartSetPin, nullptr, {{"Int32", "part"}, {"Int32", "pin"}});
    ::Register("APM_ChainSetMode", &ChainSetMode, nullptr, {{"Int32", "mode"}});
    ::Register("APM_PartHasLinkedChains", &PartHasLinkedChains, "Bool", {{"Int32", "part"}});
    ::Register("APM_PartFollowWeight", &PartFollowWeight, "Float", {{"Int32", "part"}, {"Int32", "other"}});
    ::Register("APM_PartGroupEdited", &PartGroupEdited, "Bool", {{"Int32", "part"}});
    ::Register("APM_ResetPhysics", &ResetPhysics, nullptr, {{"Int32", "category"}});
    ::Register("APM_GizmoMoveIk", &GizmoMoveIk, "Bool", {{"Int32", "chain"}, {"Vector4", "modelDelta"}});
    ::Register("APM_GizmoGetEntity", &GizmoGetEntity, "handle:entEntity", {});
    ::Register("APM_GizmoRotatePart", &GizmoRotatePart, "Bool",
               {{"Int32", "part"}, {"Vector4", "modelAxis"}, {"Float", "degrees"}});
    ::Register("APM_GizmoGetComponent", &GizmoGetComponent, "handle:entIPlacedComponent", {});

    ::Register("APM_UiIsOwnAttribute", &UiIsOwnAttribute, "Bool", {{"Uint32", "attribute"}});
    ::Register("APM_UiSetValue", &UiSetValue, nullptr, {{"Uint32", "attribute"}, {"Float", "value"}});
    ::Register("APM_UiGetValue", &UiGetValue, "Float", {{"Uint32", "attribute"}});
    ::Register("APM_UiIsAttributeEnabled", &UiIsAttributeEnabled, "Bool", {{"Uint32", "attribute"}});
    ::Register("APM_UiConsumeRefresh", &UiConsumeRefresh, "Bool", {});
    ::Register("APM_UiRequestRefresh", &UiRequestRefresh, nullptr, {});
    ::Register("APM_UiGetOptionCount", &UiGetOptionCount, "Int32", {{"Uint32", "attribute"}});
    ::Register("APM_UiGetOptionLabel", &UiGetOptionLabel, "String", {{"Uint32", "attribute"}, {"Int32", "index"}});
    ::Register("APM_UiIsPartEdited", &UiIsPartEdited, "Bool", {{"Int32", "part"}});
    ::Register("APM_UiGetOptionGroup", &UiGetOptionGroup, "String", {{"Uint32", "attribute"}, {"Int32", "index"}});
    ::Register("APM_UiGetSlotCount", &UiGetSlotCount, "Int32", {});
    ::Register("APM_UiIsSlotSaved", &UiIsSlotSaved, "Bool", {{"Int32", "slot"}});

    Log::Info("Script API registered");
}
} // namespace APM::ScriptApi
