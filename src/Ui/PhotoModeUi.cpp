#include "Ui/PhotoModeUi.hpp"

#include "Core/Log.hpp"
#include "Core/NamedFiles.hpp"
#include "Core/Runtime.hpp"
#include "Math/Vec3.hpp"
#include "Pose/ChainLayout.hpp"
#include "Pose/Characters.hpp"
#include "Pose/FacePoses.hpp"
#include "Pose/GizmoState.hpp"
#include "Pose/JointLimits.hpp"
#include "Pose/LookAtCamera.hpp"
#include "Pose/PoseOverrides.hpp"
#include "Pose/PoseProcessor.hpp"
#include "Pose/TargetRegistry.hpp"
#include "Ui/BoneCatalog.hpp"
#include "Pose/PhysicsBones.hpp"

#include <nlohmann/json.hpp>

#include <RED4ext/CName.hpp>
#include <string_view>

#include <Windows.h>

#include <algorithm>
#include <string_view>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
using namespace APM;
using namespace APM::Ui::PhotoModeUi;

constexpr int32_t SlotCount = 10;
constexpr const char* IkLimbLabels[] = {"Left hand", "Right hand", "Left foot", "Right foot"};
constexpr const char* IkPinLabels[] = {"Off", "World", "Body", "Hand"};

// Mirror mode: every edit of a left / right part is copied, mirrored, to the same part on the other side.
std::atomic<bool> g_mirror{false};
std::atomic<bool> g_faceLinked{true};
std::atomic<bool> g_faceUnlocked{false}; // face rows up to 400% instead of 100%
// Last focus distance set for the eyes (cm), used when their lines of sight do not cross.
float g_eyeFocus = 150.f;
float g_shownEyeFocus = 0.f; // focus distance shown (cm), eased; 0 = not measured yet
void MirrorCurrentPart();
void MirrorCurrentChain();
void MirrorPhysicsChain(const Ui::CatalogEntry& aEntry);

// Hair and clothes: bones of the connected chains that move along with the edited one.
std::atomic<Pose::ChainLayout::Mode> g_chainMode{Pose::ChainLayout::Mode::All};
uint32_t g_physicsRevision = 0; // of the physics entries in the catalog (RefreshPhysicsParts)
std::vector<Pose::ChainLayout::Follower> GroupFollowers(int32_t aPart, bool aSkipPinned = true);
void ApplyAnglesToGroup(const std::array<float, 3>& aAngles);
void ResetCurrentGroup();
constexpr const char* ActionLabels[] = {"-", "Apply"};

// Distances are shown in centimeters: the game's sliders only update live with whole-number steps.
constexpr float CentimetersPerMeter = 100.f;

// Main-thread state (natives are called from redscript on the game thread).
int32_t g_bodyPart = 0;
int32_t g_ikLimb = 0;
int32_t g_slot = 0; // 0-based slot index
std::atomic<bool> g_refresh{true};

const Ui::CatalogEntry& CurrentEntry()
{
    const auto& catalog = Ui::GetBoneCatalog();
    return catalog[std::clamp<int32_t>(g_bodyPart, 0, static_cast<int32_t>(catalog.size()) - 1)];
}

Pose::IkChain CurrentChain()
{
    return static_cast<Pose::IkChain>(std::clamp<int32_t>(g_ikLimb, 0, Pose::IkChainCount - 1));
}

std::string SlotName(int32_t aSlot)
{
    char name[16]{};
    std::snprintf(name, sizeof(name), "slot_%02d", aSlot);
    return name;
}

bool SlotExists(int32_t aSlot)
{
    std::error_code ec;
    return std::filesystem::exists(Pose::PoseOverrides::GetPoseDirectory() / (SlotName(aSlot) + ".json"), ec);
}

bool Same(float a, float b)
{
    return std::abs(a - b) < 1e-4f;
}

std::array<float, 3> CurrentAngles()
{
    std::array<float, 3> angles{};
    Pose::PoseOverrides::GetUiAngles(CurrentEntry().bones.front(), angles);
    return angles;
}

std::array<float, 3> CurrentTranslation()
{
    std::array<float, 3> translation{};
    Pose::PoseOverrides::GetTranslation(CurrentEntry().bones.front(), translation);
    return translation;
}

// Panel axes of a bone; a group (Pose/PhysicsBones) uses those of the chest, the bone its members hang from.
bool GetPanelAxes(const char* aBone, Math::Vec3& aBend1, Math::Vec3& aBend2, Math::Vec3& aTwist)
{
    const bool group = Pose::PhysicsBones::IsGroupBone(aBone);
    return Pose::TargetRegistry::GetBoneAxes(RED4ext::CName(group ? "Spine3" : aBone).hash, aBend1, aBend2, aTwist);
}

// Physics bones (hair, clothes, breasts) move a few centimeters at most.
constexpr float PhysicsMaxOffset = 0.15f;

// aSwapBends: fingers point sideways like the arms, but for them "bend forward / back" must be the curl
// (rotation around the forward axis) and "bend sideways" the spread (rotation around the vertical axis).
Math::Quat AnglesToRotation(const char* aBone, const std::array<float, 3>& aAngles, bool aSwapBends)
{
    Math::Vec3 bend1;
    Math::Vec3 bend2;
    Math::Vec3 twist;
    if (!GetPanelAxes(aBone, bend1, bend2, twist))
    {
        // Main skeleton not available yet: fall back to the bone's raw local axes.
        return Math::FromEulerXYZDegrees(aAngles[0], aAngles[1], aAngles[2]);
    }
    if (aSwapBends)
    {
        std::swap(bend1, bend2);
    }
    const auto q1 = Math::FromAxisAngle(bend1, Math::DegToRad(aAngles[0]));
    const auto q2 = Math::FromAxisAngle(bend2, Math::DegToRad(aAngles[1]));
    const auto q3 = Math::FromAxisAngle(twist, Math::DegToRad(aAngles[2]));
    return Math::Normalize(Math::Mul(Math::Mul(q1, q2), q3));
}

bool RotationToAngles(const char* aBone, const Math::Quat& q, bool aSwapBends, std::array<float, 3>& aOut);

constexpr const char* IkChainEnds[] = {"LeftHand", "RightHand", "LeftFoot", "RightFoot"};

bool IsPinnedChainEnd(std::string_view aBone)
{
    for (size_t c = 0; c < 4; ++c)
    {
        if (aBone == IkChainEnds[c] && Pose::PoseOverrides::GetIkChain(static_cast<Pose::IkChain>(c)).enabled)
        {
            return true;
        }
    }
    return false;
}

// Photo Mode's "Look at camera" turns these bones itself: they cannot be edited while it is on (eyes; head and neck;
// the back, from the lower back, and chest for the torso).
bool IsLookAtLockedBone(std::string_view aBone)
{
    const int32_t reach = Pose::LookAtCamera::Reach(Pose::Characters::Selected());
    if (reach >= 1 && (aBone == "LeftEye" || aBone == "RightEye"))
    {
        return true;
    }
    if (reach >= 2 && (aBone == "Head" || aBone == "Neck" || aBone == "Neck1"))
    {
        return true;
    }
    return reach >= 3 && (aBone == "Spine" || aBone == "Spine1" || aBone == "Spine2" || aBone == "Spine3");
}

bool IsLookAtLockedEntry(const Ui::CatalogEntry& aEntry)
{
    return std::any_of(aEntry.bones.begin(), aEntry.bones.end(), [](const char* aBone) { return IsLookAtLockedBone(aBone); });
}

// The edit (anim * edit = final local rotation) kept within the bone's natural range (Pose/JointLimits).
bool g_noLimits = false; // hand presets: their rotations are natural already, store them as they are

Math::Quat LimitEdit(const char* aBone, const Math::Quat& aEdit, bool aSwapBends)
{
    if (g_noLimits || !Pose::JointLimits::HasRange(aBone) || IsPinnedChainEnd(aBone))
    {
        return aEdit;
    }
    Math::Quat animated{};
    Math::Vec3 unused{};
    if (!Pose::GizmoState::GetAnimatedLocal(RED4ext::CName(aBone).hash, animated, unused))
    {
        return aEdit;
    }
    const Math::Quat wanted = Math::Mul(animated, aEdit);
    const Math::Quat limited = Pose::JointLimits::LimitLocal(aBone, wanted, animated, aSwapBends);
    const float dot = limited.i * wanted.i + limited.j * wanted.j + limited.k * wanted.k + limited.r * wanted.r;
    if (std::abs(dot) >= 0.999999f)
    {
        return aEdit;
    }
    return Math::Normalize(Math::Mul(Math::Conjugate(animated), limited));
}

bool IsWithinLimits(const char* aBone, const Math::Quat& aEdit, bool aSwapBends)
{
    const Math::Quat limited = LimitEdit(aBone, aEdit, aSwapBends);
    return std::abs(limited.i * aEdit.i + limited.j * aEdit.j + limited.k * aEdit.k + limited.r * aEdit.r) >= 0.999999f;
}

// Stores an edit given as UI angles, within the joint limits (the stored angles follow the limited rotation).
void StoreEdit(const char* aBone, std::array<float, 3> aAngles, bool aSwapBends)
{
    if (IsLookAtLockedBone(aBone))
    {
        return;
    }
    const Math::Quat wanted = AnglesToRotation(aBone, aAngles, aSwapBends);
    const Math::Quat limited = LimitEdit(aBone, wanted, aSwapBends);
    const float dot = limited.i * wanted.i + limited.j * wanted.j + limited.k * wanted.k + limited.r * wanted.r;
    if (std::abs(dot) < 0.999999f)
    {
        std::array<float, 3> angles{};
        if (RotationToAngles(aBone, limited, aSwapBends, angles))
        {
            for (auto& angle : angles)
            {
                angle = std::clamp(angle, -180.f, 180.f);
            }
            aAngles = angles;
        }
    }
    Pose::PoseOverrides::SetRotationQuat(aBone, limited, aAngles);
}


// The pin of the current chain switches between world and body: convert its offset and the hand / foot rotation so
// that nothing moves on screen.
void KeepPinnedEndInPlace(Pose::IkChainSettings& aSettings)
{
    const auto chain = CurrentChain();
    Pose::PoseProcessor::IkFrame frame;
    if (!Pose::PoseProcessor::GetIkFrame(static_cast<size_t>(chain), frame))
    {
        return;
    }
    const Math::Vec3 offset{aSettings.offset[0], aSettings.offset[1], aSettings.offset[2]};
    Math::Vec3 converted;
    Math::Quat worldChange; // applied to the hand / foot's world rotation by the switch, to undo
    if (aSettings.followBody)
    {
        // World -> body: same target, expressed relative to the shoulder / hips.
        const Math::Vec3 target = frame.originalEnd + offset;
        converted = Math::Rotate(Math::Conjugate(frame.body), target - frame.currentParent) - frame.originalEnd +
                    frame.originalParent;
        worldChange = Math::Conjugate(frame.body);
    }
    else
    {
        const Math::Vec3 target =
            frame.currentParent + Math::Rotate(frame.body, frame.originalEnd + offset - frame.originalParent);
        converted = target - frame.originalEnd;
        worldChange = frame.body;
    }
    aSettings.offset = {converted.x, converted.y, converted.z};

    // Hand / foot edit O: world rotation = (body) * original * O. Keep it: O' = original^-1 * change * original * O.
    const char* bone = IkChainEnds[static_cast<size_t>(chain)];
    std::array<float, 3> angles{};
    Pose::PoseOverrides::GetUiAngles(bone, angles);
    const Math::Quat edit = AnglesToRotation(bone, angles, false);
    const Math::Quat updated = Math::Normalize(Math::Mul(
        Math::Mul(Math::Mul(Math::Conjugate(frame.originalEndRotation), worldChange), frame.originalEndRotation), edit));
    std::array<float, 3> updatedAngles{};
    if (RotationToAngles(bone, updated, false, updatedAngles))
    {
        for (auto& angle : updatedAngles)
        {
            angle = std::clamp(angle, -180.f, 180.f);
        }
        Pose::PoseOverrides::SetRotationQuat(bone, AnglesToRotation(bone, updatedAngles, false), updatedAngles);
    }
}

constexpr const char* IkChainParents[] = {"LeftShoulder", "RightShoulder", "Hips", "Hips"};

// The pin of the current chain is turned on: pin the hand / foot where it is shown now (after the edits above it),
// instead of where the animation had it.
void PinAtCurrentPlace(Pose::IkChainSettings& aSettings, size_t aChain = static_cast<size_t>(CurrentChain()))
{
    const auto chain = aChain;
    const char* end = IkChainEnds[chain];
    const uint64_t endHash = RED4ext::CName(end).hash;
    const uint64_t parentHash = RED4ext::CName(IkChainParents[chain]).hash;
    Math::Vec3 currentEnd{};
    Math::Quat currentEndRotation{};
    Math::Vec3 originalEnd{};
    Math::Quat originalEndRotation{};
    Math::Vec3 currentParent{};
    Math::Quat currentParentRotation{};
    Math::Vec3 originalParent{};
    Math::Quat originalParentRotation{};
    if (!Pose::GizmoState::GetBoneModelPosition(endHash, currentEnd) ||
        !Pose::GizmoState::GetBoneModelRotation(endHash, currentEndRotation) ||
        !Pose::GizmoState::GetAnimatedModel(endHash, originalEnd, originalEndRotation) ||
        !Pose::GizmoState::GetBoneModelPosition(parentHash, currentParent) ||
        !Pose::GizmoState::GetBoneModelRotation(parentHash, currentParentRotation) ||
        !Pose::GizmoState::GetAnimatedModel(parentHash, originalParent, originalParentRotation))
    {
        return;
    }
    // Same frame the solver uses (see PoseProcessor: target and hand rotation, world or body).
    const Math::Quat body = Math::Normalize(Math::Mul(currentParentRotation, Math::Conjugate(originalParentRotation)));
    Math::Vec3 offset;
    Math::Quat handWorld = currentEndRotation;
    if (aSettings.followBody)
    {
        offset = Math::Rotate(Math::Conjugate(body), currentEnd - currentParent) - originalEnd + originalParent;
        handWorld = Math::Mul(Math::Conjugate(body), currentEndRotation);
    }
    else
    {
        offset = currentEnd - originalEnd;
    }
    aSettings.offset = {offset.x, offset.y, offset.z};
    aSettings.swivel = 0.f; // the solver keeps the elbow / knee where the pose has it

    // Hand / foot edit O: pinned world rotation = (body) * original * O.
    const Math::Quat edit = Math::Normalize(Math::Mul(Math::Conjugate(originalEndRotation), handWorld));
    std::array<float, 3> angles{};
    if (RotationToAngles(end, edit, false, angles))
    {
        for (auto& angle : angles)
        {
            angle = std::clamp(angle, -180.f, 180.f);
        }
        Pose::PoseOverrides::SetRotationQuat(end, AnglesToRotation(end, angles, false), angles);
    }
}

