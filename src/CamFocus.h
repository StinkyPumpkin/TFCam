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

#include <string>

// 0.17.0: what a TFCam camera looks at / keeps sharp. Shared by the camera path (CamPath.h), the orbit's "console
// selection" target (SceneCam) and the background blur (CamBlur.h).
//
// Main thread only.
namespace CamFocus {

    // The reference picked in the console (click it with the console open, or `prid`), while it is usable: not
    // deleted / disabled and with its 3D loaded. Null otherwise.
    RE::NiPointer<RE::TESObjectREFR> ConsoleRef();

    // A point to look at on a reference: an actor's torso (pelvis to spine2 middle), else the centre of its 3D bound,
    // else its position. a_floor: the reference's own z (an actor's feet). False without a reference.
    bool RefPoint(RE::TESObjectREFR* a_ref, RE::NiPoint3& a_out, float* a_floor = nullptr);

    // An actor's head node (NPC Head [Head]); false when the skeleton has none.
    bool HeadPoint(RE::Actor* a_actor, RE::NiPoint3& a_out);

    // "Lydia (000A2C94)" for log lines and the menu.
    std::string Describe(RE::TESObjectREFR* a_ref);
}
