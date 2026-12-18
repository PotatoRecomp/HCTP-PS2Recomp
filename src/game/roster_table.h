#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hctp {

struct RosterEntry {
    uint8_t base_id;
    const char* id;
    const char* name;
};

struct ModTargetSlot {
    const char* id;
    const char* label;
};

const std::vector<ModTargetSlot>& ModTargetSlots();
int FindWrestlerBaseById(const std::string& target_id);
const char* FindWrestlerNameByBase(uint8_t base_id);

}  // namespace hctp
