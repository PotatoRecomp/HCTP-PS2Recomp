#include "game/mod_packs.h"
#include "game/model_replace.h"
#include "game/pach_override.h"
#include "app/app.h"
#include "core/log.h"
#include "elf/iso9660.h"
#include "gpu/texture_dumper.h"
#include "kernel/runtime.h"

#include <miniz.h>
#include <toml++/toml.hpp>

#include <algorithm>
#include <cctype>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hctp {

namespace fs = std::filesystem;

namespace {

struct LoadedPack {
    ModPackInfo info;
    fs::path zip_path;
    mz_zip_archive zip{};
    bool zip_open = false;

    LoadedPack() = default;
    ~LoadedPack() {
        if (zip_open) {
            mz_zip_reader_end(&zip);
            zip_open = false;
        }
    }
    LoadedPack(const LoadedPack&) = delete;
    LoadedPack& operator=(const LoadedPack&) = delete;
};

struct ZipTexEntry {
    size_t pack_idx = 0;
    mz_uint entry_idx = 0;
};

std::mutex g_mu;
std::vector<std::string> g_pack_order;
std::vector<std::string> g_disabled_packs;
std::vector<std::pair<std::string, std::string>> g_mod_targets;
std::vector<std::unique_ptr<LoadedPack>> g_packs;
std::unordered_map<uint64_t, ZipTexEntry> g_tex_index;
std::unordered_set<std::string> g_mounted_iso_paths;
bool g_lookup_registered = false;

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string NormalizeZipPath(std::string p) {
    for (char& c : p) {
        if (c == '\\') c = '/';
    }
    while (p.size() >= 2 && p[0] == '.' && p[1] == '/') p.erase(0, 2);
    while (!p.empty() && p.front() == '/') p.erase(p.begin());
    return p;
}

bool IsSupportedImageExt(const std::string& ext_lower) {
    return ext_lower == ".png" || ext_lower == ".jpg" || ext_lower == ".jpeg" ||
           ext_lower == ".tga" || ext_lower == ".bmp";
}

ModelPackKind ModelKindForExt(const std::string& ext_lower) {
    if (ext_lower == ".glb" || ext_lower == ".gltf" || ext_lower == ".vrm") return ModelPackKind::Glb;
    if (ext_lower == ".pach" || ext_lower == ".pac") return ModelPackKind::Pach;
    return ModelPackKind::None;
}

bool ParseHex64(const std::string& stem, uint64_t& out) {
    if (stem.size() < 16) return false;
    if (stem.size() > 16 && stem[16] != '_') return false;
    uint64_t v = 0;
    for (size_t i = 0; i < 16; ++i) {
        const char c = stem[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= static_cast<uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f') v |= static_cast<uint64_t>(10 + c - 'a');
        else if (c >= 'A' && c <= 'F') v |= static_cast<uint64_t>(10 + c - 'A');
        else return false;
    }
    out = v;
    return true;
}

std::string SanitizeFilename(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (std::isalnum(c) || c == '.' || c == '_' || c == '-' || c == ' ') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    while (!out.empty() && (out.front() == '.' || out.front() == ' ')) out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.empty()) out = "mod_pack.zip";
    if (ToLowerAscii(fs::path(out).extension().string()) != ".zip") out += ".zip";
    return out;
}

bool IsDisabledLocked(const std::string& id) {
    return std::find(g_disabled_packs.begin(), g_disabled_packs.end(), id) != g_disabled_packs.end();
}

std::string TargetOverrideLocked(const std::string& id) {
    for (const auto& [k, v] : g_mod_targets) {
        if (k == id) return v;
    }
    return {};
}

fs::path PacksDir() {
    const fs::path base = ps2::gpu::TextureStore::instance().base_dir();
    if (!base.empty()) return base / "textures" / "packs";
#if defined(__ANDROID__)
    return app::StorageDir() / "textures" / "packs";
#else
    return app::ExeDir() / "textures" / "packs";
#endif
}

bool InspectZipPackLocked(mz_zip_archive& zip, const fs::path& zip_path, const std::string& game_id,
                          ModPackInfo& info, std::unordered_map<uint64_t, mz_uint>& tex_entries,
                          std::vector<std::pair<std::string, mz_uint>>& mod_entries) {
    info = ModPackInfo{};
    info.id = zip_path.filename().string();
    info.name = zip_path.stem().string();
    {
        std::error_code ec;
        const auto sz = fs::file_size(zip_path, ec);
        const auto mt = fs::last_write_time(zip_path, ec);
        info.file_stamp = static_cast<uint64_t>(sz) ^
                          (static_cast<uint64_t>(mt.time_since_epoch().count()) * 11400714819323198485ull);
    }
    tex_entries.clear();
    mod_entries.clear();

    const mz_uint num_files = mz_zip_reader_get_num_files(&zip);
    if (num_files == 0) return false;

    std::unordered_map<std::string, mz_uint> path_to_idx;
    path_to_idx.reserve(num_files);

    mz_uint pack_toml_idx = UINT32_MAX;
    std::string pack_toml_dir;
    int pack_toml_depth = 999;

    for (mz_uint i = 0; i < num_files; ++i) {
        if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
        char name_buf[512]{};
        if (mz_zip_reader_get_filename(&zip, i, name_buf, sizeof(name_buf)) == 0) continue;
        const std::string norm = NormalizeZipPath(name_buf);
        if (norm.empty()) continue;
        const std::string low = ToLowerAscii(norm);
        if (low.rfind("__macosx/", 0) == 0) continue;
        path_to_idx.emplace(low, i);

        if (low.rfind("mods/", 0) == 0) {
            mod_entries.emplace_back(norm.substr(5), i);
        } else if (const size_t pos = low.find("/mods/"); pos != std::string::npos) {
            mod_entries.emplace_back(norm.substr(pos + 6), i);
        }

        const size_t slash = low.rfind('/');
        const std::string base = (slash == std::string::npos) ? low : low.substr(slash + 1);
        if (base == "pack.toml") {
            const int depth = static_cast<int>(std::count(low.begin(), low.end(), '/'));
            if (depth <= 1 && depth < pack_toml_depth) {
                pack_toml_depth = depth;
                pack_toml_idx = i;
                pack_toml_dir = (slash == std::string::npos) ? std::string() : low.substr(0, slash + 1);
            }
        }
    }

    if (pack_toml_idx != UINT32_MAX) {
        size_t sz = 0;
        void* raw = mz_zip_reader_extract_to_heap(&zip, pack_toml_idx, &sz, 0);
        if (raw && sz > 0 && sz < 2u * 1024u * 1024u) {
            try {
                std::string_view sv(static_cast<const char*>(raw), sz);
                toml::table tbl = toml::parse(sv);
                if (auto v = tbl["name"].value<std::string>(); v && !v->empty()) info.name = *v;
                if (auto v = tbl["author"].value<std::string>()) info.author = *v;
                if (auto v = tbl["version"].value<std::string>()) info.version = *v;
                if (auto v = tbl["game"].value<std::string>()) info.game = *v;
                if (auto v = tbl["description"].value<std::string>()) info.description = *v;

                if (auto* mdl = tbl["model"].as_table()) {
                    auto file_val = (*mdl)["file"].value<std::string>();
                    if (!file_val || file_val->empty()) file_val = (*mdl)["entry"].value<std::string>();
                    if (file_val && !file_val->empty()) {
                        const std::string norm_rel = ToLowerAscii(NormalizeZipPath(*file_val));
                        auto it = path_to_idx.find(pack_toml_dir + norm_rel);
                        if (it == path_to_idx.end()) it = path_to_idx.find(norm_rel);
                        if (it != path_to_idx.end()) {
                            const ModelPackKind k = ModelKindForExt(ToLowerAscii(fs::path(it->first).extension().string()));
                            if (k != ModelPackKind::None) {
                                info.model_kind = k;
                                info.model_entry = it->first;
                            }
                        }
                    }
                    if (auto v = (*mdl)["default_target"].value<std::string>(); v && !v->empty()) {
                        info.model_default_target = ToLowerAscii(*v);
                    } else if (auto v2 = (*mdl)["target"].value<std::string>(); v2 && !v2->empty()) {
                        info.model_default_target = ToLowerAscii(*v2);
                    }
                    if (auto v = (*mdl)["mode"].value<std::string>()) info.model_mode = ToLowerAscii(*v);
                    if (auto v = (*mdl)["attach_bone"].value<std::string>()) info.model_attach_bone = ToLowerAscii(*v);
                    if (auto v = (*mdl)["scale"].value<double>(); v && *v > 0.01 && *v < 100.0) {
                        info.model_scale = static_cast<float>(*v);
                    }
                    if (auto* off = (*mdl)["offset"].as_array(); off && off->size() >= 3) {
                        for (size_t k = 0; k < 3; ++k) {
                            if (auto fv = (*off)[k].value<double>()) info.model_offset[k] = static_cast<float>(*fv);
                        }
                    }
                }

                if (auto* map_tbl = tbl["map"].as_table()) {
                    for (const auto& [k, val] : *map_tbl) {
                        uint64_t h = 0;
                        if (!ParseHex64(std::string(k.str()), h)) continue;
                        auto rel = val.value<std::string>();
                        if (!rel || rel->empty()) continue;
                        const std::string norm_rel = ToLowerAscii(NormalizeZipPath(*rel));
                        auto it = path_to_idx.find(pack_toml_dir + norm_rel);
                        if (it == path_to_idx.end()) it = path_to_idx.find(norm_rel);
                        if (it != path_to_idx.end()) {
                            tex_entries[h] = it->second;
                        }
                    }
                }
            } catch (...) {
                LOGW("mods: failed to parse pack.toml in %s", info.id.c_str());
            }
        }
        if (raw) mz_free(raw);
    }

    for (const auto& [low_path, idx] : path_to_idx) {
        if (low_path.rfind("mods/", 0) == 0 || low_path.find("/mods/") != std::string::npos) continue;
        const fs::path p(low_path);
        const std::string ext = p.extension().string();
        if (info.model_kind == ModelPackKind::None) {
            const ModelPackKind mk = ModelKindForExt(ext);
            if (mk != ModelPackKind::None) {
                info.model_kind = mk;
                info.model_entry = low_path;
            }
        }
        if (!IsSupportedImageExt(ext)) continue;
        uint64_t h = 0;
        if (ParseHex64(p.stem().string(), h)) {
            tex_entries.try_emplace(h, idx);
        }
    }

    if (!info.game.empty() && !game_id.empty() && ToLowerAscii(info.game) != ToLowerAscii(game_id)) {
        info.game_mismatch = true;
    }
    info.texture_count = static_cast<uint32_t>(tex_entries.size());
    info.mod_file_count = static_cast<uint32_t>(mod_entries.size());
    if (info.model_kind != ModelPackKind::None) {
        const std::string ov = TargetOverrideLocked(info.id);
        info.model_target = !ov.empty() ? ov : info.model_default_target;
    }
    return info.texture_count > 0 || info.mod_file_count > 0 || info.model_kind != ModelPackKind::None ||
           pack_toml_idx != UINT32_MAX;
}

bool LookupPackTexture(uint64_t hash, uint32_t& width, uint32_t& height, std::vector<uint32_t>& rgba) {
    std::vector<uint8_t> raw_bytes;
    {
        std::lock_guard lk(g_mu);
        auto it = g_tex_index.find(hash);
        if (it == g_tex_index.end()) return false;
        const ZipTexEntry& ze = it->second;
        if (ze.pack_idx >= g_packs.size() || !g_packs[ze.pack_idx]->zip_open) return false;
        size_t sz = 0;
        void* raw = mz_zip_reader_extract_to_heap(&g_packs[ze.pack_idx]->zip, ze.entry_idx, &sz, 0);
        if (!raw || sz == 0) {
            if (raw) mz_free(raw);
            return false;
        }
        raw_bytes.assign(static_cast<const uint8_t*>(raw), static_cast<const uint8_t*>(raw) + sz);
        mz_free(raw);
    }
    return ps2::gpu::TextureStore::decode_image_memory(raw_bytes.data(), raw_bytes.size(), width, height, rgba);
}

}  // namespace

