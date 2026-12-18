#include "app/app.h"
#include "app/menu.h"
#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"
#include "game/camera.h"
#include "game/crowd.h"
#include "game/flash.h"
#include "game/rdram.h"
#include "gpu/texture_dumper.h"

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
constexpr uint32_t kOptStrPoolAddr = 0x000F8800u;
constexpr uint32_t kOptStrStride = 32u;

constexpr uint32_t kOptStrIdTitle = 0x7FFF0000u;
constexpr uint32_t kOptStrIdRowBase = 0x7FFF0001u;
constexpr uint32_t kOptStrIdValBase = 0x7FFF0100u;

constexpr uint32_t kOptRecompIdx = 3u;
constexpr uint32_t kOptSaveExitIdx = 4u;
constexpr uint32_t kOptTopCount = 5u;

enum class RowKind : uint8_t {
    DisplayMode,
    Resolution,
    Scale,
    RenderPercent,
    Aspect,
    Filter,
    AntiAliasing,
    Vsync,
    FrameSkip,
    FpsCap,
    DebugOverlay,
    Renderer,
    CustomTextures,
    MaxTextureSize,
    CameraFov,
    Crowd,
    CameraFlash,
    Volume,
};

struct RowDef {
    RowKind kind;
    const char* label;
};

#if defined(__ANDROID__)
constexpr RowDef kRecompRows[] = {
    {RowKind::RenderPercent,  "RENDER RESOLUTION"},
    {RowKind::Aspect,         "ASPECT RATIO"},
    {RowKind::Filter,         "SCALING FILTER"},
    {RowKind::AntiAliasing,   "ANTI-ALIASING"},
    {RowKind::Vsync,          "VERTICAL SYNC"},
    {RowKind::FrameSkip,      "FRAME SKIP"},
    {RowKind::DebugOverlay,   "DEBUG OVERLAY"},
    {RowKind::CustomTextures, "CUSTOM TEXTURES"},
    {RowKind::MaxTextureSize, "MAX TEXTURE SIZE"},
    {RowKind::CameraFov,      "CAMERA FOV"},
    {RowKind::Crowd,          "CROWD"},
    {RowKind::CameraFlash,    "CAMERA FLASH"},
    {RowKind::Volume,         "MASTER VOLUME"},
};
#else
constexpr RowDef kRecompRows[] = {
    {RowKind::DisplayMode,    "DISPLAY MODE"},
    {RowKind::Resolution,     "RESOLUTION"},
    {RowKind::Scale,          "RENDER SCALE"},
    {RowKind::Aspect,         "ASPECT RATIO"},
    {RowKind::Filter,         "SCALING FILTER"},
    {RowKind::AntiAliasing,   "ANTI-ALIASING"},
    {RowKind::Vsync,          "VERTICAL SYNC"},
    {RowKind::FrameSkip,      "FRAME SKIP"},
    {RowKind::FpsCap,         "MAX FRAME RATE"},
    {RowKind::DebugOverlay,   "DEBUG OVERLAY"},
    {RowKind::Renderer,       "RENDERER"},
    {RowKind::CustomTextures, "CUSTOM TEXTURES"},
    {RowKind::MaxTextureSize, "MAX TEXTURE SIZE"},
    {RowKind::CameraFov,      "CAMERA FOV"},
    {RowKind::Crowd,          "CROWD"},
    {RowKind::CameraFlash,    "CAMERA FLASH"},
};
#endif

constexpr uint32_t kOptModeRecomp = 4u;
constexpr uint32_t kOptSubValueCount = static_cast<uint32_t>(sizeof(kRecompRows) / sizeof(kRecompRows[0]));
constexpr uint32_t kOptSubCount = kOptSubValueCount + 2u;
constexpr uint32_t kOptParamBase = 100u;
constexpr uint32_t kOptStrIdDefault = 119u;
constexpr uint32_t kOptStrIdDecision = 91u;

