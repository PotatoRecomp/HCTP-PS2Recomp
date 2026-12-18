#include "game/cheats.h"
#include "game/rdram.h"
#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"

#include <toml++/toml.hpp>

#include <cstdint>

namespace hctp {

bool g_cheat_inf_finishers = false;
bool g_cheat_god_mode = false;
bool g_cheat_weak_opponents = false;
bool g_cheat_auto_reversal = false;
bool g_cheat_no_countout = false;
bool g_cheat_unlock_all = false;
bool g_cheat_max_money_exp = false;

const std::vector<CheatEntry>& AllCheats() {
    static const std::vector<CheatEntry> kCheats = {
        {"cheat_inf_finishers",  "Infinite Finishers (P1)",  "MATCH",           &g_cheat_inf_finishers},
        {"cheat_god_mode",       "God Mode (P1)",            "MATCH",           &g_cheat_god_mode},
        {"cheat_weak_opponents", "Weak Opponents",           "MATCH",           &g_cheat_weak_opponents},
        {"cheat_auto_reversal",  "Auto Reversal (P1)",       "MATCH",           &g_cheat_auto_reversal},
        {"cheat_no_countout",    "No Count-Out",             "MATCH",           &g_cheat_no_countout},
        {"cheat_unlock_all",     "Unlock Everything",        "UNLOCK & SEASON", &g_cheat_unlock_all},
        {"cheat_max_money_exp",  "Max Season Money & EXP",   "UNLOCK & SEASON", &g_cheat_max_money_exp},
    };
    return kCheats;
}

void LoadCheats(const void* toml_table) {
    if (!toml_table) return;
    const auto& t = *static_cast<const toml::table*>(toml_table);
    for (const CheatEntry& ch : AllCheats()) {
        if (ch.key && ch.value) *ch.value = t[ch.key].value_or(false);
    }
}

void SaveCheats(void* toml_table) {
    if (!toml_table) return;
    auto& t = *static_cast<toml::table*>(toml_table);
    for (const CheatEntry& ch : AllCheats()) {
        if (ch.key && ch.value) t.insert_or_assign(ch.key, *ch.value);
    }
}

void ResetCheats() {
    for (const CheatEntry& ch : AllCheats()) {
        if (ch.value) *ch.value = false;
    }
}

}  // namespace hctp

namespace {

constexpr uint32_t kCharTableAddr = 0x00526EA0u;
constexpr uint32_t kComiTag = 0x434F4D49u;
constexpr uint32_t kSaveMoneyAddr = 0x004C007Cu;
constexpr uint32_t kMaxSeasonMoney = 9999999u;
constexpr uint32_t kMaxSeasonExp = 999999u;

uint32_t find_component(ps2::CpuContext& ctx, uint32_t list_node, uint32_t tag) {
    if (!list_node || !hctp::rdram_ptr(ctx, list_node, 20u)) return 0u;
    uint32_t cur = list_node;
    for (int i = 0; i < 64; ++i) {
        if (!cur || !hctp::rdram_ptr(ctx, cur, 20u)) break;
        const uint32_t prev = ps2::mem::read32(ctx, cur + 12u);
        if (!prev) break;
        cur = prev;
        if (!hctp::rdram_ptr(ctx, cur, 20u)) break;
        if (ps2::mem::read32(ctx, cur) == tag) {
            return ps2::mem::read32(ctx, cur + 16u);
        }
    }
    cur = list_node;
    for (int i = 0; i < 64; ++i) {
        if (!cur || !hctp::rdram_ptr(ctx, cur, 20u)) break;
        if (ps2::mem::read32(ctx, cur) == tag) {
            return ps2::mem::read32(ctx, cur + 16u);
        }
        cur = ps2::mem::read32(ctx, cur + 8u);
    }
    return 0u;
}

bool is_referee(ps2::CpuContext& ctx, uint32_t chr) {
    return ps2::mem::read32(ctx, chr + 0x1D0u) == 1u;
}

bool is_com(ps2::CpuContext& ctx, uint32_t chr) {
    const uint32_t comi = find_component(ctx, chr + 0x1B4u, kComiTag);
    if (!comi || !hctp::rdram_ptr(ctx, comi, 40u)) return false;
    return ps2::mem::read8(ctx, comi + 36u) != 0u;
}

bool is_p1(ps2::CpuContext& ctx, uint32_t chr) {
    if (!chr || !hctp::rdram_ptr(ctx, chr, 0x3C0u)) return false;
    if (is_referee(ctx, chr)) return false;
    if (is_com(ctx, chr)) return false;
    return ps2::mem::read32(ctx, chr + 0x1D4u) == 0u;
}

bool is_opponent(ps2::CpuContext& ctx, uint32_t chr) {
    if (!chr || !hctp::rdram_ptr(ctx, chr, 0x3C0u)) return false;
    if (is_referee(ctx, chr) || is_p1(ctx, chr)) return false;
    if (!hctp::rdram_ptr(ctx, kCharTableAddr, 32u)) return false;
    uint32_t p1 = 0u;
    for (uint32_t i = 0; i < 8u; ++i) {
        const uint32_t c = ps2::mem::read32(ctx, kCharTableAddr + i * 4u);
        if (c && is_p1(ctx, c)) {
            p1 = c;
            break;
        }
    }
    if (!p1) return false;
    return ps2::mem::read32(ctx, chr + 0x270u) != ps2::mem::read32(ctx, p1 + 0x270u);
}

void restore_full_hp(ps2::CpuContext& ctx, uint32_t hp_obj) {
    for (uint32_t i = 0; i < 4u; ++i) {
        const uint16_t max_hp = ps2::mem::read16(ctx, hp_obj + 0x28u + i * 2u);
        ps2::mem::write16(ctx, hp_obj + 0x20u + i * 2u, max_hp);
    }
}

void weaken_hp(ps2::CpuContext& ctx, uint32_t hp_obj) {
    for (uint32_t i = 0; i < 4u; ++i) {
        const int16_t cur = static_cast<int16_t>(ps2::mem::read16(ctx, hp_obj + 0x20u + i * 2u));
        if (cur > 0) {
            ps2::mem::write16(ctx, hp_obj + 0x20u + i * 2u, 0u);
        }
    }
}

}