void LoadModSettings(const void* toml_table) {
    if (!toml_table) return;
    const auto& t = *static_cast<const toml::table*>(toml_table);
    std::lock_guard lk(g_mu);
    g_pack_order.clear();
    if (auto* arr = t["texture_pack_order"].as_array()) {
        for (const auto& elem : *arr) {
            if (auto v = elem.value<std::string>(); v && !v->empty()) g_pack_order.push_back(*v);
        }
    }
    g_disabled_packs.clear();
    if (auto* arr = t["disabled_texture_packs"].as_array()) {
        for (const auto& elem : *arr) {
            if (auto v = elem.value<std::string>(); v && !v->empty()) g_disabled_packs.push_back(*v);
        }
    }
    g_mod_targets.clear();
    if (auto* mt = t["mod_targets"].as_table()) {
        for (const auto& [k, val] : *mt) {
            if (auto v = val.value<std::string>(); v && !v->empty()) {
                g_mod_targets.emplace_back(std::string(k.str()), *v);
            }
        }
    }
}

void SaveModSettings(void* toml_table) {
    if (!toml_table) return;
    auto& t = *static_cast<toml::table*>(toml_table);
    std::lock_guard lk(g_mu);
    if (!g_pack_order.empty()) {
        toml::array arr;
        for (const auto& id : g_pack_order) arr.push_back(id);
        t.insert_or_assign("texture_pack_order", std::move(arr));
    }
    if (!g_disabled_packs.empty()) {
        toml::array arr;
        for (const auto& id : g_disabled_packs) arr.push_back(id);
        t.insert_or_assign("disabled_texture_packs", std::move(arr));
    }
    if (!g_mod_targets.empty()) {
        toml::table mt;
        for (const auto& [k, v] : g_mod_targets) {
            if (!k.empty() && !v.empty()) mt.insert_or_assign(k, v);
        }
        if (!mt.empty()) t.insert_or_assign("mod_targets", std::move(mt));
    }
}

