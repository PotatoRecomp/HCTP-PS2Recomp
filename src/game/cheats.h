#pragma once

#include <vector>

namespace hctp {

extern bool g_cheat_inf_finishers;
extern bool g_cheat_god_mode;
extern bool g_cheat_weak_opponents;
extern bool g_cheat_auto_reversal;
extern bool g_cheat_no_countout;
extern bool g_cheat_unlock_all;
extern bool g_cheat_max_money_exp;

struct CheatEntry {
    const char* key;
    const char* label;
    const char* section;
    bool* value;
};

const std::vector<CheatEntry>& AllCheats();
void LoadCheats(const void* toml_table);
void SaveCheats(void* toml_table);
void ResetCheats();

}  // namespace hctp