constexpr const char* kDisplayModeLabels[] = {"FULLSCREEN", "BORDERLESS", "WINDOWED"};
constexpr float kScaleValues[] = {1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 4.5f, 5.0f, 6.0f};
constexpr const char* kScaleLabels[] = {"1X", "1.5X", "2X", "2.5X", "3X", "3.5X", "4X", "4.5X", "5X", "6X"};
constexpr uint32_t kScaleCount = static_cast<uint32_t>(sizeof(kScaleValues) / sizeof(kScaleValues[0]));
constexpr uint32_t kRenderPctValues[] = {35u, 50u, 60u, 70u, 75u, 80u, 90u, 100u, 125u, 150u};
constexpr const char* kRenderPctLabels[] = {"35%", "50%", "60%", "70%", "75%", "80%", "90%", "100%", "125%", "150%"};
constexpr uint32_t kRenderPctCount = static_cast<uint32_t>(sizeof(kRenderPctValues) / sizeof(kRenderPctValues[0]));
constexpr uint32_t kMaxTexValues[] = {0u, 1024u, 512u};
constexpr const char* kMaxTexLabels[] = {"FULL", "1024", "512"};
constexpr uint32_t kMaxTexCount = static_cast<uint32_t>(sizeof(kMaxTexValues) / sizeof(kMaxTexValues[0]));
constexpr const char* kAspectLabels[] = {"4:3", "16:9", "FULLSCREEN"};
constexpr const char* kFilterLabels[] = {"NEAREST", "BILINEAR", "CAS", "FSR 1"};
constexpr const char* kAaLabels[] = {"OFF", "FXAA", "SMAA", "MSAA 2X", "MSAA 4X", "MSAA 2X+FXAA", "MSAA 4X+SMAA"};
constexpr uint32_t kAaCount = static_cast<uint32_t>(sizeof(kAaLabels) / sizeof(kAaLabels[0]));
constexpr const char* kOnOffLabels[] = {"ON", "OFF"};
constexpr const char* kFrameSkipLabels[] = {"OFF", "AUTO"};
constexpr const char* kDebugOverlayLabels[] = {"OFF", "MINIMAL", "FULL"};
constexpr uint32_t kFpsValues[] = {60u, 120u, 144u, 240u, app::kFpsCapRefresh, 0u};
constexpr const char* kFpsLabels[] = {"60 FPS", "120 FPS", "144 FPS", "240 FPS", "REFRESH", "UNLIMITED"};
constexpr app::Renderer kRendererValues[] = {app::Renderer::D3D12, app::Renderer::D3D11, app::Renderer::Vulkan};
constexpr const char* kRendererLabels[] = {"D3D12", "D3D11", "VULKAN"};
constexpr float kFovValues[] = {0.75f, 0.85f, 0.90f, 0.95f, 1.00f, 1.05f, 1.10f, 1.15f, 1.25f, 1.40f};
constexpr const char* kFovLabels[] = {"75%", "85%", "90%", "95%", "100%", "105%", "110%", "115%", "125%", "140%"};
constexpr uint32_t kFovCount = static_cast<uint32_t>(sizeof(kFovValues) / sizeof(kFovValues[0]));
constexpr int kVolumeSteps[] = {0, 20, 40, 60, 80, 100};
constexpr const char* kVolumeLabels[] = {"MUTE", "20%", "40%", "60%", "80%", "100%"};

bool g_creating_recomp_frame = false;
bool g_recomp_title_override = false;
std::vector<app::Mode> g_res_modes;
std::vector<std::string> g_res_labels;

