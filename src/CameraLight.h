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

namespace CameraLight {
    void  Toggle();
    bool  IsActive();

    // Shift+Scroll: increase/decrease light
    void  ScrollUp();    // turn on or increase
    void  ScrollDown();  // decrease or turn off

    void  SetIntensity(float intensity);
    float GetIntensity();

    void  SetRadius(float radius);
    float GetRadius();

    void  SetFade(float fade);
    float GetFade();

    void  SetColor(float r, float g, float b);
    void  GetColor(float& r, float& g, float& b);

    // Menu checkboxes: what does scroll affect?
    void  SetScrollBrightness(bool enabled);
    bool  GetScrollBrightness();
    void  SetScrollRadius(bool enabled);
    bool  GetScrollRadius();

    void  Update();
    void  Cleanup();
}
