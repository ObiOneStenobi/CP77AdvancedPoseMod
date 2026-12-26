#include "Game/PhotoModeMenuGuard.hpp"

#include "Core/CrashGuard.hpp"
#include "Core/Log.hpp"
#include "Core/Runtime.hpp"
#include "Core/SafeMemory.hpp"
#include "Game/AddressHashes.hpp"
#include "Game/PhotoModeTracker.hpp"
#include "Pose/EyelidFollow.hpp"
#include "Pose/FacePoses.hpp"
#include "Pose/LookAtCamera.hpp"
#include "Ui/PhotoModeUi.hpp"

#include <RED4ext/Detail/AddressHashes.hpp>
#include <RED4ext/RED4ext.hpp>
#include <RED4ext/Relocation.hpp>

#include <array>
#include <cstring>

// Our menu items use attribute keys the game does not know (7700-7999). Their values are handled by the
// plugin, so they must not reach the game's Photo Mode system. gameuiPhotoModeMenuController::OnAttributeUpdated
// (native) parses its arguments and forwards them with `call Forward(this + 0x130, attribute, value, apply)`
// (+0x140 since 2.5);
// we hook that internal call and drop our keys. In 2.51 the call is inlined in the handler: we hook the callback it runs
// (parameters by address), which only the menu uses; it jumps to PhotoModeSystem::SetAttributeValue, which the game also
// calls on its own (not hooked for that).
namespace
{
using Forward_t = void (*)(void* aCallback, uint32_t aAttribute, float aValue, bool aApply);

void* g_addrForward = nullptr;
Forward_t g_origForward = nullptr;
// The menu's forward target and its last "apply" flag, to send the game Look at camera values of our own (game thread
// only: the menu forwards and UpdateGameLookAt run there). Dropped when leaving Photo Mode is confirmed and when it ends
// (the menu goes away).
std::atomic<void*> g_menuCallback = nullptr;
std::atomic<bool> g_menuApply = true;

void Detour_Forward(void* aCallback, uint32_t aAttribute, float aValue, bool aApply)
{
    if (APM::Ui::PhotoModeUi::IsOwnAttribute(aAttribute))
    {
        return;
    }
    g_menuCallback = aCallback;
    g_menuApply = aApply;
    APM::CrashGuard::Guard("Photo Mode menu attribute", [&] {
        if (aAttribute == 15 || aAttribute == 74)
        {
            APM::Log::Verbose("Photo Mode look at camera: attribute %u = %.0f", aAttribute, aValue);
        }
        else if (aAttribute == 28)
        {
            APM::Log::Verbose("Photo Mode facial expression: %.0f", aValue);
            APM::Pose::EyelidFollow::SetExpression(0, static_cast<int32_t>(aValue + 0.5f));
            APM::Pose::FacePoses::OnExpressionChanged(0, static_cast<int32_t>(aValue + 0.5f));
        }
        else if (aAttribute == 56)
        {
            // Facial expression of the character selected in the NPC page (attribute 68).
            const int32_t npc = APM::Pose::LookAtCamera::g_selectedNpc.load();
            APM::Log::Verbose("Photo Mode facial expression of added character %d: %.0f", npc + 1, aValue);
            if (npc >= 0 && npc < 3)
            {
                APM::Pose::EyelidFollow::SetExpression(static_cast<uint32_t>(npc) + 1, static_cast<int32_t>(aValue + 0.5f));
                APM::Pose::FacePoses::OnExpressionChanged(static_cast<uint32_t>(npc) + 1,
                                                          static_cast<int32_t>(aValue + 0.5f));
            }
        }
        else
        {
            // Research (debug log): which attributes the Photo Mode menu changes (e.g. the added characters' options).
            APM::Log::Verbose("Photo Mode attribute %u = %.3f", aAttribute, aValue);
        }
        // While the plugin holds the game's Look at camera off, the menu sends its target back to "head" (74 / 78 = 1 a
        // few frames after 15 = 0, test 31/10): that is not the user's choice.
        const int32_t npc = APM::Pose::LookAtCamera::g_selectedNpc;
        const uint32_t owner = aAttribute == 74 ? 0u : (aAttribute == 78 && npc >= 0 && npc < 3 ? static_cast<uint32_t>(npc) + 1 : 4u);
        if (owner < 4 && APM::Pose::LookAtCamera::g_gameOffSince[owner] != 0)
        {
            APM::Log::Verbose("Character %u: look at camera target %.0f from the menu ignored (game's turn held off)",
                              owner, aValue);
            return;
        }
        APM::Pose::LookAtCamera::OnPhotoModeAttribute(aAttribute, aValue);
    });
    g_origForward(aCallback, aAttribute, aValue, aApply);
}

#ifdef APM_GAME_251
using Callback_t = void (*)(void* aCallback, const uint32_t* aAttribute, const float* aValue, const bool* aApply);
Callback_t g_origCallback = nullptr;

void Detour_Callback(void* aCallback, const uint32_t* aAttribute, const float* aValue, const bool* aApply)
{
    Detour_Forward(aCallback, *aAttribute, *aValue, *aApply);
}

void CallCallback(void* aCallback, uint32_t aAttribute, float aValue, bool aApply)
{
    g_origCallback(aCallback, &aAttribute, &aValue, &aApply);
}

// The callback, when its code is the expected one: reads the parameters and jumps to SetAttributeValue.
uintptr_t FindCallback()
{
    constexpr std::array<uint8_t, 16> expected = {0x45, 0x0F, 0xB6, 0x09,        // movzx r9d, byte ptr [r9]
                                                  0xF3, 0x41, 0x0F, 0x10, 0x10,  // movss xmm2, dword ptr [r8]
                                                  0x8B, 0x12,                    // mov edx, dword ptr [rdx]
                                                  0x48, 0x8B, 0x49, 0x08, 0xE9}; // mov rcx, [rcx+8]; jmp
    const uintptr_t callback = APM::SafeMemory::FindAddress(APM::AddressHashes::PhotoModeMenu_UpdateAttribute);
    const uintptr_t target = APM::SafeMemory::FindAddress(APM::AddressHashes::PhotoModeSystem_SetAttributeValue);
    std::array<uint8_t, expected.size() + sizeof(int32_t)> code{};
    if (!callback || !target || !APM::SafeMemory::ReadBytes(callback, code.data(), code.size()) ||
        std::memcmp(code.data(), expected.data(), expected.size()) != 0)
    {
        return 0;
    }
    int32_t rel = 0;
    std::memcpy(&rel, &code[expected.size()], sizeof(rel));
    return callback + code.size() + static_cast<intptr_t>(rel) == target ? callback : 0;
}
#else
uintptr_t FindForwardCall(uintptr_t aHandler)
{
    // lea rcx, [rdi+disp32] with a small displacement (0x130 in 2.31, 0x140 in 2.5)
    constexpr std::array<uint8_t, 3> leaPattern = {0x48, 0x8D, 0x8F};

    std::array<uint8_t, 0x140> code{};
    if (!APM::SafeMemory::ReadBytes(aHandler, code.data(), code.size()))
    {
        return 0;
    }

    for (size_t i = 0; i + 7 < code.size(); ++i)
    {
        if (std::memcmp(&code[i], leaPattern.data(), leaPattern.size()) != 0 || code[i + 5] != 0 || code[i + 6] != 0 ||
            code[i + 4] != 0x01)
        {
            continue;
        }
        for (size_t j = i + 7; j + 5 <= code.size() && j < i + 0x24; ++j)
        {
            if (code[j] == 0xE8)
            {
                int32_t rel = 0;
                std::memcpy(&rel, &code[j + 1], sizeof(rel));
                const uintptr_t target = aHandler + j + 5 + static_cast<intptr_t>(rel);
                return APM::SafeMemory::IsInGameImage(target) ? target : 0;
            }
        }
    }
    return 0;
}
#endif

// Photo Mode's Look at camera of a character, as the game sees it (the plugin's state is not touched). An added
// character's values go through the NPC page's character selector, put back after. Nothing is sent once leaving Photo
// Mode is confirmed, nor for an added character that is gone (the game may be tearing the characters down: selecting
// one then could make it work on a puppet being destroyed). False when nothing was sent.
bool SendGameLookAt(uint32_t aCharacter, int32_t aMode, int32_t aTarget, bool aWithTarget)
{
    void* const callback = g_menuCallback.load();
    const bool apply = g_menuApply.load();
    if (!callback || !APM::PhotoModeTracker::IsActive() ||
        (aCharacter > 0 && APM::PhotoModeTracker::GetCharacterPuppet(aCharacter) == 0))
    {
        return false;
    }
    if (aCharacter == 0)
    {
        g_origForward(callback, 15, static_cast<float>(aMode), apply);
        if (aWithTarget)
        {
            g_origForward(callback, 74, static_cast<float>(aTarget), apply);
        }
        return true;
    }
    const int32_t selected = APM::Pose::LookAtCamera::g_selectedNpc;
    g_origForward(callback, 68, static_cast<float>(aCharacter - 1), apply);
    g_origForward(callback, 58, static_cast<float>(aMode), apply);
    if (aWithTarget)
    {
        g_origForward(callback, 78, static_cast<float>(aTarget), apply);
    }
    g_origForward(callback, 68, static_cast<float>(selected), apply);
    return true;
}
} // namespace

