#include "cpu/ee_abi.h"
#include "game/rdram.h"

#include <cstdint>
#include <cstring>

EE_FUNC(sub_0015D560) {
    constexpr uint32_t kRdramSize = 32u * 1024u * 1024u;
    const uint32_t src_addr = ctx.gpr[4].u32[0];
    const uint32_t dst_addr = ctx.gpr[5].u32[0];
    const uint8_t* src = hctp::rdram_ptr(ctx, src_addr, 16u);
    if (!src) {
        __imp__sub_0015D560(ctx);
        return;
    }
    uint32_t out_size = 0;
    std::memcpy(&out_size, src + 12, sizeof(out_size));
    uint8_t* dst = hctp::rdram_ptr(ctx, dst_addr, out_size);
    if (!dst) {
        __imp__sub_0015D560(ctx);
        return;
    }

    const uint8_t* const rdram_end = ctx.rdram + kRdramSize;
    const uint8_t* p = src + 16;
    uint8_t* out = dst;
    uint8_t* const out_end = dst + out_size;
    uint8_t left[256];
    uint8_t right[256];
    uint8_t stack[512];

    while (out < out_end) {
        for (int i = 0; i < 256; ++i) left[i] = static_cast<uint8_t>(i);
        int c = 0;
        while (c < 256) {
            if (p >= rdram_end) {
                __imp__sub_0015D560(ctx);
                return;
            }
            const uint8_t b = *p++;
            if (b >= 128u) {
                c += static_cast<int>(b) - 127;
                if (c >= 256) break;
                if (p >= rdram_end) {
                    __imp__sub_0015D560(ctx);
                    return;
                }
                const uint8_t ch = *p++;
                left[c] = ch;
                if (ch != static_cast<uint8_t>(c)) {
                    if (p >= rdram_end) {
                        __imp__sub_0015D560(ctx);
                        return;
                    }
                    right[c] = *p++;
                }
                ++c;
            } else {
                int cnt = static_cast<int>(b) + 1;
                while (cnt-- > 0 && c < 256) {
                    if (p >= rdram_end) {
                        __imp__sub_0015D560(ctx);
                        return;
                    }
                    const uint8_t ch = *p++;
                    left[c] = ch;
                    if (ch != static_cast<uint8_t>(c)) {
                        if (p >= rdram_end) {
                            __imp__sub_0015D560(ctx);
                            return;
                        }
                        right[c] = *p++;
                    }
                    ++c;
                }
            }
        }
        if (p + 2 > rdram_end) {
            __imp__sub_0015D560(ctx);
            return;
        }
        uint32_t block_size = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8);
        p += 2;
        int sp = 0;
        while (block_size-- > 0) {
            if (p >= rdram_end) {
                __imp__sub_0015D560(ctx);
                return;
            }
            uint8_t ch = *p++;
            for (;;) {
                if (left[ch] == ch) {
                    if (out < out_end) *out++ = ch;
                    if (sp == 0) break;
                    ch = stack[--sp];
                } else {
                    if (sp >= static_cast<int>(sizeof(stack))) {
                        __imp__sub_0015D560(ctx);
                        return;
                    }
                    stack[sp++] = right[ch];
                    ch = left[ch];
                }
            }
        }
    }
}