uint32_t write_pool_string(ps2::CpuContext& ctx, uint32_t slot, const char* text) {
    const uint32_t addr = kOptStrPoolAddr + slot * kOptStrStride;
    uint8_t* dst = hctp::rdram_ptr(ctx, addr, kOptStrStride);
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
    if (row >= kOptSubValueCount) return 0u;
    switch (kRecompRows[row].kind) {
        case RowKind::DisplayMode:  return 3u;
        case RowKind::Resolution:
            if (g_res_modes.empty()) refresh_resolution_choices();
            return static_cast<uint32_t>(g_res_modes.size());
        case RowKind::Scale:          return kScaleCount;
        case RowKind::RenderPercent:  return kRenderPctCount;
        case RowKind::Aspect:         return 3u;
        case RowKind::Filter:         return 4u;
        case RowKind::AntiAliasing:   return kAaCount;
        case RowKind::Vsync:          return 2u;
        case RowKind::FrameSkip:      return 2u;
        case RowKind::FpsCap:         return 6u;
        case RowKind::DebugOverlay:   return 3u;
        case RowKind::Renderer:       return 3u;
        case RowKind::CustomTextures: return 2u;
        case RowKind::MaxTextureSize: return kMaxTexCount;
        case RowKind::CameraFov:      return kFovCount;
        case RowKind::Crowd:          return 2u;
        case RowKind::CameraFlash:    return 2u;
        case RowKind::Volume:         return 6u;
    }
    return 0u;
}

const char* recomp_choice_label(uint32_t row, uint32_t choice) {
    if (row >= kOptSubValueCount) return "";
    switch (kRecompRows[row].kind) {
        case RowKind::DisplayMode:  return choice < 3u ? kDisplayModeLabels[choice] : "";
        case RowKind::Resolution:
            if (g_res_labels.empty()) refresh_resolution_choices();
            return choice < g_res_labels.size() ? g_res_labels[choice].c_str() : "";
        case RowKind::Scale:          return choice < kScaleCount ? kScaleLabels[choice] : "";
        case RowKind::RenderPercent:  return choice < kRenderPctCount ? kRenderPctLabels[choice] : "";
        case RowKind::Aspect:         return choice < 3u ? kAspectLabels[choice] : "";
        case RowKind::Filter:         return choice < 4u ? kFilterLabels[choice] : "";
        case RowKind::AntiAliasing:   return choice < kAaCount ? kAaLabels[choice] : "";
        case RowKind::Vsync:          return choice < 2u ? kOnOffLabels[choice] : "";
        case RowKind::FrameSkip:      return choice < 2u ? kFrameSkipLabels[choice] : "";
        case RowKind::FpsCap:         return choice < 6u ? kFpsLabels[choice] : "";
        case RowKind::DebugOverlay:   return choice < 3u ? kDebugOverlayLabels[choice] : "";
        case RowKind::Renderer:       return choice < 3u ? kRendererLabels[choice] : "";
        case RowKind::CustomTextures: return choice < 2u ? kOnOffLabels[choice] : "";
        case RowKind::MaxTextureSize: return choice < kMaxTexCount ? kMaxTexLabels[choice] : "";
        case RowKind::CameraFov:      return choice < kFovCount ? kFovLabels[choice] : "";
        case RowKind::Crowd:          return choice < 2u ? kOnOffLabels[choice] : "";
        case RowKind::CameraFlash:    return choice < 2u ? kOnOffLabels[choice] : "";
        case RowKind::Volume:         return choice < 6u ? kVolumeLabels[choice] : "";
    }
    return "";
}

