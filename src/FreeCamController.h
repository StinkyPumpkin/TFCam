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

#pragma once

namespace FreeCam {

    void Install();

    struct Settings {
        float fovStep      = 5.0f;   // 0.7.9: code defaults = the values the no-longer-shipped TFCam.ini gave
        float fovMin       = 10.0f;
        float fovMax       = 150.0f;
        float rollSpeed    = 1.6f;
        std::uint32_t rollCCWKey      = 0x10; // Q
        std::uint32_t rollCWKey       = 0x12; // E
        std::uint32_t resetKey        = 0x13; // R
        std::uint32_t freezeTimeKey   = 0;    // keyboard shortcut for freeze time
        std::uint32_t screenshotKey   = 0;    // keyboard shortcut for screenshot
        bool          blockAttacks    = true;  // block LMB/RMB attacks in free cam (default on)
        int           lmbAction       = 0;    // remap LMB → see MouseAction enum
        int           rmbAction       = 0;    // remap RMB → see MouseAction enum
        bool          dialogueCam     = false; // --Claude: allow free-cam movement during dialogue (WASD move, hold Alt to look)
        bool          raceMenuCam     = true;
        std::uint32_t slowKey         = 0x38;  // 0.7.1: hold to move at 1/5 speed (DX scancode, 0x38 = Left Alt, 0 = off)
        std::uint32_t fastKey         = 0;     // 0.14.0: hold to move at fastMultiplier x speed (DX scancode, 0 = off)
        float         fastMultiplier  = 4.0f;  // 0.14.0: 1.5 .. 10
        bool          smoothFov       = true;  // 0.14.0: the mouse wheel / FOV actions ease the FOV in instead of jumping
        float         fovSmoothTime   = 0.12f; // 0.14.0: seconds the FOV takes to cover ~63% of the way (0.02 .. 0.6)
        bool          disableShift    = false; // 0.7.1: Shift does nothing to the player in free cam (Sprint/Run/ToggleRun + FreeCameraState ProcessButton hooks, 0.7.6)
        bool          disableSpace    = true;  // 0.7.1: Space / Jump does nothing in free cam (JumpHandler hook, 0.7.6; default ON keeps the 0.7.5 jump block)
        bool          disableActivate = true;  // 0.7.2: eat the Activate user event (E / gamepad A) in free cam - no sitting on furniture or using load doors the crosshair hits from the camera's viewpoint
    };

    // Actions that LMB/RMB can be remapped to.
    enum MouseAction : int {
        kNone = 0,        // just block, do nothing
        kScreenshot,      // 1  one-shot
        kFreezeTime,      // 2  one-shot
        kToggleLight,     // 3  one-shot
        kFovIn,           // 4  one-shot
        kFovOut,          // 5  one-shot
        kResetCam,        // 6  one-shot
        kMoveForward,     // 7  continuous (hold) — like W
        kMoveBackward,    // 8  continuous (hold) — like S
        kMoveUp,          // 9  continuous (hold) — world up
        kMoveDown,        // 10 continuous (hold) — world down
        kMouseActionCount
    };

    Settings& GetSettings();

    float GetRollDegrees();
    float GetRollRadians();          // 0.10.0: Scene Camera reads / blends the roll (saved shots carry it)
    void  SetRollRadians(float a_roll);
    // 0.17.0: a second roll on top of the free camera's own (Q / E), owned by whatever moves the camera: the orbit's
    // roll / roll speed, a camera path's points. Not saved in shots; cleared when the free camera begins / ends.
    float GetExtraRoll();
    void  SetExtraRoll(float a_roll);
    void  SetApiRoll(float a_roll);  // 0.17.0 TFCamAPI v5: another mod's free camera (PhotoStudio), cleared at Begin / End
    void  ResetAll();
    bool  IsActive();       // vanilla free camera is on - whoever drives it (input blocks key on this)

    // 0.7.7: free camera is on AND no FreeCamera Framework timeline owns it (SLCC's cinematic camera
    // runs inside the same FreeCameraState). Camera writes (FOV, roll, reset, transforms, HUD hide)
    // key on this, evaluated at call time.
    bool  TFCamDriving();

    // 0.9.5: a free cam that began while SLCC / FCFW owned it becomes a TFCam session (base FOV, HUD hide) once
    // they let go and TFCam takes it over without a fresh Begin. Main thread. No-op if it already is one.
    void  AdoptSession(std::string_view a_why);

    // 0.7.7 SLCC hand-over: read the live free-cam transform (FCFW's, just before SLCC lets go) and
    // start the next TFCam-driven free-cam session from it instead of from the third-person camera.
    bool  CaptureFreeCamPose(RE::NiPoint3& a_pos, float& a_pitch, float& a_yaw);
    void  SetEntryPose(const RE::NiPoint3& a_pos, float a_pitch, float a_yaw);
    void  ClearEntryPose();

    // 11-14 (TFCamAPI v6): a menu pauses TFCam's free-fly (pose kept, free-fly off) and resumes it after (same pose, roll, FOV).
    // Main thread. Resume refuses after a cell / worldspace change, a far move or with the free camera on already.
    bool  SuspendForMenu(const char* a_who);
    bool  ResumeAfterMenu(const char* a_who);
    bool  SuspendedForMenu();
    void  ForgetMenuPause();  // kPostLoadGame / kNewGame

    // 0.7.9 diagnostics. SKSEPluginLoad runs on the game's main thread (kDataLoaded does NOT: it runs on the
    // data-loading thread), so that is where the main thread id is recorded.
    void        NoteMainThread();
    bool        OnMainThreadNow();  // 0.16.0: the calling thread is the game's main thread
    std::string ThreadTag();  // "thread N (main)" / "thread N (NOT the main thread ...)"

    // 0.7.9 scripted-tfc guard (SlccBridge's console tfc wrapper). Poser Hotkeys Plus closes ANY free camera on
    // the Jump key with ConsoleUtil.ExecuteCommand("tfc"); these tell the wrapper what happened just before.
    bool  JumpPressedWithin(double a_seconds, double& a_msAgo);  // last physical Jump press seen by TFCam's input sink
    void  ReapplyCameraSpeed();          // TFCam's free-fly speed (1/5 while the slow key is held)
    void  NoteScriptTfcOpenedSession();  // a script's console tfc turned free cam ON (e.g. Poser's pose camera)
    bool  SessionOpenedByScriptTfc();    // ...and this free cam session is that one

    // 0.9.2 photo hand-off (TFCamAPI.h): while a handler is set, the screenshot key/button calls it
    // instead of pressing PrintScreen (PEM / Whore Horde photo studio flights).
    void  SetSnapHandler(void (*a_handler)());
}