// The current hand starts following the other hand: its place and turn now, in the frame of the other hand's item slot
// (the item it holds moves and turns the hand along) or of the other hand itself when that slot is not by the hand.
bool LinkToOtherHand(Pose::IkChainSettings& aSettings, size_t aChain)
{
    if (aChain > 1)
    {
        return false;
    }
    const bool leftLeads = aChain == 1;
    const char* end = IkChainEnds[aChain];
    const uint64_t endHash = RED4ext::CName(end).hash;
    const uint64_t leaderHandHash = RED4ext::CName(leftLeads ? "LeftHand" : "RightHand").hash;
    const uint64_t slotHash = RED4ext::CName(leftLeads ? "WeaponLeft" : "WeaponRight").hash;
    Math::Vec3 hand{};
    Math::Quat handRotation{};
    Math::Vec3 leaderHand{};
    Math::Quat leaderHandRotation{};
    if (!Pose::GizmoState::GetBoneModelPosition(endHash, hand) ||
        !Pose::GizmoState::GetBoneModelRotation(endHash, handRotation) ||
        !Pose::GizmoState::GetBoneModelPosition(leaderHandHash, leaderHand) ||
        !Pose::GizmoState::GetBoneModelRotation(leaderHandHash, leaderHandRotation))
    {
        return false;
    }
    Math::Vec3 frame = leaderHand;
    Math::Quat frameRotation = leaderHandRotation;
    Math::Vec3 slot{};
    Math::Quat slotRotation{};
    // Some poses animate the item slot away from the hand: then the hand is the frame.
    constexpr float MaxSlotDistance = 0.3f;
    const bool useSlot = Pose::GizmoState::GetBoneModelPosition(slotHash, slot) &&
                         Pose::GizmoState::GetBoneModelRotation(slotHash, slotRotation) &&
                         Math::Length(slot - leaderHand) < MaxSlotDistance;
    if (useSlot)
    {
        frame = slot;
        frameRotation = slotRotation;
    }
    const Math::Vec3 offset = Math::Rotate(Math::Conjugate(frameRotation), hand - frame);
    std::array<float, 3> angles{};
    Pose::PoseOverrides::GetUiAngles(end, angles);
    const Math::Quat edit = AnglesToRotation(end, angles, false);
    // Solver: hand world rotation = frame * linkRotation * edit.
    aSettings.linkRotation = Math::Normalize(
        Math::Mul(Math::Mul(Math::Conjugate(frameRotation), handRotation), Math::Conjugate(edit)));
    aSettings.offset = {offset.x, offset.y, offset.z};
    aSettings.linkHand = !useSlot;
    return true;
}

// The pin of the current chain is turned off: the arm / leg keeps the pose the IK gave it, as plain rotations
// (Reset part puts it back).
void BakeChainPose()
{
    constexpr const char* chainBones[4][3] = {{"LeftArm", "LeftForeArm", "LeftHand"},
                                              {"RightArm", "RightForeArm", "RightHand"},
                                              {"LeftUpLeg", "LeftLeg", "LeftFoot"},
                                              {"RightUpLeg", "RightLeg", "RightFoot"}};
    for (const char* bone : chainBones[static_cast<size_t>(CurrentChain())])
    {
        const uint64_t hash = RED4ext::CName(bone).hash;
        Math::Quat finalLocal{};
        Math::Quat animated{};
        Math::Vec3 unused{};
        if (!Pose::GizmoState::GetFinalLocal(hash, finalLocal, unused) ||
            !Pose::GizmoState::GetAnimatedLocal(hash, animated, unused))
        {
            continue;
        }
        const Math::Quat edit = Math::Normalize(Math::Mul(Math::Conjugate(animated), finalLocal));
        std::array<float, 3> angles{};
        if (RotationToAngles(bone, edit, false, angles))
        {
            Pose::PoseOverrides::SetRotationQuat(bone, edit, angles);
        }
    }
}

bool UsesFingerAxes(const Ui::CatalogEntry& aEntry)
{
    return aEntry.mode == Ui::EntryMode::Curl || aEntry.mode == Ui::EntryMode::FingerSegment;
}

void ApplyAngles(const std::array<float, 3>& aAngles)
{
    const auto& entry = CurrentEntry();
    const float curlChange = aAngles[0] - CurrentAngles()[0];
    for (size_t i = 0; i < entry.bones.size(); ++i)
    {
        std::array<float, 3> angles = aAngles;
        if (entry.mode == Ui::EntryMode::Curl && i > 0)
        {
            // Only the curl reaches the outer finger segments, as a change: their own edits (close-up gizmos) stay.
            std::array<float, 3> segment{};
            Pose::PoseOverrides::GetUiAngles(entry.bones[i], segment);
            angles = segment;
            angles[0] = std::clamp(segment[0] + curlChange, -180.f, 180.f);
        }
        const bool isFinger = UsesFingerAxes(entry);
        StoreEdit(entry.bones[i], angles, isFinger);
    }
}

// Euler decomposition q = Rx(a) * Ry(b) * Rz(c) for a right-handed orthonormal basis (x, y, z); degrees.
std::array<float, 3> DecomposeXYZ(const Math::Quat& q, const Math::Vec3& x, const Math::Vec3& y, const Math::Vec3& z)
{
    const Math::Vec3 rx = Math::Rotate(q, x);
    const Math::Vec3 ry = Math::Rotate(q, y);
    const Math::Vec3 rz = Math::Rotate(q, z);
    // m[i][j] = axis_i . (q * axis_j)
    const float m00 = Math::Dot(x, rx);
    const float m01 = Math::Dot(x, ry);
    const float m02 = Math::Dot(x, rz);
    const float m12 = Math::Dot(y, rz);
    const float m22 = Math::Dot(z, rz);
    constexpr float RadToDeg = 57.29577951308232f;
    const float b = std::asin(std::clamp(m02, -1.f, 1.f));
    const float a = std::atan2(-m12, m22);
    const float c = std::atan2(-m01, m00);
    return {a * RadToDeg, b * RadToDeg, c * RadToDeg};
}

// UI angles (bend1, bend2, twist) that produce the local rotation q, inverse of AnglesToRotation.
bool RotationToAngles(const char* aBone, const Math::Quat& q, bool aSwapBends, std::array<float, 3>& aOut)
{
    Math::Vec3 bend1;
    Math::Vec3 bend2;
    Math::Vec3 twist;
    if (!GetPanelAxes(aBone, bend1, bend2, twist))
    {
        return false;
    }
    if (aSwapBends)
    {
        std::swap(bend1, bend2);
    }
    // The decomposition needs a right-handed basis: when (bend1, bend2, twist) is left-handed (fingers, left limbs)
    // use the negated twist axis and negate the twist angle back.
    if (Math::Dot(Math::Cross(bend1, bend2), twist) >= 0.f)
    {
        aOut = DecomposeXYZ(q, bend1, bend2, twist);
        return true;
    }
    const auto angles = DecomposeXYZ(q, bend1, bend2, twist * -1.f);
    aOut = {angles[0], angles[1], -angles[2]};
    return true;
}

// Eyes: no twist, and they turn at most this far from where the animation points them (like the game's own look-at).
constexpr float EyeMaxDegrees = 30.f;

bool IsEyeEntry(const APM::Ui::CatalogEntry& aEntry)
{
    const std::string label = aEntry.label;
    return label == "Eyes (both)" || label == "Left eye" || label == "Right eye";
}

// "Eyes (both)": the third row is the focus distance (how far the eyes look; nearer = more converged).
bool IsBothEyes()
{
    return std::string(CurrentEntry().label) == "Eyes (both)";
}

constexpr float EyeFocusMin = 10.f;   // cm
constexpr float EyeFocusMax = 1000.f; // cm

// Point between the eyes, the direction they look and how far their lines of sight meet (cm).
bool GetEyeFocus(Math::Vec3& aMiddle, Math::Vec3& aDirection, float& aDistance)
{
    const uint64_t leftHash = RED4ext::CName("LeftEye").hash;
    const uint64_t rightHash = RED4ext::CName("RightEye").hash;
    Math::Vec3 left{};
    Math::Vec3 right{};
    Math::Quat leftRotation{};
    Math::Quat rightRotation{};
    Math::Vec3 leftForward{};
    Math::Vec3 rightForward{};
    if (!Pose::GizmoState::GetBoneModelPosition(leftHash, left) || !Pose::GizmoState::GetBoneModelPosition(rightHash, right) ||
        !Pose::GizmoState::GetBoneModelRotation(leftHash, leftRotation) ||
        !Pose::GizmoState::GetBoneModelRotation(rightHash, rightRotation) ||
        !Pose::TargetRegistry::GetBoneReferenceForward(leftHash, leftForward) ||
        !Pose::TargetRegistry::GetBoneReferenceForward(rightHash, rightForward))
    {
        return false;
    }
    const Math::Vec3 gl = Math::Normalize(Math::Rotate(leftRotation, leftForward));
    const Math::Vec3 gr = Math::Normalize(Math::Rotate(rightRotation, rightForward));
    aMiddle = (left + right) * 0.5f;
    aDirection = Math::Normalize(gl + gr);
    aDistance = g_shownEyeFocus > 0.f ? g_shownEyeFocus : g_eyeFocus;
    const Math::Vec3 w = left - right;
    const float b = Math::Dot(gl, gr);
    const float d = Math::Dot(gl, w);
    const float e = Math::Dot(gr, w);
    const float denom = 1.f - b * b;
    // Only when the lines of sight clearly converge (at least ~1 degree): with nearly parallel eyes the animation's
    // small eye movements made the meeting point jump (test 31/10); the last distance stays, eased towards the new one.
    if (denom > 3e-4f)
    {
        const float sl = (b * e - d) / denom;
        const float sr = (e - b * d) / denom;
        if (sl > 0.05f && sr > 0.05f)
        {
            const Math::Vec3 meet = (left + gl * sl + right + gr * sr) * 0.5f;
            const float measured = std::clamp(Math::Length(meet - aMiddle) * CentimetersPerMeter, EyeFocusMin, EyeFocusMax);
            g_shownEyeFocus = g_shownEyeFocus <= 0.f ? measured : g_shownEyeFocus + (measured - g_shownEyeFocus) * 0.2f;
            aDistance = g_shownEyeFocus;
        }
    }
    return true;
}