uint32_t recomp_get_index(uint32_t row) {
    if (row >= kOptSubValueCount) return 0u;
    const app::Settings& s = app::Get();
    switch (kRecompRows[row].kind) {
        case RowKind::DisplayMode:
            return static_cast<uint32_t>(std::clamp(static_cast<int>(s.display_mode), 0, 2));
        case RowKind::Resolution: {
            if (g_res_modes.empty()) refresh_resolution_choices();
            if (s.width == 0u || s.height == 0u) return 0u;
            for (uint32_t i = 1u; i < g_res_modes.size(); ++i) {
                if (g_res_modes[i].width == s.width && g_res_modes[i].height == s.height) return i;
            }
            return 0u;
        }
        case RowKind::Scale: {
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
        case RowKind::RenderPercent: {
            uint32_t best = 0u;
            int best_d = 10000;
            for (uint32_t i = 0u; i < kRenderPctCount; ++i) {
                const int d = std::abs(static_cast<int>(kRenderPctValues[i]) - static_cast<int>(s.render_percent));
                if (d < best_d) {
                    best_d = d;
                    best = i;
                }
            }
            return best;
        }
        case RowKind::Aspect:
            return std::min(s.aspect_mode, 2u);
        case RowKind::Filter:
            return std::min(s.filter_mode, 3u);
        case RowKind::AntiAliasing:
            return std::min(s.anti_aliasing, kAaCount - 1u);
        case RowKind::Vsync:
            return s.vsync ? 0u : 1u;
        case RowKind::FrameSkip:
            return std::min(s.frame_skip, 1u);
        case RowKind::FpsCap: {
            for (uint32_t i = 0u; i < 6u; ++i) {
                if (kFpsValues[i] == s.fps_cap) return i;
            }
            return 0u;
        }
        case RowKind::DebugOverlay:
            return std::min(s.debug_overlay, 2u);
        case RowKind::Renderer:
            for (uint32_t i = 0u; i < 3u; ++i) {
                if (kRendererValues[i] == s.renderer) return i;
            }
            return 0u;
        case RowKind::CustomTextures:
            return s.custom_textures ? 0u : 1u;
        case RowKind::MaxTextureSize:
            for (uint32_t i = 0u; i < kMaxTexCount; ++i) {
                if (kMaxTexValues[i] == s.texture_max_size) return i;
            }
            return 0u;
        case RowKind::CameraFov: {
            uint32_t best = 0u;
            float best_d = 1e9f;
            for (uint32_t i = 0u; i < kFovCount; ++i) {
                const float d = std::fabs(kFovValues[i] - hctp::g_cam_fov);
                if (d < best_d) {
                    best_d = d;
                    best = i;
                }
            }
            return best;
        }
        case RowKind::Crowd:
            return hctp::g_show_crowd ? 0u : 1u;
        case RowKind::CameraFlash:
            return hctp::g_camera_flash ? 0u : 1u;
        case RowKind::Volume: {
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
    }
    return 0u;
}

void sync_recomp_sub_items(ps2::CpuContext& ctx) {
    refresh_resolution_choices();
    const bool borderless = app::Get().display_mode == app::DisplayMode::Borderless;
    for (uint32_t i = 0u; i < kOptSubValueCount; ++i) {
        const uint32_t disabled = (kRecompRows[i].kind == RowKind::Resolution && borderless) ? 1u : 0u;
        ps2::mem::write32(ctx, kOptSubItemsAddr + i * 8u, disabled);
        ps2::mem::write32(ctx, kOptSubItemsAddr + i * 8u + 4u, kOptStrIdRowBase + i);
    }
    ps2::mem::write32(ctx, kOptSubItemsAddr + kOptSubValueCount * 8u, 0u);
    ps2::mem::write32(ctx, kOptSubItemsAddr + kOptSubValueCount * 8u + 4u, kOptStrIdDefault);
    ps2::mem::write32(ctx, kOptSubItemsAddr + (kOptSubValueCount + 1u) * 8u, 0u);
    ps2::mem::write32(ctx, kOptSubItemsAddr + (kOptSubValueCount + 1u) * 8u + 4u, kOptStrIdDecision);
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
    if (row >= kOptSubValueCount) return;
    app::Settings& s = app::Get();
    switch (kRecompRows[row].kind) {
        case RowKind::DisplayMode:
            if (choice < 3u) {
                s.display_mode = static_cast<app::DisplayMode>(choice);
                sync_recomp_sub_items(ctx);
                app::ApplyDisplay();
                app::Save();
            }
            break;
        case RowKind::Resolution:
            if (choice < g_res_modes.size()) {
                s.width = g_res_modes[choice].width;
                s.height = g_res_modes[choice].height;
                app::ApplyDisplay();
                app::Save();
            }
            break;
        case RowKind::Scale:
            if (choice < kScaleCount) {
                s.resolution_scale = kScaleValues[choice];
                app::Save();
            }
            break;
        case RowKind::RenderPercent:
            if (choice < kRenderPctCount) {
                s.render_percent = kRenderPctValues[choice];
                app::Save();
            }
            break;
        case RowKind::Aspect:
            if (choice < 3u) {
                s.aspect_mode = choice;
                app::Save();
            }
            break;
        case RowKind::Filter:
            if (choice < 4u) {
                s.filter_mode = choice;
                app::Save();
            }
            break;
        case RowKind::AntiAliasing:
            if (choice < kAaCount) {
                s.anti_aliasing = choice;
                app::Save();
            }
            break;
        case RowKind::Vsync:
            s.vsync = (choice == 0u);
            app::Save();
            break;
        case RowKind::FrameSkip:
            if (choice < 2u) {
                s.frame_skip = choice;
                app::Save();
            }
            break;
        case RowKind::FpsCap:
            if (choice < 6u) {
                s.fps_cap = kFpsValues[choice];
                app::Save();
            }
            break;
        case RowKind::DebugOverlay:
            if (choice < 3u) {
                s.debug_overlay = choice;
                app::Save();
            }
            break;
        case RowKind::Renderer:
            if (choice < 3u && kRendererValues[choice] != s.renderer) {
                app::RequestRendererSwitch(kRendererValues[choice]);
            }
            break;
        case RowKind::CustomTextures:
            s.custom_textures = (choice == 0u);
            app::Save();
            ps2::gpu::TextureStore::instance().notify_settings_changed();
            break;
        case RowKind::MaxTextureSize:
            if (choice < kMaxTexCount) {
                ps2::gpu::TextureStore::instance().set_max_texture_size(kMaxTexValues[choice]);
            }
            break;
        case RowKind::CameraFov:
            if (choice < kFovCount) {
                hctp::g_cam_fov = kFovValues[choice];
                app::Save();
            }
            break;
        case RowKind::Crowd:
            hctp::g_show_crowd = (choice == 0u);
            app::Save();
            break;
        case RowKind::CameraFlash:
            hctp::g_camera_flash = (choice == 0u);
            app::Save();
            break;
        case RowKind::Volume:
            if (choice == 0u) {
                s.audio_muted = true;
            } else if (choice < 6u) {
                s.audio_muted = false;
                s.audio_volume = static_cast<float>(kVolumeSteps[choice]) / 100.0f;
            }
            app::Save();
            break;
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
    uint8_t* src = hctp::rdram_ptr(ctx, orig, 32u);
    uint8_t* dst = hctp::rdram_ptr(ctx, kOptTopItemsAddr, kOptTopCount * 8u);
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
        if (const uint32_t addr = write_pool_string(ctx, 1u + row, kRecompRows[row].label)) {
            ctx.gpr[2].s64[0] = static_cast<int64_t>(static_cast<int32_t>(addr));
            return;
        }
    }
    if (str_id >= kOptStrIdValBase && str_id < kOptStrIdValBase + kOptSubValueCount * 16u) {
        const uint32_t rel = str_id - kOptStrIdValBase;
        const uint32_t row = rel / 16u;
        const uint32_t choice = rel % 16u;
        if (choice < 16u) {
            if (const uint32_t addr = write_pool_string(ctx, 32u + row * 16u + choice, recomp_choice_label(row, choice))) {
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
    if (row == kOptSubValueCount) {
        app::menu::RestoreDefaults();
        ps2::gpu::TextureStore::instance().notify_settings_changed();
        sync_recomp_sub_items(ctx);
        sync_recomp_wind_tables(ctx);
        ctx.gpr[31].u64[0] = saved_ra;
        return;
    }
    if (row == kOptSubValueCount + 1u) {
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
