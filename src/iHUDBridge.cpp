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

#include "iHUDBridge.h"

#include <atomic>

namespace iHUDBridge {

    static std::atomic<bool> s_hidden{false};

    bool IsHiddenByExternal() {
        return s_hidden.load(std::memory_order_relaxed);
    }

    static void __cdecl Callback(SKSE::MessagingInterface::Message* msg) {
        if (!msg) return;
        switch (msg->type) {
        case kHideAll:
            s_hidden.store(true, std::memory_order_relaxed);
            SKSE::log::info("iHUDBridge: HideAll received");
            break;
        case kRestoreAll:
            s_hidden.store(false, std::memory_order_relaxed);
            SKSE::log::info("iHUDBridge: RestoreAll received");
            break;
        default:
            break;
        }
    }

    void Register() {
        auto* mi = SKSE::GetMessagingInterface();
        if (!mi) {
            SKSE::log::error("iHUDBridge: no messaging interface");
            return;
        }
        if (!mi->RegisterListener("iHUDClaude", Callback)) {
            SKSE::log::info("iHUDBridge: RegisterListener('iHUDClaude') failed (iHUDClaude may not be installed)");
            return;
        }
        SKSE::log::info("iHUDBridge: listening for iHUDClaude messages");
    }
}
