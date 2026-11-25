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

namespace HUDHider {
    void SetEnabled(bool enabled);   // checkbox state
    bool IsEnabled();

    void OnFreeCamEnter();           // called from FreeCamBeginHook
    void OnFreeCamExit();            // called from FreeCamEndHook
    void OnGameLoaded(bool a_freeCam);  // a load rebuilt the HUD: hide it again if the free camera is still on
}