int32_t CatalogIndexOf(std::string_view aLabel)
{
    const auto& catalog = Ui::GetBoneCatalog();
    for (size_t i = 0; i < catalog.size(); ++i)
    {
        if (aLabel == catalog[i].label)
        {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

// Both eyes look at the point that far along their current direction.
void SetEyeFocus(float aCentimeters)
{
    Math::Vec3 middle{};
    Math::Vec3 direction{};
    float current = 0.f;
    if (!GetEyeFocus(middle, direction, current))
    {
        return;
    }
    g_eyeFocus = std::clamp(aCentimeters, EyeFocusMin, EyeFocusMax);
    g_shownEyeFocus = g_eyeFocus;
    const Math::Vec3 target = middle + direction * (g_eyeFocus / CentimetersPerMeter);
    const int32_t selected = g_bodyPart;
    const int32_t leftEye = CatalogIndexOf("Left eye");
    const int32_t rightEye = CatalogIndexOf("Right eye");
    if (leftEye >= 0 && rightEye >= 0)
    {
        APM::Ui::PhotoModeUi::AimPart(leftEye, target);
        APM::Ui::PhotoModeUi::AimPart(rightEye, target);
    }
    g_bodyPart = selected; // AimPart selects the eye it turns
}

void ResetCurrentPart()
{
    // IK chains: upper bone, middle bone, end bone.
    constexpr const char* chainBones[4][3] = {{"LeftArm", "LeftForeArm", "LeftHand"},
                                              {"RightArm", "RightForeArm", "RightHand"},
                                              {"LeftUpLeg", "LeftLeg", "LeftFoot"},
                                              {"RightUpLeg", "RightLeg", "RightFoot"}};
    for (const auto* bone : CurrentEntry().bones)
    {
        Pose::PoseOverrides::ResetBone(bone);
        // A pinned limb is placed by its pin: the hand / foot goes back to where the pose puts it (pin kept),
        // the upper / middle bones lose the elbow / knee turn.
        for (size_t c = 0; c < 4; ++c)
        {
            const auto chain = static_cast<Pose::IkChain>(c);
            auto settings = Pose::PoseOverrides::GetIkChain(chain);
            if (!settings.enabled)
            {
                continue;
            }
            if (std::string_view(bone) == chainBones[c][2] && settings.followHand)
            {
                // A hand that follows the other one: unlinked, back to the pose.
                Pose::PoseOverrides::SetIkChain(chain, Pose::IkChainSettings{});
            }
            else if (std::string_view(bone) == chainBones[c][2])
            {
                settings.offset = {};
                settings.swivel = 0.f;
                Pose::PoseOverrides::SetIkChain(chain, settings);
            }
            else if (std::string_view(bone) == chainBones[c][0] || std::string_view(bone) == chainBones[c][1])
            {
                settings.swivel = 0.f;
                Pose::PoseOverrides::SetIkChain(chain, settings);
            }
        }
    }
}

void RunAction(uint32_t aAttribute)
{
    switch (aAttribute)
    {
    case Attr::ResetPart:
        ResetCurrentGroup();
        break;
    case Attr::ResetAll:
        Pose::PoseOverrides::ResetAll();
        break;
    case Attr::SavePose:
        Pose::PoseOverrides::Save(SlotName(g_slot + 1));
        break;
    case Attr::LoadPose:
        Pose::PoseOverrides::Load(SlotName(g_slot + 1));
        break;
    default:
        return;
    }
    RequestRefresh(); // action selectors go back to "-", values and slot labels are redrawn
}
} // namespace

namespace APM::Ui::PhotoModeUi
{
bool IsOwnAttribute(uint32_t aAttribute)
{
    return aAttribute >= Attr::First && aAttribute <= Attr::Last;
}

void RequestRefresh()
{
    g_refresh = true;
}

bool ConsumeRefresh()
{
    return g_refresh.exchange(false);
}

float GetValue(uint32_t aAttribute)
{
    switch (aAttribute)
    {
    case Attr::Enabled:
        return Pose::PoseOverrides::IsEnabled() ? 1.f : 0.f;
    case Attr::BodyPart:
        return static_cast<float>(g_bodyPart);
    case Attr::Bend1:
    case Attr::Bend2:
    case Attr::Twist:
    {
        if (aAttribute == Attr::Twist && IsEyeEntry(CurrentEntry()) && !IsBothEyes())
        {
            return 0.f; // single eyes have no twist
        }
        if (aAttribute == Attr::Twist && IsBothEyes())
        {
            Math::Vec3 middle{};
            Math::Vec3 direction{};
            float distance = g_eyeFocus;
            GetEyeFocus(middle, direction, distance);
            return distance;
        }
        return CurrentAngles()[aAttribute - Attr::Bend1];
    }
    case Attr::MoveX:
    case Attr::MoveY:
    case Attr::MoveZ:
        return CurrentEntry().allowsTranslation
                   ? CurrentTranslation()[aAttribute - Attr::MoveX] * CentimetersPerMeter
                   : 0.f;
    case Attr::IkLimb:
        return static_cast<float>(g_ikLimb);
    case Attr::IkPin:
    {
        const auto chain = Pose::PoseOverrides::GetIkChain(CurrentChain());
        return chain.enabled ? (chain.followHand ? 3.f : chain.followBody ? 2.f : 1.f) : 0.f;
    }
    case Attr::IkX:
    case Attr::IkY:
    case Attr::IkZ:
        return Pose::PoseOverrides::GetIkChain(CurrentChain()).offset[aAttribute - Attr::IkX] * CentimetersPerMeter;
    case Attr::IkSwivel:
        return Pose::PoseOverrides::GetIkChain(CurrentChain()).swivel;
    case Attr::Slot:
        return static_cast<float>(g_slot);
    default:
        if (aAttribute >= Attr::FacePose && aAttribute < Attr::FacePose + Pose::FacePoses::Count())
        {
            return Pose::FacePoses::ShownValue(aAttribute - Attr::FacePose) * 100.f;
        }
        return 0.f; // action selectors always rest on "-"
    }
}

void SetValue(uint32_t aAttribute, float aValue)
{
    // Redrawing the menu feeds the current values back here: ignore anything that does not change.
    switch (aAttribute)
    {
    case Attr::Enabled:
    {
        const bool enabled = aValue > 0.5f;
        if (enabled != Pose::PoseOverrides::IsEnabled())
        {
            Pose::PoseOverrides::SetEnabled(enabled);
        }
        break;
    }
    case Attr::BodyPart:
    {
        const auto index = static_cast<int32_t>(std::lround(aValue));
        if (index != g_bodyPart)
        {
            g_bodyPart = std::clamp<int32_t>(index, 0, static_cast<int32_t>(GetBoneCatalog().size()) - 1);
            RequestRefresh();
        }
        break;
    }
    case Attr::Bend1:
    case Attr::Bend2:
    case Attr::Twist:
    {
        if (aAttribute == Attr::Twist && IsBothEyes())
        {
            SetEyeFocus(aValue);
            RequestRefresh();
            break;
        }
        auto angles = CurrentAngles();
        auto& angle = angles[aAttribute - Attr::Bend1];
        float value = aValue;
        if (IsEyeEntry(CurrentEntry()))
        {
            value = aAttribute == Attr::Twist ? 0.f : std::clamp(value, -EyeMaxDegrees, EyeMaxDegrees);
        }
        if (!Same(angle, value))
        {
            angle = value;
            ApplyAnglesToGroup(angles);
        }
        break;
    }
    case Attr::MoveX:
    case Attr::MoveY:
    case Attr::MoveZ:
    {
        if (!CurrentEntry().allowsTranslation)
        {
            break;
        }
        auto translation = CurrentTranslation();
        auto& component = translation[aAttribute - Attr::MoveX];
        float meters = aValue / CentimetersPerMeter;
        if (CurrentEntry().skeleton)
        {
            meters = std::clamp(meters, -PhysicsMaxOffset, PhysicsMaxOffset);
        }
        if (!Same(component, meters))
        {
            component = meters;
            Pose::PoseOverrides::SetTranslation(CurrentEntry().bones.front(), translation[0], translation[1],
                                                translation[2]);
            MirrorCurrentPart();
        }
        break;
    }
    case Attr::IkLimb:
    {
        const auto index = std::clamp<int32_t>(static_cast<int32_t>(std::lround(aValue)), 0, Pose::IkChainCount - 1);
        if (index != g_ikLimb)
        {
            g_ikLimb = index;
            RequestRefresh();
        }
        break;
    }
    case Attr::IkPin:
    case Attr::IkX:
    case Attr::IkY:
    case Attr::IkZ:
    case Attr::IkSwivel:
    {
        auto settings = Pose::PoseOverrides::GetIkChain(CurrentChain());
        auto updated = settings;
        if (aAttribute == Attr::IkPin)
        {
            const auto chain = static_cast<size_t>(CurrentChain());
            int32_t mode = std::clamp<int32_t>(static_cast<int32_t>(std::lround(aValue)), 0, 3);
            if (mode == 3 && chain > 1)
            {
                break; // only a hand follows the other hand
            }
            updated.enabled = mode > 0;
            updated.followBody = mode == 2;
            updated.followHand = mode == 3;
            if (updated.followHand && !settings.followHand)
            {
                // Only one hand follows: the other one, if it followed this one, stays where it is, pinned in the world.
                const auto other = Pose::OtherHand(CurrentChain());
                auto otherSettings = Pose::PoseOverrides::GetIkChain(other);
                if (otherSettings.followHand)
                {
                    otherSettings.followHand = false;
                    otherSettings.followBody = false;
                    PinAtCurrentPlace(otherSettings, static_cast<size_t>(other));
                    Pose::PoseOverrides::SetIkChain(other, otherSettings);
                }
                if (!LinkToOtherHand(updated, chain))
                {
                    break;
                }
                if (!settings.enabled)
                {
                    updated.swivel = 0.f; // the solver keeps the elbow where the pose has it
                }
            }
            else if (settings.followHand && !updated.followHand)
            {
                // Unlinked: the hand stays where it is (pinned in the world / to the body, or as plain rotations).
                if (updated.enabled)
                {
                    PinAtCurrentPlace(updated);
                }
                else
                {
                    BakeChainPose();
                }
            }
            else if (settings.enabled && updated.enabled && settings.followBody != updated.followBody)
            {
                KeepPinnedEndInPlace(updated);
            }
            else if (!settings.enabled && updated.enabled)
            {
                PinAtCurrentPlace(updated);
            }
            else if (settings.enabled && !updated.enabled)
            {
                BakeChainPose();
            }
        }
        else if (aAttribute == Attr::IkSwivel)
        {
            updated.swivel = aValue;
        }
        else
        {
            updated.offset[aAttribute - Attr::IkX] = aValue / CentimetersPerMeter;
        }

        const bool changed = updated.enabled != settings.enabled || updated.followBody != settings.followBody ||
                             updated.followHand != settings.followHand || aAttribute == Attr::IkPin ||
                             !Same(updated.swivel, settings.swivel) ||
                             !Same(updated.offset[0], settings.offset[0]) ||
                             !Same(updated.offset[1], settings.offset[1]) ||
                             !Same(updated.offset[2], settings.offset[2]);
        if (changed)
        {
            Pose::PoseOverrides::SetIkChain(CurrentChain(), updated);
            MirrorCurrentChain();
            if (aAttribute == Attr::IkPin)
            {
                RequestRefresh(); // offset sliders become (un)available
            }
        }
        break;
    }
    case Attr::Slot:
    {
        g_slot = std::clamp<int32_t>(static_cast<int32_t>(std::lround(aValue)), 0, SlotCount - 1);
        break;
    }
    case Attr::ResetPart:
    case Attr::ResetAll:
    case Attr::SavePose:
    case Attr::LoadPose:
        if (aValue > 0.5f)
        {
            RunAction(aAttribute);
        }
        break;
    default:
        if (aAttribute >= Attr::FacePose && aAttribute < Attr::FacePose + Pose::FacePoses::Count())
        {
            const size_t pose = aAttribute - Attr::FacePose;
            const float weight = std::clamp(aValue / 100.f, 0.f, g_faceUnlocked ? 4.f : 1.f);
            // Each side on its own: with L+R the other one may differ although this one already has the value.
            const int32_t mirror = g_faceLinked ? Pose::FacePoses::Mirror(pose) : -1;
            for (const int32_t side : {static_cast<int32_t>(pose), mirror})
            {
                if (side >= 0 && !Same(weight, Pose::FacePoses::ShownValue(static_cast<size_t>(side))))
                {
                    Pose::PoseOverrides::SetFaceWeight(static_cast<size_t>(side), weight);
                }
            }
        }
        break;
    }
}

bool IsAttributeEnabled(uint32_t aAttribute)
{
    switch (aAttribute)
    {
    case Attr::MoveX:
    case Attr::MoveY:
    case Attr::MoveZ:
        return CurrentEntry().allowsTranslation;
    case Attr::IkX:
    case Attr::IkY:
    case Attr::IkZ:
    case Attr::IkSwivel:
        return Pose::PoseOverrides::GetIkChain(CurrentChain()).enabled;
    case Attr::Bend1:
    case Attr::Bend2:
        return !IsLookAtLockedEntry(CurrentEntry());
    case Attr::Twist:
        return (!IsEyeEntry(CurrentEntry()) || IsBothEyes()) && !IsLookAtLockedEntry(CurrentEntry()); // both eyes: focus
    default:
        return true;
    }
}

int32_t GetOptionCount(uint32_t aAttribute)
{
    switch (aAttribute)
    {
    case Attr::Enabled:
    case Attr::IkPin:
        return static_cast<int32_t>(std::size(IkPinLabels));
    case Attr::BodyPart:
        return static_cast<int32_t>(GetBoneCatalog().size());
    case Attr::IkLimb:
        return static_cast<int32_t>(std::size(IkLimbLabels));
    case Attr::Slot:
        return SlotCount;
    case Attr::ResetPart:
    case Attr::ResetAll:
    case Attr::SavePose:
    case Attr::LoadPose:
        return static_cast<int32_t>(std::size(ActionLabels));
    default:
        return 0;
    }
}

std::string GetOptionLabel(uint32_t aAttribute, int32_t aIndex)
{
    if (aIndex < 0 || aIndex >= GetOptionCount(aAttribute))
    {
        return {};
    }
    switch (aAttribute)
    {
    case Attr::Enabled:
    case Attr::IkPin:
        return IkPinLabels[aIndex];
    case Attr::BodyPart:
        return GetBoneCatalog()[aIndex].label;
    case Attr::IkLimb:
        return IkLimbLabels[aIndex];
    case Attr::Slot:
    {
        const int32_t slot = aIndex + 1;
        return "Slot " + std::to_string(slot) + (SlotExists(slot) ? " (saved)" : " (empty)");
    }
    case Attr::ResetPart:
    case Attr::ResetAll:
    case Attr::SavePose:
    case Attr::LoadPose:
        return ActionLabels[aIndex];
    default:
        return {};
    }
}

std::string GetOptionGroup(uint32_t aAttribute, int32_t aIndex)
{
    if (aAttribute != Attr::BodyPart || aIndex < 0 || aIndex >= GetOptionCount(aAttribute))
    {
        return {};
    }
    return GetBoneCatalog()[aIndex].group;
}

int32_t GetSlotCount()
{
    return SlotCount;
}

bool IsSlotSaved(int32_t aSlot)
{
    return aSlot >= 0 && aSlot < SlotCount && SlotExists(aSlot + 1);
}

float GetPreference(const std::string& aKey, float aDefault)
{
    const auto file = (GetRuntime().pluginDir / L"panel.ini").wstring();
    const std::wstring key(aKey.begin(), aKey.end());
    wchar_t buffer[64]{};
    GetPrivateProfileStringW(L"Panel", key.c_str(), L"", buffer, static_cast<DWORD>(std::size(buffer)), file.c_str());
    if (buffer[0] == L'\0')
    {
        return aDefault;
    }
    return static_cast<float>(_wtof(buffer));
}

void SetPreference(const std::string& aKey, float aValue)
{
    const auto file = (GetRuntime().pluginDir / L"panel.ini").wstring();
    const std::wstring key(aKey.begin(), aKey.end());
    const std::wstring value = std::to_wstring(aValue);
    WritePrivateProfileStringW(L"Panel", key.c_str(), value.c_str(), file.c_str());
}

namespace
{
bool RotateOnePart(int32_t aPart, const Math::Vec3& aModelAxis, float aDegrees)
{
    const auto& catalog = GetBoneCatalog();
    if (aPart < 0 || aPart >= static_cast<int32_t>(catalog.size()) || Math::Length(aModelAxis) < 1e-4f)
    {
        return false;
    }
    g_bodyPart = aPart;
    const auto& entry = CurrentEntry();
    const char* bone = entry.bones.front();
    const bool isFinger = UsesFingerAxes(entry);

    // Current bone rotation in model space (with the current edit) and the current edit itself.
    Math::Quat boneModel{};
    if (!Pose::GizmoState::GetBoneModelRotation(RED4ext::CName(bone).hash, boneModel))
    {
        return false;
    }
    const auto angles = CurrentAngles();
    const Math::Quat offset = AnglesToRotation(bone, angles, isFinger);

    // Rotate around a model-space axis: new offset = offset * (B^-1 * R * B).
    Math::Quat r = Math::FromAxisAngle(Math::Normalize(aModelAxis), Math::DegToRad(aDegrees));
    if (IsPinnedChainEnd(bone) && Pose::JointLimits::HasRange(bone))
    {
        // A pinned hand / foot: the IK keeps it within the wrist / ankle range, so turn it only as far as that goes
        // (otherwise the stored rotation runs past what is shown and dragging back seems to do nothing).
        Math::Quat parentModel{};
        Math::Quat animated{};
        Math::Vec3 unused{};
        const uint64_t hash = RED4ext::CName(bone).hash;
        if (Pose::GizmoState::GetParentModelRotation(hash, parentModel) &&
            Pose::GizmoState::GetAnimatedLocal(hash, animated, unused))
        {
            const Math::Quat wanted = Math::Mul(Math::Conjugate(parentModel), Math::Mul(r, boneModel));
            const Math::Quat limited = Pose::JointLimits::LimitLocal(bone, wanted, animated, false);
            r = Math::Normalize(Math::Mul(Math::Mul(parentModel, limited), Math::Conjugate(boneModel)));
        }
    }
    const auto rotated = [&](const Math::Quat& aModelRotation)
    {
        const Math::Quat local = Math::Mul(Math::Mul(Math::Conjugate(boneModel), aModelRotation), boneModel);
        return Math::Normalize(Math::Mul(offset, local));
    };
    Math::Quat updated = rotated(r);
    if (!IsPinnedChainEnd(bone) && !IsWithinLimits(bone, updated, isFinger) && IsWithinLimits(bone, offset, isFinger))
    {
        // The limits clamp each angle on its own: past one, the rest of the rotation would turn the bone around other
        // axes. Turn around the gizmo axis only as far as the limit allows.
        const Math::Vec3 axis = Math::Normalize(aModelAxis);
        float inside = 0.f;
        float outside = 1.f;
        for (int i = 0; i < 10; ++i)
        {
            const float middle = 0.5f * (inside + outside);
            const Math::Quat edit = rotated(Math::FromAxisAngle(axis, Math::DegToRad(aDegrees * middle)));
            (IsWithinLimits(bone, edit, isFinger) ? inside : outside) = middle;
        }
        if (inside > 0.01f)
        {
            updated = rotated(Math::FromAxisAngle(axis, Math::DegToRad(aDegrees * inside)));
        }
        else
        {
            // Already at a limit (a finger hardly goes sideways) and the axis is not exactly the free one: turn along
            // the limit, as long as that is still mostly the wanted rotation.
            const Math::Quat limited = LimitEdit(bone, updated, isFinger);
            Math::Quat change = Math::Mul(Math::Conjugate(offset), limited);
            const float sign = change.r < 0.f ? -1.f : 1.f;
            const Math::Vec3 turn{change.i * sign, change.j * sign, change.k * sign};
            const Math::Vec3 wanted = Math::Rotate(Math::Conjugate(boneModel), axis * (aDegrees < 0.f ? -1.f : 1.f));
            if (Math::Length(turn) < 1e-5f || Math::Dot(turn, wanted) < 0.5f * Math::Length(turn))
            {
                return true;
            }
            updated = limited;
        }
    }

    std::array<float, 3> result{};
    if (!RotationToAngles(bone, updated, isFinger, result))
    {
        return false;
    }
    for (auto& angle : result)
    {
        angle = std::clamp(angle, -180.f, 180.f);
    }
    ApplyAngles(result);
    MirrorCurrentPart();
    RequestRefresh();
    return true;
}
} // namespace

bool RotatePart(int32_t aPart, const Math::Vec3& aModelAxis, float aDegrees)
{
    const Pose::PoseOverrides::Batch batch;
    const auto followers = GroupFollowers(aPart);
    const bool done = RotateOnePart(aPart, aModelAxis, aDegrees);
    if (done && !followers.empty())
    {
        // Same axis for all, each chain from where it hangs.
        for (const auto& follower : followers)
        {
            RotateOnePart(follower.part, aModelAxis, aDegrees * follower.weight);
        }
        g_bodyPart = aPart;
    }
    return done;
}

bool IsPartLookAtLocked(int32_t aPart)
{
    const auto& catalog = GetBoneCatalog();
    return aPart >= 0 && aPart < static_cast<int32_t>(catalog.size()) && IsLookAtLockedEntry(catalog[aPart]);
}

bool CanMovePart(int32_t aPart)
{
    const auto& catalog = GetBoneCatalog();
    return aPart >= 0 && aPart < static_cast<int32_t>(catalog.size()) &&
           (catalog[aPart].allowsTranslation || catalog[aPart].ikMove);
}

bool MoveChainBone(int32_t aPart, const Math::Vec3& aModelDelta);

namespace
{
bool MoveOnePart(int32_t aPart, const Math::Vec3& aModelDelta)
{
    if (!CanMovePart(aPart))
    {
        return false;
    }
    if (GetBoneCatalog()[aPart].ikMove)
    {
        return MoveChainBone(aPart, aModelDelta);
    }
    g_bodyPart = aPart;
    const char* bone = CurrentEntry().bones.front();
    // The offset is in the parent bone's space.
    Math::Quat parent{};
    if (!Pose::GizmoState::GetParentModelRotation(RED4ext::CName(bone).hash, parent))
    {
        return false;
    }
    const Math::Vec3 local = Math::Rotate(Math::Conjugate(parent), aModelDelta);
    auto translation = CurrentTranslation();
    const float limit = CurrentEntry().skeleton ? PhysicsMaxOffset : 10.f;
    translation[0] = std::clamp(translation[0] + local.x, -limit, limit);
    translation[1] = std::clamp(translation[1] + local.y, -limit, limit);
    translation[2] = std::clamp(translation[2] + local.z, -limit, limit);
    Pose::PoseOverrides::SetTranslation(bone, translation[0], translation[1], translation[2]);
    MirrorCurrentPart();
    RequestRefresh();
    return true;
}
} // namespace

bool MovePart(int32_t aPart, const Math::Vec3& aModelDelta)
{
    const Pose::PoseOverrides::Batch batch;
    const auto followers = GroupFollowers(aPart);
    const bool done = MoveOnePart(aPart, aModelDelta);
    if (done && !followers.empty())
    {
        for (const auto& follower : followers)
        {
            MoveOnePart(follower.part, aModelDelta * follower.weight);
        }
        g_bodyPart = aPart;
    }
    return done;
}

namespace
{
// Mirror of a model-space rotation across the body's left / right plane (X = 0).
Math::Quat MirrorRotation(const Math::Quat& q)
{
    return {q.i, -q.j, -q.k, q.r};
}

// Writes a bone's edit so that its local rotation becomes aWanted (keeping the face rig link and UI angles right).
bool SetBoneLocal(const char* aBone, const Math::Quat& aWanted, bool aFingerAxes)
{
    Math::Quat animated{};
    Math::Vec3 unused{};
    if (!Pose::GizmoState::GetAnimatedLocal(RED4ext::CName(aBone).hash, animated, unused))
    {
        return false;
    }
    const Math::Quat edit = Math::Normalize(Math::Mul(Math::Conjugate(animated), aWanted));
    std::array<float, 3> angles{};
    if (!RotationToAngles(aBone, edit, aFingerAxes, angles))
    {
        return false;
    }
    for (auto& angle : angles)
    {
        angle = std::clamp(angle, -180.f, 180.f);
    }
    StoreEdit(aBone, angles, aFingerAxes);
    return true;
}
} // namespace

// Hair / clothing chain IK: the bone is dragged to a new place and the bones above it in its chain turn to reach it
// (cyclic coordinate descent), stored as their edits. Several drags in one frame build on the last target.
bool MoveChainBone(int32_t aPart, const Math::Vec3& aModelDelta)
{
    const auto& catalog = GetBoneCatalog();
    const auto& entry = catalog[aPart];
    if (!entry.skeleton || !entry.chainRoot || entry.bones.empty())
    {
        return false;
    }
    const uint64_t moved = RED4ext::CName(entry.bones.front()).hash;
    const uint64_t root = RED4ext::CName(entry.chainRoot).hash;

    // A pinned bone: its pin moves (the solver bends the chain every frame).
    std::array<float, 3> pinTarget{};
    if (const uint8_t pin = Pose::PoseOverrides::GetPin(entry.bones.front(), pinTarget))
    {
        Math::Vec3 delta = aModelDelta;
        Math::Quat hips{};
        if (pin == 2 && Pose::GizmoState::GetBoneModelRotation(RED4ext::CName("Hips").hash, hips))
        {
            delta = Math::Rotate(Math::Conjugate(hips), aModelDelta);
        }
        Pose::PoseOverrides::SetPin(entry.bones.front(), pin,
                                    {pinTarget[0] + delta.x, pinTarget[1] + delta.y, pinTarget[2] + delta.z});
        g_bodyPart = aPart;
        MirrorPhysicsChain(entry);
        RequestRefresh();
        return true;
    }

    // Bones from the chain's first one down to the dragged bone's parent.
    std::vector<uint64_t> path;
    for (const auto& skeleton : Pose::GizmoState::GetPhysicsSkeletons())
    {
        const auto it = std::find_if(skeleton.bones.begin(), skeleton.bones.end(), [&](const auto& b) { return b.hash == moved; });
        if (it == skeleton.bones.end())
        {
            continue;
        }
        for (int32_t i = it->parent; i >= 0 && static_cast<size_t>(i) < skeleton.bones.size() && path.size() < 64;
             i = skeleton.bones[i].parent)
        {
            path.insert(path.begin(), skeleton.bones[i].hash);
            if (skeleton.bones[i].hash == root)
            {
                break;
            }
        }
        if (path.empty() || path.front() != root)
        {
            path.clear();
        }
        break;
    }
    if (path.empty())
    {
        return false;
    }

    const size_t n = path.size();
    std::vector<Math::Vec3> positions(n);
    std::vector<Math::Quat> rotations(n);
    Math::Vec3 effector{};
    Math::Quat rootParent{};
    for (size_t j = 0; j < n; ++j)
    {
        if (!Pose::GizmoState::GetBoneModelPosition(path[j], positions[j]) ||
            !Pose::GizmoState::GetBoneModelRotation(path[j], rotations[j]))
        {
            return false;
        }
    }
    if (!Pose::GizmoState::GetBoneModelPosition(moved, effector) ||
        !Pose::GizmoState::GetParentModelRotation(root, rootParent))
    {
        return false;
    }

    struct LastTarget
    {
        uint64_t time = 0;
        Math::Vec3 point{};
    };
    static std::unordered_map<uint64_t, LastTarget> s_targets; // per bone: connected chains are dragged together
    const uint64_t now = GetTickCount64();
    std::erase_if(s_targets, [&](const auto& t) { return now - t.second.time >= 150; });
    const auto last = s_targets.find(moved);
    const Math::Vec3 target = (last != s_targets.end() ? last->second.point : effector) + aModelDelta;
    s_targets[moved] = {now, target};

    for (int iteration = 0; iteration < 12; ++iteration)
    {
        for (size_t step = 0; step < n; ++step)
        {
            const size_t j = n - 1 - step;
            const Math::Vec3 from = effector - positions[j];
            const Math::Vec3 to = target - positions[j];
            if (Math::Length(from) < 1e-4f || Math::Length(to) < 1e-4f)
            {
                continue;
            }
            const Math::Vec3 axis = Math::Cross(Math::Normalize(from), Math::Normalize(to));
            const float angle = Math::AngleBetween(Math::Normalize(from), Math::Normalize(to));
            if (Math::Length(axis) < 1e-6f || angle < 1e-4f)
            {
                continue;
            }
            const Math::Quat turn = Math::FromAxisAngle(Math::Normalize(axis), angle);
            for (size_t k = j + 1; k < n; ++k)
            {
                positions[k] = positions[j] + Math::Rotate(turn, positions[k] - positions[j]);
                rotations[k] = Math::Normalize(Math::Mul(turn, rotations[k]));
            }
            rotations[j] = Math::Normalize(Math::Mul(turn, rotations[j]));
            effector = positions[j] + Math::Rotate(turn, effector - positions[j]);
        }
        if (Math::Length(effector - target) < 0.002f)
        {
            break;
        }
    }

    bool done = false;
    for (size_t j = 0; j < n; ++j)
    {
        const Math::Quat parent = j == 0 ? rootParent : rotations[j - 1];
        const char* name = RED4ext::CName(path[j]).ToString();
        if (name)
        {
            done = SetBoneLocal(name, Math::Normalize(Math::Mul(Math::Conjugate(parent), rotations[j])), false) || done;
        }
    }
    g_bodyPart = aPart;
    MirrorCurrentPart();
    RequestRefresh();
    return done;
}

uint32_t RefreshPhysicsParts()
{
    const uint32_t revision = Ui::RefreshPhysicsEntries();
    if (revision != g_physicsRevision)
    {
        g_physicsRevision = revision;
        if (g_bodyPart >= static_cast<int32_t>(Ui::GetBodyPartCount()))
        {
            g_bodyPart = 0; // the list of physics bones changed under the selection
        }
        RequestRefresh();
    }
    return revision;
}

int32_t PartPin(int32_t aPart)
{
    const auto& catalog = GetBoneCatalog();
    if (aPart < 0 || aPart >= static_cast<int32_t>(catalog.size()) || !catalog[aPart].ikMove)
    {
        return 0;
    }
    std::array<float, 3> target{};
    return Pose::PoseOverrides::GetPin(catalog[aPart].bones.front(), target);
}

// Pins a hair / clothing bone where it is shown now (world: model space; body: in the hips' frame), or unpins it
// keeping the chain as the solver bent it (as plain rotations).
void SetPartPin(int32_t aPart, int32_t aPin)
{
    const auto& catalog = GetBoneCatalog();
    if (aPart < 0 || aPart >= static_cast<int32_t>(catalog.size()) || !catalog[aPart].ikMove || aPin < 0 || aPin > 2)
    {
        return;
    }
    const char* bone = catalog[aPart].bones.front();
    const uint64_t hash = RED4ext::CName(bone).hash;
    const uint64_t root = RED4ext::CName(catalog[aPart].chainRoot).hash;
    Math::Vec3 position{};
    if (!Pose::GizmoState::GetBoneModelPosition(hash, position))
    {
        return;
    }
    Pose::PoseOverrides::Checkpoint();
    if (aPin == 0)
    {
        // The chain above it keeps its current shape.
        for (const auto& skeleton : Pose::GizmoState::GetPhysicsSkeletons())
        {
            const auto it = std::find_if(skeleton.bones.begin(), skeleton.bones.end(), [&](const auto& b) { return b.hash == hash; });
            if (it == skeleton.bones.end())
            {
                continue;
            }
            for (int32_t i = it->parent; i >= 0 && static_cast<size_t>(i) < skeleton.bones.size(); i = skeleton.bones[i].parent)
            {
                Math::Quat finalLocal{};
                Math::Vec3 unused{};
                const char* name = RED4ext::CName(skeleton.bones[i].hash).ToString();
                if (name && Pose::GizmoState::GetFinalLocal(skeleton.bones[i].hash, finalLocal, unused))
                {
                    SetBoneLocal(name, finalLocal, false);
                }
                if (skeleton.bones[i].hash == root)
                {
                    break;
                }
            }
            break;
        }
        Pose::PoseOverrides::SetPin(bone, 0, {});
    }
    else
    {
        Math::Vec3 target = position;
        Math::Vec3 hipsPosition{};
        Math::Quat hipsRotation{};
        if (aPin == 2 && Pose::GizmoState::GetBoneModelPosition(RED4ext::CName("Hips").hash, hipsPosition) &&
            Pose::GizmoState::GetBoneModelRotation(RED4ext::CName("Hips").hash, hipsRotation))
        {
            target = Math::Rotate(Math::Conjugate(hipsRotation), position - hipsPosition);
        }
        Pose::PoseOverrides::SetPin(bone, static_cast<uint8_t>(aPin), {target.x, target.y, target.z});
    }
    g_bodyPart = aPart;
    MirrorPhysicsChain(catalog[aPart]); // mirror mode: the chain on the other side too
    RequestRefresh();
}

void ResetPhysicsSection(int32_t aCategory)
{
    std::vector<uint64_t> bones;
    for (const auto& entry : GetBoneCatalog())
    {
        if (!entry.skeleton || entry.category != aCategory)
        {
            continue;
        }
        for (const char* name : entry.bones)
        {
            bones.push_back(RED4ext::CName(name).hash);
        }
        if (entry.chainRoot)
        {
            bones.push_back(RED4ext::CName(entry.chainRoot).hash);
        }
    }
    if (!bones.empty())
    {
        Pose::PoseOverrides::ResetBones(bones);
    }
    RequestRefresh();
}

bool PartKeepsPhysics(int32_t aPart)
{
    const auto& catalog = GetBoneCatalog();
    return aPart >= 0 && aPart < static_cast<int32_t>(catalog.size()) && catalog[aPart].chainRoot &&
           Pose::PoseOverrides::GetKeepPhysics(catalog[aPart].chainRoot);
}

void SetPartKeepsPhysics(int32_t aPart, bool aKeep)
{
    const auto& catalog = GetBoneCatalog();
    if (aPart < 0 || aPart >= static_cast<int32_t>(catalog.size()) || !catalog[aPart].chainRoot ||
        catalog[aPart].mode == Ui::EntryMode::Group)
    {
        return;
    }
    Pose::PoseOverrides::Checkpoint();
    const Pose::PoseOverrides::Batch batch;
    const auto followers = GroupFollowers(aPart, false);
    Pose::PoseOverrides::SetKeepPhysics(catalog[aPart].chainRoot, aKeep);
    MirrorPhysicsChain(catalog[aPart]); // mirror mode: the chain on the other side too
    for (const auto& follower : followers)
    {
        Pose::PoseOverrides::SetKeepPhysics(catalog[follower.part].chainRoot, aKeep);
        MirrorPhysicsChain(catalog[follower.part]);
    }
    RequestRefresh();
}

int32_t MirrorParts(bool aFromLeft, const std::string& aGroup)
{
    Pose::TargetRegistry::ReferencePose reference;
    if (!Pose::TargetRegistry::GetReferencePose(reference))
    {
        return 0;
    }
    const auto refIndex = [&](const char* aBone) -> int32_t
    {
        const auto it = std::find(reference.boneNames.begin(), reference.boneNames.end(), RED4ext::CName(aBone).hash);
        return it == reference.boneNames.end() ? -1 : static_cast<int32_t>(std::distance(reference.boneNames.begin(), it));
    };

    const std::string from = aFromLeft ? "Left " : "Right ";
    const std::string to = aFromLeft ? "Right " : "Left ";
    const auto& catalog = GetBoneCatalog();
    int32_t copied = 0;
    std::array<bool, Pose::IkChainCount> touchedChains{};
    constexpr const char* chainBones[Pose::IkChainCount][3] = {{"LeftArm", "LeftForeArm", "LeftHand"},
                                                               {"RightArm", "RightForeArm", "RightHand"},
                                                               {"LeftUpLeg", "LeftLeg", "LeftFoot"},
                                                               {"RightUpLeg", "RightLeg", "RightFoot"}};

    Pose::PoseOverrides::Checkpoint();
    for (const auto& source : catalog)
    {
        const std::string label = source.label;
        if (label.rfind(from, 0) != 0 || (!aGroup.empty() && aGroup != source.group))
        {
            continue;
        }
        if (aGroup.empty() && std::string(source.group) == "Head")
        {
            continue; // mirrored eyes would look apart: the gaze is set with its own gizmo
        }
        const std::string targetLabel = to + label.substr(from.size());
        const auto target = std::find_if(catalog.begin(), catalog.end(),
                                         [&](const CatalogEntry& e) { return targetLabel == e.label; });
        if (target == catalog.end() || target->bones.size() != source.bones.size())
        {
            continue;
        }
        const bool fingerAxes = UsesFingerAxes(*target);
        bool any = false;
        for (size_t b = 0; b < source.bones.size(); ++b)
        {
            const int32_t is = refIndex(source.bones[b]);
            const int32_t it = refIndex(target->bones[b]);
            Math::Quat current{};
            Math::Vec3 translation{};
            if (is < 0 || it < 0 ||
                !Pose::GizmoState::GetFinalLocal(RED4ext::CName(source.bones[b]).hash, current, translation))
            {
                continue;
            }
            // Change from the reference pose, seen in model space at the reference pose, mirrored, then expressed
            // for the other side's bone (the reference pose is symmetric).
            const Math::Quat change = Math::Mul(Math::Conjugate(reference.localRotations[is]), current);
            const Math::Quat changeModel = Math::Mul(Math::Mul(reference.modelRotations[is], change),
                                                     Math::Conjugate(reference.modelRotations[is]));
            const Math::Quat mirrored = MirrorRotation(changeModel);
            const Math::Quat targetChange = Math::Mul(Math::Mul(Math::Conjugate(reference.modelRotations[it]), mirrored),
                                                      reference.modelRotations[it]);
            const Math::Quat wanted = Math::Normalize(Math::Mul(reference.localRotations[it], targetChange));
            any = SetBoneLocal(target->bones[b], wanted, fingerAxes) || any;

            for (size_t c = 0; c < Pose::IkChainCount; ++c)
            {
                for (const char* bone : chainBones[c])
                {
                    touchedChains[c] = touchedChains[c] || std::string(bone) == target->bones[b];
                }
            }
        }
        // Held props: mirror the position offset too (it is in the hand's space).
        if (source.allowsTranslation && target->allowsTranslation)
        {
            std::array<float, 3> offset{};
            Pose::PoseOverrides::GetTranslation(source.bones.front(), offset);
            const int32_t is = refIndex(source.bones.front());
            const int32_t it = refIndex(target->bones.front());
            const int16_t ps = is >= 0 ? reference.parents[is] : int16_t(-1);
            const int16_t pt = it >= 0 ? reference.parents[it] : int16_t(-1);
            if (ps >= 0 && pt >= 0 && static_cast<size_t>(ps) < reference.modelRotations.size() &&
                static_cast<size_t>(pt) < reference.modelRotations.size())
            {
                const Math::Vec3 model = Math::Rotate(reference.modelRotations[ps], Math::Vec3{offset[0], offset[1], offset[2]});
                const Math::Vec3 local =
                    Math::Rotate(Math::Conjugate(reference.modelRotations[pt]), Math::Vec3{-model.x, model.y, model.z});
                Pose::PoseOverrides::SetTranslation(target->bones.front(), local.x, local.y, local.z);
            }
        }
        copied += any ? 1 : 0;
    }
    // The copied side is now posed by rotations (IK results included): its pin would fight them.
    for (size_t c = 0; c < Pose::IkChainCount; ++c)
    {
        if (touchedChains[c])
        {
            auto settings = Pose::PoseOverrides::GetIkChain(static_cast<Pose::IkChain>(c));
            if (settings.enabled)
            {
                settings.enabled = false;
                Pose::PoseOverrides::SetIkChain(static_cast<Pose::IkChain>(c), settings);
            }
        }
    }
    RequestRefresh();
    return copied;
}

bool AimPart(int32_t aPart, const Math::Vec3& aModelTarget)
{
    const auto& catalog = GetBoneCatalog();
    if (aPart < 0 || aPart >= static_cast<int32_t>(catalog.size()))
    {
        return false;
    }
    const char* bone = catalog[aPart].bones.front();
    const uint64_t hash = RED4ext::CName(bone).hash;
    Math::Vec3 position{};
    Math::Quat model{};
    Math::Quat parent{};
    Math::Vec3 forwardLocal{};
    if (!Pose::GizmoState::GetBoneModelPosition(hash, position) || !Pose::GizmoState::GetBoneModelRotation(hash, model) ||
        !Pose::GizmoState::GetParentModelRotation(hash, parent) ||
        !Pose::TargetRegistry::GetBoneReferenceForward(hash, forwardLocal))
    {
        return false;
    }
    Math::Vec3 wanted = Math::Normalize(aModelTarget - position);
    // Eyes: keep the direction within a cone around where the animation (under the current head) points them.
    Math::Quat animatedLocal{};
    Math::Vec3 animatedTranslation{};
    if (IsEyeEntry(catalog[aPart]) && Pose::GizmoState::GetAnimatedLocal(hash, animatedLocal, animatedTranslation))
    {
        const Math::Vec3 neutral = Math::Normalize(Math::Rotate(Math::Mul(parent, animatedLocal), forwardLocal));
        const float maxAngle = EyeMaxDegrees * 3.14159265f / 180.f;
        const Math::Vec3 side = Math::Cross(neutral, wanted);
        if (Math::AngleBetween(neutral, wanted) > maxAngle && Math::Length(side) > 1e-6f)
        {
            wanted = Math::Normalize(Math::Rotate(Math::FromAxisAngle(side, maxAngle), neutral));
        }
    }
    const Math::Vec3 current = Math::Normalize(Math::Rotate(model, forwardLocal));
    Math::Quat turned = model;
    const Math::Vec3 axis = Math::Cross(current, wanted);
    if (Math::Length(axis) > 1e-6f)
    {
        turned = Math::Mul(Math::FromAxisAngle(axis, Math::AngleBetween(current, wanted)), model);
    }
    // Absolute: computed from the animation and the parent, so repeated calls do not add up.
    g_bodyPart = aPart;
    const bool done = SetBoneLocal(bone, Math::Normalize(Math::Mul(Math::Conjugate(parent), turned)), false);
    RequestRefresh();
    return done;
}
} // namespace APM::Ui::PhotoModeUi

namespace
{
using namespace APM;
using APM::Ui::CatalogEntry;
using APM::Ui::GetBoneCatalog;

// Counterpart of a left / right entry ("Left forearm" <-> "Right forearm"), or nullptr.
const CatalogEntry* OtherSide(const CatalogEntry& aEntry)
{
    const std::string label = aEntry.label;
    std::string other;
    if (label.rfind("Left ", 0) == 0)
    {
        other = "Right " + label.substr(5);
    }
    else if (label.rfind("Right ", 0) == 0)
    {
        other = "Left " + label.substr(6);
    }
    if (other.empty())
    {
        return nullptr;
    }
    for (const auto& entry : GetBoneCatalog())
    {
        if (other == entry.label)
        {
            return entry.bones.size() == aEntry.bones.size() ? &entry : nullptr;
        }
    }
    return nullptr;
}

Math::Quat MirrorModel(const Math::Quat& q)
{
    return {q.i, -q.j, -q.k, q.r};
}

// Writes the edit that gives a bone the local rotation aWanted (on top of its animation).
void SetLocalRotation(const char* aBone, const Math::Quat& aAnimated, const Math::Quat& aWanted, bool aFingerAxes)
{
    const Math::Quat edit = Math::Normalize(Math::Mul(Math::Conjugate(aAnimated), aWanted));
    std::array<float, 3> angles{};
    if (RotationToAngles(aBone, edit, aFingerAxes, angles))
    {
        for (auto& angle : angles)
        {
            angle = std::clamp(angle, -180.f, 180.f);
        }
        StoreEdit(aBone, angles, aFingerAxes);
    }
}

constexpr const char* MirrorChainBones[4][4] = {{"LeftArm", "LeftForeArm", "LeftHand", "LeftShoulder"},
                                                {"RightArm", "RightForeArm", "RightHand", "RightShoulder"},
                                                {"LeftUpLeg", "LeftLeg", "LeftFoot", "Hips"},
                                                {"RightUpLeg", "RightLeg", "RightFoot", "Hips"}};

// IK chain that ends at a bone, or -1.
int32_t ChainOfEnd(const std::string& aBone)
{
    for (int32_t c = 0; c < 4; ++c)
    {
        if (aBone == MirrorChainBones[c][2])
        {
            return c;
        }
    }
    return -1;
}

// Pinned hand / foot of the source chain mirrored onto the other chain: same target and orientation, mirrored
// across the body's left / right plane.
void MirrorChain(int32_t aSource, const Pose::TargetRegistry::ReferencePose& aReference)
{
    const int32_t target = aSource ^ 1;
    const auto source = Pose::PoseOverrides::GetIkChain(static_cast<Pose::IkChain>(aSource));
    auto settings = Pose::PoseOverrides::GetIkChain(static_cast<Pose::IkChain>(target));
    if (source.followHand || settings.followHand)
    {
        return; // hands linked to each other: nothing to mirror
    }
    if (!source.enabled)
    {
        if (settings.enabled)
        {
            settings.enabled = false;
            Pose::PoseOverrides::SetIkChain(static_cast<Pose::IkChain>(target), settings);
        }
        return;
    }
    const auto hash = [](const char* aName) { return RED4ext::CName(aName).hash; };
    const auto refIndex = [&](const char* aBone) -> int32_t
    {
        const auto it = std::find(aReference.boneNames.begin(), aReference.boneNames.end(), hash(aBone));
        return it == aReference.boneNames.end() ? -1 : static_cast<int32_t>(std::distance(aReference.boneNames.begin(), it));
    };
    // Frames of both limbs: end bone and the bone the limb hangs from, in the animation and now.
    struct Frame
    {
        Math::Vec3 end;
        Math::Quat endRotation;
        Math::Vec3 parent;
        Math::Quat parentRotation;
        Math::Vec3 currentParent;
        Math::Quat currentParentRotation;
    };
    const auto frame = [&](int32_t aChain, Frame& aOut)
    {
        const char* end = MirrorChainBones[aChain][2];
        const char* parent = MirrorChainBones[aChain][3];
        return Pose::GizmoState::GetAnimatedModel(hash(end), aOut.end, aOut.endRotation) &&
               Pose::GizmoState::GetAnimatedModel(hash(parent), aOut.parent, aOut.parentRotation) &&
               Pose::GizmoState::GetBoneModelPosition(hash(parent), aOut.currentParent) &&
               Pose::GizmoState::GetBoneModelRotation(hash(parent), aOut.currentParentRotation);
    };
    Frame from;
    Frame to;
    const int32_t refFrom = refIndex(MirrorChainBones[aSource][2]);
    const int32_t refTo = refIndex(MirrorChainBones[target][2]);
    if (!frame(aSource, from) || !frame(target, to) || refFrom < 0 || refTo < 0)
    {
        return;
    }
    const Math::Vec3 offset{source.offset[0], source.offset[1], source.offset[2]};
    const Math::Quat bodyFrom =
        Math::Normalize(Math::Mul(from.currentParentRotation, Math::Conjugate(from.parentRotation)));
    const Math::Quat bodyTo = Math::Normalize(Math::Mul(to.currentParentRotation, Math::Conjugate(to.parentRotation)));

    // Where the source pins its hand / foot, and how it turns it (model space).
    std::array<float, 3> angles{};
    Pose::PoseOverrides::GetUiAngles(MirrorChainBones[aSource][2], angles);
    const Math::Quat sourceEdit = AnglesToRotation(MirrorChainBones[aSource][2], angles, false);
    Math::Vec3 pin = from.end + offset;
    Math::Quat pinRotation = Math::Mul(from.endRotation, sourceEdit);
    if (source.followBody)
    {
        pin = from.currentParent + Math::Rotate(bodyFrom, from.end + offset - from.parent);
        pinRotation = Math::Mul(bodyFrom, pinRotation);
    }

    // Mirrored for the other limb (the reference pose is symmetric: its frames tell how the two sides differ).
    const Math::Vec3 mirroredPin{-pin.x, pin.y, pin.z};
    const Math::Quat correction =
        Math::Mul(Math::Conjugate(MirrorModel(aReference.modelRotations[refFrom])), aReference.modelRotations[refTo]);
    const Math::Quat mirroredRotation = Math::Normalize(Math::Mul(MirrorModel(pinRotation), correction));

    settings.enabled = true;
    settings.followBody = source.followBody;
    settings.swivel = -source.swivel;
    Math::Vec3 targetOffset = mirroredPin - to.end;
    Math::Quat targetWorld = mirroredRotation;
    if (source.followBody)
    {
        targetOffset = Math::Rotate(Math::Conjugate(bodyTo), mirroredPin - to.currentParent) - to.end + to.parent;
        targetWorld = Math::Mul(Math::Conjugate(bodyTo), mirroredRotation);
    }
    settings.offset = {targetOffset.x, targetOffset.y, targetOffset.z};
    Pose::PoseOverrides::SetIkChain(static_cast<Pose::IkChain>(target), settings);
    // Pinned rotation = (body) * animation * edit.
    Pose::GizmoState::GetAnimatedModel(hash(MirrorChainBones[target][2]), to.end, to.endRotation);
    const Math::Quat targetEdit = Math::Normalize(Math::Mul(Math::Conjugate(to.endRotation), targetWorld));
    std::array<float, 3> targetAngles{};
    if (RotationToAngles(MirrorChainBones[target][2], targetEdit, false, targetAngles))
    {
        for (auto& angle : targetAngles)
        {
            angle = std::clamp(angle, -180.f, 180.f);
        }
        Pose::PoseOverrides::SetRotationQuat(MirrorChainBones[target][2],
                                             AnglesToRotation(MirrorChainBones[target][2], targetAngles, false), targetAngles);
    }
}

// --- Mirror of physics bones (hair, breasts, clothes) ---------------------------------------------------------------

// Reference pose of a physics skeleton, with each bone's model-space position at rest.
struct PhysicsReference
{
    std::vector<uint64_t> names;
    std::vector<int16_t> parents;
    std::vector<Math::Quat> local;
    std::vector<Math::Quat> model;
    std::vector<Math::Vec3> positions;
};

bool GetPhysicsReference(const Pose::GizmoState::PhysicsSkeleton& aSkeleton, PhysicsReference& aOut)
{
    bool found = false;
    Pose::TargetRegistry::ForEach(
        [&](const Pose::Target& aTarget)
        {
            if (found || aTarget.rig != aSkeleton.rig || aTarget.entity != aSkeleton.entity ||
                aTarget.refRotationsMS.size() != aTarget.boneNames.size() ||
                aTarget.refRotationsLS.size() != aTarget.boneNames.size() ||
                aTarget.refTranslationsLS.size() != aTarget.boneNames.size() ||
                aTarget.parents.size() != aTarget.boneNames.size())
            {
                return;
            }
            found = true;
            aOut.names = aTarget.boneNames;
            aOut.parents = aTarget.parents;
            aOut.local = aTarget.refRotationsLS;
            aOut.model = aTarget.refRotationsMS;
            aOut.positions.assign(aTarget.boneNames.size(), Math::Vec3{});
            for (size_t i = 0; i < aOut.positions.size(); ++i)
            {
                const int16_t p = aOut.parents[i];
                aOut.positions[i] = p >= 0 && static_cast<size_t>(p) < i
                                        ? aOut.positions[p] + Math::Rotate(aOut.model[p], aTarget.refTranslationsLS[i])
                                        : aTarget.refTranslationsLS[i];
            }
        });
    return found;
}

// The name with its side swapped ("dyng_left_chain_02" <-> "dyng_right_chain_02", "l_chest_..." <-> "r_chest_...",
// "..._l" <-> "..._r"), or "" when the name has no side.
std::string SwapSideName(const std::string& aName)
{
    static const std::pair<const char*, const char*> words[] = {{"left", "right"}, {"Left", "Right"}, {"LEFT", "RIGHT"}};
    for (const auto& [a, b] : words)
    {
        for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}})
        {
            const size_t at = aName.find(from);
            if (at != std::string::npos)
            {
                return aName.substr(0, at) + to + aName.substr(at + std::strlen(from));
            }
        }
    }
    static const std::pair<const char*, const char*> marks[] = {{"_l_", "_r_"}, {"_L_", "_R_"}};
    for (const auto& [a, b] : marks)
    {
        for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}})
        {
            const size_t at = aName.find(from);
            if (at != std::string::npos)
            {
                return aName.substr(0, at) + to + aName.substr(at + 3);
            }
        }
    }
    if (aName.size() > 2)
    {
        const std::string head = aName.substr(0, 2);
        const std::string tail = aName.substr(aName.size() - 2);
        if (head == "l_" || head == "r_" || head == "L_" || head == "R_")
        {
            const char side = head[0] == 'l' ? 'r' : head[0] == 'r' ? 'l' : head[0] == 'L' ? 'R' : 'L';
            return std::string(1, side) + aName.substr(1);
        }
        if (tail == "_l" || tail == "_r" || tail == "_L" || tail == "_R")
        {
            const char side = tail[1] == 'l' ? 'r' : tail[1] == 'r' ? 'l' : tail[1] == 'L' ? 'R' : 'L';
            return aName.substr(0, aName.size() - 1) + side;
        }
    }
    return {};
}

