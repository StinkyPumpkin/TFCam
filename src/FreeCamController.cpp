// TFCam - free camera for Skyrim
// Copyright (C) 2026 StinkyPumpkin and the TFCam contributors listed in NOTICE.txt
// SPDX-License-Identifier: GPL-3.0-only
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, version 3 of the License.
//
// This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
// even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
// General Public License for more details.
//
// You should have received a copy of the GNU General Public License along with this program. If
// not, see <https://www.gnu.org/licenses/>.

#include "FreeCamController.h"
#include "KeyCode.h"
#include "CamPathPrisma.h"
#include "FreezeTime.h"
#include "FixedCam.h"
#include "FovFx.h"
#include "FreeCamMenu.h"
#include "CameraLight.h"
#include "HUDHider.h"
#include "FcfwBridge.h"
#include "SlccBridge.h"
#include "SceneTracker.h"
#include "CellEntryCam.h"
#include "SceneCam.h"
#include "AmbientCam.h"
#include "ConvoCam.h"
#include "CamCollision.h"
#include "CamBlur.h"
#include "CamPath.h"

#include <RE/I/INISettingCollection.h>
#include <RE/A/AttackBlockHandler.h>
#include <RE/M/MouseMoveEvent.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <chrono>
#include <thread>
#include <Windows.h>
#include <intrin.h>

namespace FreeCam {

    static Settings s_settings;
    static std::atomic<void (*)()> s_snapHandler{ nullptr };  // 0.9.2: photo tool owns the screenshot key
    static float    s_rollAngle = 0.0f;
    static float    s_extraRoll = 0.0f;  // 0.17.0: orbit roll / camera path roll on top of s_rollAngle
    static float    s_apiRoll   = 0.0f;  // 0.17.0: TFCamAPI v5 - another mod's free camera (PhotoStudio)
    static float    s_baseFOV   = 0.0f;
    static bool     s_altSlow   = false;  // Alt slow-mode active
    static bool     s_slowHeld  = false;  // configurable slow key currently held (fed by the input sink)
    static bool     s_fastHeld  = false;  // 0.14.0: configurable fast key currently held
    static float    s_speedScale = 1.0f;  // 0.14.0: factor on the base speed while s_altSlow (1/5 slow, fastMultiplier fast)
    // 0.14.0 smooth FOV: the wheel / FOV actions set a target and the Update hook eases the live FOV toward it. Whenever
    // the live FOV is not what the easing wrote last (another mod, the Scene Camera, a menu restore), it is theirs and
    // the easing lets go.
    static bool     s_fovEasing = false;
    static float    s_fovTarget = 0.0f;
    static float    s_fovLast   = 0.0f;
    // FreeCameraState fields (capture + freeze the transform). 0.8.0: read through CommonLibSSE-NG's typed
    // RE::FreeCameraState instead of raw offsets. NG keeps one layout for SE 1.5.97, AE 1.6.x and 1.7.x (no 1.7
    // change modelled for this class); the asserts pin it to the offsets 0.7.x hard-coded, so the fields read and
    // written are byte-for-byte the same as before.
    //   translation (NiPoint3) 0x30, rotation (x = pitch, y = yaw) 0x3C, zUpDown 0x44, verticalDirection 0x4C
    static_assert(offsetof(RE::FreeCameraState, translation) == 0x30);
    static_assert(offsetof(RE::FreeCameraState, rotation) == 0x3C);
    static_assert(offsetof(RE::FreeCameraState, zUpDown) == 0x44);
    static_assert(offsetof(RE::FreeCameraState, verticalDirection) == 0x4C);

    // Only ever called on the free camera's own state (the FreeCameraState vtable hooks, or currentState while
    // IsInFreeCameraMode()). TESCameraState is FreeCameraState's first base, at offset 0.
    static RE::FreeCameraState* AsFreeCam(RE::TESCameraState* a_state) {
        return static_cast<RE::FreeCameraState*>(a_state);
    }

    // 0.8.0: PlayerCamera's FOVs sit in NG's RUNTIME_DATA2 block (0x13C on SE/AE incl. 1.7, 0x158 on VR).
    static float& WorldFOV(RE::PlayerCamera* a_cam) { return a_cam->GetRuntimeData2().worldFOV; }
    static float& FirstPersonFOV(RE::PlayerCamera* a_cam) { return a_cam->GetRuntimeData2().firstPersonFOV; }

    // 0.14.0: one wheel notch / FOV action. With smoothing on, successive notches add up on the target instead of on the
    // half-eased live value, so a fast scroll covers the full distance.
    static void NudgeFOV(RE::PlayerCamera* a_cam, float a_delta) {
        const float cur = WorldFOV(a_cam);
        const float lo  = s_settings.fovMin;
        const float hi  = s_settings.fovMax;
        if (!s_settings.smoothFov) {
            s_fovEasing = false;
            WorldFOV(a_cam) = std::clamp(cur + a_delta, lo, hi);
            return;
        }
        const float from = (s_fovEasing && std::fabs(cur - s_fovLast) < 0.05f) ? s_fovTarget : cur;
        s_fovTarget = std::clamp(from + a_delta, lo, hi);
        s_fovLast   = cur;
        s_fovEasing = true;
    }

    // Menu-exit camera restore: other mods (e.g. Show-Player-In-Inventory) reposition
    // the camera on menu open and RESET it on menu close — which yanks the free cam
    // back onto the player. We continuously save the live free-cam transform (while no
    // menu is up) and re-assert it the frame AFTER a menu closes, so we win that fight.
    static RE::NiPoint3  s_menuSaveTrans{0.0f, 0.0f, 0.0f};
    static float         s_menuSaveRot[2] = {0.0f, 0.0f};  // pitch, yaw
    static float         s_menuSaveFOV = 0.0f;
    static bool          s_menuRestorePending = false;
    static bool          s_menuSaveValid = false;  // have we captured a real position this session?

    // 0.7.7: this free-cam session was begun by TFCam / vanilla tfc (no FCFW timeline at Begin).
    static bool          s_sessionDriven = false;

    // 0.7.7 SLCC hand-over: pose to start the next TFCam-driven session from (applied on its first Update).
    static bool          s_entryPosePending = false;
    static RE::NiPoint3  s_entryPos{0.0f, 0.0f, 0.0f};
    static float         s_entryPitch = 0.0f;
    static float         s_entryYaw   = 0.0f;

    static void SetCameraSpeed(float speed) {
        auto* ini = RE::INISettingCollection::GetSingleton();
        if (!ini) return;
        auto* setting = ini->GetSetting("fFreeCameraTranslationSpeed:Camera");
        if (setting) {
            setting->data.f = speed;
        }
    }

    // 0.14.0: Ctrl + mouse wheel = the base fly speed, up or down 15% a notch (0.5 .. 50, the menu slider's range). Saved to
    // TFCam.ini like the slider; the slow / fast key factor stays applied on top.
    static void AdjustFlySpeed(int a_dir) {
        const float before = FreeCamMenu::GetCameraSpeed();
        FreeCamMenu::SetCameraSpeed(before * (a_dir > 0 ? 1.15f : 1.0f / 1.15f));
        const float now = FreeCamMenu::GetCameraSpeed();
        SetCameraSpeed(s_altSlow ? now * s_speedScale : now);
        SKSE::log::info("FreeCam: fly speed {:.1f} (Ctrl + wheel)", now);  // no HUD message: the HUD is hidden in free cam
    }

    // ---- 0.7.9 diagnostics + scripted-tfc guard state ---------------------------------------------------------
    // The Begin/End hooks do NOT always run on the main thread: PapyrusUtil's MiscUtil.ToggleFreeCamera (SexLab P+,
    // Prism) and ConsoleUtil.ExecuteCommand("tfc") (Poser Hotkeys Plus) call into the camera from Papyrus VM threads
    // (proven 2026-09-26: SKSEMenuFramework.log shows TFCam's HUD RestoreAll on threads 7528/19496/25188, main = 7960).
    // Everything below is safe to touch from any thread.
    static std::atomic<std::uint32_t> s_mainThreadId{ 0 };

    // Last key-down TFCam's input sink saw on the keyboard / gamepad (written on the main thread by the sink).
    struct LastPress {
        std::uint32_t code      = 0;
        int           device    = -1;
        char          event[32] = {};
        std::int64_t  qpc       = 0;
    };
    static std::mutex                s_lastPressLock;
    static LastPress                 s_lastPress;
    static std::atomic<std::int64_t> s_lastJumpQpc{ 0 };       // last press of the Jump key (user event or mapped key)
    static std::atomic<bool>         s_scriptTfcSession{ false };  // this free cam was opened by a script's console tfc

    static std::int64_t QpcNow() {
        LARGE_INTEGER t;
        ::QueryPerformanceCounter(&t);
        return t.QuadPart;
    }

    static double MsSince(std::int64_t a_qpc) {
        static const double freq = [] {
            LARGE_INTEGER f;
            ::QueryPerformanceFrequency(&f);
            return static_cast<double>(f.QuadPart);
        }();
        return static_cast<double>(QpcNow() - a_qpc) * 1000.0 / freq;
    }

    void NoteMainThread() {
        s_mainThreadId = static_cast<std::uint32_t>(::GetCurrentThreadId());
    }

    std::string ThreadTag() {
        const auto id   = static_cast<std::uint32_t>(::GetCurrentThreadId());
        const auto main = s_mainThreadId.load();
        if (main == 0) return std::format("thread {}", id);
        return id == main ? std::format("thread {} (main)", id)
                          : std::format("thread {} (NOT the main thread: a Papyrus VM thread or another worker)", id);
    }

