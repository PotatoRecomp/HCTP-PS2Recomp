#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "app/app.h"
#include "app/menu.h"
#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"
#include "game/camera.h"

namespace hctp {
float g_cam_fov = 1.0f;
}

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr uint32_t kOptTopItemsAddr = 0x000F8000u;
constexpr uint32_t kOptSubItemsAddr = 0x000F8040u;
constexpr uint32_t kOptWindListAddr = 0x000F8100u;
constexpr uint32_t kOptWindIdsAddr = 0x000F8200u;
constexpr uint32_t kOptStrPoolAddr = 0x000F8600u;
constexpr uint32_t kOptStrStride = 32u;

constexpr uint32_t kOptStrIdTitle = 0x7FFF0000u;
constexpr uint32_t kOptStrIdRowBase = 0x7FFF0001u;
constexpr uint32_t kOptStrIdValBase = 0x7FFF0100u;

constexpr uint32_t kOptRecompIdx = 3u;
constexpr uint32_t kOptSaveExitIdx = 4u;
constexpr uint32_t kOptTopCount = 5u;

constexpr uint32_t kOptModeRecomp = 4u;
constexpr uint32_t kOptSubCount = 12u;
constexpr uint32_t kOptSubValueCount = 10u;
constexpr uint32_t kOptParamBase = 100u;
constexpr uint32_t kOptStrIdDefault = 119u;
constexpr uint32_t kOptStrIdDecision = 91u;

constexpr const char* kRecompRowNames[kOptSubValueCount] = {
    "DISPLAY MODE",
    "RESOLUTION",
    "RENDER SCALE",
    "VERTICAL SYNC",
    "MAX FRAME RATE",
    "DEBUG OVERLAY",
    "PAUSE ON FOCUS",
    "RENDERER",
    "TEXTURE FILTER",
    "MASTER VOLUME",
};

constexpr const char* kDisplayModeLabels[] = {"FULLSCREEN", "BORDERLESS", "WINDOWED"};
constexpr float kScaleValues[] = {1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 4.5f, 5.0f, 6.0f};
constexpr const char* kScaleLabels[] = {"1X", "1.5X", "2X", "2.5X", "3X", "3.5X", "4X", "4.5X", "5X", "6X"};
constexpr uint32_t kScaleCount = static_cast<uint32_t>(sizeof(kScaleValues) / sizeof(kScaleValues[0]));
constexpr const char* kOnOffLabels[] = {"ON", "OFF"};
constexpr const char* kDebugOverlayLabels[] = {"OFF", "MINIMAL", "FULL"};
constexpr uint32_t kFpsValues[] = {60u, 120u, 144u, 240u, app::kFpsCapRefresh, 0u};
constexpr const char* kFpsLabels[] = {"60 FPS", "120 FPS", "144 FPS", "240 FPS", "REFRESH", "UNLIMITED"};
constexpr app::Renderer kRendererValues[] = {app::Renderer::D3D12, app::Renderer::D3D11, app::Renderer::Vulkan};
constexpr const char* kRendererLabels[] = {"D3D12", "D3D11", "VULKAN"};
constexpr const char* kFilterLabels[] = {"NEAREST", "BILINEAR"};
constexpr int kVolumeSteps[] = {0, 20, 40, 60, 80, 100};
constexpr const char* kVolumeLabels[] = {"MUTE", "20%", "40%", "60%", "80%", "100%"};

bool g_creating_recomp_frame = false;
bool g_recomp_title_override = false;
std::vector<app::Mode> g_res_modes;
std::vector<std::string> g_res_labels;
std::vector<uint32_t> g_active_nowload;
std::vector<uint32_t> g_active_warnings;
thread_local int g_match_cam_depth = 0;
thread_local bool g_cam_wrote_proj = false;
thread_local float g_ui_shift_x = 0.0f;
thread_local uint32_t g_active_hud = 0u;
thread_local bool g_in_menubar = false;

constexpr uint32_t kMainViewMatAddr = 0x00527C60u;
constexpr uint32_t kMainProjMatAddr = 0x00527CA0u;
constexpr uint32_t kMainVpMatAddr = 0x00527CE0u;
constexpr uint32_t kGameCamPtrAddr = 0x00526E70u;
constexpr uint32_t kGsCtxPtrAddr = 0x00524EB0u;

