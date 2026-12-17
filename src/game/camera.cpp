#include "app/app.h"
#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"
#include "game/camera.h"
#include "game/rdram.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace hctp {
float g_cam_fov = 1.0f;
}

namespace {

constexpr uint32_t kMainViewMatAddr = 0x00527C60u;
constexpr uint32_t kMainProjMatAddr = 0x00527CA0u;
constexpr uint32_t kMainVpMatAddr = 0x00527CE0u;
constexpr uint32_t kGameCamPtrAddr = 0x00526E70u;

thread_local int g_match_cam_depth = 0;
thread_local bool g_cam_wrote_proj = false;

void mul_mat4(float out[16], const float a[16], const float b[16]) {
    for (int col = 0; col < 4; ++col) {
        const float b0 = b[col * 4 + 0];
        const float b1 = b[col * 4 + 1];
        const float b2 = b[col * 4 + 2];
        const float b3 = b[col * 4 + 3];
        for (int row = 0; row < 4; ++row) {
            out[col * 4 + row] = a[0 + row] * b0 + a[4 + row] * b1 + a[8 + row] * b2 + a[12 + row] * b3;
        }
    }
}

void finalize_match_camera(ps2::CpuContext& ctx, bool allow_custom) {
    if (!g_cam_wrote_proj) return;

    uint8_t* proj_ptr = hctp::rdram_ptr(ctx, kMainProjMatAddr, 64u);
    uint8_t* view_ptr = hctp::rdram_ptr(ctx, kMainViewMatAddr, 64u);
    if (!proj_ptr || !view_ptr) return;

    constexpr float kBaseAspect = 4.0f / 3.0f;
    const float target_aspect = app::OutputAspect();
    const float aspect_scale = (target_aspect > kBaseAspect + 0.01f) ? (kBaseAspect / target_aspect) : 1.0f;
    const float fov = allow_custom ? std::clamp(hctp::g_cam_fov, 0.75f, 1.40f) : 1.0f;
    const float sx = aspect_scale / fov;
    const float sy = 1.0f / fov;
    if (std::fabs(sx - 1.0f) <= 1e-4f && std::fabs(sy - 1.0f) <= 1e-4f) return;

    float m00 = 0.0f, m11 = 0.0f;
    std::memcpy(&m00, proj_ptr, sizeof(float));
    std::memcpy(&m11, proj_ptr + 20u, sizeof(float));
    m00 *= sx;
    m11 *= sy;
    std::memcpy(proj_ptr, &m00, sizeof(float));
    std::memcpy(proj_ptr + 20u, &m11, sizeof(float));

    const uint32_t cam_ptr = ps2::mem::read32(ctx, kGameCamPtrAddr);
    if (cam_ptr) {
        if (uint8_t* dst = hctp::rdram_ptr(ctx, cam_ptr + 160u, 64u)) {
            std::memcpy(dst, proj_ptr, 64u);
        }
    }

    if (uint8_t* vp_ptr = hctp::rdram_ptr(ctx, kMainVpMatAddr, 64u)) {
        float proj[16], view[16], vp[16];
        std::memcpy(proj, proj_ptr, 64u);
        std::memcpy(view, view_ptr, 64u);
        mul_mat4(vp, proj, view);
        std::memcpy(vp_ptr, vp, 64u);
    }
}

void run_match_camera(ps2::CpuContext& ctx, void (*orig)(ps2::CpuContext&), bool allow_custom) {
    const bool outer = (g_match_cam_depth == 0);
    if (outer) {
        g_cam_wrote_proj = false;
    }
    ++g_match_cam_depth;
    orig(ctx);
    --g_match_cam_depth;
    if (outer) {
        finalize_match_camera(ctx, allow_custom);
    }
}

}

EE_FUNC(sub_00104080) {
    if (g_match_cam_depth > 0 && ctx.gpr[4].u32[0] == kMainProjMatAddr) {
        g_cam_wrote_proj = true;
        __imp__sub_00104080(ctx);
        return;
    }
    constexpr float kBaseAspect = 4.0f / 3.0f;
    const float target_aspect = app::OutputAspect();
    if (target_aspect > kBaseAspect + 0.01f) {
        const float k = kBaseAspect / target_aspect;
        float ax = std::bit_cast<float>(ctx.fpr[13]);
        float cx = std::bit_cast<float>(ctx.fpr[15]);
        ax *= k;
        cx = 2048.0f + (cx - 2048.0f) * k;
        ctx.fpr[13] = std::bit_cast<uint32_t>(ax);
        ctx.fpr[15] = std::bit_cast<uint32_t>(cx);
    }
    __imp__sub_00104080(ctx);
}

EE_FUNC(sub_002046D0) {
    run_match_camera(ctx, __imp__sub_002046D0, true);
}

EE_FUNC(sub_00205910) {
    run_match_camera(ctx, __imp__sub_00205910, true);
}

EE_FUNC(sub_00206870) {
    run_match_camera(ctx, __imp__sub_00206870, true);
}

EE_FUNC(sub_00207B90) {
    const uint32_t obj = ctx.gpr[4].u32[0];
    const bool allow_custom = obj && ps2::mem::read32(ctx, obj + 476u) <= 1u;
    run_match_camera(ctx, __imp__sub_00207B90, allow_custom);
}