// The physics bone on the other side of bone aIndex, or -1: by name (left / right, l_ / r_), checked against the
// rest pose mirrored across the body (within 3 cm: asymmetric hair is left alone), else the own bone found at the
// mirrored rest position (within 1 cm). Bones in the middle have no other side.
int32_t PhysicsPartner(const Pose::GizmoState::PhysicsSkeleton& aSkeleton, const PhysicsReference& aReference,
                       size_t aIndex)
{
    if (aIndex >= aReference.positions.size() || aIndex >= aSkeleton.bones.size())
    {
        return -1;
    }
    const Math::Vec3 rest = aReference.positions[aIndex];
    const Math::Vec3 mirrored{-rest.x, rest.y, rest.z};
    if (std::abs(rest.x) < 0.01f)
    {
        return -1; // in the middle
    }
    const auto own = [&](size_t aBone) { return aBone < aSkeleton.bones.size() && aSkeleton.bones[aBone].chainRoot >= 0; };
    const char* name = RED4ext::CName(aReference.names[aIndex]).ToString();
    const std::string other = name ? SwapSideName(name) : std::string{};
    if (!other.empty())
    {
        const uint64_t hash = RED4ext::CName(other.c_str()).hash;
        const auto it = std::find(aReference.names.begin(), aReference.names.end(), hash);
        if (it == aReference.names.end())
        {
            return -1;
        }
        const size_t index = static_cast<size_t>(std::distance(aReference.names.begin(), it));
        return own(index) && Math::Length(aReference.positions[index] - mirrored) < 0.03f ? static_cast<int32_t>(index) : -1;
    }
    int32_t best = -1;
    float bestDistance = 0.01f;
    for (size_t j = 0; j < aReference.positions.size(); ++j)
    {
        const float distance = Math::Length(aReference.positions[j] - mirrored);
        if (j != aIndex && own(j) && distance < bestDistance)
        {
            best = static_cast<int32_t>(j);
            bestDistance = distance;
        }
    }
    return best;
}