uint8_t* rdram_ptr(ps2::CpuContext& ctx, uint32_t addr, uint32_t len);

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

    uint8_t* proj_ptr = rdram_ptr(ctx, kMainProjMatAddr, 64u);
    uint8_t* view_ptr = rdram_ptr(ctx, kMainViewMatAddr, 64u);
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
        if (uint8_t* dst = rdram_ptr(ctx, cam_ptr + 160u, 64u)) {
            std::memcpy(dst, proj_ptr, 64u);
        }
    }

    if (uint8_t* vp_ptr = rdram_ptr(ctx, kMainVpMatAddr, 64u)) {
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

void set_nowload_active(uint32_t obj, bool active) {
    if (!obj) return;
    auto it = std::find(g_active_nowload.begin(), g_active_nowload.end(), obj);
    if (active) {
        if (it == g_active_nowload.end()) g_active_nowload.push_back(obj);
    } else if (it != g_active_nowload.end()) {
        g_active_nowload.erase(it);
    }
    app::SetForce43Aspect(!g_active_nowload.empty());
}

void set_warning_active(uint32_t obj, bool active) {
    if (!obj) return;
    auto it = std::find(g_active_warnings.begin(), g_active_warnings.end(), obj);
    if (active) {
        if (it == g_active_warnings.end()) g_active_warnings.push_back(obj);
    } else if (it != g_active_warnings.end()) {
        g_active_warnings.erase(it);
    }
}

float ui_disp_width(ps2::CpuContext& ctx) {
    float dw = 640.0f;
    const uint32_t gs_ctx = ps2::mem::read32(ctx, kGsCtxPtrAddr);
    if (gs_ctx) {
        const uint32_t w = ps2::mem::read32(ctx, gs_ctx + 0x1058Cu);
        if (w >= 256u && w <= 1024u) dw = static_cast<float>(w);
    }
    return dw;
}

float ui_edge_shift(ps2::CpuContext& ctx) {
    if (!g_active_nowload.empty()) return 0.0f;
    constexpr float kBaseAspect = 4.0f / 3.0f;
    const float target_aspect = app::OutputAspect();
    if (target_aspect <= kBaseAspect + 0.01f) return 0.0f;
    const float k = kBaseAspect / target_aspect;
    return (ui_disp_width(ctx) * 0.5f) * (1.0f / k - 1.0f);
}

float hud_sprite_shift(ps2::CpuContext& ctx, uint32_t spr) {
    if (g_ui_shift_x != 0.0f) return g_ui_shift_x;
    if (!g_active_hud || !spr) return 0.0f;
    const float edge = ui_edge_shift(ctx);
    if (edge == 0.0f) return 0.0f;

    for (uint32_t slot = 0u; slot < 6u; ++slot) {
        const uint32_t base = g_active_hud + 3080u + (75u + slot * 6u) * 4u;
        for (uint32_t p = 0u; p < 6u; ++p) {
            if (ps2::mem::read32(ctx, base + p * 4u) == spr) {
                return ((slot & 1u) == 0u) ? -edge : edge;
            }
        }
    }
    for (uint32_t i = 0u; i < 5u; ++i) {
        if (ps2::mem::read32(ctx, g_active_hud + 3320u + i * 4u) == spr) {
            return edge;
        }
    }
    for (uint32_t i = 0u; i < 2u; ++i) {
        const float dir = (i == 0u) ? -edge : edge;
        const uint32_t base = g_active_hud + 3740u + i * 16u;
        if (ps2::mem::read32(ctx, base) == spr ||
            ps2::mem::read32(ctx, base + 4u) == spr ||
            ps2::mem::read32(ctx, base + 8u) == spr ||
            ps2::mem::read32(ctx, base + 12u) == spr ||
            ps2::mem::read32(ctx, g_active_hud + 17712u + i * 4u) == spr ||
            g_active_hud + 5280u + (16u + i * 2u) * 256u == spr ||
            g_active_hud + 5280u + (17u + i * 2u) * 256u == spr) {
            return dir;
        }
    }
    return 0.0f;
}

uint8_t* rdram_ptr(ps2::CpuContext& ctx, uint32_t addr, uint32_t len) {
    constexpr uint32_t kRdramSize = 32u * 1024u * 1024u;
    if (!ctx.rdram) return nullptr;
    uint32_t off = addr;
    if ((addr & 0xEE000000u) == 0x20000000u) {
        off = addr & 0x01FFFFFFu;
    }
    if (off >= kRdramSize || len > kRdramSize - off) return nullptr;
    return ctx.rdram + off;
}

uint32_t write_pool_string(ps2::CpuContext& ctx, uint32_t slot, const char* text) {
    const uint32_t addr = kOptStrPoolAddr + slot * kOptStrStride;
    uint8_t* dst = rdram_ptr(ctx, addr, kOptStrStride);
    if (!dst) return 0u;
    const size_t n = std::min(std::strlen(text), static_cast<size_t>(kOptStrStride - 1u));
    std::memcpy(dst, text, n);
    dst[n] = 0;
    return addr;
}

void refresh_resolution_choices() {
    g_res_modes.clear();
    g_res_labels.clear();
    g_res_modes.push_back({0u, 0u});
    g_res_labels.emplace_back("DESKTOP");

    const std::vector<app::Mode> avail = app::menu::DisplayModes();
    auto add_mode = [&](uint32_t w, uint32_t h) {
        if (w == 0u || h == 0u || g_res_modes.size() >= 6u) return;
        for (const auto& m : g_res_modes) {
            if (m.width == w && m.height == h) return;
        }
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%u x %u", w, h);
        g_res_modes.push_back({w, h});
        g_res_labels.emplace_back(buf);
    };

    const app::Settings& s = app::Get();
    if (s.width && s.height) add_mode(s.width, s.height);

    constexpr app::Mode kPreferred[] = {
        {1280u, 720u},
        {1600u, 900u},
        {1920u, 1080u},
        {2560u, 1440u},
        {3840u, 2160u},
    };
    for (const auto& pref : kPreferred) {
        for (const auto& m : avail) {
            if (m.width == pref.width && m.height == pref.height) {
                add_mode(m.width, m.height);
                break;
            }
        }
    }
    for (auto it = avail.rbegin(); it != avail.rend() && g_res_modes.size() < 6u; ++it) {
        add_mode(it->width, it->height);
    }
}

uint32_t recomp_choice_count(uint32_t row) {
    switch (row) {
        case 0u: return 3u;
        case 1u:
            if (g_res_modes.empty()) refresh_resolution_choices();
            return static_cast<uint32_t>(g_res_modes.size());
        case 2u: return kScaleCount;
        case 3u: return 2u;
        case 4u: return 6u;
        case 5u: return 3u;
        case 6u: return 2u;
        case 7u: return 3u;
        case 8u: return 2u;
        case 9u: return 6u;
        default: return 0u;
    }
}

const char* recomp_choice_label(uint32_t row, uint32_t choice) {
    switch (row) {
        case 0u: return choice < 3u ? kDisplayModeLabels[choice] : "";
        case 1u:
            if (g_res_labels.empty()) refresh_resolution_choices();
            return choice < g_res_labels.size() ? g_res_labels[choice].c_str() : "";
        case 2u: return choice < kScaleCount ? kScaleLabels[choice] : "";
        case 3u: return choice < 2u ? kOnOffLabels[choice] : "";
        case 4u: return choice < 6u ? kFpsLabels[choice] : "";
        case 5u: return choice < 3u ? kDebugOverlayLabels[choice] : "";
        case 6u: return choice < 2u ? kOnOffLabels[choice] : "";
        case 7u: return choice < 3u ? kRendererLabels[choice] : "";
        case 8u: return choice < 2u ? kFilterLabels[choice] : "";
        case 9u: return choice < 6u ? kVolumeLabels[choice] : "";
        default: return "";
    }
}

uint32_t recomp_get_index(uint32_t row) {
    const app::Settings& s = app::Get();
    switch (row) {
        case 0u:
            return static_cast<uint32_t>(std::clamp(static_cast<int>(s.display_mode), 0, 2));
        case 1u: {
            if (g_res_modes.empty()) refresh_resolution_choices();
            if (s.width == 0u || s.height == 0u) return 0u;
            for (uint32_t i = 1u; i < g_res_modes.size(); ++i) {
                if (g_res_modes[i].width == s.width && g_res_modes[i].height == s.height) return i;
            }
            return 0u;
        }
        case 2u: {
            uint32_t best = 0u;
            float best_d = 1e9f;
            for (uint32_t i = 0u; i < kScaleCount; ++i) {
                const float d = std::fabs(kScaleValues[i] - s.resolution_scale);
                if (d < best_d) {
                    best_d = d;
                    best = i;
                }
            }
            return best;
        }
        case 3u:
            return s.vsync ? 0u : 1u;
        case 4u: {
            for (uint32_t i = 0u; i < 6u; ++i) {
                if (kFpsValues[i] == s.fps_cap) return i;
            }
            return 0u;
        }
        case 5u:
            return std::min(s.debug_overlay, 2u);
        case 6u:
            return s.pause_on_focus_loss ? 0u : 1u;
        case 7u:
            for (uint32_t i = 0u; i < 3u; ++i) {
                if (kRendererValues[i] == s.renderer) return i;
            }
            return 0u;
        case 8u:
            return s.filter_mode == 0u ? 0u : 1u;
        case 9u: {
            if (s.audio_muted) return 0u;
            const int pct = std::clamp(static_cast<int>(std::lround(s.audio_volume * 100.0f)), 0, 100);
            uint32_t best = 1u;
            int best_d = 1000;
            for (uint32_t i = 1u; i < 6u; ++i) {
                const int d = std::abs(kVolumeSteps[i] - pct);
                if (d < best_d) {
                    best_d = d;
                    best = i;
                }
            }
            return best;
        }
        default:
            return 0u;
    }
}

void sync_recomp_sub_items(ps2::CpuContext& ctx) {
    refresh_resolution_choices();
    const bool borderless = app::Get().display_mode == app::DisplayMode::Borderless;
    for (uint32_t i = 0u; i < kOptSubValueCount; ++i) {
        const uint32_t disabled = (i == 1u && borderless) ? 1u : 0u;
        ps2::mem::write32(ctx, kOptSubItemsAddr + i * 8u, disabled);
        ps2::mem::write32(ctx, kOptSubItemsAddr + i * 8u + 4u, kOptStrIdRowBase + i);
    }
    ps2::mem::write32(ctx, kOptSubItemsAddr + 10u * 8u, 0u);
    ps2::mem::write32(ctx, kOptSubItemsAddr + 10u * 8u + 4u, kOptStrIdDefault);
    ps2::mem::write32(ctx, kOptSubItemsAddr + 11u * 8u, 0u);
    ps2::mem::write32(ctx, kOptSubItemsAddr + 11u * 8u + 4u, kOptStrIdDecision);
}

void sync_recomp_wind_tables(ps2::CpuContext& ctx) {
    if (g_res_modes.empty()) refresh_resolution_choices();
    for (uint32_t row = 0u; row < kOptSubValueCount; ++row) {
        const uint32_t cnt = recomp_choice_count(row);
        const uint32_t ids_addr = kOptWindIdsAddr + row * 16u * 4u;
        for (uint32_t c = 0u; c < cnt; ++c) {
            ps2::mem::write32(ctx, ids_addr + c * 4u, kOptStrIdValBase + row * 16u + c);
        }
        ps2::mem::write32(ctx, kOptWindListAddr + row * 8u, ids_addr);
        ps2::mem::write32(ctx, kOptWindListAddr + row * 8u + 4u, cnt);
    }
}

void recomp_apply_choice(ps2::CpuContext& ctx, uint32_t row, uint32_t choice) {
    app::Settings& s = app::Get();
    switch (row) {
        case 0u:
            if (choice < 3u) {
                s.display_mode = static_cast<app::DisplayMode>(choice);
                sync_recomp_sub_items(ctx);
                app::ApplyDisplay();
                app::Save();
            }
            break;
        case 1u:
            if (choice < g_res_modes.size()) {
                s.width = g_res_modes[choice].width;
                s.height = g_res_modes[choice].height;
                app::ApplyDisplay();
                app::Save();
            }
            break;
        case 2u:
            if (choice < kScaleCount) {
                s.resolution_scale = kScaleValues[choice];
                app::Save();
            }
            break;
        case 3u:
            s.vsync = (choice == 0u);
            app::Save();
            break;
        case 4u:
            if (choice < 6u) {
                s.fps_cap = kFpsValues[choice];
                app::Save();
            }
            break;
        case 5u:
            if (choice < 3u) {
                s.debug_overlay = choice;
                app::Save();
            }
            break;
        case 6u:
            s.pause_on_focus_loss = (choice == 0u);
            app::Save();
            break;
        case 7u:
            if (choice < 3u && kRendererValues[choice] != s.renderer) {
                app::RequestRendererSwitch(kRendererValues[choice]);
            }
            break;
        case 8u:
            s.filter_mode = (choice == 0u) ? 0u : 1u;
            app::Save();
            break;
        case 9u:
            if (choice == 0u) {
                s.audio_muted = true;
            } else if (choice < 6u) {
                s.audio_muted = false;
                s.audio_volume = static_cast<float>(kVolumeSteps[choice]) / 100.0f;
            }
            app::Save();
            break;
        default:
            break;
    }
}

}  // namespace

