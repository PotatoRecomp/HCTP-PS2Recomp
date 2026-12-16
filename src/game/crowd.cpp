#include "game/crowd.h"
#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"

namespace hctp {

bool g_show_crowd = true;

}

namespace {

constexpr uint32_t kAudiTypeAddr = 0x0041A028u;

}

EE_FUNC(sub_00215B30) {
    ps2::mem::write32(ctx, kAudiTypeAddr, hctp::g_show_crowd ? 1u : 0u);
    if (!hctp::g_show_crowd) return;
    __imp__sub_00215B30(ctx);
}

EE_FUNC(sub_00215590) {
    if (!hctp::g_show_crowd) return;
    __imp__sub_00215590(ctx);
}

EE_FUNC(sub_002162F0) {
    if (!hctp::g_show_crowd) return;
    __imp__sub_002162F0(ctx);
}