void RescanModPacks() {
    const fs::path packs_dir = PacksDir();
    const std::string game_id = ps2::gpu::TextureStore::instance().game_id();

    std::vector<std::pair<std::string, std::shared_ptr<const std::vector<uint8_t>>>> iso_overrides;
    std::unordered_set<std::string> prev_mounted;
    bool need_register = false;

    {
        std::lock_guard lk(g_mu);
        g_packs.clear();
        g_tex_index.clear();
        prev_mounted = std::move(g_mounted_iso_paths);
        g_mounted_iso_paths.clear();
        if (!g_lookup_registered) {
            g_lookup_registered = true;
            need_register = true;
        }

        std::error_code ec;
        std::vector<fs::path> zip_files;
        if (fs::exists(packs_dir, ec) && fs::is_directory(packs_dir, ec)) {
            for (const auto& e : fs::directory_iterator(packs_dir, ec)) {
                if (!e.is_regular_file(ec)) continue;
                if (ToLowerAscii(e.path().extension().string()) == ".zip") {
                    zip_files.push_back(e.path());
                }
            }
        }
        auto rank = [&](const fs::path& p) -> size_t {
            const std::string id = p.filename().string();
            for (size_t i = 0; i < g_pack_order.size(); ++i) {
                if (g_pack_order[i] == id) return i;
            }
            return g_pack_order.size();
        };
        std::sort(zip_files.begin(), zip_files.end(), [&](const fs::path& a, const fs::path& b) {
            const size_t ra = rank(a);
            const size_t rb = rank(b);
            if (ra != rb) return ra < rb;
            return a.filename().string() < b.filename().string();
        });

        std::unordered_set<std::string> claimed_iso;
        for (const fs::path& zp : zip_files) {
            auto lp = std::make_unique<LoadedPack>();
            lp->zip_path = zp;
            if (!mz_zip_reader_init_file(&lp->zip, zp.string().c_str(), 0)) continue;
            lp->zip_open = true;

            std::unordered_map<uint64_t, mz_uint> tex_entries;
            std::vector<std::pair<std::string, mz_uint>> mod_entries;
            if (!InspectZipPackLocked(lp->zip, zp, game_id, lp->info, tex_entries, mod_entries)) continue;
            lp->info.enabled = !IsDisabledLocked(lp->info.id);

            const size_t pack_idx = g_packs.size();
            if (lp->info.enabled && !lp->info.game_mismatch) {
                for (const auto& [h, eidx] : tex_entries) {
                    g_tex_index.try_emplace(h, ZipTexEntry{pack_idx, eidx});
                }
                for (const auto& [rel, eidx] : mod_entries) {
                    const std::string norm = ps2::host::Iso9660Reader::normalize_path(rel);
                    if (norm.empty() || !claimed_iso.insert(norm).second) continue;
                    size_t sz = 0;
                    void* raw = mz_zip_reader_extract_to_heap(&lp->zip, eidx, &sz, 0);
                    if (raw && sz > 0 && sz <= 0xFFFFFFFFull) {
                        auto buf = std::make_shared<std::vector<uint8_t>>(
                            static_cast<const uint8_t*>(raw), static_cast<const uint8_t*>(raw) + sz);
                        iso_overrides.emplace_back(norm, std::move(buf));
                        g_mounted_iso_paths.insert(norm);
                    }
                    if (raw) mz_free(raw);
                }
            }
            g_packs.push_back(std::move(lp));
        }
    }

    if (ps2::Runtime* rt = app::ActiveRuntime(); rt && rt->iso) {
        for (const std::string& old_path : prev_mounted) {
            rt->iso->unpatch_file(old_path);
        }
        for (const auto& [norm, buf] : iso_overrides) {
            const uint32_t fsize = static_cast<uint32_t>(buf->size());
            std::vector<ps2::host::Iso9660Reader::PatchedSegment> segs;
            segs.push_back(ps2::host::Iso9660Reader::PatchedSegment{0, fsize, 0, buf});
            rt->iso->mount_patched_file(norm, fsize, std::move(segs));
        }
    }

    if (need_register) {
        ps2::gpu::TextureStore::instance().set_extra_lookup(LookupPackTexture);
    } else {
        ps2::gpu::TextureStore::instance().clear_cache();
    }

    OnModPacksChanged();
}

