#include "common/hctp_menu.h"

#if !defined(__ANDROID__)

#include "app/menu.h"
#include "game/cheats.h"
#include "game/mod_packs.h"
#include "game/roster_table.h"

#include <string>

namespace hctp {

void DrawHctpMenuRows() {
    using namespace app::menu;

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

}  // namespace hctp

#else

namespace hctp {
void DrawHctpMenuRows() {}
}  // namespace hctp

#endif