// sceVu0ViewScreenMatrix
EE_FUNC(sub_00104080) {
    if (g_match_cam_depth > 0 && ctx.gpr[4].u32[0] == kMainProjMatAddr) {
        g_cam_wrote_proj = true;
        __imp__sub_00104080(ctx);
        return;
    }
    constexpr float kBaseAspect = 4.0f / 3.0f;
    const float target_aspect = app::OutputAspect();
    if (target_aspect > kBaseAspect + 0.01f) {
        float ax = std::bit_cast<float>(ctx.fpr[13]);
        ax *= (kBaseAspect / target_aspect);
        ctx.fpr[13] = std::bit_cast<uint32_t>(ax);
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

EE_FUNC(sub_002A34E0) {
    set_nowload_active(ctx.gpr[4].u32[0], true);
    __imp__sub_002A34E0(ctx);
}

EE_FUNC(sub_002A32D0) {
    const uint32_t obj = ctx.gpr[4].u32[0];
    if (obj && ps2::mem::read32(ctx, obj + 4u) <= 4u) {
        set_nowload_active(obj, true);
    }
    __imp__sub_002A32D0(ctx);
    if (obj) {
        set_nowload_active(obj, ps2::mem::read32(ctx, obj + 4u) <= 4u);
    }
}

EE_FUNC(sub_002A3250) {
    set_nowload_active(ctx.gpr[4].u32[0], false);
    __imp__sub_002A3250(ctx);
}

EE_FUNC(sub_0014B500) {
    const uint32_t spr = ctx.gpr[4].u32[0];
    const uint32_t verts = ctx.gpr[5].u32[0];
    const float shift = hud_sprite_shift(ctx, spr);
    __imp__sub_0014B500(ctx);
    if (verts == 0u) return;
    if (shift != 0.0f) {
        const float dx16 = shift * 16.0f;
        for (uint32_t i = 0u; i < 4u; ++i) {
            const uint32_t a = verts + i * 16u;
            const float x = std::bit_cast<float>(ps2::mem::read32(ctx, a)) + dx16;
            ps2::mem::write32(ctx, a, std::bit_cast<uint32_t>(x));
        }
        return;
    }
    if (g_in_menubar) {
        const float edge = ui_edge_shift(ctx);
        if (edge > 0.0f) {
            const float dw = ui_disp_width(ctx);
            float vx[4];
            float minx = 1e9f;
            float maxx = -1e9f;
            for (uint32_t i = 0u; i < 4u; ++i) {
                vx[i] = std::bit_cast<float>(ps2::mem::read32(ctx, verts + i * 16u)) / 16.0f;
                minx = std::min(minx, vx[i]);
                maxx = std::max(maxx, vx[i]);
            }
            const float span = maxx - minx;
            if (span > 1.0f && span < dw * 0.9f) {
                if (minx <= 4.0f && minx >= -16.0f && maxx < dw * 0.85f) {
                    for (uint32_t i = 0u; i < 4u; ++i) {
                        if (vx[i] <= minx + 1.0f) {
                            ps2::mem::write32(ctx, verts + i * 16u, std::bit_cast<uint32_t>((vx[i] - edge) * 16.0f));
                        }
                    }
                } else if (maxx >= dw - 4.0f && maxx <= dw + 16.0f && minx > dw * 0.15f) {
                    for (uint32_t i = 0u; i < 4u; ++i) {
                        if (vx[i] >= maxx - 1.0f) {
                            ps2::mem::write32(ctx, verts + i * 16u, std::bit_cast<uint32_t>((vx[i] + edge) * 16.0f));
                        }
                    }
                }
            }
        }
    }
}

EE_FUNC(sub_0015E530) {
    const uint32_t spr = ctx.gpr[4].u32[0];
    const float shift = hud_sprite_shift(ctx, spr);
    if (shift == 0.0f || spr == 0u) {
        __imp__sub_0015E530(ctx);
        return;
    }
    const float dx16 = shift * 16.0f;
    const uint32_t orig_x0 = ps2::mem::read32(ctx, spr + 192u);
    const uint32_t orig_x1 = ps2::mem::read32(ctx, spr + 208u);
    ps2::mem::write32(ctx, spr + 192u, std::bit_cast<uint32_t>(std::bit_cast<float>(orig_x0) + dx16));
    ps2::mem::write32(ctx, spr + 208u, std::bit_cast<uint32_t>(std::bit_cast<float>(orig_x1) + dx16));
    __imp__sub_0015E530(ctx);
    ps2::mem::write32(ctx, spr + 192u, orig_x0);
    ps2::mem::write32(ctx, spr + 208u, orig_x1);
}

EE_FUNC(sub_0015F450) {
    const uint32_t spr = ctx.gpr[4].u32[0];
    const float shift = hud_sprite_shift(ctx, spr);
    if (shift == 0.0f || spr == 0u) {
        __imp__sub_0015F450(ctx);
        return;
    }
    const float dx16 = shift * 16.0f;
    const uint32_t orig_x0 = ps2::mem::read32(ctx, spr + 192u);
    const uint32_t orig_x1 = ps2::mem::read32(ctx, spr + 208u);
    ps2::mem::write32(ctx, spr + 192u, std::bit_cast<uint32_t>(std::bit_cast<float>(orig_x0) + dx16));
    ps2::mem::write32(ctx, spr + 208u, std::bit_cast<uint32_t>(std::bit_cast<float>(orig_x1) + dx16));
    __imp__sub_0015F450(ctx);
    ps2::mem::write32(ctx, spr + 192u, orig_x0);
    ps2::mem::write32(ctx, spr + 208u, orig_x1);
}

EE_FUNC(sub_0023C740) {
    const uint32_t prev = g_active_hud;
    g_active_hud = ctx.gpr[4].u32[0];
    __imp__sub_0023C740(ctx);
    g_active_hud = prev;
}

EE_FUNC(sub_0023CCE0) {
    const uint32_t slot = ctx.gpr[5].u32[0];
    const float prev = g_ui_shift_x;
    const float edge = ui_edge_shift(ctx);
    if (edge != 0.0f) {
        g_ui_shift_x = ((slot & 1u) == 0u) ? -edge : edge;
    }
    __imp__sub_0023CCE0(ctx);
    g_ui_shift_x = prev;
}

EE_FUNC(sub_0023D2B0) {
    const uint32_t slot = ctx.gpr[5].u32[0];
    const float prev = g_ui_shift_x;
    const float edge = ui_edge_shift(ctx);
    if (edge != 0.0f) {
        g_ui_shift_x = ((slot & 1u) == 0u) ? -edge : edge;
    }
    __imp__sub_0023D2B0(ctx);
    g_ui_shift_x = prev;
}

EE_FUNC(sub_00169200) {
    const uint32_t obj = ctx.gpr[4].u32[0];
    __imp__sub_00169200(ctx);
    set_warning_active(obj, true);
}

EE_FUNC(sub_0016AA30) {
    const uint32_t obj = ctx.gpr[4].u32[0];
    __imp__sub_0016AA30(ctx);
    set_warning_active(obj, true);
}

EE_FUNC(sub_001690E0) {
    set_warning_active(ctx.gpr[4].u32[0], false);
    __imp__sub_001690E0(ctx);
}

EE_FUNC(sub_00196E20) {
    const uint32_t obj = ctx.gpr[4].u32[0];
    const bool prev_mb = g_in_menubar;
    if (obj) {
        const uint32_t vt = ps2::mem::read32(ctx, obj);
        if (vt == 0x0047D620u || vt == 0x0047D5E0u || vt == 0x0047D5A0u) {
            g_in_menubar = true;
        }
    }
    float shift = 0.0f;
    if (obj && !g_active_warnings.empty()) {
        for (uint32_t w : g_active_warnings) {
            if (obj == ps2::mem::read32(ctx, w + 40u) || obj == ps2::mem::read32(ctx, w + 44u)) {
                shift = -ui_edge_shift(ctx);
                break;
            }
        }
    }
    if (shift == 0.0f) {
        __imp__sub_00196E20(ctx);
        g_in_menubar = prev_mb;
        return;
    }
    const float prev = g_ui_shift_x;
    g_ui_shift_x = shift;
    __imp__sub_00196E20(ctx);
    g_ui_shift_x = prev;
    g_in_menubar = prev_mb;
}

EE_FUNC(sub_00163420) {
    const uint32_t obj = ctx.gpr[4].u32[0];
    float shift = 0.0f;
    if (obj && !g_active_warnings.empty()) {
        for (uint32_t w : g_active_warnings) {
            if (obj == ps2::mem::read32(ctx, w + 108u)) {
                shift = -ui_edge_shift(ctx);
                break;
            }
        }
    }
    if (shift == 0.0f) {
        __imp__sub_00163420(ctx);
        return;
    }
    const float prev = g_ui_shift_x;
    g_ui_shift_x = shift;
    __imp__sub_00163420(ctx);
    g_ui_shift_x = prev;
}

// CBpe::Expand
EE_FUNC(sub_0015D560) {
    constexpr uint32_t kRdramSize = 32u * 1024u * 1024u;
    const uint32_t src_addr = ctx.gpr[4].u32[0];
    const uint32_t dst_addr = ctx.gpr[5].u32[0];
    const uint8_t* src = rdram_ptr(ctx, src_addr, 16u);
    if (!src) {
        __imp__sub_0015D560(ctx);
        return;
    }
    uint32_t out_size = 0;
    std::memcpy(&out_size, src + 12, sizeof(out_size));
    uint8_t* dst = rdram_ptr(ctx, dst_addr, out_size);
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

EE_FUNC(sub_00181A30) {
    const uint32_t mode = ctx.gpr[4].u32[0];
    if (mode == kOptModeRecomp || (g_creating_recomp_frame && mode == 2u)) {
        sync_recomp_sub_items(ctx);
        sync_recomp_wind_tables(ctx);
        ctx.gpr[2].s64[0] = static_cast<int64_t>(static_cast<int32_t>(kOptSubItemsAddr));
        return;
    }
    __imp__sub_00181A30(ctx);
    if (mode != 0u) return;
    const uint32_t orig = ctx.gpr[2].u32[0];
    uint8_t* src = rdram_ptr(ctx, orig, 32u);
    uint8_t* dst = rdram_ptr(ctx, kOptTopItemsAddr, kOptTopCount * 8u);
    if (!src || !dst) return;
    std::memcpy(dst, src, 24u);
    ps2::mem::write32(ctx, kOptTopItemsAddr + 24u, 0u);
    ps2::mem::write32(ctx, kOptTopItemsAddr + 28u, kOptStrIdTitle);
    std::memcpy(dst + 32u, src + 24u, 8u);
    ctx.gpr[2].s64[0] = static_cast<int64_t>(static_cast<int32_t>(kOptTopItemsAddr));
}

EE_FUNC(sub_00181A90) {
    const uint32_t mode = ctx.gpr[4].u32[0];
    if (mode == 0u) {
        ctx.gpr[2].s64[0] = static_cast<int64_t>(kOptTopCount);
        return;
    }
    if (mode == kOptModeRecomp || (g_creating_recomp_frame && mode == 2u)) {
        ctx.gpr[2].s64[0] = static_cast<int64_t>(kOptSubCount);
        return;
    }
    __imp__sub_00181A90(ctx);
}

EE_FUNC(sub_0012FD60) {
    const uint32_t str_id = ctx.gpr[4].u32[0];
    if (str_id == kOptStrIdTitle || (g_recomp_title_override && str_id == 106u)) {
        if (const uint32_t addr = write_pool_string(ctx, 0u, "RECOMP SETTINGS")) {
            ctx.gpr[2].s64[0] = static_cast<int64_t>(static_cast<int32_t>(addr));
            return;
        }
    }
    if (str_id >= kOptStrIdRowBase && str_id < kOptStrIdRowBase + kOptSubValueCount) {
        const uint32_t row = str_id - kOptStrIdRowBase;
        if (const uint32_t addr = write_pool_string(ctx, 1u + row, kRecompRowNames[row])) {
            ctx.gpr[2].s64[0] = static_cast<int64_t>(static_cast<int32_t>(addr));
            return;
        }
    }
    if (str_id >= kOptStrIdValBase && str_id < kOptStrIdValBase + kOptSubValueCount * 16u) {
        const uint32_t rel = str_id - kOptStrIdValBase;
        const uint32_t row = rel / 16u;
        const uint32_t choice = rel % 16u;
        if (choice < 12u) {
            if (const uint32_t addr = write_pool_string(ctx, 16u + row * 12u + choice, recomp_choice_label(row, choice))) {
                ctx.gpr[2].s64[0] = static_cast<int64_t>(static_cast<int32_t>(addr));
                return;
            }
        }
    }
    __imp__sub_0012FD60(ctx);
}

EE_FUNC(sub_00182CA0) {
    const uint32_t frame = ctx.gpr[4].u32[0];
    uint32_t ui = 0u;
    uint32_t orig_idx = 0u;
    bool remapped = false;
    if (frame != 0u) {
        ui = ps2::mem::read32(ctx, frame + 24u);
        if (ui != 0u) {
            orig_idx = ps2::mem::read32(ctx, ui + 24u);
            if (orig_idx == kOptRecompIdx) {
                ps2::mem::write32(ctx, ui + 24u, 0u);
                remapped = true;
            } else if (orig_idx == kOptSaveExitIdx) {
                ps2::mem::write32(ctx, ui + 24u, 3u);
                remapped = true;
            }
        }
    }
    __imp__sub_00182CA0(ctx);
    if (remapped) {
        ps2::mem::write32(ctx, ui + 24u, orig_idx);
    }
}

EE_FUNC(sub_00182180) {
    const uint32_t seq = ctx.gpr[4].u32[0];
    if (seq != 0u && ps2::mem::read32(ctx, seq + 20u) == 0u) {
        const uint32_t idx = ctx.gpr[5].u32[0];
        if (idx == kOptRecompIdx) {
            g_creating_recomp_frame = true;
            ctx.gpr[5].s64[0] = 1;
            __imp__sub_00182180(ctx);
            g_creating_recomp_frame = false;
            ps2::mem::write32(ctx, seq + 20u, kOptModeRecomp);
            return;
        }
        if (idx == kOptSaveExitIdx) {
            ctx.gpr[5].s64[0] = 3;
        }
    }
    __imp__sub_00182180(ctx);
}

EE_FUNC(sub_00182440) {
    const uint32_t seq = ctx.gpr[4].u32[0];
    const bool from_recomp = (seq != 0u && ps2::mem::read32(ctx, seq + 20u) == kOptModeRecomp);
    if (from_recomp) {
        ps2::mem::write32(ctx, seq + 20u, 3u);
    }
    __imp__sub_00182440(ctx);
    if (from_recomp) {
        const uint64_t ret = ctx.gpr[2].u64[0];
        const uint64_t saved_ra = ctx.gpr[31].u64[0];
        const uint32_t top_frame = ps2::mem::read32(ctx, seq + 12u);
        if (top_frame != 0u) {
            ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(top_frame));
            ctx.gpr[5].s64[0] = static_cast<int64_t>(kOptRecompIdx);
            ps2::call_indirect(ctx, 0x00182554u, 0x001302B0u);
        }
        ctx.gpr[2].u64[0] = ret;
        ctx.gpr[31].u64[0] = saved_ra;
    }
}

EE_FUNC(sub_00183260) {
    if (!g_creating_recomp_frame || ctx.gpr[5].u32[0] != 2u) {
        __imp__sub_00183260(ctx);
        return;
    }
    g_recomp_title_override = true;
    __imp__sub_00183260(ctx);
    g_recomp_title_override = false;
    const uint32_t frame = ctx.gpr[2].u32[0];
    if (frame == 0u) return;
    ps2::mem::write32(ctx, frame + 52u, kOptModeRecomp);
    const uint32_t params = ps2::mem::read32(ctx, frame + 56u);
    if (params != 0u) {
        for (uint32_t i = 0u; i < kOptSubCount; ++i) {
            ps2::mem::write32(ctx, params + i * 8u, kOptParamBase + i);
            ps2::mem::write32(ctx, params + i * 8u + 4u, 0u);
        }
    }
    sync_recomp_sub_items(ctx);
    sync_recomp_wind_tables(ctx);
}

EE_FUNC(sub_001847B0) {
    const uint32_t frame = ctx.gpr[4].u32[0];
    if (frame != 0u && ps2::mem::read32(ctx, frame + 52u) == kOptModeRecomp) {
        ps2::mem::write32(ctx, ctx.gpr[5].u32[0], kOptSubCount);
        ps2::mem::write32(ctx, ctx.gpr[6].u32[0], kOptSubValueCount);
        return;
    }
    __imp__sub_001847B0(ctx);
}

EE_FUNC(sub_00185A60) {
    const uint32_t param = ctx.gpr[4].u32[0];
    if (param >= kOptParamBase && param < kOptParamBase + kOptSubValueCount) {
        sync_recomp_wind_tables(ctx);
        const uint32_t addr = kOptWindListAddr + (param - kOptParamBase) * 8u;
        ctx.gpr[2].s64[0] = static_cast<int64_t>(static_cast<int32_t>(addr));
        return;
    }
    __imp__sub_00185A60(ctx);
}

EE_FUNC(sub_00185150) {
    const uint32_t param = ctx.gpr[5].u32[0];
    if (param >= kOptParamBase && param < kOptParamBase + kOptSubValueCount) {
        ctx.gpr[2].s64[0] = static_cast<int64_t>(recomp_get_index(param - kOptParamBase));
        return;
    }
    __imp__sub_00185150(ctx);
}

EE_FUNC(sub_00184C00) {
    const uint32_t frame = ctx.gpr[4].u32[0];
    if (frame == 0u || ps2::mem::read32(ctx, frame + 52u) != kOptModeRecomp) {
        __imp__sub_00184C00(ctx);
        return;
    }
    const uint64_t saved_ra = ctx.gpr[31].u64[0];
    const uint32_t ui = ps2::mem::read32(ctx, frame + 24u);
    if (ui == 0u) {
        ctx.gpr[31].u64[0] = saved_ra;
        return;
    }
    const uint32_t row = ps2::mem::read32(ctx, ui + 24u);
    if (row == 10u) {
        app::menu::RestoreDefaults();
        sync_recomp_sub_items(ctx);
        sync_recomp_wind_tables(ctx);
        ctx.gpr[31].u64[0] = saved_ra;
        return;
    }
    if (row == 11u) {
        app::Save();
        const uint32_t vt = ps2::mem::read32(ctx, frame);
        const uint32_t fn = ps2::mem::read32(ctx, vt + 32u);
        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(frame));
        ps2::call_indirect(ctx, 0x00184D70u, fn);
        ctx.gpr[31].u64[0] = saved_ra;
        return;
    }
    if (row >= kOptSubValueCount) {
        ctx.gpr[31].u64[0] = saved_ra;
        return;
    }

    sync_recomp_wind_tables(ctx);
    const uint32_t old_items = ps2::mem::read32(ctx, frame + 64u);
    if (old_items != 0u) {
        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(old_items));
        ps2::call_indirect(ctx, 0x00184DC8u, 0x00100210u);
        ps2::mem::write32(ctx, frame + 64u, 0u);
    }

    const uint32_t param_id = kOptParamBase + row;
    const uint32_t choice_count = recomp_choice_count(row);
    ctx.gpr[4].s64[0] = static_cast<int64_t>(choice_count << 3);
    ps2::call_indirect(ctx, 0x00184DE0u, 0x001001F0u);
    const uint32_t win_items = ctx.gpr[2].u32[0];
    ps2::mem::write32(ctx, frame + 64u, win_items);

    ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(frame));
    ctx.gpr[5].s64[0] = static_cast<int64_t>(static_cast<int32_t>(win_items));
    ctx.gpr[6].s64[0] = static_cast<int64_t>(static_cast<int32_t>(param_id));
    ps2::call_indirect(ctx, 0x00184DF4u, 0x00185250u);

    ctx.gpr[4].s64[0] = 144;
    ps2::call_indirect(ctx, 0x00184E4Cu, 0x001001E0u);
    uint32_t win = ctx.gpr[2].u32[0];
    if (win != 0u) {
        const uint32_t cur_idx = recomp_get_index(row);
        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(win));
        ctx.gpr[5].s64[0] = static_cast<int64_t>(static_cast<int32_t>(win_items));
        ctx.gpr[6].s64[0] = static_cast<int64_t>(choice_count);
        ctx.gpr[7].s64[0] = static_cast<int64_t>(cur_idx);
        ctx.gpr[8].s64[0] = static_cast<int64_t>(static_cast<int32_t>(param_id));
        ps2::call_indirect(ctx, 0x00184E6Cu, 0x00185A80u);
        win = ctx.gpr[2].u32[0];
    }
    ps2::mem::write32(ctx, frame + 136u, win);
    if (win != 0u) {
        const uint32_t vt = ps2::mem::read32(ctx, win);
        const uint32_t init_fn = ps2::mem::read32(ctx, vt + 16u);
        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(win));
        ps2::call_indirect(ctx, 0x00184E84u, init_fn);
    }
    ps2::mem::write32(ctx, ui + 36u, 0u);
    ctx.gpr[31].u64[0] = saved_ra;
}