// Mirror mode on a physics bone: its whole chain is copied to the chain on the other side (rotations as a mirror
// image from the skeleton's own reference pose, offsets of the breast bones, the chain's physics switch, pins).
void MirrorPhysicsChain(const CatalogEntry& aEntry)
{
    if (!g_mirror || !aEntry.skeleton || !aEntry.chainRoot || aEntry.bones.empty())
    {
        return;
    }
    const uint64_t moved = RED4ext::CName(aEntry.bones.front()).hash;
    for (const auto& skeleton : Pose::GizmoState::GetPhysicsSkeletons())
    {
        const auto at = std::find_if(skeleton.bones.begin(), skeleton.bones.end(),
                                     [&](const auto& b) { return b.hash == moved && b.chainRoot >= 0; });
        if (at == skeleton.bones.end())
        {
            continue;
        }
        PhysicsReference reference;
        if (!GetPhysicsReference(skeleton, reference) || reference.names.size() != skeleton.bones.size())
        {
            return;
        }
        const int16_t chain = at->chainRoot;
        // Bones of the chain that have another side, and whether the chain has any edit left.
        struct Pair
        {
            size_t s;
            int32_t t;
            const char* sourceName;
            const char* targetName;
        };
        std::vector<Pair> pairs;
        std::string unpaired; // bones of the chain with no other side (diagnostics)
        bool edited = false;
        for (size_t s = 0; s < skeleton.bones.size(); ++s)
        {
            if (skeleton.bones[s].chainRoot != chain)
            {
                continue;
            }
            const char* sourceName = RED4ext::CName(reference.names[s]).ToString();
            if (!sourceName)
            {
                continue;
            }
            std::array<float, 3> values{};
            std::array<float, 3> pinTarget{};
            edited = edited || Pose::PoseOverrides::GetUiAngles(sourceName, values) ||
                     Pose::PoseOverrides::GetTranslation(sourceName, values) ||
                     Pose::PoseOverrides::GetKeepPhysics(sourceName) || Pose::PoseOverrides::GetPin(sourceName, pinTarget);
            const int32_t t = PhysicsPartner(skeleton, reference, s);
            const char* targetName = t >= 0 ? RED4ext::CName(reference.names[t]).ToString() : nullptr;
            if (targetName)
            {
                pairs.push_back({s, t, sourceName, targetName});
            }
            else
            {
                unpaired += std::string(unpaired.empty() ? "" : ", ") + sourceName;
            }
        }
        // Diagnostics (Log=1, at most once a second): each pair, how it was found, how far apart the two rest
        // positions are from a mirror image, and how far the other bone's final rotation is from the mirror of this
        // one's (measured on the last frame, so it shows whether the previous mirror took hold).
        static uint64_t s_lastLog = 0;
        const uint64_t now = GetTickCount64();
        if (Log::g_verbose.load(std::memory_order_relaxed) && now - s_lastLog > 1000)
        {
            s_lastLog = now;
            if (!unpaired.empty())
            {
                Log::Verbose("Mirror physics: no other side for %s", unpaired.c_str());
            }
            for (const auto& pair : pairs)
            {
                const Math::Vec3 rs = reference.positions[pair.s];
                const Math::Vec3 rt = reference.positions[pair.t];
                const float restError = Math::Length(rt - Math::Vec3{-rs.x, rs.y, rs.z}) * 100.f;
                const bool byName = !SwapSideName(pair.sourceName).empty();
                float finalError = -1.f;
                Math::Quat fs{};
                Math::Quat ft{};
                Math::Vec3 unused{};
                if (Pose::GizmoState::GetFinalLocal(reference.names[pair.s], fs, unused) &&
                    Pose::GizmoState::GetFinalLocal(reference.names[pair.t], ft, unused))
                {
                    const Math::Quat change = Math::Mul(Math::Conjugate(reference.local[pair.s]), fs);
                    const Math::Quat changeModel =
                        Math::Mul(Math::Mul(reference.model[pair.s], change), Math::Conjugate(reference.model[pair.s]));
                    const Math::Quat expected = Math::Normalize(Math::Mul(
                        reference.local[pair.t],
                        Math::Mul(Math::Mul(Math::Conjugate(reference.model[pair.t]), MirrorModel(changeModel)),
                                  reference.model[pair.t])));
                    const float dot = std::abs(expected.i * ft.i + expected.j * ft.j + expected.k * ft.k + expected.r * ft.r);
                    finalError = 2.f * std::acos(std::clamp(dot, 0.f, 1.f)) * 57.29578f;
                }
                Log::Verbose("Mirror physics: %s -> %s (%s, rest %.1f cm from a mirror image, final rotation %.1f deg "
                             "from the mirror)",
                             pair.sourceName, pair.targetName, byName ? "name" : "position", restError, finalError);
            }
        }
        if (!edited)
        {
            // The chain was reset: the other one goes back to its physics too (not held in the mirrored pose).
            for (const auto& pair : pairs)
            {
                Pose::PoseOverrides::ResetBone(pair.targetName);
            }
            return;
        }
        // With the physics on, the edits go on top of what the physics does now: only they are mirrored, each side keeps
        // its own movement (the moving pose of this side would be copied otherwise).
        const char* rootName = RED4ext::CName(reference.names[chain]).ToString();
        const bool physicsOn = rootName && Pose::PoseOverrides::GetKeepPhysics(rootName);
        Math::Quat hips{0.f, 0.f, 0.f, 1.f}; // body pins are in the hips' space
        if (Pose::TargetRegistry::ReferencePose body; Pose::TargetRegistry::GetReferencePose(body))
        {
            const auto it = std::find(body.boneNames.begin(), body.boneNames.end(), RED4ext::CName("Hips").hash);
            if (it != body.boneNames.end())
            {
                hips = body.modelRotations[static_cast<size_t>(std::distance(body.boneNames.begin(), it))];
            }
        }
        for (const auto& [s, t, sourceName, targetName] : pairs)
        {
            std::array<float, 3> sourcePin{};
            std::array<float, 3> targetPin{};
            const uint8_t pin = Pose::PoseOverrides::GetPin(sourceName, sourcePin);
            if (pin != 0)
            {
                Math::Vec3 point{sourcePin[0], sourcePin[1], sourcePin[2]};
                point = pin == 2 ? Math::Rotate(hips, point) : point;
                point.x = -point.x;
                point = pin == 2 ? Math::Rotate(Math::Conjugate(hips), point) : point;
                Pose::PoseOverrides::SetPin(targetName, pin, {point.x, point.y, point.z});
            }
            else if (Pose::PoseOverrides::GetPin(targetName, targetPin) != 0)
            {
                Pose::PoseOverrides::SetPin(targetName, 0, {});
            }

            Math::Quat animatedSource{};
            Math::Quat animatedTarget{};
            Math::Vec3 unused{};
            if (!Pose::GizmoState::GetAnimatedLocal(reference.names[s], animatedSource, unused) ||
                !Pose::GizmoState::GetAnimatedLocal(reference.names[t], animatedTarget, unused))
            {
                continue;
            }
            // Same recipe as the body: the change from the reference pose, seen in model space, mirrored.
            std::array<float, 3> angles{};
            Pose::PoseOverrides::GetUiAngles(sourceName, angles);
            const Math::Quat edit = AnglesToRotation(sourceName, angles, false);
            const Math::Quat change =
                physicsOn ? edit : Math::Mul(Math::Conjugate(reference.local[s]), Math::Mul(animatedSource, edit));
            const Math::Quat changeModel =
                Math::Mul(Math::Mul(reference.model[s], change), Math::Conjugate(reference.model[s]));
            const Math::Quat targetChange =
                Math::Mul(Math::Mul(Math::Conjugate(reference.model[t]), MirrorModel(changeModel)), reference.model[t]);
            if (physicsOn)
            {
                SetLocalRotation(targetName, Math::Quat{0.f, 0.f, 0.f, 1.f}, Math::Normalize(targetChange), false);
            }
            else
            {
                SetLocalRotation(targetName, animatedTarget,
                                 Math::Normalize(Math::Mul(reference.local[t], targetChange)), false);
            }

            if (aEntry.allowsTranslation)
            {
                std::array<float, 3> offset{};
                Pose::PoseOverrides::GetTranslation(sourceName, offset);
                const int16_t ps = reference.parents[s];
                const int16_t pt = reference.parents[t];
                if (ps >= 0 && pt >= 0)
                {
                    const Math::Vec3 model = Math::Rotate(reference.model[ps], Math::Vec3{offset[0], offset[1], offset[2]});
                    const Math::Vec3 other =
                        Math::Rotate(Math::Conjugate(reference.model[pt]), Math::Vec3{-model.x, model.y, model.z});
                    Pose::PoseOverrides::SetTranslation(targetName, other.x, other.y, other.z);
                }
            }
            if (static_cast<int16_t>(s) == chain && skeleton.bones[t].chainRoot == t)
            {
                Pose::PoseOverrides::SetKeepPhysics(targetName, Pose::PoseOverrides::GetKeepPhysics(sourceName));
            }
        }
        return;
    }
}

