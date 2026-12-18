#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"
#include "game/rdram.h"
#include "gpu/texture_dumper.h"

#include <algorithm>
#include <cstdint>

namespace {

bool ReadAsciiName(ps2::CpuContext& ctx, uint32_t addr, char (&out)[17]) {
    const uint8_t* p = hctp::rdram_ptr(ctx, addr, 16u);
    if (!p) return false;
    size_t n = 0;
    for (; n < 16u; ++n) {
        const uint8_t ch = p[n];
        if (ch == 0u) break;
        if (ch < 0x20u || ch > 0x7Eu) return false;
        out[n] = static_cast<char>(ch);
    }
    out[n] = '\0';
    return n > 0;
}

void RegisterCTexData(ps2::CpuContext& ctx, uint32_t self) {
    if (!self || !hctp::rdram_ptr(ctx, self, 64u)) return;
    const uint32_t tex0_ptr = ps2::mem::read32(ctx, self + 44u);
    if (!tex0_ptr || !hctp::rdram_ptr(ctx, tex0_ptr, 8u)) return;
    char name[17]{};
    if (!ReadAsciiName(ctx, self + 24u, name)) return;
    const uint64_t tex0 = ps2::mem::read64(ctx, tex0_ptr);
    ps2::gpu::TextureStore::instance().register_tex0_label(tex0, name);
}

}  // namespace

// CTexData::UpdateTBP
EE_FUNC(sub_0015B110) {
    const uint32_t self = ctx.gpr[4].u32[0];
    __imp__sub_0015B110(ctx);
    RegisterCTexData(ctx, self);
}

// CTexDataFPac::UpLoadTexture
EE_FUNC(sub_0015BB40) {
    const uint32_t self = ctx.gpr[4].u32[0];
    __imp__sub_0015BB40(ctx);
    RegisterCTexData(ctx, self);
}

// CTexDataTxc::UpLoadTexture
EE_FUNC(sub_0015C6E0) {
    const uint32_t self = ctx.gpr[4].u32[0];
    __imp__sub_0015C6E0(ctx);
    RegisterCTexData(ctx, self);
}

// CVramLocater::BlockUpLoad
EE_FUNC(sub_00180760) {
    const uint32_t self = ctx.gpr[4].u32[0];
    __imp__sub_00180760(ctx);
    if (!self || !hctp::rdram_ptr(ctx, self, 2200u)) return;
    const uint32_t list_ptr = ps2::mem::read32(ctx, self + 2184u);
    const uint32_t raw_count = ps2::mem::read32(ctx, self + 2192u);
    if (!list_ptr || raw_count == 0u) return;
    const uint32_t count = std::min<uint32_t>(raw_count, 2048u);
    if (!hctp::rdram_ptr(ctx, list_ptr, count * 8u)) return;
    auto& store = ps2::gpu::TextureStore::instance();
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t info_ptr = ps2::mem::read32(ctx, list_ptr + i * 8u);
        if (!info_ptr || !hctp::rdram_ptr(ctx, info_ptr, 24u)) continue;
        char name[17]{};
        if (!ReadAsciiName(ctx, info_ptr, name)) continue;
        const uint64_t tex0 = ps2::mem::read64(ctx, info_ptr + 16u);
        store.register_tex0_label(tex0, name);
    }
}