EE_FUNC(sub_00184EB0) {
    const uint32_t frame = ctx.gpr[4].u32[0];
    if (frame == 0u || ps2::mem::read32(ctx, frame + 52u) != kOptModeRecomp) {
        __imp__sub_00184EB0(ctx);
        return;
    }
    const uint64_t saved_ra = ctx.gpr[31].u64[0];
    const uint32_t win = ps2::mem::read32(ctx, frame + 136u);
    if (win == 0u) {
        ctx.gpr[31].u64[0] = saved_ra;
        return;
    }
    const uint32_t vt = ps2::mem::read32(ctx, win);
    ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(win));
    ps2::call_indirect(ctx, 0x00184ED8u, ps2::mem::read32(ctx, vt + 52u));
    const bool decided = (ctx.gpr[2].u64[0] != 0ull);
    uint32_t chosen = 0u;
    if (decided) {
        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(win));
        ps2::call_indirect(ctx, 0x00184F20u, ps2::mem::read32(ctx, vt + 48u));
        chosen = ctx.gpr[2].u32[0];
    }
    ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(win));
    ctx.gpr[5].s64[0] = 1;
    ps2::call_indirect(ctx, 0x00184F48u, ps2::mem::read32(ctx, vt + 8u));
    ps2::mem::write32(ctx, frame + 136u, 0u);

    if (decided) {
        const uint32_t ui = ps2::mem::read32(ctx, frame + 24u);
        if (ui != 0u) {
            const uint32_t row = ps2::mem::read32(ctx, ui + 24u);
            if (row < kOptSubValueCount) {
                recomp_apply_choice(ctx, row, chosen);
            }
        }
    }
    ctx.gpr[31].u64[0] = saved_ra;
}

