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

namespace FreeCamMenu {
    void Register();
    void LoadSettings();
    void ApplyGameSettings();  // apply camera speed to game setting (call after DataLoaded)
    float GetCameraSpeed();    // current user-set camera speed
    void  SetCameraSpeed(float a_speed);  // 0.14.0: Ctrl + mouse wheel in free cam; clamps, applies and saves it
    int  GetFreeFlyKey();

    bool IsCapturingKey();
    void StartKeyCapture();
    void OnKeyCaptured(int dxScanCode);
    void CancelCapture();
    bool CaptureFrom(const RE::ButtonEvent* a_btn);  // 12-18: key or mouse button while a key field waits; true = used

    // True while the SKSE Menu Framework overlay (our config window) is open, so the
    // controller can suspend mouse handling and let the user interact with the menu.
    bool IsOverlayOpen();

    // 0.10.0: writes TFCam.ini [SceneCam] only (Scene Camera changes made outside the page: SLUI, the orbit wheel).
    void SaveSceneCamSettings();

    // 0.18.0: the Camera Path window saves its settings through these; key names for its hints.
    void        SaveCamPathSettings();
    const char* KeyName(int a_dxScanCode);
}