// Mirror mode: the whole tab of the part just edited ("Left arm", "Right hand", ...) is copied to the other side as a
// mirror image - the other limb jumps to the same pose and then follows every change. Physics bones: their chain.
void MirrorGroup(const std::string& aGroup)
{
    if (g_mirror && !aGroup.empty() && aGroup[0] == '~')
    {
        MirrorPhysicsChain(CurrentEntry());
        return;
    }
    Pose::TargetRegistry::ReferencePose reference;
    if (!g_mirror || aGroup.empty() || aGroup == "Head" || !Pose::TargetRegistry::GetReferencePose(reference))
    {
        return;
    }
    const auto refIndex = [&](const char* aBone) -> int32_t
    {
        const auto it = std::find(reference.boneNames.begin(), reference.boneNames.end(), RED4ext::CName(aBone).hash);
        return it == reference.boneNames.end() ? -1 : static_cast<int32_t>(std::distance(reference.boneNames.begin(), it));
    };
    for (const auto& source : GetBoneCatalog())
    {
        if (aGroup != source.group)
        {
            continue;
        }
        const auto* target = OtherSide(source);
        if (!target)
        {
            continue;
        }
        const bool fingerAxes = UsesFingerAxes(*target);
        for (size_t b = 0; b < source.bones.size(); ++b)
        {
            const int32_t chain = ChainOfEnd(source.bones[b]);
            if (chain >= 0 && Pose::PoseOverrides::GetIkChain(static_cast<Pose::IkChain>(chain)).enabled)
            {
                continue; // its hand / foot is placed by the pin, mirrored below
            }
            const int32_t is = refIndex(source.bones[b]);
            const int32_t it = refIndex(target->bones[b]);
            Math::Quat animatedSource{};
            Math::Quat animatedTarget{};
            Math::Vec3 unused{};
            if (is < 0 || it < 0 ||
                !Pose::GizmoState::GetAnimatedLocal(RED4ext::CName(source.bones[b]).hash, animatedSource, unused) ||
                !Pose::GizmoState::GetAnimatedLocal(RED4ext::CName(target->bones[b]).hash, animatedTarget, unused))
            {
                continue;
            }
            // The source bone's local rotation now (animation + edit), as a change from the symmetric reference pose
            // seen in model space, mirrored, and given to the other bone.
            std::array<float, 3> angles{};
            Pose::PoseOverrides::GetUiAngles(source.bones[b], angles);
            const Math::Quat local = Math::Mul(animatedSource, AnglesToRotation(source.bones[b], angles, UsesFingerAxes(source)));
            const Math::Quat change = Math::Mul(Math::Conjugate(reference.localRotations[is]), local);
            const Math::Quat changeModel =
                Math::Mul(Math::Mul(reference.modelRotations[is], change), Math::Conjugate(reference.modelRotations[is]));
            const Math::Quat targetChange = Math::Mul(
                Math::Mul(Math::Conjugate(reference.modelRotations[it]), MirrorModel(changeModel)), reference.modelRotations[it]);
            SetLocalRotation(target->bones[b], animatedTarget,
                             Math::Normalize(Math::Mul(reference.localRotations[it], targetChange)), fingerAxes);
        }
        if (source.allowsTranslation && target->allowsTranslation)
        {
            std::array<float, 3> offset{};
            Pose::PoseOverrides::GetTranslation(source.bones.front(), offset);
            const int32_t is = refIndex(source.bones.front());
            const int32_t it = refIndex(target->bones.front());
            const int16_t ps = is >= 0 ? reference.parents[is] : int16_t(-1);
            const int16_t pt = it >= 0 ? reference.parents[it] : int16_t(-1);
            if (ps >= 0 && pt >= 0 && static_cast<size_t>(ps) < reference.modelRotations.size() &&
                static_cast<size_t>(pt) < reference.modelRotations.size())
            {
                const Math::Vec3 model = Math::Rotate(reference.modelRotations[ps], Math::Vec3{offset[0], offset[1], offset[2]});
                const Math::Vec3 local =
                    Math::Rotate(Math::Conjugate(reference.modelRotations[pt]), Math::Vec3{-model.x, model.y, model.z});
                Pose::PoseOverrides::SetTranslation(target->bones.front(), local.x, local.y, local.z);
            }
        }
    }
    // Limbs: mirror the pin (or drop the other side's pin when this side has none).
    for (int32_t c = 0; c < 4; ++c)
    {
        const bool sourceSide = std::string(MirrorChainBones[c][2]).rfind(aGroup.substr(0, aGroup.find(' ')), 0) == 0;
        const bool limbGroup = aGroup.find("arm") != std::string::npos ? c < 2 : (aGroup.find("leg") != std::string::npos && c >= 2);
        if (sourceSide && limbGroup)
        {
            MirrorChain(c, reference);
        }
    }
}

