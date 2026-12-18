#include "game/pach_override.h"
#include "game/mod_packs.h"
#include "game/roster_table.h"
#include "app/app.h"
#include "core/log.h"
#include "elf/iso9660.h"
#include "kernel/runtime.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

namespace hctp {

namespace {

uint32_t Align2048(uint32_t v) {
    return (v + 2047u) & ~2047u;
}

uint16_t Rd16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t Rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void Wr16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void Wr32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void PatchArchive(ps2::host::Iso9660Reader& iso,
                  const char* pac_path,
                  const std::unordered_map<uint8_t, std::shared_ptr<const std::vector<uint8_t>>>& overrides) {
    auto orig_opt = iso.find_original_file(pac_path);
    if (!orig_opt) return;
    const ps2::host::IsoFileEntry orig = *orig_opt;
    if (orig.size < 0x4000u) return;

    std::vector<uint8_t> hdr(0x4000u);
    if (iso.read_file_bytes(orig, 0, hdr.data(), hdr.size()) < 0x1000u) return;
    if (std::memcmp(hdr.data(), "DPAC", 4) != 0) return;

    const uint32_t dir_sz = Rd32(hdr.data() + 4);
    const uint32_t data_sz = Rd32(hdr.data() + 8);
    if (dir_sz < 12u || 0x800u + dir_sz > hdr.size() || data_sz >= orig.size) return;

    const uint32_t data_base = orig.size - data_sz;
    if (data_base > hdr.size()) return;

    const uint8_t* emd = hdr.data() + 0x800u;
    const uint32_t cnt = Rd32(emd + 4) & 0x7FFFu;
    if (8u + cnt * 4u > dir_sz) return;

    bool any_match = false;
    for (uint32_t i = 0; i < cnt; ++i) {
        const uint16_t slot_id = Rd16(emd + 8u + i * 4u);
        const uint8_t base_id = static_cast<uint8_t>(slot_id >> 8);
        // Replace primary ring attire slots (low nibble 0) while preserving entrance prop slots (0xXX02).
        if ((slot_id & 0x0Fu) == 0u && overrides.count(base_id)) {
            any_match = true;
            break;
        }
    }

    if (!any_match) {
        iso.unpatch_file(pac_path);
        return;
    }

    auto new_hdr = std::make_shared<std::vector<uint8_t>>(hdr.begin(), hdr.begin() + static_cast<ptrdiff_t>(data_base));
    std::vector<ps2::host::Iso9660Reader::PatchedSegment> segs;
    segs.reserve(cnt + 2u);
    segs.push_back(ps2::host::Iso9660Reader::PatchedSegment{0, data_base, 0, new_hdr});

    uint32_t orig_cur = data_base;
    uint32_t new_cur = data_base;
    const uint64_t iso_file_base = static_cast<uint64_t>(orig.lsn) * 2048ull;

    for (uint32_t i = 0; i < cnt; ++i) {
        const uint16_t slot_id = Rd16(emd + 8u + i * 4u);
        const uint32_t orig_sz = static_cast<uint32_t>(Rd16(emd + 10u + i * 4u)) * 256u;
        const uint32_t orig_aligned = Align2048(orig_sz);
        const uint8_t base_id = static_cast<uint8_t>(slot_id >> 8);

        auto ov_it = ((slot_id & 0x0Fu) == 0u) ? overrides.find(base_id) : overrides.end();
        if (ov_it != overrides.end() && ov_it->second && !ov_it->second->empty()) {
            const uint32_t mod_sz = static_cast<uint32_t>(ov_it->second->size());
            const uint32_t sz_units = std::min<uint32_t>(0xFFFFu, (mod_sz + 255u) / 256u);
            const uint32_t mod_aligned = Align2048(sz_units * 256u);
            Wr16(new_hdr->data() + 0x800u + 8u + i * 4u + 2u, static_cast<uint16_t>(sz_units));
            segs.push_back(ps2::host::Iso9660Reader::PatchedSegment{new_cur, mod_aligned, 0, ov_it->second});
            new_cur += mod_aligned;
        } else {
            segs.push_back(ps2::host::Iso9660Reader::PatchedSegment{new_cur, orig_aligned, iso_file_base + orig_cur, nullptr});
            new_cur += orig_aligned;
        }
        orig_cur += orig_aligned;
    }

    Wr32(new_hdr->data() + 8u, new_cur - data_base);
    if (iso.mount_patched_file(pac_path, new_cur, std::move(segs))) {
        LOGR("mods: virtualized %s (%u bytes, %zu PACH override(s))", pac_path, new_cur, overrides.size());
    }
}

}  // namespace

void RefreshPachOverrides() {
    ps2::Runtime* rt = app::ActiveRuntime();
    if (!rt || !rt->iso) return;

    const auto packs = ListModPacks();
    std::unordered_map<uint8_t, std::shared_ptr<const std::vector<uint8_t>>> pach_by_base;

    for (const auto& p : packs) {
        if (!p.enabled || p.game_mismatch || p.model_kind != ModelPackKind::Pach) continue;
        if (p.model_entry.empty() || p.model_target.empty()) continue;
        const int base = FindWrestlerBaseById(p.model_target);
        if (base < 0 || base > 0xFF) continue;
        if (pach_by_base.count(static_cast<uint8_t>(base))) continue;

        auto buf = std::make_shared<std::vector<uint8_t>>();
        if (ExtractModPackEntry(p.id, p.model_entry, *buf) && buf->size() >= 64u) {
            pach_by_base.emplace(static_cast<uint8_t>(base), std::move(buf));
        }
    }

    PatchArchive(*rt->iso, "PAC/CH.PAC", pach_by_base);
    PatchArchive(*rt->iso, "PAC/CH2.PAC", pach_by_base);
}

}  // namespace hctp
