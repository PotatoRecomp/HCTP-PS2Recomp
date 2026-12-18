#include "game/flash.h"
#include "game/rdram.h"
#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"

namespace hctp {

bool g_camera_flash = true;

}

namespace {

constexpr uint32_t kGameFlashTimerAddr = 0x0041A3D8u;

}

EE_FUNC(sub_0022C7B0) {
    if (!hctp::g_camera_flash) {
        ps2::mem::write32(ctx, kGameFlashTimerAddr, 0u);
    }
    __imp__sub_0022C7B0(ctx);
}

EE_FUNC(sub_0022B550) {
    if (!hctp::g_camera_flash) return;
    __imp__sub_0022B550(ctx);
}

EE_FUNC(sub_00200F30) {
    if (!hctp::g_camera_flash) {
        const uint32_t self = ctx.gpr[4].u32[0];
        if (self && hctp::rdram_ptr(ctx, self, 96u)) {
            const uint32_t rest_col = ps2::mem::read32(ctx, self + 48u);
            ps2::mem::write32(ctx, self + 40u, rest_col);
            ps2::mem::write32(ctx, self + 44u, rest_col);
            ps2::mem::write32(ctx, self + 52u, 0u);
            ps2::mem::write32(ctx, self + 56u, 0u);
            ps2::mem::write32(ctx, self + 80u, 0u);
            ps2::mem::write32(ctx, self + 84u, 0u);
            ps2::mem::write8(ctx, self + 92u, 0u);
        }
        return;
    }
    __imp__sub_00200F30(ctx);
}