std::vector<ModPackInfo> ListModPacks() {
    std::lock_guard lk(g_mu);
    std::vector<ModPackInfo> out;
    out.reserve(g_packs.size());
    for (const auto& p : g_packs) out.push_back(p->info);
    return out;
}

bool SetModPackEnabled(const std::string& pack_id, bool enabled) {
    {
        std::lock_guard lk(g_mu);
        auto it = std::find(g_disabled_packs.begin(), g_disabled_packs.end(), pack_id);
        if (enabled) {
            if (it != g_disabled_packs.end()) g_disabled_packs.erase(it);
        } else {
            if (it == g_disabled_packs.end()) g_disabled_packs.push_back(pack_id);
        }
    }
    app::Save();
    RescanModPacks();
    return true;
}

bool SetModPackTarget(const std::string& pack_id, const std::string& target_id) {
    {
        std::lock_guard lk(g_mu);
        const std::string norm = ToLowerAscii(target_id);
        auto it = std::find_if(g_mod_targets.begin(), g_mod_targets.end(),
                               [&](const auto& kv) { return kv.first == pack_id; });
        if (norm.empty()) {
            if (it != g_mod_targets.end()) g_mod_targets.erase(it);
        } else if (it != g_mod_targets.end()) {
            it->second = norm;
        } else {
            g_mod_targets.emplace_back(pack_id, norm);
        }
    }
    app::Save();
    RescanModPacks();
    return true;
}

