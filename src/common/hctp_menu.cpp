#include "common/hctp_menu.h"

#include "game/camera.h"
#include "game/crowd.h"
#include "game/flash.h"

#include <toml++/toml.hpp>

#include <algorithm>
#include <cmath>

#if !defined(__ANDROID__)
#include "app/menu.h"
#include "game/cheats.h"
#include "game/mod_packs.h"
#include "game/roster_table.h"

#include <string>
#endif

namespace hctp {

void LoadGameOptions(const void* toml_table) {
    if (!toml_table) return;
    const auto& t = *static_cast<const toml::table*>(toml_table);
    const double fov = t["camera_fov"].value_or(static_cast<double>(g_cam_fov));
    g_cam_fov = std::clamp(static_cast<float>(fov), 0.75f, 1.40f);
    g_show_crowd = t["crowd"].value_or(true);
    g_camera_flash = t["camera_flash"].value_or(true);
}

void SaveGameOptions(void* toml_table) {
    if (!toml_table) return;
    auto& t = *static_cast<toml::table*>(toml_table);
    t.insert_or_assign("camera_fov", static_cast<double>(g_cam_fov));
    t.insert_or_assign("crowd", g_show_crowd);
    t.insert_or_assign("camera_flash", g_camera_flash);
}

void ResetGameOptions() {
    g_cam_fov = 1.0f;
    g_show_crowd = true;
    g_camera_flash = true;
}

#if !defined(__ANDROID__)

void DrawHctpMenuRows() {
    using namespace app::menu;

    Section("CAMERA");
    {
        int pct = std::clamp(static_cast<int>(std::lround(g_cam_fov * 100.0f)), 75, 140);
        pct = 75 + static_cast<int>(std::lround(static_cast<float>(pct - 75) / 5.0f)) * 5;
        std::string fov_text = std::to_string(pct) + "%";
        if (int step = OptionRow("Camera FOV", fov_text.c_str())) {
            pct = std::clamp(pct + step * 5, 75, 140);
            g_cam_fov = static_cast<float>(pct) / 100.0f;
            SaveNow();
        }
    }

    Section("GAME");
    if (OptionRow("Crowd", OnOff(g_show_crowd))) {
        g_show_crowd = !g_show_crowd;
        SaveNow();
    }
    if (OptionRow("Camera Flash", OnOff(g_camera_flash))) {
        g_camera_flash = !g_camera_flash;
        SaveNow();
    }

    const auto packs = ListModPacks();
    if (!packs.empty()) {
        Section("MOD PACKS");
        const auto& slots = ModTargetSlots();
        for (const auto& p : packs) {
            std::string label = p.name;
            if (!p.version.empty()) label += " v" + p.version;
            label += " (";
            bool need_sep = false;
            if (p.model_kind == ModelPackKind::Pach) {
                label += "3D PACH";
                need_sep = true;
            } else if (p.model_kind == ModelPackKind::Glb) {
                label += "3D GLB";
                need_sep = true;
            }
            if (p.texture_count > 0 || (p.mod_file_count == 0 && p.model_kind == ModelPackKind::None)) {
                if (need_sep) label += ", ";
                label += std::to_string(p.texture_count) + " tex";
                need_sep = true;
            }
            if (p.mod_file_count > 0) {
                if (need_sep) label += ", ";
                label += std::to_string(p.mod_file_count) + (p.mod_file_count == 1 ? " mod" : " mods");
            }
            label += ")";
            const char* val = p.game_mismatch ? "WRONG GAME" : OnOff(p.enabled);
            if (OptionRow(label.c_str(), val, p.game_mismatch)) {
                SetModPackEnabled(p.id, !p.enabled);
            }
            if (!p.game_mismatch && p.model_kind != ModelPackKind::None && !slots.empty()) {
                int cur = -1;
                for (size_t si = 0; si < slots.size(); ++si) {
                    if (slots[si].id && p.model_target == slots[si].id) {
                        cur = static_cast<int>(si);
                        break;
                    }
                }
                const char* cur_label = (cur >= 0 && slots[cur].label) ? slots[cur].label : "NONE";
                if (int step = OptionRow("  REPLACE TARGET", cur_label)) {
                    const int total = static_cast<int>(slots.size()) + 1;
                    const int next = ((cur + 1) + step + total) % total - 1;
                    const std::string next_id =
                        (next >= 0 && slots[next].id) ? std::string(slots[next].id) : std::string();
                    SetModPackTarget(p.id, next_id);
                }
            }
        }
    }

    const auto& cheats = AllCheats();
    if (!cheats.empty()) {
        std::string last_sec;
        for (const CheatEntry& ch : cheats) {
            if (!ch.label || !ch.value) continue;
            const char* sec = (ch.section && ch.section[0]) ? ch.section : "CHEATS";
            if (last_sec != sec) {
                Section(sec);
                last_sec = sec;
            }
            if (OptionRow(ch.label, OnOff(*ch.value))) {
                *ch.value = !*ch.value;
                SaveNow();
            }
        }
    }
}

#else

void DrawHctpMenuRows() {}

#endif

}  // namespace hctp