EE_FUNC(sub_001BAFD0) {
    const uint32_t chr = ctx.gpr[4].u32[0];
    if (hctp::g_cheat_inf_finishers && is_p1(ctx, chr)) {
        const int32_t max_stock = static_cast<int32_t>(ps2::mem::read32(ctx, chr + 0x2B0u));
        if (max_stock > 0 && max_stock <= 10) {
            ps2::mem::write32(ctx, chr + 0x2ACu, static_cast<uint32_t>(max_stock));
            ps2::mem::write32(ctx, chr + 0x2B4u, 99u);
        }
    }
    __imp__sub_001BAFD0(ctx);
}

EE_FUNC(sub_001F4DC0) {
    const uint32_t hp_obj = ctx.gpr[4].u32[0];
    if ((hctp::g_cheat_god_mode || hctp::g_cheat_weak_opponents) && hp_obj &&
        hctp::rdram_ptr(ctx, hp_obj, 0x30u)) {
        const uint32_t owner = ps2::mem::read32(ctx, hp_obj + 0x1Cu);
        if (hctp::g_cheat_god_mode && is_p1(ctx, owner)) {
            restore_full_hp(ctx, hp_obj);
        } else if (hctp::g_cheat_weak_opponents && is_opponent(ctx, owner)) {
            weaken_hp(ctx, hp_obj);
        }
    }
    __imp__sub_001F4DC0(ctx);
}

EE_FUNC(sub_001F44A0) {
    const uint32_t hp_obj = ctx.gpr[4].u32[0];
    __imp__sub_001F44A0(ctx);
    if (hctp::g_cheat_god_mode && hp_obj && hctp::rdram_ptr(ctx, hp_obj, 0x30u)) {
        const uint32_t owner = ps2::mem::read32(ctx, hp_obj + 0x1Cu);
        if (is_p1(ctx, owner)) {
            restore_full_hp(ctx, hp_obj);
        }
    }
}

EE_FUNC(sub_001C4830) {
    if (hctp::g_cheat_auto_reversal && is_p1(ctx, ctx.gpr[4].u32[0])) {
        ctx.gpr[2].s64[0] = 1;
        return;
    }
    __imp__sub_001C4830(ctx);
}

EE_FUNC(sub_001F9340) {
    if (hctp::g_cheat_no_countout) {
        const uint32_t ref_obj = ctx.gpr[4].u32[0];
        if (ref_obj && hctp::rdram_ptr(ctx, ref_obj, 72u)) {
            ps2::mem::write32(ctx, ref_obj + 40u, 0u);
            ps2::mem::write32(ctx, ref_obj + 44u, 0u);
            for (uint32_t i = 0; i < 8u; ++i) {
                ps2::mem::write8(ctx, ref_obj + 64u + i, 0u);
            }
        }
        ctx.gpr[2].s64[0] = 0;
        return;
    }
    __imp__sub_001F9340(ctx);
}

EE_FUNC(sub_00306060) {
    if (hctp::g_cheat_unlock_all) {
        ctx.gpr[2].s64[0] = 1;
        return;
    }
    __imp__sub_00306060(ctx);
}

EE_FUNC(sub_00306930) {
    if (hctp::g_cheat_max_money_exp && hctp::rdram_ptr(ctx, kSaveMoneyAddr, 4u)) {
        ps2::mem::write32(ctx, kSaveMoneyAddr, kMaxSeasonMoney);
    }
    __imp__sub_00306930(ctx);
    if (hctp::g_cheat_max_money_exp) {
        const uint32_t shop = ctx.gpr[2].u32[0];
        if (shop && hctp::rdram_ptr(ctx, shop, 580u)) {
            ps2::mem::write32(ctx, shop + 576u, kMaxSeasonMoney);
        }
    }
}

EE_FUNC(sub_00307570) {
    if (hctp::g_cheat_max_money_exp) {
        if (hctp::rdram_ptr(ctx, kSaveMoneyAddr, 4u)) {
            ps2::mem::write32(ctx, kSaveMoneyAddr, kMaxSeasonMoney);
        }
        const uint32_t shop = ctx.gpr[4].u32[0];
        if (shop && hctp::rdram_ptr(ctx, shop, 580u)) {
            ps2::mem::write32(ctx, shop + 576u, kMaxSeasonMoney);
            const uint32_t cost_disp = ps2::mem::read32(ctx, shop + 52u);
            if (cost_disp && hctp::rdram_ptr(ctx, cost_disp, 640u)) {
                ps2::mem::write32(ctx, cost_disp + 624u, kMaxSeasonMoney);
                ps2::mem::write32(ctx, cost_disp + 632u, kMaxSeasonMoney);
            }
        }
    }
    __imp__sub_00307570(ctx);
}

EE_FUNC(sub_002ED890) {
    if (hctp::g_cheat_max_money_exp) {
        const uint32_t frame = ctx.gpr[4].u32[0];
        if (frame && hctp::rdram_ptr(ctx, frame, 88u)) {
            ps2::mem::write32(ctx, frame + 76u, kMaxSeasonExp);
            ps2::mem::write32(ctx, frame + 80u, kMaxSeasonExp);
        }
    }
    __imp__sub_002ED890(ctx);
}
