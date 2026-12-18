#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hctp {

enum class ModelPackKind : uint8_t {
    None = 0,
    Pach = 1,
    Glb = 2,
};

struct ModPackInfo {
    std::string id;
    std::string name;
    std::string author;
    std::string version;
    std::string game;
    std::string description;
    uint32_t texture_count = 0;
    uint32_t mod_file_count = 0;
    uint64_t file_stamp = 0;
    ModelPackKind model_kind = ModelPackKind::None;
    std::string model_entry;
    std::string model_default_target;
    std::string model_target;
    std::string model_mode;
    std::string model_attach_bone;
    float model_scale = 1.0f;
    float model_offset[3]{0.0f, 0.0f, 0.0f};
    bool enabled = true;
    bool game_mismatch = false;
};

void LoadModSettings(const void* toml_table);
void SaveModSettings(void* toml_table);

void RescanModPacks();
std::vector<ModPackInfo> ListModPacks();
bool SetModPackEnabled(const std::string& pack_id, bool enabled);
bool SetModPackTarget(const std::string& pack_id, const std::string& target_id);
bool MoveModPack(const std::string& pack_id, int delta);
bool InstallModPackFromFile(const std::filesystem::path& src_zip, std::string& out_msg);
bool DeleteModPack(const std::string& pack_id);
bool ExtractModPackEntry(const std::string& pack_id, const std::string& entry_path, std::vector<uint8_t>& out);

}  // namespace hctp