EE_FUNC(sub_001854F0) {
    const uint32_t frame = ctx.gpr[4].u32[0];
    if (frame != 0u && ps2::mem::read32(ctx, frame + 52u) == kOptModeRecomp) {
        return;
    }
    __imp__sub_001854F0(ctx);
}

EE_FUNC(sub_00182DB0) {
    const uint32_t frame = ctx.gpr[4].u32[0];
    if (frame == 0u) {
        __imp__sub_00182DB0(ctx);
        return;
    }
    const uint64_t saved_ra = ctx.gpr[31].u64[0];
    const uint32_t g_opt = ps2::mem::read32(ctx, 5373952u + 26392u);
    if (g_opt == 0u) {
        ctx.gpr[31].u64[0] = saved_ra;
        return;
    }

    const uint32_t title_font = ps2::mem::read32(ctx, g_opt + 224u);
    if (title_font != 0u) {
        ctx.gpr[4].s64[0] = 0;
        ps2::call_indirect(ctx, 0x00182DECu, 0x00227A50u);
        ps2::mem::write128(ctx, title_font + 48u, ps2::mem::read128(ctx, ctx.gpr[2].u32[0]));
        const uint32_t anim_arr = ps2::mem::read32(ctx, frame + 52u);
        const uint32_t anim0 = ps2::mem::read32(ctx, anim_arr);
        const float alpha_f = std::bit_cast<float>(ps2::mem::read32(ctx, anim0 + 12u));
        ps2::mem::write32(ctx, title_font + 60u, static_cast<uint32_t>(static_cast<int32_t>(alpha_f)));

        ctx.gpr[4].s64[0] = 210;
        ps2::call_indirect(ctx, 0x00182E14u, 0x0012FD60u);
        ps2::mem::write32(ctx, title_font + 352u, ctx.gpr[2].u32[0]);
        ps2::mem::write32(ctx, title_font + 356u, 0u);
        const uint32_t one_bits = std::bit_cast<uint32_t>(1.0f);
        ps2::mem::write32(ctx, title_font + 16u, one_bits);
        ps2::mem::write32(ctx, title_font + 20u, ps2::mem::read32(ctx, 4587520u + 12384u));
        ps2::mem::write32(ctx, title_font + 24u, one_bits);
        {
            const uint32_t vt = ps2::mem::read32(ctx, title_font + 176u);
            const uint32_t fn = ps2::mem::read32(ctx, vt + 32u);
            ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(title_font));
            ctx.fpr[12] = std::bit_cast<uint32_t>(30.0f);
            ctx.fpr[13] = std::bit_cast<uint32_t>(92.0f);
            ctx.fpr[14] = std::bit_cast<uint32_t>(static_cast<float>(0x00FFFFFFu));
            ps2::call_indirect(ctx, 0x00182E5Cu, fn);
        }
        {
            const uint32_t vt = ps2::mem::read32(ctx, title_font + 176u);
            const uint32_t fn = ps2::mem::read32(ctx, vt + 12u);
            ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(title_font));
            ps2::call_indirect(ctx, 0x00182E6Cu, fn);
        }
    }

    const uint32_t font_main = ps2::mem::read32(ctx, g_opt + 440u);
    const uint32_t font_glow = ps2::mem::read32(ctx, g_opt + 444u);
    const uint32_t items = ps2::mem::read32(ctx, frame + 28u);
    const uint32_t count = ps2::mem::read32(ctx, frame + 32u);
    const uint32_t ui = ps2::mem::read32(ctx, frame + 24u);
    if (font_main == 0u || items == 0u || ui == 0u) {
        ctx.gpr[31].u64[0] = saved_ra;
        return;
    }

    const uint32_t anim_arr = ps2::mem::read32(ctx, frame + 52u);
    const uint32_t anim1 = ps2::mem::read32(ctx, anim_arr + 4u);
    const uint32_t alpha_u = static_cast<uint32_t>(static_cast<int32_t>(
        std::bit_cast<float>(ps2::mem::read32(ctx, anim1 + 12u))));
    const uint32_t one_bits = std::bit_cast<uint32_t>(1.0f);
    const uint32_t two_bits = std::bit_cast<uint32_t>(2.0f);
    ps2::mem::write32(ctx, font_main + 300u, alpha_u);
    ps2::mem::write32(ctx, font_main + 60u, alpha_u);
    ps2::mem::write32(ctx, font_main + 16u, one_bits);
    ps2::mem::write32(ctx, font_main + 20u, one_bits);
    ps2::mem::write32(ctx, font_main + 24u, one_bits);
    ps2::mem::write32(ctx, font_main + 304u, two_bits);
    ps2::mem::write32(ctx, font_main + 308u, two_bits);
    ps2::mem::write32(ctx, font_main + 312u, 0u);
    ps2::mem::write32(ctx, font_main + 316u, one_bits);

    const uint32_t selected = ps2::mem::read32(ctx, ui + 24u);
    const uint32_t z_bits = std::bit_cast<uint32_t>(static_cast<float>(0x0015464Fu));
    const uint32_t x_bits = std::bit_cast<uint32_t>(30.0f);
    const float start_y = (count > 4u) ? 158.0f : 170.0f;

    for (uint32_t i = 0u; i < count; ++i) {
        const uint32_t item = items + (i << 3);
        const uint32_t str_id = ps2::mem::read32(ctx, item + 4u);
        const uint8_t disabled = ps2::mem::read8(ctx, item);
        const float y = start_y + 27.0f * static_cast<float>(i);
        const uint32_t y_bits = std::bit_cast<uint32_t>(y);

        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(str_id));
        ps2::call_indirect(ctx, 0x00182F04u, 0x0012FD60u);
        const uint32_t str_ptr = ctx.gpr[2].u32[0];

        ps2::mem::write32(ctx, font_main + 352u, str_ptr);
        ps2::mem::write32(ctx, font_main + 356u, 0u);
        {
            const uint32_t vt = ps2::mem::read32(ctx, font_main + 176u);
            const uint32_t fn = ps2::mem::read32(ctx, vt + 32u);
            ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font_main));
            ctx.fpr[12] = x_bits;
            ctx.fpr[13] = y_bits;
            ctx.fpr[14] = z_bits;
            ps2::call_indirect(ctx, 0x00182F30u, fn);
        }

        ctx.gpr[4].s64[0] = disabled ? 2 : 0;
        ps2::call_indirect(ctx, 0x00182F78u, 0x00227A50u);
        const uint32_t col = ctx.gpr[2].u32[0];
        ps2::mem::write32(ctx, font_main + 48u, ps2::mem::read32(ctx, col));
        ps2::mem::write32(ctx, font_main + 52u, ps2::mem::read32(ctx, col + 4u));
        ps2::mem::write32(ctx, font_main + 56u, ps2::mem::read32(ctx, col + 8u));

        if (i == selected && font_glow != 0u) {
            if (ps2::mem::read32(ctx, frame + 8u) == 2u) {
                ps2::mem::write128(ctx, font_glow + 48u, ps2::mem::read128(ctx, frame + 144u));
            } else {
                ps2::mem::write32(ctx, font_glow + 48u, ps2::mem::read32(ctx, frame + 144u));
                ps2::mem::write32(ctx, font_glow + 52u, ps2::mem::read32(ctx, frame + 148u));
                ps2::mem::write32(ctx, font_glow + 56u, ps2::mem::read32(ctx, frame + 152u));
                ps2::mem::write32(ctx, font_glow + 60u, alpha_u);
            }

            const float sx = std::bit_cast<float>(ps2::mem::read32(ctx, font_main + 16u));
            const float sy = std::bit_cast<float>(ps2::mem::read32(ctx, font_main + 20u));
            const float sz = std::bit_cast<float>(ps2::mem::read32(ctx, font_main + 24u));
            ps2::mem::write32(ctx, font_glow + 16u, std::bit_cast<uint32_t>(sx));
            ps2::mem::write32(ctx, font_glow + 20u, std::bit_cast<uint32_t>(sy * 2.0f));
            ps2::mem::write32(ctx, font_glow + 24u, std::bit_cast<uint32_t>(sz));
            ps2::mem::write32(ctx, font_glow + 352u, str_ptr);
            ps2::mem::write32(ctx, font_glow + 356u, 0u);
            {
                const uint32_t vt = ps2::mem::read32(ctx, font_glow + 176u);
                const uint32_t fn = ps2::mem::read32(ctx, vt + 32u);
                ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font_glow));
                ctx.fpr[12] = x_bits;
                ctx.fpr[13] = y_bits;
                ctx.fpr[14] = z_bits;
                ps2::call_indirect(ctx, 0x0018305Cu, fn);
            }
            {
                const uint32_t vt = ps2::mem::read32(ctx, font_glow + 176u);
                const uint32_t fn = ps2::mem::read32(ctx, vt + 12u);
                ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font_glow));
                ps2::call_indirect(ctx, 0x0018306Cu, fn);
            }
            {
                const uint32_t vt = ps2::mem::read32(ctx, font_main + 176u);
                const uint32_t fn = ps2::mem::read32(ctx, vt + 12u);
                ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font_main));
                ps2::call_indirect(ctx, 0x0018307Cu, fn);
            }
        } else {
            {
                const uint32_t vt = ps2::mem::read32(ctx, font_main + 176u);
                const uint32_t fn = ps2::mem::read32(ctx, vt + 68u);
                ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font_main));
                ctx.gpr[5].s64[0] = 1;
                ctx.gpr[6].s64[0] = 0;
                ctx.gpr[7].s64[0] = -1;
                ctx.gpr[8].s64[0] = 2;
                ps2::call_indirect(ctx, 0x001830A4u, fn);
            }
            {
                const uint32_t vt = ps2::mem::read32(ctx, font_main + 176u);
                const uint32_t fn = ps2::mem::read32(ctx, vt + 68u);
                ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font_main));
                ctx.gpr[5].s64[0] = 1;
                ctx.gpr[6].s64[0] = 0;
                ctx.gpr[7].s64[0] = -1;
                ctx.gpr[8].s64[0] = 0;
                ps2::call_indirect(ctx, 0x001830C4u, fn);
            }
        }
    }
    ctx.gpr[31].u64[0] = saved_ra;
}
