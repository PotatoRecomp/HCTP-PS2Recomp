#pragma once

namespace hctp {

void LoadGameOptions(const void* toml_table);
void SaveGameOptions(void* toml_table);
void ResetGameOptions();
void DrawHctpMenuRows();

}  // namespace hctp