bool MoveModPack(const std::string& pack_id, int delta) {
    if (delta == 0) return false;
    {
        std::lock_guard lk(g_mu);
        std::vector<std::string> ids;
        ids.reserve(g_packs.size());
        for (const auto& p : g_packs) ids.push_back(p->info.id);
        auto it = std::find(ids.begin(), ids.end(), pack_id);
        if (it == ids.end()) return false;
        const ptrdiff_t cur = std::distance(ids.begin(), it);
        const ptrdiff_t dst = cur + (delta < 0 ? -1 : 1);
        if (dst < 0 || dst >= static_cast<ptrdiff_t>(ids.size())) return false;
        std::swap(ids[static_cast<size_t>(cur)], ids[static_cast<size_t>(dst)]);
        g_pack_order = std::move(ids);
    }
    app::Save();
    RescanModPacks();
    return true;
}

bool InstallModPackFromFile(const fs::path& src_zip, std::string& out_msg) {
    const fs::path packs_dir = PacksDir();
    const std::string game_id = ps2::gpu::TextureStore::instance().game_id();

    mz_zip_archive probe{};
    if (!mz_zip_reader_init_file(&probe, src_zip.string().c_str(), 0)) {
        out_msg = "Invalid ZIP archive";
        return false;
    }
    ModPackInfo info{};
    std::unordered_map<uint64_t, mz_uint> tex_entries;
    std::vector<std::pair<std::string, mz_uint>> mod_entries;
    bool valid = false;
    {
        std::lock_guard lk(g_mu);
        valid = InspectZipPackLocked(probe, src_zip, game_id, info, tex_entries, mod_entries);
    }
    mz_zip_reader_end(&probe);

    if (!valid || (tex_entries.empty() && mod_entries.empty() && info.model_kind == ModelPackKind::None)) {
        out_msg = "No valid textures, models, or mods found in ZIP";
        return false;
    }
    if (info.game_mismatch) {
        out_msg = "Pack is for " + info.game + " (expected " + game_id + ")";
        return false;
    }

    std::error_code ec;
    fs::create_directories(packs_dir, ec);
    const std::string dest_name = SanitizeFilename(src_zip.filename().string());
    const fs::path dst = packs_dir / dest_name;

    {
        std::lock_guard lk(g_mu);
        for (auto& p : g_packs) {
            if (p->info.id == dest_name && p->zip_open) {
                mz_zip_reader_end(&p->zip);
                p->zip_open = false;
            }
        }
    }

    if (!fs::equivalent(src_zip, dst, ec)) {
        ec.clear();
        fs::copy_file(src_zip, dst, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            out_msg = "Failed to copy pack: " + ec.message();
            return false;
        }
    }

    {
        std::lock_guard lk(g_mu);
        g_disabled_packs.erase(std::remove(g_disabled_packs.begin(), g_disabled_packs.end(), dest_name),
                               g_disabled_packs.end());
        if (std::find(g_pack_order.begin(), g_pack_order.end(), dest_name) == g_pack_order.end()) {
            g_pack_order.insert(g_pack_order.begin(), dest_name);
        }
    }
    app::Save();
    RescanModPacks();

    out_msg = info.name;
    if (info.model_kind == ModelPackKind::Glb) {
        out_msg += " (3D GLB model)";
    } else if (info.model_kind == ModelPackKind::Pach) {
        out_msg += " (3D PACH model)";
    } else if (info.texture_count > 0 && info.mod_file_count > 0) {
        out_msg += " (" + std::to_string(info.texture_count) + " tex, " +
                   std::to_string(info.mod_file_count) + " mod files)";
    } else if (info.texture_count > 0) {
        out_msg += " (" + std::to_string(info.texture_count) + " textures)";
    } else {
        out_msg += " (" + std::to_string(info.mod_file_count) + " mod files)";
    }
    return true;
}