    // Who called into the camera, as module+offset return addresses (SkyrimSE.exe offsets map to Address Library
    // IDs offline). A few microseconds per free cam toggle; never used per frame. The first entry is TFCam's own hook.
    __declspec(noinline) static std::string CallerChain(unsigned long a_frames) {
        void*       frames[32] = {};
        const auto  count      = ::CaptureStackBackTrace(1, (std::min)(a_frames, 32ul), frames, nullptr);
        std::string out;
        for (unsigned short i = 0; i < count; ++i) {
            const auto  addr = reinterpret_cast<std::uintptr_t>(frames[i]);
            HMODULE     mod  = nullptr;
            std::string entry;
            if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(frames[i]), &mod) && mod) {
                wchar_t           path[MAX_PATH] = {};
                const DWORD       len            = ::GetModuleFileNameW(mod, path, MAX_PATH);
                std::wstring_view full(path, len);
                const auto        slash = full.find_last_of(L"\\/");
                const auto        base  = slash == std::wstring_view::npos ? full : full.substr(slash + 1);
                for (const wchar_t c : base) entry.push_back(c < 0x80 ? static_cast<char>(c) : '?');
                entry += std::format("+0x{:X}", addr - reinterpret_cast<std::uintptr_t>(mod));
            } else {
                entry = std::format("0x{:X}", addr);
            }
            if (!out.empty()) out += " < ";
            out += entry;
        }
        return out.empty() ? std::string("(no frames)") : out;
    }

    static std::string DescribeLastPress() {
        LastPress p;
        {
            std::lock_guard lock(s_lastPressLock);
            p = s_lastPress;
        }
        if (p.qpc == 0) return "none seen yet";
        const char* dev = p.device == static_cast<int>(RE::INPUT_DEVICE::kKeyboard) ? "keyboard" :
                          p.device == static_cast<int>(RE::INPUT_DEVICE::kGamepad)  ? "gamepad" : "device";
        return std::format("{} 0x{:X} '{}' {:.0f} ms ago", dev, p.code, static_cast<const char*>(p.event), MsSince(p.qpc));
    }

    // Input sink, main thread, before any eat below can clear the user event.
    static void RecordPress(RE::ButtonEvent* a_btn, RE::INPUT_DEVICE a_device, std::uint32_t a_code) {
        const auto  now = QpcNow();
        const auto& ue  = a_btn->QUserEvent();
        {
            std::lock_guard lock(s_lastPressLock);
            s_lastPress.code   = a_code;
            s_lastPress.device = static_cast<int>(a_device);
            std::snprintf(s_lastPress.event, sizeof(s_lastPress.event), "%s", ue.c_str() ? ue.c_str() : "");
            s_lastPress.qpc = now;
        }
        auto* events = RE::UserEvents::GetSingleton();
        bool  jump   = events && ue == events->jump;
        if (!jump && a_device == RE::INPUT_DEVICE::kKeyboard) {
            // Poser Hotkeys Plus tests the raw key against Input.GetMappedKey("Jump"), whatever the context maps it to.
            if (auto* map = RE::ControlMap::GetSingleton()) {
                const auto mapped = map->GetMappedKey("Jump"sv, RE::INPUT_DEVICE::kKeyboard);
                jump              = mapped != 0xFF && a_code == mapped;
            }
        }
        if (jump) s_lastJumpQpc = now;
    }

    bool JumpPressedWithin(double a_seconds, double& a_msAgo) {
        const auto t = s_lastJumpQpc.load();
        if (t == 0) {
            a_msAgo = -1.0;
            return false;
        }
        a_msAgo = MsSince(t);
        return a_msAgo >= 0.0 && a_msAgo <= a_seconds * 1000.0;
    }

    void NoteScriptTfcOpenedSession() { s_scriptTfcSession = true; }
    bool SessionOpenedByScriptTfc() { return s_scriptTfcSession.load(); }

    // ---- 0.7.10: the Begin/End hooks' engine work runs on the main thread -------------------------------------
    // Begin/End also run on Papyrus VM threads (SexLab P+ / Prism via PapyrusUtil's MiscUtil.ToggleFreeCamera,
    // Poser Hotkeys Plus' scripted tfc). Only cheap bookkeeping stays on the calling thread. Everything that touches
    // the engine - Scaleform (HUDHider, and the HideAll / RestoreAll broadcast other plugins handle on the sender's
    // thread), the camera light (scene graph + ShadowSceneNode), FOV and speed writes, FreezeTime, and the SLCC
    // bridge callbacks (DebugNotification, its main-thread-only state) - goes through ONE FIFO of one-shot SKSE tasks.
    // On the main thread with nothing queued it runs inline, exactly as before. While a batch is queued, even a
    // main-thread hook queues behind it, so a fast exit -> enter across threads applies in order. No task re-queues
    // itself; SKSE drains the queue, so a batch queued from inside a batch runs in the same drain, after it.
    static std::atomic<int>  s_hookBatchesPending{ 0 };
    static std::atomic<bool> s_beginOffMainLogged{ false };
    static std::atomic<bool> s_endOffMainLogged{ false };

    bool OnMainThreadNow();

    static bool OnMainThread() {
        const auto main = s_mainThreadId.load();
        return main != 0 && static_cast<std::uint32_t>(::GetCurrentThreadId()) == main;
    }

    bool OnMainThreadNow() { return OnMainThread(); }

    static bool HookWorkRunsInline() {
        return OnMainThread() && s_hookBatchesPending.load() == 0;
    }

    static void QueueHookWork(std::function<void()> a_work) {
        auto* tasks = SKSE::GetTaskInterface();
        if (!tasks) {  // never expected in game; better late-thread work than none
            a_work();
            return;
        }
        ++s_hookBatchesPending;
        tasks->AddTask([work = std::move(a_work)] {
            work();
            --s_hookBatchesPending;
        });
    }

    // Returns true when the work ran inline.
    static bool RunHookWork(std::function<void()> a_work) {
        if (HookWorkRunsInline()) {
            a_work();
            return true;
        }
        QueueHookWork(std::move(a_work));
        return false;
    }

    // Once per game session per hook, so the log shows the first off-main-thread call and what happens to it.
    static void NoteOffMainThread(const char* a_hook, std::atomic<bool>& a_logged) {
        if (!OnMainThread() && !a_logged.exchange(true)) {
            SKSE::log::info("FreeCameraState::{} ran off the main thread for the first time this session [{}] - its "
                            "engine work (HUD, camera light, FOV, speed, FreezeTime, SLCC bridge) is queued to the main "
                            "thread from now on", a_hook, ThreadTag());
        }
    }

    // Poser Hotkeys Plus' DisableFreeCam runs MiscUtil.SetFreeCameraSpeed(10) right before its tfc; when that tfc is
    // refused (a Papyrus VM thread), put TFCam's own speed back - on the main thread, in order.
    void ReapplyCameraSpeed() {
        RunHookWork([] {
            const float speed = FreeCamMenu::GetCameraSpeed();
            SetCameraSpeed(s_altSlow ? speed * s_speedScale : speed);
        });
    }

    static LARGE_INTEGER s_qpcFreq = {};
    static LARGE_INTEGER s_qpcLast = {};
    static float         s_frameDt = 0.016f;

    // --Claude: accumulated mouse delta for dialogue free-cam look. Written by the
    // input sink (main thread), consumed+cleared every frame by the Update hook.
    static float s_dlgMouseDX = 0.0f;
    static float s_dlgMouseDY = 0.0f;

    static void UpdateFrameTimer() {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (s_qpcLast.QuadPart != 0 && s_qpcFreq.QuadPart != 0) {
            s_frameDt = static_cast<float>(now.QuadPart - s_qpcLast.QuadPart)
                      / static_cast<float>(s_qpcFreq.QuadPart);
            if (s_frameDt > 0.1f) s_frameDt = 0.016f;
        }
        s_qpcLast = now;
    }

    Settings& GetSettings() { return s_settings; }

    bool IsActive() {
        auto* cam = RE::PlayerCamera::GetSingleton();
        return cam && cam->IsInFreeCameraMode();
    }

    // 0.9.5: an FCFW timeline plays, or SLCC's director owns the player's scene camera without one (its re-entry
    // deferred after a menu, 10-01). Either way the vanilla free cam is not TFCam's to move.
    static bool CameraOwnedElsewhere() {
        return FcfwBridge::FcfwOwnsCamera() || SlccBridge::SlccOwnsCamera();
    }

    bool TFCamDriving() {
        return IsActive() && !CameraOwnedElsewhere();
    }

    void AdoptSession(std::string_view a_why) {
        auto* cam = RE::PlayerCamera::GetSingleton();
        if (!cam || !cam->IsInFreeCameraMode() || s_sessionDriven || CameraOwnedElsewhere()) return;
        s_sessionDriven = true;
        s_baseFOV       = WorldFOV(cam);
        HUDHider::OnFreeCamEnter();
        SKSE::log::info("FreeCam: TFCam takes over the running free cam ({}), FOV={:.1f} [{}]", a_why, s_baseFOV,
            ThreadTag());
    }

    bool CaptureFreeCamPose(RE::NiPoint3& a_pos, float& a_pitch, float& a_yaw) {
        auto* cam = RE::PlayerCamera::GetSingleton();
        if (!cam || !cam->IsInFreeCameraMode()) return false;
        auto* state = cam->currentState.get();
        if (!state) return false;
        const auto* fcs = AsFreeCam(state);
        a_pos   = fcs->translation;
        a_pitch = fcs->rotation.x;
        a_yaw   = fcs->rotation.y;
        const bool ok = std::isfinite(a_pos.x) && std::isfinite(a_pos.y) && std::isfinite(a_pos.z) &&
                        std::isfinite(a_pitch) && std::isfinite(a_yaw) &&
                        (a_pos.x != 0.0f || a_pos.y != 0.0f || a_pos.z != 0.0f);
        SKSE::log::info("FreeCam: hand-over pose captured ({:.1f}, {:.1f}, {:.1f}) pitch={:.3f} yaw={:.3f}{}",
            a_pos.x, a_pos.y, a_pos.z, a_pitch, a_yaw, ok ? "" : " - rejected");
        return ok;
    }

    void SetEntryPose(const RE::NiPoint3& a_pos, float a_pitch, float a_yaw) {
        s_entryPos         = a_pos;
        s_entryPitch       = a_pitch;
        s_entryYaw         = a_yaw;
        s_entryPosePending = true;
    }

    void ClearEntryPose() {
        s_entryPosePending = false;
    }

    // ---- 11-14 (user: "I was able to open the Tween and inventory while flying the free camera - the slot cams, move char etc did
    // not work"; chose "leave, then return"): a menu mod (Bye Sky UI, API v6) pauses TFCam's free-fly before its menu opens - the
    // pose (place, look, roll, FOV) is kept and free-fly ends, so the menu's own camera works - and resumes it once the player is
    // back in the game: free-fly again at exactly that pose. Not after a load, a cell / worldspace change or a 3000-unit move of the
    // player (fast travel), and not when free-fly is on again already. Main thread.
    namespace {
        struct MenuPause {
            bool         on = false;
            RE::NiPoint3 pos{};
            float        pitch = 0.0f;
            float        yaw   = 0.0f;
            float        roll  = 0.0f;
            float        fov   = 0.0f;
            RE::FormID   space = 0;  // the player's interior cell, or worldspace
            RE::NiPoint3 player{};
        } s_menuPause;
        bool  s_entryLookPending = false;  // roll + FOV to put back with the entry pose
        float s_entryRoll        = 0.0f;
        float s_entryFov         = 0.0f;

        RE::FormID PlayerSpace() {
            auto* pc   = RE::PlayerCharacter::GetSingleton();
            auto* cell = pc ? pc->GetParentCell() : nullptr;
            if (!cell) return 0;
            if (cell->IsInteriorCell()) return cell->GetFormID();
            auto* ws = pc->GetWorldspace();
            return ws ? ws->GetFormID() : 0;
        }
    }

    bool SuspendForMenu(const char* a_who) {
        auto* cam = RE::PlayerCamera::GetSingleton();
        auto* pc  = RE::PlayerCharacter::GetSingleton();
        if (!cam || !pc || !TFCamDriving()) return false;
        // only the player's own flight: the idle and Scene cameras step aside for menus themselves
        if (AmbientCam::OwnsMotion() || SceneCam::OwnsMotion() || ConvoCam::OwnsMotion()) return false;
        MenuPause p;
        if (!CaptureFreeCamPose(p.pos, p.pitch, p.yaw)) return false;
        p.on     = true;
        p.roll   = s_rollAngle;
        p.fov    = WorldFOV(cam);
        p.space  = PlayerSpace();
        p.player = pc->GetPosition();
        s_menuPause = p;
        SKSE::log::info("FreeCam: paused for {} - free-fly ends, it comes back at ({:.0f}, {:.0f}, {:.0f}) roll {:.1f} FOV {:.1f}",
            a_who ? a_who : "a menu", p.pos.x, p.pos.y, p.pos.z, p.roll * 57.29578f, p.fov);
        SlccBridge::LeaveFreeFly(a_who ? a_who : "a menu");
        return true;
    }

    bool SuspendedForMenu() { return s_menuPause.on; }

    bool ResumeAfterMenu(const char* a_who) {
        if (!s_menuPause.on) return false;
        const MenuPause p = s_menuPause;
        s_menuPause.on    = false;
        auto* cam = RE::PlayerCamera::GetSingleton();
        auto* pc  = RE::PlayerCharacter::GetSingleton();
        if (!cam || !pc) return false;
        const char* why = nullptr;
        const auto  d   = pc->GetPosition() - p.player;
        if (cam->IsInFreeCameraMode()) why = "the free camera is on already";
        else if (PlayerSpace() != p.space) why = "she is in another cell / worldspace now";
        else if (d.x * d.x + d.y * d.y + d.z * d.z > 3000.0f * 3000.0f) why = "she moved far (fast travel?)";
        if (why) {
            SKSE::log::info("FreeCam: not resumed after {} - {}", a_who ? a_who : "a menu", why);
            return false;
        }
        SetEntryPose(p.pos, p.pitch, p.yaw);
        s_entryRoll        = p.roll;
        s_entryFov         = p.fov;
        s_entryLookPending = true;
        SKSE::log::info("FreeCam: resumed after {} at ({:.0f}, {:.0f}, {:.0f})", a_who ? a_who : "a menu", p.pos.x, p.pos.y, p.pos.z);
        SlccBridge::RequestEnterFreeFly(a_who ? a_who : "a menu");
        return true;
    }

    void ForgetMenuPause() {   // a load: the kept pose is from another place / time
        if (s_menuPause.on) SKSE::log::info("FreeCam: a kept menu pause was dropped (a game load)");
        s_menuPause.on     = false;
        s_entryLookPending = false;
    }

    float GetRollDegrees() {
        return s_rollAngle * (180.0f / 3.14159265f);
    }

    float GetRollRadians() { return s_rollAngle; }

    float GetExtraRoll() { return s_extraRoll; }

    void SetExtraRoll(float a_roll) {
        if (std::isfinite(a_roll)) s_extraRoll = a_roll;
    }

    void SetApiRoll(float a_roll) {
        if (!std::isfinite(a_roll)) return;
        if ((a_roll != 0.0f) != (s_apiRoll != 0.0f)) {
            SKSE::log::info("FreeCam: another mod's camera roll {} ({:.1f} degrees)", a_roll != 0.0f ? "set" : "cleared",
                a_roll * 57.29578f);
        }
        s_apiRoll = a_roll;
    }

    void SetRollRadians(float a_roll) {
        if (std::isfinite(a_roll)) s_rollAngle = a_roll;
    }

    static void ResetCamera() {
        s_fovEasing = false;  // 0.14.0: a reset is instant and wins over a running ease
        if (s_baseFOV > 0.0f) {
            if (auto* cam = RE::PlayerCamera::GetSingleton())
                WorldFOV(cam) = s_baseFOV;
        }
        s_rollAngle = 0.0f;
    }

    void ResetAll() {
        SKSE::log::info("FreeCam: ResetAll() — roll={:.2f} baseFOV={:.1f}", s_rollAngle, s_baseFOV);
        ResetCamera();
    }

    // 0.7.9: reset while an FCFW timeline (SLCC) drives the camera - roll only, the FOV stays SLCC's.
    static void ResetRoll() {
        SKSE::log::info("FreeCam: roll reset ({:.2f} rad) - FCFW timeline {} keeps its FOV", s_rollAngle,
            FcfwBridge::ActiveTimelineID());
        s_rollAngle = 0.0f;
    }

    // --- FreeCameraState::GetRotation hook ---

    struct GetRotationHook {
        static void thunk(RE::TESCameraState* a_this, RE::NiQuaternion& a_rotation) {
            func(a_this, a_rotation);
            FreezeTime::Tick();  // 0.18.0: every free-camera frame keeps a full freeze on

            // 0.7.9: the roll also applies on top of an FCFW (SLCC) camera. Checked in FCFW's source (8b4df64):
            // TimelineManager::Update rewrites the state's translation + pitch/yaw and its roll (a write_call on
            // FromEulerAnglesZXY INSIDE this vanilla GetRotation, 49814/50744+0x1B) from the timeline every frame, and
            // only ever reads back the state's pitch/yaw fields and its own roll variable. SLCC hooks the same call
            // site and keeps its own post-layer rotation (its log: baseRot/finalRot + roll). This multiply touches
            // only the returned quaternion, after all of them, so nothing feeds back and nothing is fought over.
            const float roll = s_rollAngle + s_extraRoll + s_apiRoll;  // 0.17.0: + the orbit's / a path's / an API roll
            static bool s_apiRollSeen = false;  // 0.17.0: one log line the first time another mod's roll reaches the camera
            if (s_apiRoll != 0.0f && !s_apiRollSeen) {
                s_apiRollSeen = true;
                SKSE::log::info("FreeCam: another mod's roll ({:.1f} degrees) applied to the free camera's rotation",
                    s_apiRoll * 57.29578f);
            }
            if (roll != 0.0f) {
                float halfAngle = roll * 0.5f;
                float cH = std::cos(halfAngle);
                float sH = std::sin(halfAngle);

                RE::NiQuaternion qRoll;
                qRoll.w = cH;
                qRoll.x = 0.0f;
                qRoll.y = sH;
                qRoll.z = 0.0f;

                RE::NiQuaternion q = a_rotation;
                a_rotation.w = q.w * qRoll.w - q.x * qRoll.x - q.y * qRoll.y - q.z * qRoll.z;
                a_rotation.x = q.w * qRoll.x + q.x * qRoll.w + q.y * qRoll.z - q.z * qRoll.y;
                a_rotation.y = q.w * qRoll.y - q.x * qRoll.z + q.y * qRoll.w + q.z * qRoll.x;
                a_rotation.z = q.w * qRoll.z + q.x * qRoll.y - q.y * qRoll.x + q.z * qRoll.w;
            }

            // "Block mouse buttons" mode: no movement here. LMB/RMB are consumed
            // in the input sink and the vertical they'd cause is undone in the
            // Update hook. (Dolly forward/back removed per user request.)
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // Run a remapped mouse-button action (LMB/RMB → one of our functions).
    // 0.7.7: the camera-writing actions (FOV, reset) only while TFCam drives the camera.
    // 0.7.9: under an FCFW (SLCC) camera, Reset still clears TFCam's roll (the FOV stays SLCC's).
    // 0.9.2: every screenshot trigger goes through here. A photo tool (PEM / Whore Horde) that set a
    // handler gets the shot instead of Windows' PrintScreen.
    static void TakeScreenshot(const char* a_source) {
        if (auto* handler = s_snapHandler.load()) {
            SKSE::log::info("Screenshot ({}) handed to the photo tool", a_source);
            handler();
            return;
        }
        keybd_event(VK_SNAPSHOT, 0x2C, 0, 0);
        keybd_event(VK_SNAPSHOT, 0x2C, KEYEVENTF_KEYUP, 0);
        SKSE::log::info("Screenshot triggered ({})", a_source);
    }

    void SetSnapHandler(void (*a_handler)()) {
        s_snapHandler.store(a_handler);
        SKSE::log::info("Photo tool screenshot hand-off {}", a_handler ? "ON" : "off");
    }

    static void ExecuteMouseAction(int action, bool a_driving) {
        auto* cam = RE::PlayerCamera::GetSingleton();
        if (!a_driving && action == kResetCam) {
            ResetRoll();
            return;
        }
        if (!a_driving && (action == kFovIn || action == kFovOut)) {
            return;
        }
        switch (action) {
            case kScreenshot:
                TakeScreenshot("remapped mouse button");
                break;
            case kFreezeTime:
                FreezeTime::Toggle();
                break;
            case kToggleLight:
                CameraLight::Toggle();
                break;
            case kFovIn:
                if (cam) NudgeFOV(cam, -s_settings.fovStep);
                break;
            case kFovOut:
                if (cam) NudgeFOV(cam, s_settings.fovStep);
                break;
            case kResetCam:
                ResetAll();
                break;
            default:
                break;
        }
    }

    // --- FreeCameraState::Update hook ---
    // While a mouse button is HELD, freeze the camera's vertical so the
    // (blocked) button can't raise/lower the camera.
    // Only while held → keyboard up/down still works normally otherwise.
    static bool MenuBlocksCamera() {
        auto* ui = RE::UI::GetSingleton();
        return ui && (ui->IsMenuOpen("UIListMenu") ||
                      ui->IsMenuOpen("UIWheelMenu") ||
                      ui->IsMenuOpen("UITextEntryMenu"));
    }

    // True when a menu/overlay is up — used to DISABLE our mouse-button block so
    // the player can use menus normally (inventory, MCM, console, and the SKSE
    // Menu Framework overlay where the checkbox lives). Cursor Menu is open
    // whenever the mouse cursor is shown (covers the SMF overlay + most menus).
    static bool AnyMenuOpen() {
        // SKSE Menu Framework overlay (our config window) — the SMF overlay does not
        // always register a game "Cursor Menu", so check it explicitly. While it's
        // open we suspend mouse handling so the user can click the menu.
        if (FreeCamMenu::IsOverlayOpen()) return true;
        // 11-14 (user: "when the UI is open right click is moving the camera down"): the Camera Path editor (a PrismaUI page) is a
        // menu too - the mouse buttons are its clicks, not the free camera's up / down
        if (CamPathPrisma::IsOpen()) return true;
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return false;
        if (ui->GameIsPaused()) return true;
        if (ui->IsMenuOpen("Cursor Menu")) return true;
        if (ui->IsMenuOpen("Console")) return true;
        if (ui->IsMenuOpen("RaceSex Menu")) return true;
        return false;
    }

    // --Claude: true while the vanilla Dialogue Menu is up. The game suppresses
    // free-cam movement input in this state, so the dialogue free-cam feature
    // drives the camera manually (see the Update hook).
    static bool InDialogue() {
        auto* ui = RE::UI::GetSingleton();
        return ui && ui->IsMenuOpen("Dialogue Menu");
    }

    // --Claude: true while RaceMenu (the "RaceSex Menu") is up. Like dialogue, the
    // game suppresses free-cam movement input under this menu, so when the user opts
    // in we drive the camera manually (same WASD-move / hold-Alt-to-look path as the
    // dialogue free-cam) — letting them fly around the character while editing.
    static bool InRaceMenu() {
        auto* ui = RE::UI::GetSingleton();
        return ui && ui->IsMenuOpen("RaceSex Menu");
    }

    // FreeCameraState internal member offsets (from FreeCameraFramework RE):
    //   0x44 BSTPoint2<float> zUpDown          (accumulated vertical)
    //   0x4C std::int16_t     verticalDirection (per-frame up/down input)
    // Vertical = verticalDirection → zUpDown → translation.z, all inside Update.
    // Zeroing verticalDirection BEFORE the original Update means no vertical input
    // is ever processed → nothing accumulates internally → no snap on release.
    // (0.8.0: these are RE::FreeCameraState's typed members; see AsFreeCam up top.)

    // Zero the free cam's vertical input on the CURRENT state (used from the input
    // sink too, to catch very fast clicks the per-frame Update check can miss).
    static void ZeroFreeCamVertical() {
        auto* cam = RE::PlayerCamera::GetSingleton();
        if (!cam || !cam->IsInFreeCameraMode()) return;
        auto* state = cam->currentState.get();
        if (!state) return;
        auto* fcs              = AsFreeCam(state);
        fcs->verticalDirection = 0;
        fcs->zUpDown.x         = 0.0f;
        fcs->zUpDown.y         = 0.0f;
    }

    // 12-18: a mouse button bound to a TFCam key (KeyCode.h) does that key's job instead of its own: no right-click
    // action, no middle-click screenshot / freeze. The free-fly, Scene Camera and camera path keys count too.
    static bool MouseButtonIsAKey(int a_key) {
        if (!TFKey::IsMouse(a_key)) return false;
        const auto  k = static_cast<std::uint32_t>(a_key);
        const auto& s = s_settings;
        for (std::uint32_t bound : { s.rollCCWKey, s.rollCWKey, s.resetKey, s.freezeTimeKey, s.screenshotKey, s.slowKey, s.fastKey }) {
            if (bound == k) return true;
        }
        return a_key == FreeCamMenu::GetFreeFlyKey() || SceneCam::UsesKey(a_key) || CamPath::UsesKey(a_key);
    }

    // NOTE on attack blocking: we previously disabled the Fighting control group via
    // ControlMap::ToggleControls(kFighting). That CRASHED in free cam (2026-06-02) —
    // leaving Fighting disabled while the free camera's input context is active makes
    // the engine's per-frame input poll (Main::Update) read a bad control-handler
    // entry, especially alongside TrueDirectionalMovement/SmoothCam which hook attack
    // input. So we do NOT mutate ControlMap. Instead, blockAttacks neutralizes the
    // LMB/RMB ButtonEvents at the input sink (see ProcessEvent) — no engine-state
    // mutation, no crash. Trade-off: consuming the buttons also stops mouse-driven
    // camera vertical while active (use keyboard up/down).

    struct FreeCamUpdateHook {
        static void thunk(RE::TESCameraState* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_next) {
            bool lmb = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
            bool rmb = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;

            // 0.7.7: this Update runs for EVERY FreeCameraState, including the one an FCFW timeline
            // (SLCC) drives. Every camera write below is TFCam's only while no timeline owns it.
            // 0.9.5: ...and while SLCC's director does not own the scene camera without one.
            const bool driving = !CameraOwnedElsewhere();
            SlccBridge::Pump();

            // 0.7.9: TFCam's roll also rides on an FCFW camera now. If an FCFW session starts or ends while the free
            // cam stays on (no Begin/End in between), the roll belonged to the other camera: clear it.
            static bool s_prevDriving = true;
            if (driving != s_prevDriving) {
                if (s_rollAngle != 0.0f) {
                    SKSE::log::info("FreeCam: roll cleared - an FCFW timeline / SLCC {} the camera without a free cam exit",
                        driving ? "released" : "took");
                    s_rollAngle = 0.0f;
                    s_extraRoll = 0.0f;
                    s_apiRoll   = 0.0f;
                }
                s_prevDriving = driving;
            }

            // 0.7.7 SLCC hand-over: start where SLCC's camera was, not behind the player. Written
            // before the vanilla Update, the same way as the menu-exit restore below.
            if (s_entryPosePending && a_this && driving) {
                s_entryPosePending = false;
                auto* fcs          = AsFreeCam(a_this);
                fcs->translation   = s_entryPos;
                fcs->rotation.x    = s_entryPitch;
                fcs->rotation.y    = s_entryYaw;
                SKSE::log::info("FreeCam: started from {} ({:.1f}, {:.1f}, {:.1f})", s_entryLookPending ? "the pose kept for a menu" : "SLCC's last camera pose",
                    s_entryPos.x, s_entryPos.y, s_entryPos.z);
                if (s_entryLookPending) {   // 11-14: a menu pause also puts back the roll and the FOV
                    s_entryLookPending = false;
                    s_rollAngle        = s_entryRoll;
                    if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && s_entryFov > 0.0f) WorldFOV(cam) = s_entryFov;
                }
            }

            // Menu-exit restore: a game menu just closed → re-assert our saved free-cam
            // transform IF the camera was actually yanked (another mod reset it). Guards:
            //  - only with a VALID capture from THIS free-cam session (never restore a
            //    stale/zero position on entry — that was the 0,0,0 / far-jump bug), and
            //  - only when the camera moved a real distance from our save (so benign menu
            //    closes / HUD toggles don't cause a 1-frame hitch).
            if (s_menuRestorePending && a_this) {
                s_menuRestorePending = false;
                // 0.10.0: never over the Scene Camera's orbit / eye view / blend (it moved the camera on purpose).
                if (s_menuSaveValid && driving && !SceneCam::OwnsMotion()) {
                    auto* fcs = AsFreeCam(a_this);
                    auto* cur = &fcs->translation;
                    float dx = cur->x - s_menuSaveTrans.x;
                    float dy = cur->y - s_menuSaveTrans.y;
                    float dz = cur->z - s_menuSaveTrans.z;
                    if (dx * dx + dy * dy + dz * dz > 2500.0f) {  // > ~50 units → was reset
                        *cur = s_menuSaveTrans;
                        fcs->rotation.x = s_menuSaveRot[0];
                        fcs->rotation.y = s_menuSaveRot[1];
                        if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && s_menuSaveFOV > 0.0f) {
                            WorldFOV(cam) = s_menuSaveFOV;
                        }
                    }
                }
            }

            // Block the mouse-button-driven vertical at its source.
            // LMB/RMB are always remapped — vanilla up/down is replaced by
            // the remap system (user can assign Move Up/Down if desired).
            // 11-14 (user: right-click in the Camera Path editor still moved the camera down): with the editor counted as a menu
            // this zeroing was skipped too, so the GAME's own mouse-button up / down ran - it is always zeroed while the editor is up
            // 11-14 round 12 (user: "it stops fast but it still moves down each click slightly"): the frame the button comes up
            // GetAsyncKeyState already says up while the game's own down from the press is still set (its release is read a frame
            // later), so that one frame moved - while the editor is up it is zeroed every frame, pressed or not
            // 12-18 (the camera sank through the floor after a wheel scroll and went on sinking): the game's own vertical
            // input is not only the mouse buttons - a wheel notch could leave it set with nothing to clear it. TFCam never
            // uses the game's own up / down (Move Up / Down are its own remaps), so it is zeroed every frame it drives
            if (driving && a_this) {
                auto* fcs              = AsFreeCam(a_this);
                fcs->verticalDirection = 0;
                fcs->zUpDown.x         = 0.0f;
                fcs->zUpDown.y         = 0.0f;
            }

            // 0.10.0: the rotation going into the vanilla Update - the Scene Camera's eye view reads what the vanilla
            // Update turned (the user's mouse look) from the difference.
            const float prePitch = a_this ? AsFreeCam(a_this)->rotation.x : 0.0f;
            const float preYaw   = a_this ? AsFreeCam(a_this)->rotation.y : 0.0f;

            func(a_this, a_next);  // vanilla Update

            // 0.10.0: while the Scene Camera orbits / looks through a partner's eyes / blends to a shot, it writes the
            // whole camera below; the mouse-button moves and the dialogue / RaceMenu drive stand down.
            const bool sceneCamOwns = SceneCam::OwnsMotion();

            // 0.14.0 smooth FOV: ease the live FOV toward the wheel's target (exponential, frame-rate independent). Real
            // time, so it also runs with time frozen. It lets go the moment anything else changes the FOV.
            {
                static std::int64_t s_easeQpc = 0;
                const std::int64_t  nowQpc    = QpcNow();
                const float         dt        = s_easeQpc ? static_cast<float>(MsSince(s_easeQpc) / 1000.0) : 0.0f;
                s_easeQpc                     = nowQpc;
                if (s_fovEasing) {
                    auto* cam = RE::PlayerCamera::GetSingleton();
                    if (!driving || !cam || !cam->IsInFreeCameraMode() || SceneCam::OwnsMotion() ||
                        std::fabs(WorldFOV(cam) - s_fovLast) > 0.05f) {
                        s_fovEasing = false;
                    } else {
                        const float tau  = std::max(s_settings.fovSmoothTime, 0.01f);
                        const float step = 1.0f - std::exp(-std::clamp(dt, 0.0f, 0.1f) / tau);
                        float       next = WorldFOV(cam) + (s_fovTarget - WorldFOV(cam)) * step;
                        if (std::fabs(s_fovTarget - next) < 0.02f) {
                            next        = s_fovTarget;
                            s_fovEasing = false;
                        }
                        WorldFOV(cam) = next;
                        s_fovLast     = next;
                    }
                }
            }

            // Continuous move actions (LMB/RMB remapped) — applied AFTER Update
            // by adding to translation. Only when blockAttacks is on (remap active).
            if (driving && s_settings.blockAttacks && !AnyMenuOpen() && a_this && !sceneCamOwns) {
                auto applyMove = [&](int action, bool held) {
                    if (!held) return;

                    auto*  fcs   = AsFreeCam(a_this);
                    float* trans = &fcs->translation.x;  // x, y, z

                    float speed = 10.0f;
                    if (auto* ini = RE::INISettingCollection::GetSingleton()) {
                        if (auto* s = ini->GetSetting("fFreeCameraTranslationSpeed:Camera"))
                            speed = s->data.f;
                    }
                    float amt = speed * s_frameDt * 30.0f;

                    if (action == kMoveForward || action == kMoveBackward) {
                        float dir = (action == kMoveForward) ? 1.0f : -1.0f;
                        float* rot = &fcs->rotation.x;  // pitch, yaw
                        float pitch = rot[0], yaw = rot[1];
                        float cp = std::cos(pitch), sp = std::sin(pitch);
                        trans[0] += std::sin(yaw) * cp * dir * amt;
                        trans[1] += std::cos(yaw) * cp * dir * amt;
                        trans[2] += -sp * dir * amt;
                    } else if (action == kMoveUp) {
                        trans[2] += amt;
                    } else if (action == kMoveDown) {
                        trans[2] -= amt;
                    }
                };
                applyMove(s_settings.lmbAction, lmb);
                applyMove(s_settings.rmbAction, rmb && !MouseButtonIsAKey(TFKey::kMouse + RE::BSWin32MouseDevice::Key::kRightButton));
            }

            // --- Dialogue free-cam (--Claude) --------------------------------
            // The engine suppresses free-cam movement input while the Dialogue
            // Menu is up. When the user opts in, we drive the camera ourselves:
            //   WASD          → move (write translation directly)
            //   hold Alt + mouse → look (yaw/pitch). Release Alt to free the
            //                      mouse for clicking dialogue options.
            // Pitching the view then holding W/S also climbs/descends, since the
            // forward vector carries the pitch component.
            // Seed accumulators from the live rotation the first frame we take over,
            // and clear the seed whenever we're not driving, so re-entry re-seeds.
            static float s_dlgYaw = 0.0f, s_dlgPitch = 0.0f;
            static bool  s_dlgSeeded = false;
            // --Claude: the same manual-drive path serves BOTH menus that suppress free-cam
            // input — the Dialogue Menu and RaceMenu (RaceSex Menu). Writing our own absolute
            // yaw/pitch/translation each frame is harmless even where vanilla doesn't re-aim.
            const bool inMenuCam = a_this && driving && !sceneCamOwns &&
                ((s_settings.dialogueCam && InDialogue()) || (s_settings.raceMenuCam && InRaceMenu()));
            if (!inMenuCam) s_dlgSeeded = false;

            if (inMenuCam) {
                auto*  fcs   = AsFreeCam(a_this);
                float* trans = &fcs->translation.x;  // x, y, z
                float* rot   = &fcs->rotation.x;     // pitch, yaw

                // The vanilla Update re-aims the free-cam rotation at the speaker every
                // frame during dialogue, which snapped an additive look straight back.
                // So we hold our OWN absolute yaw/pitch and write it authoritatively.
                if (!s_dlgSeeded) {
                    s_dlgYaw   = rot[1];
                    s_dlgPitch = rot[0];
                    s_dlgSeeded = true;
                }

                // Look — hold Left Alt + mouse (where the menu passes mouse deltas), OR keyboard:
                // Q/E turn left/right, PageUp/PageDown tilt up/down. The keyboard path needs no
                // mouse, so it works in RaceMenu too (the mouse there is the UI cursor). NOTE: if
                // the menu pins the camera's aim on its subject (RaceMenu keeps it on the character),
                // these rotation writes get overridden and look won't visibly change — that's a menu
                // limitation, not a key that isn't firing.
                constexpr float kPitchLim = 1.55f;  // ~89°, avoid gimbal flip
                if ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) {
                    constexpr float kSens = 0.0025f;
                    s_dlgYaw   += s_dlgMouseDX * kSens;
                    s_dlgPitch += s_dlgMouseDY * kSens;
                }
                s_dlgMouseDX = 0.0f;   // consume every frame (held or not)
                s_dlgMouseDY = 0.0f;
                {
                    float lookAmt = 1.6f * s_frameDt;  // keyboard look rate (rad/sec)
                    if ((GetAsyncKeyState('Q')      & 0x8000) != 0) s_dlgYaw   -= lookAmt; // turn left
                    if ((GetAsyncKeyState('E')      & 0x8000) != 0) s_dlgYaw   += lookAmt; // turn right
                    if ((GetAsyncKeyState(VK_PRIOR) & 0x8000) != 0) s_dlgPitch -= lookAmt; // PageUp = up
                    if ((GetAsyncKeyState(VK_NEXT)  & 0x8000) != 0) s_dlgPitch += lookAmt; // PageDown = down
                }
                if (s_dlgPitch >  kPitchLim) s_dlgPitch =  kPitchLim;
                if (s_dlgPitch < -kPitchLim) s_dlgPitch = -kPitchLim;

                // Write our orientation back every frame, overriding the vanilla
                // per-frame reset so the view the user set actually sticks.
                rot[1] = s_dlgYaw;
                rot[0] = s_dlgPitch;

                // Move.
                float speed = 10.0f;
                if (auto* ini = RE::INISettingCollection::GetSingleton()) {
                    if (auto* s = ini->GetSetting("fFreeCameraTranslationSpeed:Camera"))
                        speed = s->data.f;
                }
                float amt = speed * s_frameDt * 30.0f;
                float pitch = rot[0], yaw = rot[1];
                float cp = std::cos(pitch), sp = std::sin(pitch);
                auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };

                if (down('W') || down('S')) {
                    float dir = down('W') ? 1.0f : -1.0f;
                    trans[0] += std::sin(yaw) * cp * dir * amt;
                    trans[1] += std::cos(yaw) * cp * dir * amt;
                    trans[2] += -sp * dir * amt;
                }
                if (down('A') || down('D')) {
                    float dir = down('D') ? 1.0f : -1.0f;   // strafe along camera-right
                    trans[0] += std::cos(yaw) * dir * amt;
                    trans[1] += -std::sin(yaw) * dir * amt;
                }
                // --Claude: dedicated vertical — Space = up, Left Ctrl = down. This is straight
                // translation.z, independent of look, so it works even where the menu pins the
                // camera's aim (RaceMenu): you can rise/descend around the character regardless.
                if (down(VK_SPACE) && !s_settings.disableSpace) trans[2] += amt;
                if (down(VK_CONTROL)) trans[2] -= amt;
            }

            // 0.10.0 Scene Camera: orbit / eye view / shot blends, written after everything above. Not gated on
            // AnyMenuOpen(): it keeps driving under a non-pausing overlay (SLUI's docked editor, a PrismaUI view); its
            // own clock stops while the game is paused.
            if (a_this) {
                SceneCam::Drive(AsFreeCam(a_this), prePitch, preYaw, driving);
                AmbientCam::Drive(AsFreeCam(a_this), driving);  // 0.11.0: idle / furniture camera, after the Scene Camera
                ConvoCam::Drive(AsFreeCam(a_this), driving);    // 0.16.0: conversation camera
                CamPath::Drive(AsFreeCam(a_this), driving);     // 0.17.0: camera path (stops the others when it plays)
                CamCollision::Apply(AsFreeCam(a_this), driving);  // 0.12.0: walls, for whatever an automatic camera wrote
                CamBlur::Update(AsFreeCam(a_this), driving);    // 0.17.0: background blur, from the final pose
            }

            // Save the live free-cam transform as the menu-restore anchor — while no
            // menu is up, OR (dialogue free-cam) while we're driving the camera during
            // dialogue, so the menu-close restore sees no movement and never yanks us
            // back to where the camera was before dialogue opened.
            // 0.10.0: and while the Scene Camera moves it, menu or not.
            if (a_this && driving && (!AnyMenuOpen() || (s_settings.dialogueCam && InDialogue())
                                                     || (s_settings.raceMenuCam && InRaceMenu())
                                                     || SceneCam::OwnsMotion())) {
                const auto* fcs  = AsFreeCam(a_this);
                s_menuSaveTrans  = fcs->translation;
                s_menuSaveRot[0] = fcs->rotation.x;
                s_menuSaveRot[1] = fcs->rotation.y;
                if (auto* cam = RE::PlayerCamera::GetSingleton()) s_menuSaveFOV = WorldFOV(cam);
                s_menuSaveValid = true;  // we now have a real position to restore to
            }
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // 0.18.1 diagnostic: the call chain above stops where the caller has no unwind data (a stub in private memory), so
    // 2026-11-10's "stuck in the free camera after the pet sat down" could not be traced to a mod. This scans the raw
    // stack above the hook for return addresses (a call instruction right before them) inside loaded modules and lists
    // each distinct module+offset once: the mod that asked for the free camera is among them. Never per frame.
    __declspec(noinline) static std::string StackScan() {
        auto*       sp    = static_cast<std::uintptr_t*>(_AddressOfReturnAddress());
        auto*       tib   = reinterpret_cast<NT_TIB*>(::NtCurrentTeb());
        auto* const limit = static_cast<std::uintptr_t*>(tib->StackBase);
        std::string out;
        std::string seen;
        int         shown = 0;
        for (unsigned i = 0; sp + i < limit && i < 1024 && shown < 18; ++i) {
            const std::uintptr_t v = sp[i];
            if (v < 0x10000) continue;
            HMODULE mod = nullptr;
            if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(v), &mod) || !mod) continue;
            MEMORY_BASIC_INFORMATION mbi{};
            if (!::VirtualQuery(reinterpret_cast<void*>(v - 8), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) continue;
            if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) continue;
            if (reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize < v) continue;
            const auto* p = reinterpret_cast<const unsigned char*>(v);
            const bool  isCall = p[-5] == 0xE8 || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) ||
                                 (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10) || (p[-7] == 0xFF && (p[-6] & 0x38) == 0x10);
            if (!isCall) continue;
            wchar_t           path[MAX_PATH] = {};
            const DWORD       len            = ::GetModuleFileNameW(mod, path, MAX_PATH);
            std::wstring_view full(path, len);
            const auto        slash = full.find_last_of(L"\\/");
            const auto        base  = slash == std::wstring_view::npos ? full : full.substr(slash + 1);
            std::string       entry;
            for (const wchar_t c : base) entry.push_back(c < 0x80 ? static_cast<char>(c) : '?');
            entry += std::format("+0x{:X}", v - reinterpret_cast<std::uintptr_t>(mod));
            if (seen.find(entry + ";") != std::string::npos) continue;
            seen += entry + ";";
            if (!out.empty()) out += " < ";
            out += entry;
            ++shown;
        }
        return out.empty() ? std::string("(none found)") : out;
    }

    // 0.18.1 diagnostic: what the game looked like when the free camera was switched on (read before the state changes).
    static std::string EntryContext() {
        std::string s;
        if (auto* cam = RE::PlayerCamera::GetSingleton()) {
            s += std::format("camera before: state {} first={} third={}", cam->currentState ? static_cast<int>(cam->currentState->id) : -1,
                cam->IsInFirstPerson(), cam->IsInThirdPerson());
        }
        if (auto* pc = RE::PlayerCharacter::GetSingleton()) {
            s += std::format("; player sit/sleep state {}", static_cast<int>(pc->AsActorState()->GetSitSleepState()));
            if (auto furn = pc->GetOccupiedFurniture(); furn && furn.get()) {
                s += std::format("; on furniture {:08X}", furn.get()->GetFormID());
            }
        }
        std::string menus;
        if (auto* ui = RE::UI::GetSingleton()) {
            for (const char* m : { "Dialogue Menu", "ContainerMenu", "BarterMenu", "Journal Menu", "TweenMenu", "MessageBoxMenu", "Console",
                                   "Training Menu", "Sleep/Wait Menu", "InventoryMenu", "MapMenu", "LevelUp Menu", "Lockpicking Menu", "Book Menu" }) {
                if (ui->IsMenuOpen(m)) menus += std::string(menus.empty() ? "" : ",") + m;
            }
        }
        s += std::format("; menus open: {}; dialogue: {}", menus.empty() ? "none" : menus, InDialogue());
        s += std::format("; last key: {}", DescribeLastPress());
        return s;
    }

    // 0.18.1: a free camera nobody asked for. 2026-11-10: choosing "train" on an Instincts pet put the player on a furniture
    // marker; when the player stood up the game switched to the free camera on a worker thread (no TFCam call, no TFCam key,
    // no console, no FCFW / SLCC timeline) and the player had no control until the Wait menu was opened. TFCam adopted that
    // free camera as its own session (HUD hidden, E eaten, camera inertia). Now such an entry is detected and TFCam gives it
    // back after a short grace: [Camera] bExitUnrequestedFreeCam=1 (default), iUnrequestedFreeCamGraceMs=3000 in TFCam.ini.
    // "Asked for" = TFCam's own toggle, TFCam code on the stack (the conversation / furniture / idle / path cameras), a key
    // press in the last 0.6 s, the console open, or an FCFW / SLCC timeline. Anything else is unrequested. A wrong guess here
    // errs on the safe side: a TFCam stack frame left over on the stack only keeps the free camera on.
    static std::atomic<std::uint32_t> s_unrequestedSerial{ 0 };

    static const char* IniPathForUnrequested() {
        static char path[MAX_PATH] = {};
        if (!path[0]) ::GetFullPathNameA("Data\\SKSE\\Plugins\\TFCam.ini", MAX_PATH, path, nullptr);
        return path;
    }

    static void ScheduleUnrequestedExit(const std::string& a_ctx) {
        if (::GetPrivateProfileIntA("Camera", "bExitUnrequestedFreeCam", 1, IniPathForUnrequested()) == 0) {
            SKSE::log::info("FreeCam: this free camera was not asked for by TFCam, its keys, the console or a timeline; "
                            "bExitUnrequestedFreeCam=0, so it stays on");
            return;
        }
        const int graceMs = (std::max)(500, static_cast<int>(::GetPrivateProfileIntA("Camera", "iUnrequestedFreeCamGraceMs", 3000, IniPathForUnrequested())));
        const std::uint32_t serial = ++s_unrequestedSerial;
        SKSE::log::info("FreeCam: this free camera was not asked for by TFCam, its keys, the console or a timeline (probably another mod or "
                        "the game); TFCam gives it back in {} ms unless it ends first. {}", graceMs, a_ctx);
        std::thread([serial, graceMs]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(graceMs));
            SKSE::GetTaskInterface()->AddTask([serial]() {
                if (s_unrequestedSerial.load() != serial) return;  // it ended, or a newer free camera began
                auto* cam = RE::PlayerCamera::GetSingleton();
                if (!cam || !cam->IsInFreeCameraMode()) return;
                SKSE::log::info("FreeCam: leaving the free camera nobody asked TFCam for (safety exit)");
                SlccBridge::LeaveFreeFly("free camera nobody asked for");  // never touches an FCFW / SLCC timeline's camera
            });
        }).detach();
    }

    // --- FreeCameraState::Begin hook ---

    struct FreeCamBeginHook {
        static void thunk(RE::TESCameraState* a_this) {
            const std::string chain = CallerChain(24);  // 0.7.9 diagnostic: who turned free cam on
            const std::string scan  = StackScan();      // 0.18.1: the same, by scanning the raw stack (the chain stops at stubs)
            const std::string ctx   = EntryContext();   // 0.18.1: the game's state at that moment
            func(a_this);

            // 0.7.10: cheap bookkeeping stays on the calling thread (it may be a Papyrus VM thread).
            s_rollAngle = 0.0f;
            s_extraRoll = 0.0f;
            s_apiRoll   = 0.0f;
            // Start the menu-restore anchor fresh — never restore a previous session's
            // (or zero) position on entry. The first Update frame captures the real spot.
            s_menuSaveValid = false;
            s_menuRestorePending = false;

            // 0.7.7: FCFW (SLCC) enters this same FreeCameraState for its timelines. Only a session
            // nobody else owns is TFCam's: base FOV for the exit write-back and the HUD hide.
            const auto timeline = FcfwBridge::ActiveTimelineID();
            // 0.9.5: SLCC's director can own the player's scene camera with no timeline playing yet (10-01: its
            // re-entry after the Tween menu was deferred and this Begin arrived 180 ms later with none). Not TFCam's.
            const bool slccOwned = timeline == 0 && SlccBridge::SlccOwnsCamera();
            const bool driven    = timeline == 0 && !slccOwned;
            s_sessionDriven      = driven;
            if (!driven) {
                s_entryPosePending = false;
            }
            const bool selfToggle = SlccBridge::IsSelfToggle();  // read now: a queued callback runs after the toggle

            // 0.18.1: was this free camera asked for? (see ScheduleUnrequestedExit)
            if (driven) {
                int tfcamFrames = 0;
                for (std::size_t at = 0; (at = scan.find("TFCam.dll+", at)) != std::string::npos; at += 10) ++tfcamFrames;
                const bool byTfcam = selfToggle || tfcamFrames >= 2;  // frame 1 is TFCam's own hook
                double     lastKeyMs = -1.0;
                {
                    std::lock_guard lock(s_lastPressLock);
                    if (s_lastPress.qpc != 0) lastKeyMs = MsSince(s_lastPress.qpc);
                }
                auto*      ui        = RE::UI::GetSingleton();
                const bool byUser    = (ui && ui->IsMenuOpen("Console")) || (lastKeyMs >= 0.0 && lastKeyMs < 600.0);
                if (!byTfcam && !byUser) ScheduleUnrequestedExit(ctx);
            }

            NoteOffMainThread("Begin", s_beginOffMainLogged);
            const std::string thread = ThreadTag();

            // 0.7.10: FOV capture, HUD hide and the SLCC bridge on the main thread (inline when already there).
            const bool ranInline = RunHookWork([driven, slccOwned, timeline, selfToggle, thread] {
                if (driven) {
                    FixedCam::OnFreeCamBegin();  // 0.18.0: a fixed camera hands over (its FOV back before the capture)
                    FovFx::Reset();              // 0.18.0: no action-FOV offset in the FOV the free camera keeps
                    auto* cam = RE::PlayerCamera::GetSingleton();
                    s_baseFOV = cam ? WorldFOV(cam) : 0.0f;
                    HUDHider::OnFreeCamEnter();
                    SKSE::log::info("FreeCam entered, FOV={:.1f} [{}]", s_baseFOV, thread);
                } else if (slccOwned) {
                    s_baseFOV = 0.0f;
                    SKSE::log::info("FreeCam entered while SLCC's director owns the player's scene camera (no FCFW "
                                    "timeline playing) - TFCam camera features stand down except roll, input blocks "
                                    "stay [{}]", thread);
                } else {
                    s_baseFOV = 0.0f;
                    SKSE::log::info("FreeCam entered by FCFW timeline {} (SLCC / FCFW drives it) - TFCam camera "
                                    "features stand down except roll, input blocks stay [{}]", timeline, thread);
                }
                SlccBridge::OnFreeCamBegin(driven, selfToggle);
                AmbientCam::OnFreeCamBegin(driven, selfToggle);  // 0.18.2: a free camera given back after a menu
            });
            SKSE::log::info("FreeCam enter: called from {}{}", chain,
                ranInline ? "" : " (engine work queued to the main thread)");
            SKSE::log::info("FreeCam enter: stack scan (modules that called, nearest first): {}", scan);
            SKSE::log::info("FreeCam enter: {}", ctx);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // --- FreeCameraState::End hook ---

    struct FreeCamEndHook {
        static void thunk(RE::TESCameraState* a_this) {
            // 0.7.9 diagnostic (permanent, cheap): the caller chain names the DLL that ended free cam, and the last
            // key TFCam's input sink saw names the key behind it. 2026-09-26: exits with no TFCam cause ran on Papyrus
            // VM threads - Poser Hotkeys Plus' Jump handler running ConsoleUtil.ExecuteCommand("tfc").
            ++s_unrequestedSerial;  // 0.18.1: the free camera ended: a pending safety exit is moot
            const std::string chain = CallerChain(24);
            const bool        scriptSession = s_scriptTfcSession.exchange(false);

            // 0.7.10: cheap bookkeeping stays on the calling thread (it may be a Papyrus VM thread).
            // 0.7.7: s_baseFOV is only set for a TFCam-driven session. If an FCFW timeline owns the
            // camera at exit (SLCC stopping its playback), FCFW restores its own saved FOV.
            const bool fcfwOwned  = FcfwBridge::FcfwOwnsCamera();
            const bool wasTFCam   = s_sessionDriven;
            const bool selfToggle = SlccBridge::IsSelfToggle();  // read now: a queued callback runs after the toggle
            s_rollAngle          = 0.0f;
            s_extraRoll          = 0.0f;
            s_apiRoll            = 0.0f;
            s_sessionDriven      = false;
            s_entryPosePending   = false;
            s_menuSaveValid      = false;  // invalidate menu-restore anchor on exit
            s_menuRestorePending = false;

            NoteOffMainThread("End", s_endOffMainLogged);
            const bool runInline = HookWorkRunsInline();  // decided once: the pre-exit part runs before vanilla End

            if (runInline) {
                ExitWorkBeforeVanilla();
            }

            func(a_this);

            SKSE::log::info("FreeCam exited ({} session{}{}) [{}]{}", wasTFCam ? "TFCam" : "FCFW",
                fcfwOwned ? ", FCFW timeline active at exit" : "",
                scriptSession ? ", opened by a script's console tfc" : "", ThreadTag(),
                runInline ? "" : " - engine work queued to the main thread");
            SKSE::log::info("FreeCam exit: called from {}", chain);
            SKSE::log::info("FreeCam exit: last key/button press TFCam saw: {}", DescribeLastPress());

            if (runInline) {
                ExitWorkAfterVanilla(fcfwOwned, selfToggle);
            } else {
                // Same two parts, same order, one batch on the main thread.
                QueueHookWork([fcfwOwned, selfToggle] {
                    ExitWorkBeforeVanilla();
                    ExitWorkAfterVanilla(fcfwOwned, selfToggle);
                });
            }
        }
        static inline REL::Relocation<decltype(thunk)> func;

    private:
        // Main thread only. Before 0.7.10 this ran ahead of the vanilla End on whatever thread called it.
        static void ExitWorkBeforeVanilla() {
            // Restore alt-slow speed before exiting
            if (s_altSlow) {
                SetCameraSpeed(FreeCamMenu::GetCameraSpeed());
                s_altSlow = false;
            }
            s_speedScale = 1.0f;
            s_fovEasing  = false;  // 0.14.0

            // Turn off camera light and restore HUD before exiting free cam.
            // (HUDHider only restores what it hid, so this is safe for FCFW sessions too.)
            CameraLight::Cleanup();
            HUDHider::OnFreeCamExit();

            // 0.10.0: Scene Camera back to Free - partner's head shown, near clip restored, orbit / eye FOV undone
            // (ExitWorkAfterVanilla then puts the session's base FOV back as before).
            SceneCam::OnFreeCamEnd();
            AmbientCam::OnFreeCamEnd();
            CamPath::OnFreeCamEnd();          // 0.17.0
            CamBlur::Off("free camera ended");  // 0.17.0
        }

        // Main thread only. s_baseFOV is main-thread state since 0.7.10 (the Begin batch sets it, this reads it), so a
        // queued exit -> enter pair restores the old session's FOV before the new session captures its own.
        static void ExitWorkAfterVanilla(bool a_fcfwOwned, bool a_selfToggle) {
            const float savedFOV = s_baseFOV;
            s_baseFOV            = 0.0f;
            if (savedFOV > 0.0f && !a_fcfwOwned) {
                if (auto* cam = RE::PlayerCamera::GetSingleton()) {
                    WorldFOV(cam) = savedFOV;
                    FirstPersonFOV(cam) = savedFOV;
                    SKSE::log::info("FreeCam: FOV restored to {:.1f}", savedFOV);
                }
            } else if (savedFOV > 0.0f) {
                SKSE::log::info("FreeCam: FOV write-back skipped - FCFW timeline {} owns the camera at exit",
                    FcfwBridge::ActiveTimelineID());
            }

            // Note: the engine re-enables gameplay controls on a normal free-cam exit
            // (confirmed: attacks work after a plain enter→exit). We deliberately do NOT
            // call ControlMap::ToggleControls ourselves here — in this load order that
            // corrupts the input-handler table and crashes on the next input poll.

            FreezeTime::Restore();

            // --Claude 2026-07-24 (user report: "exiting tfcam, player turning was locked
            // to the mouse"): a free-cam exit can strand ThirdPersonState with
            // freeRotationEnabled=false — the state where mouse yaw steers the ACTOR
            // instead of orbiting the camera. Re-assert it one tick after the state
            // transition settles. Logged so a recurrence tells us if this was the cause.
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([]() {
                    auto* cam = RE::PlayerCamera::GetSingleton();
                    if (!cam) return;
                    // 0.8.0: cameraStates sits in NG's RUNTIME_DATA (per-runtime offset). SE/AE (1.5.97, 1.6.x,
                    // 1.7.x) only: in VR the camera-state enum and ThirdPersonState's layout both shift (NG types
                    // freeRotationEnabled at its SE/AE offset 0xDC), so the fix-up is not attempted there.
                    if (REL::Module::IsVR()) return;
                    auto& third = cam->GetRuntimeData().cameraStates[RE::CameraState::kThirdPerson];
                    if (third && cam->currentState.get() == third.get()) {
                        auto* tps = static_cast<RE::ThirdPersonState*>(third.get());
                        if (!tps->freeRotationEnabled) {
                            tps->freeRotationEnabled = true;
                            SKSE::log::info("FreeCam: third-person free rotation was OFF after exit - re-enabled");
                        }
                    }
                });
            }

            SlccBridge::OnFreeCamEnd(a_fcfwOwned, a_selfToggle);
        }
    };

    // Zero a button event in place so the free camera's internal input reader
    // sees it as not-pressed. `continue` alone only skips OUR handling — the
    // camera still reads the intact event and applies its up/down movement.
    // 0.8.0: value / heldDownSecs through NG's ButtonEvent runtime-data accessor (0x28 SE/AE incl. 1.7, 0x30 VR).
    static void ConsumeButton(RE::ButtonEvent* btn) {
        auto& data        = btn->GetRuntimeData();
        data.value        = 0.0f;
        data.heldDownSecs = 0.0f;
    }

    // --- Menu open/close watcher (menu-exit camera restore + FavoritesMenu kill) ---
    class MenuWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
    public:
        static MenuWatch* GetSingleton() { static MenuWatch instance; return &instance; }
        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_evt,
            RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
            if (!a_evt || !IsActive())
                return RE::BSEventNotifyControl::kContinue;

            if (a_evt->opening) {
                if (a_evt->menuName == RE::FavoritesMenu::MENU_NAME) {
                    auto* queue = RE::UIMessageQueue::GetSingleton();
                    if (queue) {
                        queue->AddMessage(RE::FavoritesMenu::MENU_NAME,
                            RE::UI_MESSAGE_TYPE::kForceHide, nullptr);
                    }
                }
            } else if (TFCamDriving() && !SceneCam::OwnsMotion()) {
                // 0.7.7: never re-assert a transform over an FCFW (SLCC) camera.
                // 0.10.0: nor over the Scene Camera's orbit / eye view / blend - it keeps moving behind menus.
                s_menuRestorePending = true;
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // --- Attack block hook (surgical, crash-free) ---
    // Hooks the vanilla AttackBlockHandler::ProcessButton (vtable index 4). When
    // "Block attacks" is on and free cam is active, we swallow the call so no
    // attack / block / power-attack fires. This is the SAFE replacement for the
    // ControlMap approach (which crashed in free cam). It blocks ONLY attacking —
    // mouse-button camera up/down still works (that's a separate code path), and
    // TrueDirectionalMovement does NOT hook this handler, so there's no conflict.
    struct AttackBlockHook {
        static void thunk(RE::AttackBlockHandler* a_this, RE::ButtonEvent* a_event,
                          RE::PlayerControlsData* a_data) {
            bool active = IsActive();
            if (s_settings.blockAttacks && active) {
                return;  // box checked + in free cam → no attack. Unchecked → falls through.
            }
            func(a_this, a_event, a_data);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // 0.7.5: the 0.7.3 Jump eat in InputListener never worked. That sink is added with
    // AddEventSink, i.e. AFTER PlayerControls, so JumpHandler had already jumped by the time
    // we zeroed the event (the same is true of bDisableSpace). Refuse the jump at the handler
    // itself instead, like the attack block above - covers a remapped key and the gamepad too.
    //
    // 0.7.6: gated on bDisableSpace. 0.7.5 blocked unconditionally, so the "Disable Space"
    // checkbox changed nothing: ticked or not, the jump was refused here.
    struct JumpBlockHook {
        static void thunk(RE::JumpHandler* a_this, RE::ButtonEvent* a_event,
                          RE::PlayerControlsData* a_data) {
            if (s_settings.disableSpace && IsActive()) {
                return;
            }
            func(a_this, a_event, a_data);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // 0.9.3: bDisableActivate at the handler. The 0.7.2 Activate eat in InputListener never
    // worked (same ordering problem as the 0.7.3 Jump eat: the sink runs after PlayerControls),
    // so E - the vanilla Activate key and also roll-clockwise - used whatever the camera ray hit.
    // A door, chair or NPC ends the free camera; during a PEM photo flight that dropped the
    // photo camera and left the menu half-open (2026-09-30, TFCam.log: exit 277 ms after
    // 0x12 'Activate'). Always refused while a photo tool holds the screenshot hand-off.
    struct ActivateBlockHook {
        static void thunk(RE::ActivateHandler* a_this, RE::ButtonEvent* a_event,
                          RE::PlayerControlsData* a_data) {
            // 0.16.0: the conversation camera begins right after the game has handled the RELEASE of this tap (it acts on the
            // release); the release itself must reach the game first.
            if (a_event) {
                if (a_event->IsDown()) {
                    ConvoCam::NotePress(a_event);
                } else if (ConvoCam::PendingRelease(a_event)) {
                    func(a_this, a_event, a_data);
                    ConvoCam::BeginPending();
                    return;
                }
            }
            if (IsActive() && (s_settings.disableActivate || s_snapHandler.load())) {
                return;
            }
            func(a_this, a_event, a_data);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // 0.7.6: bDisableShift at the handlers. The 0.7.1 ConsumeButton in InputListener has the
    // same ordering problem as the Jump eat: PlayerControls has already run Sprint / Run /
    // ToggleRun (and the free camera's own input handler) by the time our sink sees the event.
    // Matched by the physical key, so it follows Shift whichever of these the controlmap binds
    // it to (vanilla: Run; a common remap: Sprint).
    static bool IsShiftKey(const RE::ButtonEvent* a_event) {
        if (!a_event || a_event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) return false;
        const auto code = a_event->GetIDCode();
        return code == 0x2A || code == 0x36;  // Left Shift / Right Shift
    }

    // Decided once per press, on the key-down edge, and kept until that press is released.
    // Sprint and Run are held-state handlers and ToggleRun flips a flag: letting through the
    // release of a press we swallowed (or swallowing the release of a press that got through,
    // e.g. Shift already held when free cam starts) would leave the player sprinting or flip
    // walk/run. The latch remembers WHICH key it swallowed, so the combo case below (the event
    // arrives under the other key, not Shift) releases on that key's own key-up.
    //
    // a_comboToo (ToggleRun only): a press made while Shift is physically held also counts.
    // A Shift+key binding (the reporter's controlmap: Toggle Always Run = 0x2a+0x2e, Shift+C)
    // reaches the handler under the other key, so IsShiftKey alone never matched it and Shift+C
    // still flipped always-run while flying.
    struct ShiftGate {
        bool             swallowing = false;
        RE::INPUT_DEVICE device     = RE::INPUT_DEVICE::kNone;
        std::uint32_t    code       = 0;
        bool Blocks(const RE::ButtonEvent* a_event, bool a_comboToo) {
            if (!a_event) return false;
            const auto dev = a_event->GetDevice();
            const auto id  = a_event->GetIDCode();
            if (swallowing && dev == device && id == code) {
                if (a_event->IsUp()) swallowing = false;  // the release of the press we swallowed
                return true;
            }
            if (!a_event->IsDown()) return false;
            const bool shiftPress = IsShiftKey(a_event) ||
                (a_comboToo && dev == RE::INPUT_DEVICE::kKeyboard &&
                 (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
            if (shiftPress && s_settings.disableShift && IsActive()) {
                swallowing = true;
                device     = dev;
                code       = id;
                return true;
            }
            return false;
        }
    };

    template <class Handler, bool ComboToo = false>
    struct ShiftBlockHook {
        static void thunk(Handler* a_this, RE::ButtonEvent* a_event, RE::PlayerControlsData* a_data) {
            if (gate.Blocks(a_event, ComboToo)) {
                return;
            }
            func(a_this, a_event, a_data);
        }
        static inline ShiftGate gate;
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // --- Input event sink ---

    class InputListener : public RE::BSTEventSink<RE::InputEvent*> {
    public:
        static InputListener* GetSingleton() {
            static InputListener instance;
            return &instance;
        }

        RE::BSEventNotifyControl ProcessEvent(
            RE::InputEvent* const* a_events,
            RE::BSTEventSource<RE::InputEvent*>*) override
        {
            if (!a_events)
                return RE::BSEventNotifyControl::kContinue;

            // 0.7.7: our own injected SLCC Director key press - not user input.
            if (SlccBridge::IsInjecting())
                return RE::BSEventNotifyControl::kContinue;
            SlccBridge::Pump();

            // 0.18.0: the PrismaUI Camera Path editor has focus - its keys are handled there, nothing reaches the game
            if (CamPathPrisma::OnInput(a_events))
                return RE::BSEventNotifyControl::kStop;

            // 0.9.0: mouse movement (and keys, if set) cancels the cell-entry camera move at once.
            CellEntryCam::OnInput(a_events);
            AmbientCam::OnInput(a_events);  // 0.11.0: input ends the idle camera; movement keys end the furniture camera

            bool active = IsActive();
            // 0.7.7: camera-writing hotkeys (FOV wheel, roll, reset, FOV/reset remaps) key on this;
            // the input blocks (attack / jump / activate / shift / Tab / roll-key eat) stay on `active`.
            bool driving = active && !CameraOwnedElsewhere();
            if (active) UpdateFrameTimer();

            for (auto* evt = *a_events; evt; evt = evt->next) {
                // 0.15.0: the raw mouse Y for the Scene Camera's orbit tilt (the event still goes on as before)
                if (driving && evt->GetEventType() == RE::INPUT_EVENT_TYPE::kMouseMove) {
                    auto* mm = static_cast<RE::MouseMoveEvent*>(evt);
                    SceneCam::OnMouseMove(static_cast<float>(mm->mouseInputX), static_cast<float>(mm->mouseInputY));
                }
                // --Claude: accumulate mouse movement for the dialogue free-cam
                // look. Consumed+cleared each frame by the Update hook (only
                // applied while the hold-to-look key is down).
                if (active && (s_settings.dialogueCam || s_settings.raceMenuCam) &&
                    evt->GetEventType() == RE::INPUT_EVENT_TYPE::kMouseMove) {
                    auto* mm = static_cast<RE::MouseMoveEvent*>(evt);
                    s_dlgMouseDX += static_cast<float>(mm->mouseInputX);
                    s_dlgMouseDY += static_cast<float>(mm->mouseInputY);
                    continue;
                }
                if (evt->GetEventType() != RE::INPUT_EVENT_TYPE::kButton) continue;

                auto* btn = evt->AsButtonEvent();
                if (!btn) continue;

                auto device = btn->GetDevice();
                auto code   = btn->GetIDCode();
                // 12-18: the key number every TFCam key setting holds: a keyboard key or a mouse button (KeyCode.h);
                // 0 for the gamepad
                const int  key  = TFKey::Of(btn);
                const auto ukey = static_cast<std::uint32_t>(key);

                // 0.7.9: remember the last key-down (free cam exit diagnostic + scripted-tfc guard), before any
                // eat below zeroes the event or clears its user event.
                if (btn->IsDown() &&
                    (device == RE::INPUT_DEVICE::kKeyboard || device == RE::INPUT_DEVICE::kGamepad)) {
                    RecordPress(btn, device, code);
                }

                // -------------------------------------------------------
                // Key capture for press-to-bind (eats all input while active)
                // -------------------------------------------------------
                if (FreeCamMenu::IsCapturingKey()) {
                    FreeCamMenu::CaptureFrom(btn);  // 12-18: keyboard or mouse button
                    return RE::BSEventNotifyControl::kContinue;
                }

                // -------------------------------------------------------
                // Global hotkeys (work in any camera state)
                // -------------------------------------------------------
                // 12-18: keyboard keys and mouse buttons (was keyboard only)
                if (key != 0 && btn->IsDown() &&
                    (!AnyMenuOpen() || (s_settings.dialogueCam && InDialogue())
                                    || (s_settings.raceMenuCam && InRaceMenu()))) {
                    // 0.7.8: SexLab P+'s "Toggle Free Camera" key is watched (never eaten): P+ toggles
                    // free cam itself through PapyrusUtil, and SlccBridge follows that toggle.
                    const bool keyboard = device == RE::INPUT_DEVICE::kKeyboard;
                    if (keyboard && !AnyMenuOpen()) SlccBridge::NoteKeyDown(code);

                    int flyKey = FreeCamMenu::GetFreeFlyKey();
                    if (flyKey > 0 && key == flyKey) {
                        if (keyboard && SlccBridge::IsPplusFreeCamKey(code)) {
                            // Same key as SexLab P+'s free camera hotkey: P+ already toggles free cam on
                            // it (sslSystemConfig.OnKeyDown, through SKSE's key registration, which sees
                            // the key before this sink), so a second toggle here would undo P+'s. TFCam
                            // follows P+'s toggle instead (SlccBridge Begin/End).
                            static bool s_warned = false;
                            if (!s_warned) {
                                SKSE::log::warn("Free-fly key 0x{:X} is also SexLab P+'s Toggle Free Camera key - "
                                                "TFCam follows P+'s toggle instead of toggling itself", code);
                                s_warned = true;
                            }
                        } else {
                            // 0.7.7: plain toggle as before, unless an FCFW timeline (SLCC) owns the camera.
                            // 0.7.8: during a player SexLab scene with SLCC, the TFCam -> SLCC -> Off cycle.
                            SlccBridge::RequestCycle("free-fly key");
                            active  = IsActive();
                            driving = active && !CameraOwnedElsewhere();
                            ConsumeButton(btn);
                            continue;
                        }
                    }

                    // 0.10.0: Scene Camera keys (all unset by default). Only the key-down of a key bound here is
                    // eaten, and the `continue` sits below every other global hotkey, so it cannot hide one (the 0.7.4
                    // trap); a key also bound to reset does the Scene Camera job on its press instead.
                    if (!AnyMenuOpen() && (SceneCam::OnHotkey(ukey) || CamPath::OnHotkey(ukey))) {
                        active  = IsActive();
                        driving = active && !CameraOwnedElsewhere();
                        ConsumeButton(btn);
                        btn->SetUserEvent("");
                        continue;
                    }
                }

                // Slow-key state is tracked globally so a release outside free cam never leaves
                // it stuck held for the next activation.
                if (key != 0 && s_settings.slowKey != 0 && ukey == s_settings.slowKey) {
                    s_slowHeld = btn->IsPressed();
                }
                if (key != 0 && s_settings.fastKey != 0 && ukey == s_settings.fastKey) {
                    s_fastHeld = btn->IsPressed();
                }

                // Everything below only works when free cam is active
                if (!active) continue;

                // 0.7.6: the Shift / Space / Jump eats moved to the END of this loop (see there).
                // Up here, ending in `continue`, they swallowed any TFCam hotkey bound to Shift or
                // Space before the roll/reset/freeze/screenshot block could see it (the 0.7.4 trap).

                // 0.7.4 FIX: computed once, ahead of every user-event eat below. A roll key must
                // never be swallowed by one of those `continue`s — they sit above the roll block,
                // so anything they eat never rolls. E is the vanilla Activate binding, which is
                // exactly how roll-clockwise died in 0.7.2. Roll keys fall through; the roll block
                // consumes them itself, so they still do not reach the engine.
                const bool isRollKey =
                    key != 0 && (ukey == s_settings.rollCCWKey || ukey == s_settings.rollCWKey);
                // 12-18: a mouse button bound to a TFCam key skips the mouse's own jobs below
                const bool mouseIsKey = MouseButtonIsAKey(key);

                // 0.7.2 (Nexus request): eat the Activate user event while flying. In tfc the
                // activation ray comes from the camera, so E over a chair sat the player down and
                // E over a cave door loaded the interior. Matched by user event, so it covers a
                // remapped key and the gamepad button too.
                //
                // 0.7.4 FIX: `!isRollKey` (declared above) — with bDisableActivate=1 this eat
                // swallowed E, the vanilla Activate binding, so roll-clockwise never ran.
                if (s_settings.disableActivate && !AnyMenuOpen() && !isRollKey) {
                    auto* ue = RE::UserEvents::GetSingleton();
                    if (ue && btn->QUserEvent() == ue->activate) {
                        ConsumeButton(btn);
                        btn->SetUserEvent("");
                        continue;
                    }
                }

                // 11-14: the Camera Path editor is up - its clicks are the page's (PrismaUI has its own input); the game's
                // free camera gets no mouse button (its up / down) and no remapped action
                if (CamPathPrisma::IsOpen() && device == RE::INPUT_DEVICE::kMouse && !mouseIsKey &&
                    (code == RE::BSWin32MouseDevice::Key::kLeftButton || code == RE::BSWin32MouseDevice::Key::kRightButton)) {
                    if (driving) ZeroFreeCamVertical();
                    ConsumeButton(btn);
                    continue;
                }

                // LMB/RMB in free cam: when blockAttacks is on, consume the
                // button (prevents attacks) and fire any remapped action.
                // When blockAttacks is off, let the event pass through so
                // attacks work — the Update hook still zeros vertical movement
                // via GetAsyncKeyState regardless.
                if (s_settings.blockAttacks && !AnyMenuOpen() &&
                    device == RE::INPUT_DEVICE::kMouse &&
                    (code == RE::BSWin32MouseDevice::Key::kLeftButton ||
                     code == RE::BSWin32MouseDevice::Key::kRightButton)) {
                    int action = (code == RE::BSWin32MouseDevice::Key::kLeftButton)
                                     ? s_settings.lmbAction : s_settings.rmbAction;
                    // One-shot actions fire on the press edge. Continuous move
                    // actions (kMoveForward+) are handled in the Update hook
                    // while held, so skip them here.
                    // 12-18: the right button bound to a TFCam key does that key's job (the key block below eats it)
                    if (btn->IsDown() && !mouseIsKey &&
                        (action > kNone && action < kMoveForward))
                        ExecuteMouseAction(action, driving);
                    if (driving) ZeroFreeCamVertical();
                    if (!mouseIsKey) {
                        ConsumeButton(btn);
                        continue;
                    }
                }

                // Slow-mode (configurable key, default Left Alt): check state on every input event
                {
                    // 0.14.0: slow wins over fast when both keys are held.
                    const float scale = s_slowHeld ? 0.2f : (s_fastHeld ? s_settings.fastMultiplier : 1.0f);
                    if (scale != 1.0f && (!s_altSlow || scale != s_speedScale)) {
                        s_speedScale = scale;
                        SetCameraSpeed(FreeCamMenu::GetCameraSpeed() * s_speedScale);
                        s_altSlow = true;
                    } else if (scale == 1.0f && s_altSlow) {
                        SetCameraSpeed(FreeCamMenu::GetCameraSpeed());
                        s_altSlow = false;
                        s_speedScale = 1.0f;
                    }
                }

                // -------------------------------------------------------
                // Mouse: Shift+MMB = freeze, MMB = screenshot, Wheel = FOV
                // -------------------------------------------------------
                if (device == RE::INPUT_DEVICE::kMouse && btn->IsDown() && !AnyMenuOpen()) {
                    if (code == RE::BSWin32MouseDevice::Key::kMiddleButton && !mouseIsKey) {  // 12-18: unless it is a key
                        bool shiftHeld = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                        if (shiftHeld && s_settings.freezeTimeKey == 0) {
                            // Shift+MMB freeze only when no keyboard key is bound
                            FreezeTime::Toggle();
                            SKSE::log::info("Freeze toggled via Shift+MMB");
                        } else if (!shiftHeld && SceneCam::OnMiddleClick()) {
                            // 0.15.0: "set cam pos" saved the stage's shot - no screenshot
                        } else if (!shiftHeld && s_settings.screenshotKey == 0) {
                            // MMB screenshot only when no keyboard key is bound
                            TakeScreenshot("MMB");
                        }
                    }

                    // 0.7.7: plain wheel = FOV only while TFCam drives; under SLCC the wheel is SLCC's zoom.
                    // 0.10.0: while the Scene Camera orbits, the wheel is the orbit radius (8% a notch); in eye view
                    // it is the eye-view FOV (the drive writes that FOV every frame).
                    // 0.15.0: orbit: the wheel is the orbit FOV and Shift + wheel the radius; preset view: the wheel
                    // steps the views.
                    if (code == RE::BSWin32MouseDevice::Key::kWheelUp) {
                        bool shiftHeld = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                        const bool ctrlHeld = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                        if (shiftHeld && driving && SceneCam::OnShiftWheel(-1)) {
                            // orbit radius
                        } else if (shiftHeld) {
                            CameraLight::ScrollUp();
                        } else if (ctrlHeld && driving) {
                            AdjustFlySpeed(+1);  // 0.14.0: Ctrl + wheel = fly speed
                        } else if (driving && SceneCam::OnWheel(-1)) {
                            // orbit radius / eye FOV
                        } else if (driving) {
                            auto* cam = RE::PlayerCamera::GetSingleton();
                            if (cam) NudgeFOV(cam, -s_settings.fovStep);
                        }
                    }
                    else if (code == RE::BSWin32MouseDevice::Key::kWheelDown) {
                        bool shiftHeld = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                        const bool ctrlHeld = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                        if (shiftHeld && driving && SceneCam::OnShiftWheel(1)) {
                            // orbit radius
                        } else if (shiftHeld) {
                            CameraLight::ScrollDown();
                        } else if (ctrlHeld && driving) {
                            AdjustFlySpeed(-1);
                        } else if (driving && SceneCam::OnWheel(1)) {
                            // orbit radius / eye FOV
                        } else if (driving) {
                            auto* cam = RE::PlayerCamera::GetSingleton();
                            if (cam) NudgeFOV(cam, s_settings.fovStep);
                        }
                    }
                }

                // -------------------------------------------------------
                // Keys: Q/E = roll, R = reset, Tab block
                // 12-18: keyboard keys and mouse buttons (KeyCode.h)
                // -------------------------------------------------------
                if (key != 0) {
                    // a mouse button bound to a TFCam key never reaches the game while the free camera is on
                    bool consumed = mouseIsKey;

                    // 0.9.4 (user: SLPP Talk During Sex opens dialogue on Shift+E in a scene): in the
                    // player's SexLab scene Shift + a roll key is not a roll and is not eaten - it
                    // belongs to the scene's own mods. Plain Q/E still roll.
                    const bool sceneShiftCombo = isRollKey && SceneTracker::PlayerSceneActive() &&
                        (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

                    // 0.7.7: roll only while TFCam drives (the roll keys are still eaten below).
                    // 0.7.9: roll also on top of an FCFW (SLCC) camera - see GetRotationHook. FOV and position
                    // stay SLCC's.
                    if (active && !AnyMenuOpen() && btn->IsPressed() && !sceneShiftCombo) {
                        if (ukey == s_settings.rollCCWKey) {
                            s_rollAngle -= s_settings.rollSpeed * s_frameDt;
                            consumed = true;
                        } else if (ukey == s_settings.rollCWKey) {
                            s_rollAngle += s_settings.rollSpeed * s_frameDt;
                            consumed = true;
                        }
                    }

                    // Block Tab from reaching Wheeler/FavoritesMenu
                    if (device == RE::INPUT_DEVICE::kKeyboard && code == 0x0F) {
                        consumed = true;
                    }

                    // Block roll keys from reaching engine (prevents FavoritesMenu)
                    if (isRollKey && !sceneShiftCombo) {
                        consumed = true;
                    }

                    if (!AnyMenuOpen() && btn->IsDown()) {
                        if (ukey == s_settings.resetKey) {
                            // 0.7.9: under an FCFW (SLCC) camera the reset key clears TFCam's roll only.
                            if (driving) {
                                ResetAll();
                            } else {
                                ResetRoll();
                            }
                            consumed = true;
                        }
                        if (s_settings.freezeTimeKey > 0 && ukey == s_settings.freezeTimeKey) {
                            FreezeTime::Toggle();
                            SKSE::log::info("Freeze toggled via its key (0x{:X})", key);
                            consumed = true;
                        }
                        if (s_settings.screenshotKey > 0 && ukey == s_settings.screenshotKey) {
                            TakeScreenshot("screenshot key");
                            consumed = true;
                        }
                    }

                    if (consumed) {
                        ConsumeButton(btn);
                        btn->SetUserEvent("");
                        continue;
                    }
                }

                // 0.7.1 / 0.7.3, reworked 0.7.6: with Disable Shift / Disable Space ticked, zero
                // those keys (and, for Space, the Jump user event on any key or the gamepad) for
                // the sinks registered after this one. The engine itself is stopped at the
                // handlers (JumpBlockHook / ShiftBlockHook) - this sink runs after PlayerControls,
                // so it is too late for that. Last in the loop so a TFCam hotkey bound to one of
                // these keys has already been handled above. Unticked = the event passes untouched.
                //
                // 0.7.9: not Space / Jump during a player SexLab scene. Space is SexLab P+'s Advance hotkey there
                // (a Papyrus key registration, i.e. SKSE's own input sink), and the player cannot jump in a scene
                // anyway - so whatever order the sinks run in, P+ always gets the key.
                if (!AnyMenuOpen()) {
                    const bool isKeyboard = device == RE::INPUT_DEVICE::kKeyboard;
                    const bool isShift = isKeyboard && (code == 0x2A || code == 0x36);
                    const bool isSpace = isKeyboard && code == 0x39;
                    auto* ue = RE::UserEvents::GetSingleton();
                    const bool isJump = ue && btn->QUserEvent() == ue->jump;
                    if ((s_settings.disableShift && isShift) ||
                        (s_settings.disableSpace && (isSpace || isJump) && !SceneTracker::PlayerSceneActive())) {
                        ConsumeButton(btn);
                        btn->SetUserEvent("");
                    }
                }
            }

            return RE::BSEventNotifyControl::kContinue;
        }

    private:
        InputListener() = default;
    };

    // --- Installation ---

    void Install() {
        QueryPerformanceFrequency(&s_qpcFreq);

        // 0.8.0: vtable slots per runtime, from CommonLibSSE-NG's declarations.
        //  - TESCameraState: Begin 1 / End 2 everywhere; Update 3 and GetRotation 4 on SE/AE (1.6 and 1.7), 4 and 5
        //    on VR (VR inserts Unk_03).
        //  - PlayerInputHandler::ProcessButton: 4 on SE, AE 1.6 and VR; 6 on AE 1.7.99+, where the engine added
        //    ProcessMotionGesture / ProcessSixaxis at slots 2-3 (NG: kAE1799AddedVFuncCount). A slot-4 write on 1.7
        //    would hook ProcessThumbstick instead.
        const std::size_t kUpdateSlot      = REL::Relocate<std::size_t>(0x3, 0x3, 0x4);
        const std::size_t kGetRotationSlot = REL::Relocate<std::size_t>(0x4, 0x4, 0x5);
        const std::size_t kProcessButtonSlot =
            REL::VersionShift(0x4, RE::PlayerInputHandler::kAE1799AddedVFuncCount, SKSE::RUNTIME_SSE_1_7_99);

        REL::Relocation<std::uintptr_t> fcsVtable(RE::VTABLE_FreeCameraState[0]);

        FreeCamBeginHook::func = fcsVtable.write_vfunc(0x1, FreeCamBeginHook::thunk);
        SKSE::log::info("FreeCameraState::Begin hooked (vtable[1])");

        FreeCamEndHook::func = fcsVtable.write_vfunc(0x2, FreeCamEndHook::thunk);
        SKSE::log::info("FreeCameraState::End hooked (vtable[2])");

        FreeCamUpdateHook::func = fcsVtable.write_vfunc(kUpdateSlot, FreeCamUpdateHook::thunk);
        SKSE::log::info("FreeCameraState::Update hooked (vtable[{}])", kUpdateSlot);

        GetRotationHook::func = fcsVtable.write_vfunc(kGetRotationSlot, GetRotationHook::thunk);
        SKSE::log::info("FreeCameraState::GetRotation hooked (vtable[{}])", kGetRotationSlot);

        // Surgical attack block: hook AttackBlockHandler::ProcessButton.
        REL::Relocation<std::uintptr_t> abhVtable(RE::VTABLE_AttackBlockHandler[0]);
        AttackBlockHook::func = abhVtable.write_vfunc(kProcessButtonSlot, AttackBlockHook::thunk);
        SKSE::log::info("AttackBlockHandler::ProcessButton hooked (vtable[{}])", kProcessButtonSlot);

        REL::Relocation<std::uintptr_t> jumpVtable(RE::VTABLE_JumpHandler[0]);
        JumpBlockHook::func = jumpVtable.write_vfunc(kProcessButtonSlot, JumpBlockHook::thunk);
        SKSE::log::info("JumpHandler::ProcessButton hooked (vtable[{}])", kProcessButtonSlot);

        REL::Relocation<std::uintptr_t> activateVtable(RE::VTABLE_ActivateHandler[0]);
        ActivateBlockHook::func = activateVtable.write_vfunc(kProcessButtonSlot, ActivateBlockHook::thunk);
        SKSE::log::info("ActivateHandler::ProcessButton hooked (vtable[{}])", kProcessButtonSlot);

        // 0.7.6: Disable Shift - every handler Shift can drive while flying, ProcessButton.
        REL::Relocation<std::uintptr_t> sprintVtable(RE::VTABLE_SprintHandler[0]);
        ShiftBlockHook<RE::SprintHandler>::func =
            sprintVtable.write_vfunc(kProcessButtonSlot, ShiftBlockHook<RE::SprintHandler>::thunk);
        REL::Relocation<std::uintptr_t> runVtable(RE::VTABLE_RunHandler[0]);
        ShiftBlockHook<RE::RunHandler>::func =
            runVtable.write_vfunc(kProcessButtonSlot, ShiftBlockHook<RE::RunHandler>::thunk);
        // ToggleRun also swallows a press made while Shift is held (Shift+key combo binding).
        REL::Relocation<std::uintptr_t> toggleRunVtable(RE::VTABLE_ToggleRunHandler[0]);
        ShiftBlockHook<RE::ToggleRunHandler, true>::func =
            toggleRunVtable.write_vfunc(kProcessButtonSlot, ShiftBlockHook<RE::ToggleRunHandler, true>::thunk);
        // The free camera's own input handler (second vtable, the PlayerInputHandler base). It
        // carries a run-speed flag (FreeCameraState::useRunSpeed, +0x4E); what sets it was not
        // verified (SkyrimSE.exe .text is encrypted on disk), so this only matters if it is Shift.
        REL::Relocation<std::uintptr_t> fcsInputVtable(RE::VTABLE_FreeCameraState[1]);
        ShiftBlockHook<RE::PlayerInputHandler>::func =
            fcsInputVtable.write_vfunc(kProcessButtonSlot, ShiftBlockHook<RE::PlayerInputHandler>::thunk);
        SKSE::log::info("Sprint/Run/ToggleRun/FreeCameraState ProcessButton hooked (vtable[{}]) for Disable Shift",
            kProcessButtonSlot);

        // Menu open/close watcher (menu-exit camera restore).
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuWatch::GetSingleton());
            SKSE::log::info("Menu watcher registered (menu-exit camera restore)");
        }

        // Input listener for roll keys, Tab blocking, mouse remaps.
        if (auto* idm = RE::BSInputDeviceManager::GetSingleton()) {
            idm->AddEventSink(InputListener::GetSingleton());
            SKSE::log::info("Input listener registered");
        }

    }
}