void MirrorCurrentPart()
{
    MirrorGroup(CurrentEntry().group);
}

void MirrorCurrentChain()
{
    // The pinned limb's tab ("Left arm" for the left hand, ...).
    constexpr const char* groups[] = {"Left arm", "Right arm", "Left leg", "Right leg"};
    MirrorGroup(groups[static_cast<size_t>(CurrentChain())]);
}

// --- Connected chains (hair, clothes) -------------------------------------------------------------------------------

// The chains of every hair / clothing skeleton of the catalog, connected side by side on their rest pose.
struct ChainGroups
{
    struct Place
    {
        size_t chain = 0;
        size_t member = 0;
        int32_t otherSide = -1; // part mirrored by this one
        float x = 0.f;          // rest position, left / right of the body
    };
    uint32_t revision = 0;
    uint64_t retryAt = 0; // some skeleton's rest pose was not there yet
    std::vector<Pose::ChainLayout::Chain> chains;
    std::unordered_map<int32_t, Place> places; // by part
};

const ChainGroups& GetChainGroups()
{
    static ChainGroups s_groups;
    const uint64_t now = GetTickCount64();
    if (s_groups.revision == g_physicsRevision && (s_groups.retryAt == 0 || now < s_groups.retryAt))
    {
        return s_groups;
    }
    const bool waited = s_groups.revision == g_physicsRevision;
    s_groups = {};
    s_groups.revision = g_physicsRevision;

    const auto& catalog = GetBoneCatalog();
    const auto skeletons = Pose::GizmoState::GetPhysicsSkeletons();
    const auto isGrouped = [&](size_t aPart) { return catalog[aPart].skeleton && catalog[aPart].chainRoot &&
                                                      (catalog[aPart].category == 0 || catalog[aPart].category == 2); };
    for (size_t first = 0; first < catalog.size();)
    {
        // Parts of one skeleton follow each other.
        size_t end = first + 1;
        if (!isGrouped(first))
        {
            first = end;
            continue;
        }
        while (end < catalog.size() && isGrouped(end) && std::string_view(catalog[end].group) == catalog[first].group)
        {
            ++end;
        }
        const uint64_t firstHash = RED4ext::CName(catalog[first].bones.front()).hash;
        const auto skeleton = std::find_if(skeletons.begin(), skeletons.end(),
                                           [&](const auto& s)
                                           {
                                               return std::any_of(s.bones.begin(), s.bones.end(), [&](const auto& b)
                                                                  { return b.hash == firstHash && b.chainRoot >= 0; });
                                           });
        PhysicsReference reference;
        if (skeleton == skeletons.end() || !GetPhysicsReference(*skeleton, reference) ||
            reference.names.size() != skeleton->bones.size())
        {
            s_groups.retryAt = now + 500;
            first = end;
            continue;
        }
        std::unordered_map<uint64_t, size_t> index;
        std::vector<float> lengths(skeleton->bones.size(), 0.f);
        for (size_t i = 0; i < skeleton->bones.size(); ++i)
        {
            const auto& bone = skeleton->bones[i];
            index.emplace(bone.hash, i);
            if (bone.chainRoot >= 0 && bone.chainRoot != static_cast<int16_t>(i) && bone.parent >= 0 &&
                static_cast<size_t>(bone.parent) < i)
            {
                const auto parent = static_cast<size_t>(bone.parent);
                lengths[i] = lengths[parent] + Math::Length(reference.positions[i] - reference.positions[parent]);
            }
        }
        std::vector<Pose::ChainLayout::Chain> chains;
        std::unordered_map<size_t, int32_t> partOf; // bone -> part
        for (size_t part = first; part < end; ++part)
        {
            const auto& entry = catalog[part];
            const auto bone = index.find(RED4ext::CName(entry.bones.front()).hash);
            if (bone == index.end())
            {
                continue;
            }
            if (chains.empty() || chains.back().name != entry.chainRoot)
            {
                chains.push_back({entry.chainRoot, entry.category == 0, {}, {}});
            }
            const size_t i = bone->second;
            chains.back().members.push_back({static_cast<int32_t>(part), reference.positions[i], lengths[i], entry.ikMove});
            partOf.emplace(i, static_cast<int32_t>(part));
            s_groups.places[static_cast<int32_t>(part)] = {s_groups.chains.size() + chains.size() - 1,
                                                           chains.back().members.size() - 1, -1, reference.positions[i].x};
        }
        for (const auto& [i, part] : partOf)
        {
            const int32_t other = PhysicsPartner(*skeleton, reference, i);
            const auto it = other >= 0 ? partOf.find(static_cast<size_t>(other)) : partOf.end();
            s_groups.places[part].otherSide = it != partOf.end() ? it->second : -1;
        }
        Pose::ChainLayout::Link(chains, SwapSideName);
        const size_t offset = s_groups.chains.size();
        size_t linked = 0;
        for (auto& chain : chains)
        {
            linked += chain.links.empty() ? 0 : 1;
            for (auto& link : chain.links)
            {
                link += offset;
            }
            s_groups.chains.push_back(std::move(chain));
        }
        Log::Verbose("Connected chains: %s: %zu of %zu", catalog[first].skeleton, linked, chains.size());
        first = end;
    }
    if (waited && s_groups.retryAt == 0)
    {
        RequestRefresh(); // the panel was drawn without them
    }
    return s_groups;
}

// The bones that move along with a part in the mode chosen: none for body parts and breasts. Chains held by a pin stay
// where they are; in mirror mode only the side being edited (the other one is its mirror image).
std::vector<Pose::ChainLayout::Follower> GroupFollowers(int32_t aPart, bool aSkipPinned)
{
    const auto mode = g_chainMode.load();
    const auto& catalog = GetBoneCatalog();
    if (mode == Pose::ChainLayout::Mode::Single || aPart < static_cast<int32_t>(Ui::GetBodyPartCount()) ||
        aPart >= static_cast<int32_t>(catalog.size()))
    {
        return {};
    }
    const auto& groups = GetChainGroups();
    const auto place = groups.places.find(aPart);
    if (place == groups.places.end())
    {
        return {};
    }
    auto followers = Pose::ChainLayout::Followers(groups.chains, place->second.chain, place->second.member, mode);
    const float side = std::abs(place->second.x) < 0.01f ? 1.f : place->second.x;
    std::erase_if(followers,
                  [&](const auto& aFollower)
                  {
                      const auto& other = groups.places.at(aFollower.part);
                      if (g_mirror && other.otherSide >= 0 && other.x * side < 0.f)
                      {
                          return true;
                      }
                      const auto& members = groups.chains[other.chain].members;
                      return aSkipPinned && std::any_of(members.begin(), members.end(),
                                                        [&](const auto& aMember)
                                                        {
                                                            std::array<float, 3> target{};
                                                            return Pose::PoseOverrides::GetPin(
                                                                       catalog[aMember.part].bones.front(), target) != 0;
                                                        });
                  });
    return followers;
}

// The panel's values of the selected part, and the same turn (as seen on the body) for the bones that move along.
void ApplyAnglesToGroup(const std::array<float, 3>& aAngles)
{
    const Pose::PoseOverrides::Batch batch;
    const int32_t part = g_bodyPart;
    const auto followers = GroupFollowers(part);
    const char* bone = CurrentEntry().bones.front();
    const bool fingerAxes = UsesFingerAxes(CurrentEntry());
    const Math::Quat before = AnglesToRotation(bone, CurrentAngles(), fingerAxes);
    ApplyAngles(aAngles);
    MirrorCurrentPart();
    Math::Quat model{};
    if (followers.empty() || !Pose::GizmoState::GetBoneModelRotation(RED4ext::CName(bone).hash, model))
    {
        return;
    }
    const Math::Quat change = Math::Mul(Math::Conjugate(before), AnglesToRotation(bone, CurrentAngles(), fingerAxes));
    const Math::Quat turn = Math::Normalize(Math::Mul(Math::Mul(model, change), Math::Conjugate(model)));
    const float sign = turn.r < 0.f ? -1.f : 1.f;
    const Math::Vec3 axis{turn.i * sign, turn.j * sign, turn.k * sign};
    const float degrees = 2.f * std::atan2(Math::Length(axis), turn.r * sign) * 57.29577951308232f;
    if (degrees < 1e-4f)
    {
        return;
    }
    for (const auto& follower : followers)
    {
        RotateOnePart(follower.part, Math::Normalize(axis), degrees * follower.weight);
    }
    g_bodyPart = part;
}

void ResetCurrentGroup()
{
    const Pose::PoseOverrides::Batch batch;
    const int32_t part = g_bodyPart;
    const auto followers = GroupFollowers(part);
    ResetCurrentPart();
    MirrorCurrentPart();
    for (const auto& follower : followers)
    {
        g_bodyPart = follower.part;
        ResetCurrentPart();
        MirrorCurrentPart();
    }
    g_bodyPart = part;
}
} // namespace

