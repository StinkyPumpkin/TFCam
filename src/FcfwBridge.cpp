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

#include "FcfwBridge.h"

#include <Windows.h>

#include "FCFW_API.h"

namespace FcfwBridge {

    static FCFW_API::IVFCFW1* s_api = nullptr;

    void Init() {
        if (s_api) return;

        HMODULE mod = ::GetModuleHandleA("FreeCameraFramework.dll");
        if (!mod) {
            SKSE::log::info("FCFW: FreeCameraFramework.dll not loaded - SLCC/FCFW integration off");
            return;
        }
        auto request = reinterpret_cast<FCFW_API::_RequestPluginAPI>(::GetProcAddress(mod, "RequestPluginAPI"));
        if (!request) {
            SKSE::log::warn("FCFW: FreeCameraFramework.dll has no RequestPluginAPI export - integration off");
            return;
        }
        s_api = static_cast<FCFW_API::IVFCFW1*>(request(FCFW_API::InterfaceVersion::V1));
        if (!s_api) {
            SKSE::log::warn("FCFW: RequestPluginAPI(V1) returned null - integration off");
            return;
        }

        // The vendored header's slot order was checked against the build that reports 10000
        // (see include/FCFW_API.h). Another build still gets used, but say so in the log.
        const int ver = s_api->GetFCFWPluginVersion();
        if (ver == 10000) {
            SKSE::log::info("FCFW: API V1 acquired (plugin version {}, vtable verified for this build)", ver);
        } else {
            SKSE::log::warn("FCFW: API V1 acquired but plugin version is {} - TFCam's IVFCFW1 layout was "
                            "verified against 10000 only", ver);
        }
    }

    bool Available() { return s_api != nullptr; }

    std::size_t ActiveTimelineID() {
        return s_api ? s_api->GetActiveTimelineID() : 0;
    }

    bool FcfwOwnsCamera() {
        return ActiveTimelineID() != 0;
    }
}
