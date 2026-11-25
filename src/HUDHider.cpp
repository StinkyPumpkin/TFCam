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

#include "HUDHider.h"

#include <RE/G/GFxMovieView.h>
#include <RE/G/GFxValue.h>
#include <RE/U/UI.h>

#include <iterator>

namespace HUDHider {

    static bool s_enabled = false;  // checkbox state
    static bool s_hidden  = false;  // currently hidden?

    // ---- GFx alpha helper (same approach as iHUD--Claude) ----
    static bool SetGfxAlpha(RE::GFxMovieView* view, const char* path, double alpha) {
        RE::GFxValue obj;
        if (!view->GetVariable(&obj, path)) return false;
        if (!(obj.IsObject() || obj.IsDisplayObject())) return false;
        RE::GFxValue::DisplayInfo info;
        if (!obj.GetDisplayInfo(&info)) return false;
        info.SetAlpha(alpha);
        info.SetVisible(alpha > 0.0);
        obj.SetDisplayInfo(info);
        return true;
    }

    static void SetHudMenuPathAlpha(const char* path, double alpha) {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        auto view = ui->GetMovieView("HUD Menu");
        if (!view) return;
        SetGfxAlpha(view.get(), path, alpha);
    }

    // ---- STB widget menus (each is a separate registered Scaleform menu) ----
    static constexpr const char* kSTBMenuNames[] = {
        "equipWidget_STB",
        "gametimeWidget",
        "goldWidget",
        "lvlWidget",
        "playtimeWidget",
        "ResistWidget",
        "shoutWidget",
        "weightWidget",
        "STBActiveEffects",
    };

    static bool SetMenuRootAlpha(const char* menuName, double alpha) {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return false;
        auto view = ui->GetMovieView(menuName);
        if (!view) return false;

        RE::GFxValue root;
        if (!view->GetVariable(&root, "_root")) return false;
        if (!(root.IsObject() || root.IsDisplayObject())) return false;

        RE::GFxValue::DisplayInfo info;
        if (!root.GetDisplayInfo(&info)) return false;
        info.SetAlpha(alpha);
        info.SetVisible(alpha > 0.0);
        root.SetDisplayInfo(info);
        return true;
    }

    static void SetSTBAlpha(double alpha) {
        for (const char* name : kSTBMenuNames) {
            SetMenuRootAlpha(name, alpha);
        }
    }

    // ---- ArousedWidgetClaude messaging (same contract as iHUD--Claude) ----
    enum ArousedMsg : uint32_t {
        kHideAll    = 1,
        kRestoreAll = 2,
    };

    static void SendArousedMessage(uint32_t type) {
        auto* mi = SKSE::GetMessagingInterface();
        if (!mi) return;
        // Broadcast to all listeners (nullptr = all plugins)
        mi->Dispatch(type, nullptr, 0, nullptr);
    }

    // ---- Hide / Show everything ----
    // 0.12.2: the Scaleform writes run as an SKSE UI task. Freecam enter/exit is not on the UI
    // thread that runs the HUD movie's ActionScript, and Scaleform's ref counts are not atomic
    // (compass CTD SkyrimSE.exe+FF1FB3, a freed clip handle inside the compass's SetMarkers).
    // The decision, the Aroused Widget message and s_hidden stay synchronous.
    static void HideHUD() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return;
        if (!ui->GetMovieView("HUD Menu")) return;
        auto* tasks = SKSE::GetTaskInterface();
        if (!tasks) return;

        tasks->AddUITask([]() {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return;
            auto view = ui->GetMovieView("HUD Menu");
            if (!view) return;

            // Main HUD (compass, bars, crosshair, notifications, subtitles)
            SetGfxAlpha(view.get(), "_root.HUDMovieBaseInstance", 0.0);

            // SkyUI Widget Framework container (PSQ bar, etc.)
            SetGfxAlpha(view.get(), "_root.WidgetContainer", 0.0);

            // TrueHUD player bars (separate Scaleform menu)
            SetMenuRootAlpha("TrueHUD", 0.0);

            // STB widgets (separate menus)
            SetSTBAlpha(0.0);
        });

        // ArousedWidgetClaude (ImGui overlay, SKSE messaging)
        SendArousedMessage(kHideAll);

        s_hidden = true;
        SKSE::log::info("HUDHider: hidden (HUD + TrueHUD + STB + ArousedWidget)");
    }

    static void ShowHUD() {
        // 0.7.7 (reported by the Aroused Widget side): the old early returns on a missing UI /
        // "HUD Menu" view skipped the RestoreAll message and left s_hidden set, so the widgets
        // stayed hidden. Restore every piece that exists; the message and the flag always go out.
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddUITask([]() {
                bool hudMenu = false;
                if (auto* ui = RE::UI::GetSingleton()) {
                    if (auto view = ui->GetMovieView("HUD Menu")) {
                        SetGfxAlpha(view.get(), "_root.HUDMovieBaseInstance", 100.0);
                        SetGfxAlpha(view.get(), "_root.WidgetContainer", 100.0);
                        hudMenu = true;
                    }
                    SetMenuRootAlpha("TrueHUD", 100.0);
                    SetSTBAlpha(100.0);
                }
                SKSE::log::info("HUDHider: shown (all restored{})", hudMenu ? "" : "; HUD Menu view was not available");
            });
        }

        SendArousedMessage(kRestoreAll);

        s_hidden = false;
    }

    // ---- Public API ----

    void SetEnabled(bool enabled) { s_enabled = enabled; }
    bool IsEnabled() { return s_enabled; }

    void OnFreeCamEnter() {
        if (s_enabled && !s_hidden) {
            HideHUD();
        }
    }

    void OnFreeCamExit() {
        if (s_hidden) {
            ShowHUD();
        }
    }

    // 0.18.0: a save load rebuilds the HUD (shown again) and the Aroused Widget drops a HideAll sent before the load,
    // while the free camera can stay on through the load (user 10-28: entered at the main menu, everything showed all
    // session). Hidden again then; otherwise only our "hidden" note is dropped.
    void OnGameLoaded(bool a_freeCam) {
        if (!s_hidden) return;
        s_hidden = false;
        if (a_freeCam && s_enabled) {
            HideHUD();
            SKSE::log::info("HUDHider: hidden again after the load (the free camera is still on)");
        }
    }
}