namespace APM::Ui::PhotoModeUi
{
void SetChainMode(int32_t aMode)
{
    g_chainMode = static_cast<Pose::ChainLayout::Mode>(std::clamp(aMode, 0, 2));
}

bool HasLinkedChains(int32_t aPart)
{
    const auto& groups = GetChainGroups();
    const auto place = groups.places.find(aPart);
    if (place == groups.places.end())
    {
        return false;
    }
    const auto& catalog = GetBoneCatalog();
    return std::any_of(groups.chains.begin(), groups.chains.end(),
                       [&](const auto& aChain)
                       {
                           return !aChain.links.empty() && std::string_view(catalog[aChain.members.front().part].group) ==
                                                               catalog[aPart].group;
                       });
}

float PartFollowWeight(int32_t aPart, int32_t aOther)
{
    // Asked for every marker, every frame: worked out again ten times a second, or when something changed.
    static int32_t s_part = -1;
    static uint32_t s_revision = 0;
    static uint64_t s_time = 0;
    static bool s_mirror = false;
    static Pose::ChainLayout::Mode s_mode = Pose::ChainLayout::Mode::All;
    static std::unordered_map<int32_t, float> s_weights;
    const uint64_t now = GetTickCount64();
    if (s_part != aPart || s_revision != g_physicsRevision || s_mirror != g_mirror || s_mode != g_chainMode ||
        now - s_time > 100)
    {
        s_part = aPart;
        s_revision = g_physicsRevision;
        s_mirror = g_mirror;
        s_mode = g_chainMode;
        s_time = now;
        s_weights.clear();
        const auto& places = GetChainGroups().places;
        auto moving = GroupFollowers(aPart);
        moving.push_back({aPart, 1.f});
        for (const auto& bone : moving)
        {
            s_weights[bone.part] = std::max(s_weights[bone.part], bone.weight);
            const auto place = places.find(bone.part);
            if (s_mirror && place != places.end() && place->second.otherSide >= 0)
            {
                auto& other = s_weights[place->second.otherSide];
                other = std::max(other, bone.weight);
            }
        }
    }
    const auto it = s_weights.find(aOther);
    return it != s_weights.end() ? it->second : 0.f;
}

bool IsPartGroupEdited(int32_t aPart)
{
    if (IsPartEdited(aPart))
    {
        return true;
    }
    const auto followers = GroupFollowers(aPart);
    return std::any_of(followers.begin(), followers.end(), [](const auto& f) { return IsPartEdited(f.part); });
}

bool IsPartEdited(int32_t aPart)
{
    const auto& catalog = GetBoneCatalog();
    if (aPart < 0 || aPart >= static_cast<int32_t>(catalog.size()))
    {
        return false;
    }
    // IK chains: upper bone, middle bone, end bone (as in ResetCurrentPart).
    constexpr const char* chainBones[4][3] = {{"LeftArm", "LeftForeArm", "LeftHand"},
                                              {"RightArm", "RightForeArm", "RightHand"},
                                              {"LeftUpLeg", "LeftLeg", "LeftFoot"},
                                              {"RightUpLeg", "RightLeg", "RightFoot"}};
    const auto snapshot = Pose::PoseOverrides::GetSnapshot();
    for (const auto* name : catalog[aPart].bones)
    {
        const uint64_t hash = RED4ext::CName(name).hash;
        for (const auto& bone : snapshot->bones)
        {
            if (bone.boneHash != hash)
            {
                continue;
            }
            const bool turned = bone.hasRotation && std::fabs(bone.rotation.r) < 0.99999f;
            const bool moved = bone.hasTranslation &&
                               (bone.translation[0] != 0.f || bone.translation[1] != 0.f || bone.translation[2] != 0.f);
            if (turned || moved)
            {
                return true;
            }
        }
        for (size_t c = 0; c < 4; ++c)
        {
            const auto& chain = snapshot->ik[c];
            if (!chain.enabled)
            {
                continue;
            }
            const bool offset = chain.offset[0] != 0.f || chain.offset[1] != 0.f || chain.offset[2] != 0.f;
            const std::string_view bone(name);
            if ((bone == chainBones[c][2] && offset) ||
                ((bone == chainBones[c][0] || bone == chainBones[c][1]) && chain.swivel != 0.f))
            {
                return true;
            }
        }
    }
    return false;
}

void ResetSession()
{
    g_mirror = false;
    g_eyeFocus = 150.f;
    g_shownEyeFocus = 0.f;
}

void SetMirror(bool aMirror)
{
    g_mirror = aMirror; // nothing happens until a left / right part is edited
}

bool IsMirror()
{
    return g_mirror;
}

void SetFaceLinked(bool aLinked)
{
    g_faceLinked = aLinked;
}

bool IsFaceLinked()
{
    return g_faceLinked;
}

void SetFaceUnlocked(bool aUnlocked)
{
    g_faceUnlocked = aUnlocked;
}

void SetLimits(bool aLimits)
{
    Pose::JointLimits::SetEnabled(aLimits);
}

bool AreLimitsOn()
{
    return Pose::JointLimits::IsEnabled();
}

bool ApplyHandPreset(bool aRightHand, int32_t aPreset)
{
    // Finger curl of each segment (degrees towards the palm, from the straight reference fingers) and the thumb's
    // local rotations from the reference pose (base, first segment, tip; the same on both hands, the rig is mirrored).
    // Worked out on V's rig: the fist and point thumbs lie across the middle segments of the fingers.
    struct Preset
    {
        std::array<std::array<float, 3>, 4> fingers; // index, middle, ring, little
        std::array<Math::Quat, 3> thumb;             // i, j, k, r
    };
    static const std::array<Preset, 5> Presets = {{
        // Open: straight fingers
        {{{{0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}}},
         {{{0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 0.f, 1.f}}}},
        // Relaxed: a little more curl towards the little finger
        {{{{15.f, 20.f, 10.f}, {20.f, 25.f, 12.f}, {25.f, 30.f, 15.f}, {30.f, 35.f, 18.f}}},
         {{{0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, -0.13053f, 0.99144f}, {0.f, 0.f, -0.13053f, 0.99144f}}}},
        // Fist: the thumb across the middle segments of the index and middle fingers
        {{{{85.f, 95.f, 60.f}, {85.f, 95.f, 60.f}, {85.f, 95.f, 60.f}, {85.f, 95.f, 60.f}}},
         {{{0.16598f, -0.17244f, -0.05488f, 0.96938f},
           {0.f, 0.03699f, -0.47433f, 0.87957f},
           {0.f, -0.13479f, -0.43234f, 0.89158f}}}},
        // Point: index straight, the thumb a little further in, over the middle finger
        {{{{0.f, 0.f, 0.f}, {85.f, 95.f, 60.f}, {85.f, 95.f, 60.f}, {85.f, 95.f, 60.f}}},
         {{{0.00355f, -0.05227f, -0.18870f, 0.98064f},
           {0.f, 0.00319f, -0.44396f, 0.89604f},
           {0.f, 0.03417f, -0.40269f, 0.91470f}}}},
        // Grip: not used (see GripPose below)
        {{{{0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}}},
         {{{0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 0.f, 1.f}}}},
    }};
    if (aPreset < 0 || aPreset >= static_cast<int32_t>(Presets.size()))
    {
        return false;
    }
    // Grip: the whole hand (palm, fingers and thumb) as posed by hand around a handle, local rotations from the
    // reference pose. The rig is mirrored, so the same rotations make the left hand.
    struct BoneRotation
    {
        const char* bone;
        Math::Quat rotation;
    };
    static constexpr BoneRotation GripPose[] = {
        {"InHandThumb", {-0.03654f, 0.14878f, -0.09290f, 0.98382f}},
        {"InHandIndex", {0.00116f, 0.00468f, 0.05029f, 0.99872f}},
        {"InHandMiddle", {-0.00001f, -0.00014f, 0.02201f, 0.99976f}},
        {"InHandRing", {-0.00141f, -0.04478f, 0.02209f, 0.99875f}},
        {"InHandPinky", {-0.00282f, -0.02671f, 0.03048f, 0.99917f}},
        {"HandThumb1", {0.21192f, -0.32700f, -0.19642f, 0.89976f}},
        {"HandThumb2", {-0.17609f, 0.07082f, -0.08865f, 0.97781f}},
        {"HandIndex1", {-0.06781f, 0.07682f, -0.20249f, 0.97391f}},
        {"HandIndex2", {0.02810f, -0.02690f, -0.43799f, 0.89814f}},
        {"HandIndex3", {0.01277f, -0.09502f, -0.46056f, 0.88243f}},
        {"HandMiddle1", {0.00149f, -0.00285f, -0.22042f, 0.97540f}},
        {"HandMiddle2", {-0.01767f, 0.02189f, -0.56941f, 0.82157f}},
        {"HandMiddle3", {-0.01027f, 0.03866f, -0.36704f, 0.92935f}},
        {"HandRing1", {0.00445f, 0.04516f, -0.18019f, 0.98259f}},
        {"HandRing2", {-0.01730f, 0.03108f, -0.49654f, 0.86728f}},
        {"HandRing3", {-0.01452f, 0.06282f, -0.45375f, 0.88879f}},
        {"HandPinky1", {0.00571f, -0.11799f, -0.14799f, 0.98191f}},
        {"HandPinky2", {-0.02308f, 0.09438f, -0.38407f, 0.91818f}},
        {"HandPinky3", {0.02518f, 0.07176f, -0.32338f, 0.94321f}},
    };
    constexpr int32_t GripPreset = 4;

    const auto& preset = Presets[static_cast<size_t>(aPreset)];
    const std::string side = aRightHand ? "Right" : "Left";
    g_noLimits = true;
    bool any = false;

    if (aPreset == GripPreset)
    {
        for (const auto& entry : GripPose)
        {
            const std::string bone = side + entry.bone;
            Math::Quat reference{};
            float sign = 1.f;
            if (!Pose::JointLimits::GetReferenceFrame(bone, true, reference, sign))
            {
                continue;
            }
            any = SetBoneLocal(bone.c_str(), Math::Normalize(Math::Mul(reference, entry.rotation)), true) || any;
        }
        MirrorGroup(aRightHand ? "Right hand" : "Left hand");
        g_noLimits = false;
        RequestRefresh();
        return any;
    }

    // The other presets leave the palm to the animation.
    for (const char* palm : {"InHandIndex", "InHandMiddle", "InHandRing", "InHandPinky"})
    {
        Pose::PoseOverrides::ResetBone(side + palm);
    }

    const std::array<std::string, 3> thumbBones = {side + "InHandThumb", side + "HandThumb1", side + "HandThumb2"};
    for (size_t s = 0; s < thumbBones.size(); ++s)
    {
        Math::Quat reference{};
        float sign = 1.f;
        if (!Pose::JointLimits::GetReferenceFrame(thumbBones[s], true, reference, sign))
        {
            continue;
        }
        const Math::Quat wanted = Math::Normalize(Math::Mul(reference, preset.thumb[s]));
        any = SetBoneLocal(thumbBones[s].c_str(), wanted, true) || any;
    }

    static constexpr const char* Fingers[] = {"Index", "Middle", "Ring", "Pinky"};
    for (size_t f = 0; f < std::size(Fingers); ++f)
    {
        for (int32_t s = 0; s < 3; ++s)
        {
            const std::string bone = side + "Hand" + Fingers[f] + std::to_string(s + 1);
            Math::Quat reference{};
            float sign = 1.f;
            if (!Pose::JointLimits::GetReferenceFrame(bone, true, reference, sign))
            {
                continue;
            }
            const std::array<float, 3> angles = {preset.fingers[f][static_cast<size_t>(s)] * sign, 0.f, 0.f};
            const Math::Quat wanted = Math::Normalize(Math::Mul(reference, AnglesToRotation(bone.c_str(), angles, true)));
            any = SetBoneLocal(bone.c_str(), wanted, true) || any;
        }
    }
    MirrorGroup(aRightHand ? "Right hand" : "Left hand");
    g_noLimits = false;
    RequestRefresh();
    return any;
}

// --- Saved hand poses -----------------------------------------------------------------------------------------------
// Palm and fingers of one hand, as local rotations from the reference pose without the side (the rig is mirrored, so
// the same file poses either hand). Files: red4ext/plugins/AdvancedPoseMod/hands/<name>.json (subfolders allowed).
namespace
{
constexpr const char* HandPoseBones[] = {
    "InHandThumb", "InHandIndex", "InHandMiddle", "InHandRing", "InHandPinky", "HandThumb1",  "HandThumb2",
    "HandIndex1",  "HandIndex2",  "HandIndex3",   "HandMiddle1", "HandMiddle2", "HandMiddle3", "HandRing1",
    "HandRing2",   "HandRing3",   "HandPinky1",   "HandPinky2",  "HandPinky3",
};
} // namespace

std::filesystem::path GetHandPoseDirectory()
{
    return GetRuntime().pluginDir / L"hands";
}

std::vector<std::string> ListHandPoses()
{
    return NamedFiles::List(GetHandPoseDirectory());
}

bool SaveHandPose(const std::string& aName, bool aRightHand)
{
    std::filesystem::path path;
    if (!NamedFiles::Resolve(GetHandPoseDirectory(), aName, path))
    {
        Log::Warn("SaveHandPose: invalid name");
        return false;
    }
    const std::string side = aRightHand ? "Right" : "Left";
    nlohmann::json root;
    root["format"] = "AdvancedPoseMod.Hand";
    root["version"] = 1;
    auto& bones = root["bones"] = nlohmann::json::object();
    for (const char* bone : HandPoseBones)
    {
        const std::string name = side + bone;
        Math::Quat reference{};
        float sign = 1.f;
        Math::Quat local{};
        Math::Vec3 translation{};
        if (!Pose::JointLimits::GetReferenceFrame(name, true, reference, sign) ||
            !Pose::GizmoState::GetFinalLocal(RED4ext::CName(name.c_str()).hash, local, translation))
        {
            continue;
        }
        const Math::Quat relative = Math::Normalize(Math::Mul(Math::Conjugate(reference), local));
        bones[bone] = {relative.i, relative.j, relative.k, relative.r};
    }
    if (bones.empty())
    {
        Log::Warn("SaveHandPose: the hand is not available");
        return false;
    }
    if (!NamedFiles::Write(path, root.dump(1)))
    {
        Log::Error("SaveHandPose: cannot write %s", NamedFiles::ToUtf8(path).c_str());
        return false;
    }
    Log::Info("Hand pose saved: %s (%s hand, %zu bones)", aName.c_str(), side.c_str(), bones.size());
    return true;
}

std::string SaveNewHandPose(const std::string& aFolder, bool aRightHand)
{
    const auto name = NamedFiles::FreeName(GetHandPoseDirectory(), aFolder, "Hand");
    return !name.empty() && SaveHandPose(name, aRightHand) ? name : std::string();
}

bool LoadHandPose(const std::string& aName, bool aRightHand)
{
    std::filesystem::path path;
    if (!NamedFiles::Resolve(GetHandPoseDirectory(), aName, path))
    {
        return false;
    }
    std::ifstream in(path);
    if (!in)
    {
        Log::Warn("LoadHandPose: file not found: %s", NamedFiles::ToUtf8(path).c_str());
        return false;
    }
    std::vector<std::pair<std::string, Math::Quat>> rotations;
    try
    {
        const auto root = nlohmann::json::parse(in);
        for (const char* bone : HandPoseBones)
        {
            const auto it = root.at("bones").find(bone);
            if (it == root.at("bones").end())
            {
                continue;
            }
            const auto q = it->get<std::array<float, 4>>();
            rotations.emplace_back(bone, Math::Normalize(Math::Quat{q[0], q[1], q[2], q[3]}));
        }
    }
    catch (const std::exception& e)
    {
        Log::Error("LoadHandPose: %s: %s", aName.c_str(), e.what());
        return false;
    }
    const std::string side = aRightHand ? "Right" : "Left";
    g_noLimits = true; // stored as posed (it was within the limits, or the user wanted it so)
    bool any = false;
    for (const auto& [bone, rotation] : rotations)
    {
        const std::string name = side + bone;
        Math::Quat reference{};
        float sign = 1.f;
        if (!Pose::JointLimits::GetReferenceFrame(name, true, reference, sign))
        {
            continue;
        }
        any = SetBoneLocal(name.c_str(), Math::Normalize(Math::Mul(reference, rotation)), true) || any;
    }
    MirrorGroup(aRightHand ? "Right hand" : "Left hand");
    g_noLimits = false;
    RequestRefresh();
    Log::Info("Hand pose loaded: %s (%s hand, %zu bones)", aName.c_str(), side.c_str(), rotations.size());
    return any;
}

bool DeleteHandPose(const std::string& aName)
{
    std::filesystem::path path;
    std::error_code ec;
    return NamedFiles::Resolve(GetHandPoseDirectory(), aName, path) && std::filesystem::remove(path, ec);
}

std::string RenameHandPose(const std::string& aOldName, const std::string& aNewName)
{
    return NamedFiles::Rename(GetHandPoseDirectory(), aOldName, aNewName);
}
} // namespace APM::Ui::PhotoModeUi