namespace APM::PhotoModeMenuGuard
{
void UpdateGameLookAt()
{
    namespace LookAt = APM::Pose::LookAtCamera;
    if (!g_origForward || !g_menuCallback.load() || !PhotoModeTracker::IsActive())
    {
        return;
    }
    CrashGuard::Guard("Photo Mode look at camera (clean pose)", [] {
        for (uint32_t c = 0; c < static_cast<uint32_t>(LookAt::g_gameOffSince.size()); ++c)
        {
            const uint64_t since = LookAt::g_gameOffSince[c];
            const uint32_t generation = LookAt::PoseGeneration(c);
            if (since == 0)
            {
                if (!LookAt::g_wantsCleanFrame[c].exchange(false) || LookAt::Reach(c) < 2 || !LookAt::AimsAtCamera(c))
                {
                    continue;
                }
                LookAt::g_cleanFrameTaken[c] = false;
                LookAt::g_poseSettled[c] = false;
                LookAt::g_gameOffGeneration[c] = generation;
                LookAt::g_gameOffSince[c] = LookAt::NowMs();
                if (!SendGameLookAt(c, 0, 0, false))
                {
                    LookAt::ResetCleanFrame(c);
                    continue;
                }
                Log::Verbose("Character %u: game's Look at camera off for a moment (pose without it)", c);
                continue;
            }
            if (LookAt::g_gameOffGeneration[c] != generation)
            {
                // Another Photo Mode pose meanwhile: wait for that one.
                LookAt::g_poseSettled[c] = false;
                LookAt::g_gameOffGeneration[c] = generation;
                LookAt::g_gameOffSince[c] = LookAt::NowMs();
                continue;
            }
            if (LookAt::g_cleanFrameTaken[c] || LookAt::NowMs() - since >= LookAt::GameLookAtOffMaxMs)
            {
                const bool taken = LookAt::g_cleanFrameTaken[c];
                const bool settled = LookAt::g_poseSettled[c];
                LookAt::ResetCleanFrame(c);
                // As the plugin has it now (the user may have changed it meanwhile).
                if (!SendGameLookAt(c, LookAt::g_mode[c], LookAt::g_target[c], true))
                {
                    continue;
                }
                Log::Verbose("Character %u: game's Look at camera back on after %llu ms (%s)", c,
                             static_cast<unsigned long long>(LookAt::NowMs() - since),
                             taken ? (settled ? "pose remembered, held still" : "pose remembered, still moving") : "timeout");
            }
        }
    });
}

void ForgetMenu()
{
    g_menuCallback = nullptr;
}

void OnExitRequested()
{
    namespace LookAt = APM::Pose::LookAtCamera;
    // A pending "game's Look at camera off for a moment" is dropped: nothing more is sent to the game.
    ForgetMenu();
    for (uint32_t c = 0; c < static_cast<uint32_t>(LookAt::g_gameOffSince.size()); ++c)
    {
        LookAt::ResetCleanFrame(c);
        LookAt::g_gameOffGeneration[c] = 0;
    }
}

#ifdef APM_GAME_251
bool Install()
{
    const uintptr_t callback = FindCallback();
    if (!callback)
    {
        Log::Warn("MenuGuard: menu callback not found; custom menu values will also reach the game");
        return false;
    }
    g_addrForward = reinterpret_cast<void*>(callback);
    if (!AttachHook(g_addrForward, &Detour_Callback, &g_origCallback))
    {
        Log::Warn("MenuGuard: failed to hook the menu callback");
        g_addrForward = nullptr;
        return false;
    }
    g_origForward = &CallCallback;
    Log::Info("MenuGuard: menu callback=+0x%llX hooked",
              static_cast<unsigned long long>(callback - SafeMemory::GetGameImageBase()));
    return true;
}
#else
bool Install()
{
    auto* rtti = RED4ext::CRTTISystem::Get();
    auto* cls = rtti ? rtti->GetClass("gameuiPhotoModeMenuController") : nullptr;
    auto* func = cls ? cls->GetFunction("OnAttributeUpdated") : nullptr;
    if (!func)
    {
        Log::Warn("MenuGuard: OnAttributeUpdated not found; custom menu values will also reach the game");
        return false;
    }

    const auto* table = reinterpret_cast<const uintptr_t*>(
        SafeMemory::FindAddress(RED4ext::Detail::AddressHashes::CBaseFunction_Handlers));
    const uintptr_t handler = table ? table[func->GetRegIndex()] : 0;
    const uintptr_t forward = SafeMemory::IsInGameImage(handler) ? FindForwardCall(handler) : 0;
    if (!forward)
    {
        Log::Warn("MenuGuard: forward call not found; custom menu values will also reach the game");
        return false;
    }

    g_addrForward = reinterpret_cast<void*>(forward);
    if (!AttachHook(g_addrForward, &Detour_Forward, &g_origForward))
    {
        Log::Warn("MenuGuard: failed to hook the forward call");
        g_addrForward = nullptr;
        return false;
    }

    const auto base = SafeMemory::GetGameImageBase();
    Log::Info("MenuGuard: OnAttributeUpdated=+0x%llX forward=+0x%llX hooked",
              static_cast<unsigned long long>(handler - base), static_cast<unsigned long long>(forward - base));
    return true;
}
#endif

void Uninstall()
{
    if (g_addrForward)
    {
        DetachHook(g_addrForward);
        g_addrForward = nullptr;
    }
}
} // namespace APM::PhotoModeMenuGuard
