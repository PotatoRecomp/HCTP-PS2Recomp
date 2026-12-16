#pragma once

#include "cpu/ee_context.h"

#include <cstdint>

namespace hctp {

inline uint8_t* rdram_ptr(ps2::CpuContext& ctx, uint32_t addr, uint32_t len) {
    constexpr uint32_t kRdramSize = 32u * 1024u * 1024u;
    if (!ctx.rdram) return nullptr;
    uint32_t off = addr;
    if ((addr & 0xEE000000u) == 0x20000000u) {
        off = addr & 0x01FFFFFFu;
    }
    if (off >= kRdramSize || len > kRdramSize - off) return nullptr;
    return ctx.rdram + off;
}

}
