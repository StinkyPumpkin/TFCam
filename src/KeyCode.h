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

// 12-18: one number for every TFCam key, keyboard or mouse, in the SKSE / MCM numbering: a keyboard key is its
// DirectInput scan code (1-255), a mouse button is 256 + its number (257 right, 258 middle, 259-263 buttons 4-8).
// The left button (256) and the wheel (264 / 265) are never a key: the left button clicks the menus (clicking the
// key field again still cancels), and the wheel zooms.
namespace TFKey {
    constexpr int kMouse = 0x100;

    // The key number of a button event; 0 for anything else (gamepad, a code out of range).
    inline int Of(const RE::ButtonEvent* a_btn) {
        if (!a_btn) return 0;
        const auto id = a_btn->GetIDCode();
        switch (a_btn->GetDevice()) {
        case RE::INPUT_DEVICE::kKeyboard:
            return id > 0 && id <= 0xFF ? static_cast<int>(id) : 0;
        case RE::INPUT_DEVICE::kMouse:
            return id <= RE::BSWin32MouseDevice::Key::kWheelDown ? kMouse + static_cast<int>(id) : 0;
        default:
            return 0;
        }
    }

    // A key a TFCam key field may hold.
    inline bool Bindable(int a_key) {
        return (a_key > 0 && a_key <= 0xFF) ||
               (a_key > kMouse + RE::BSWin32MouseDevice::Key::kLeftButton && a_key <= kMouse + RE::BSWin32MouseDevice::Key::kButton7);
    }

    // For the ini loaders: anything else becomes 0 (unset).
    inline int Valid(int a_key) { return Bindable(a_key) ? a_key : 0; }

    inline bool IsMouse(int a_key) { return a_key >= kMouse; }
}