bool DeleteModPack(const std::string& pack_id) {
    fs::path target;
    {
        std::lock_guard lk(g_mu);
        for (auto& p : g_packs) {
            if (p->info.id == pack_id) {
                target = p->zip_path;
                if (p->zip_open) {
                    mz_zip_reader_end(&p->zip);
                    p->zip_open = false;
                }
                break;
            }
        }
    }
    if (target.empty()) return false;
    std::error_code ec;
    fs::remove(target, ec);
    {
        std::lock_guard lk(g_mu);
        g_disabled_packs.erase(std::remove(g_disabled_packs.begin(), g_disabled_packs.end(), pack_id),
                               g_disabled_packs.end());
        g_pack_order.erase(std::remove(g_pack_order.begin(), g_pack_order.end(), pack_id),
                           g_pack_order.end());
    }
    app::Save();
    RescanModPacks();
    return !ec;
}

bool ExtractModPackEntry(const std::string& pack_id, const std::string& entry_path, std::vector<uint8_t>& out) {
    out.clear();
    fs::path zip_path;
    {
        std::lock_guard lk(g_mu);
        for (const auto& p : g_packs) {
            if (p->info.id == pack_id) {
                zip_path = p->zip_path;
                break;
            }
        }
    }
    if (zip_path.empty()) return false;
    mz_zip_archive z{};
    if (!mz_zip_reader_init_file(&z, zip_path.string().c_str(), 0)) return false;
    const std::string want = ToLowerAscii(NormalizeZipPath(entry_path));
    const mz_uint n = mz_zip_reader_get_num_files(&z);
    bool ok = false;
    for (mz_uint i = 0; i < n; ++i) {
        if (mz_zip_reader_is_file_a_directory(&z, i)) continue;
        char name_buf[512]{};
        if (mz_zip_reader_get_filename(&z, i, name_buf, sizeof(name_buf)) == 0) continue;
        if (ToLowerAscii(NormalizeZipPath(name_buf)) == want) {
            size_t sz = 0;
            void* raw = mz_zip_reader_extract_to_heap(&z, i, &sz, 0);
            if (raw && sz > 0) {
                out.assign(static_cast<const uint8_t*>(raw), static_cast<const uint8_t*>(raw) + sz);
                ok = true;
            }
            if (raw) mz_free(raw);
            break;
        }
    }
    mz_zip_reader_end(&z);
    return ok;
}

}  // namespace hctp
