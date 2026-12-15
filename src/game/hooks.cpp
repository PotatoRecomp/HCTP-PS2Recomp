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
constexpr uint32_t kFpsStrAddr = 0x000F9400u;
constexpr uint32_t kFpsRefStrAddr = 0x000F9420u;
constexpr uint32_t kFontDrawVtable = 0x0047BCD0u;
constexpr uint32_t kFontDefaultSpaceAddr = 4587520u - 11032u;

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
    "FPS COUNTER",
    "PAUSE ON FOCUS",
    "RENDERER",
    "TEXTURE FILTER",
    "MASTER VOLUME",
};

constexpr const char* kDisplayModeLabels[] = {"FULLSCREEN", "BORDERLESS", "WINDOWED"};
constexpr uint32_t kScaleValues[] = {1u, 2u, 3u, 4u};
constexpr const char* kScaleLabels[] = {"1X", "2X", "3X", "4X"};
constexpr const char* kOnOffLabels[] = {"ON", "OFF"};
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
std::vector<uint32_t> g_live_fonts;
uint32_t g_fps_font = 0u;
int32_t g_fps_font_score = INT32_MAX;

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

bool is_glow_font_caller(uint32_t ra) {
    return ra == 0x00194DB4u || ra == 0x0023352Cu || ra == 0x002D336Cu || ra == 0x003A59BCu;
}

void reset_font_draw_state(ps2::CpuContext& ctx, uint32_t font) {
    const uint32_t one_bits = std::bit_cast<uint32_t>(1.0f);
    const uint32_t def_space = ps2::mem::read32(ctx, kFontDefaultSpaceAddr);
    ps2::mem::write32(ctx, font + 16u, one_bits);
    ps2::mem::write32(ctx, font + 20u, one_bits);
    ps2::mem::write32(ctx, font + 24u, one_bits);
    ps2::mem::write32(ctx, font + 32u, 0u);
    ps2::mem::write32(ctx, font + 36u, 0u);
    ps2::mem::write32(ctx, font + 40u, 0u);
    ps2::mem::write32(ctx, font + 272u, def_space);
    ps2::mem::write32(ctx, font + 276u, def_space);
    ps2::mem::write32(ctx, font + 280u, 0u);
    ps2::mem::write32(ctx, font + 284u, one_bits);
    ps2::mem::write32(ctx, font + 288u, 0u);
    ps2::mem::write32(ctx, font + 292u, 0u);
    ps2::mem::write32(ctx, font + 296u, 0u);
    ps2::mem::write32(ctx, font + 344u, 0u);
    ps2::mem::write32(ctx, font + 348u, 0u);
    ps2::mem::write32(ctx, font + 360u, 0u);
}

bool measure_fps_font(ps2::CpuContext& ctx, uint32_t font, uint32_t ref_str_addr,
                      int32_t& out_h, int32_t& out_w, int32_t& out_score) {
    uint8_t* raw = rdram_ptr(ctx, font, 368u);
    if (!raw) return false;
    if (ps2::mem::read32(ctx, font + 176u) != kFontDrawVtable) return false;
    if (ps2::mem::read64(ctx, font + 320u) == 0ull) return false;
    if (ps2::mem::read32(ctx, font + 336u) == 0u) return false;

    uint8_t saved[368];
    std::memcpy(saved, raw, sizeof(saved));

    reset_font_draw_state(ctx, font);
    ps2::mem::write32(ctx, font + 352u, ref_str_addr);
    ps2::mem::write32(ctx, font + 356u, 0u);

    ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font));
    ps2::call_indirect(ctx, 0x00162370u, 0x00162370u);
    const int32_t font_h = static_cast<int32_t>(ctx.gpr[2].u32[0]);

    ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font));
    ps2::call_indirect(ctx, 0x00162250u, 0x00162250u);
    const int32_t font_w = static_cast<int32_t>(ctx.gpr[2].u32[0]);

    std::memcpy(raw, saved, sizeof(saved));

    if (font_h <= 4 || font_w <= 20) return false;

    const float aspect = static_cast<float>(font_w) / static_cast<float>(font_h);
    int32_t score = std::abs(font_h - 20) * 4;
    if (font_h < 12 || font_h > 30) score += 200;
    if (aspect < 2.2f || aspect > 5.5f) score += 150;
    out_h = font_h;
    out_w = font_w;
    out_score = score;
    return true;
}

bool try_draw_fps_with_font(ps2::CpuContext& ctx, uint32_t font, uint32_t fps_str_addr,
                            int32_t ref_h, int32_t ref_w) {
    uint8_t* raw = rdram_ptr(ctx, font, 368u);
    if (!raw || ref_h <= 4 || ref_w <= 20) return false;
    if (ps2::mem::read32(ctx, font + 176u) != kFontDrawVtable) return false;
    if (ps2::mem::read64(ctx, font + 320u) == 0ull) return false;
    if (ps2::mem::read32(ctx, font + 336u) == 0u) return false;

    uint8_t saved[368];
    std::memcpy(saved, raw, sizeof(saved));

    reset_font_draw_state(ctx, font);
    ps2::mem::write32(ctx, font + 352u, fps_str_addr);
    ps2::mem::write32(ctx, font + 356u, 0u);

    const uint32_t one_bits = std::bit_cast<uint32_t>(1.0f);
    const float scale_y = std::clamp(13.0f / static_cast<float>(ref_h), 0.12f, 2.0f);
    const float natural_w = static_cast<float>(ref_w) * scale_y;
    const float scale_x = (natural_w > 1.0f)
        ? scale_y * std::clamp(44.0f / natural_w, 0.72f, 1.30f)
        : scale_y;
    const uint32_t scale_x_bits = std::bit_cast<uint32_t>(scale_x);
    const uint32_t scale_y_bits = std::bit_cast<uint32_t>(scale_y);
    const uint32_t shadow_off = std::bit_cast<uint32_t>(1.5f);

    ctx.gpr[4].s64[0] = 0;
    ps2::call_indirect(ctx, 0x00182F78u, 0x00227A50u);
    const uint32_t col = ctx.gpr[2].u32[0];
    ps2::mem::write128(ctx, font + 48u, ps2::mem::read128(ctx, col));
    const uint32_t alpha_u = ps2::mem::read32(ctx, col + 12u);

    ps2::mem::write32(ctx, font + 16u, scale_x_bits);
    ps2::mem::write32(ctx, font + 20u, scale_y_bits);
    ps2::mem::write32(ctx, font + 24u, one_bits);
    ps2::mem::write32(ctx, font + 300u, alpha_u);
    ps2::mem::write32(ctx, font + 304u, shadow_off);
    ps2::mem::write32(ctx, font + 308u, shadow_off);
    ps2::mem::write32(ctx, font + 312u, 0u);
    ps2::mem::write32(ctx, font + 316u, one_bits);

    const uint32_t vt = ps2::mem::read32(ctx, font + 176u);
    {
        const uint32_t fn = ps2::mem::read32(ctx, vt + 32u);
        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font));
        ctx.fpr[12] = std::bit_cast<uint32_t>(14.0f);
        ctx.fpr[13] = std::bit_cast<uint32_t>(10.0f);
        ctx.fpr[14] = std::bit_cast<uint32_t>(static_cast<float>(0x00FFFFFFu));
        ps2::call_indirect(ctx, 0x00182F30u, fn);
    }
    {
        const uint32_t fn = ps2::mem::read32(ctx, vt + 68u);
        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font));
        ctx.gpr[5].s64[0] = 1;
        ctx.gpr[6].s64[0] = 0;
        ctx.gpr[7].s64[0] = -1;
        ctx.gpr[8].s64[0] = 2;
        ps2::call_indirect(ctx, 0x001830A4u, fn);
    }
    {
        const uint32_t fn = ps2::mem::read32(ctx, vt + 68u);
        ctx.gpr[4].s64[0] = static_cast<int64_t>(static_cast<int32_t>(font));
        ctx.gpr[5].s64[0] = 1;
        ctx.gpr[6].s64[0] = 0;
        ctx.gpr[7].s64[0] = -1;
        ctx.gpr[8].s64[0] = 0;
        ps2::call_indirect(ctx, 0x001830C4u, fn);
    }

    std::memcpy(raw, saved, sizeof(saved));
    return true;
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
        case 2u: return 4u;
        case 3u: return 2u;
        case 4u: return 6u;
        case 5u: return 2u;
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
        case 2u: return choice < 4u ? kScaleLabels[choice] : "";
        case 3u: return choice < 2u ? kOnOffLabels[choice] : "";
        case 4u: return choice < 6u ? kFpsLabels[choice] : "";
        case 5u: return choice < 2u ? kOnOffLabels[choice] : "";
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
            uint32_t best_d = UINT32_MAX;
            for (uint32_t i = 0u; i < 4u; ++i) {
                const uint32_t d = kScaleValues[i] > s.resolution_scale ? kScaleValues[i] - s.resolution_scale
                                                                        : s.resolution_scale - kScaleValues[i];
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
        case 5u: {
            bool* f = app::menu::FpsCounterFlag();
            return (f && *f) ? 0u : 1u;
        }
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
            if (choice < 4u) {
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
            if (bool* f = app::menu::FpsCounterFlag()) {
                *f = (choice == 0u);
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
    constexpr float kBaseAspect = 4.0f / 3.0f;
    const float target_aspect = app::OutputAspect();
    if (target_aspect > kBaseAspect + 0.01f) {
        float ax = std::bit_cast<float>(ctx.fpr[13]);
        ax *= (kBaseAspect / target_aspect);
        ctx.fpr[13] = std::bit_cast<uint32_t>(ax);
    }
    __imp__sub_00104080(ctx);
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
        if (choice < 8u) {
            if (const uint32_t addr = write_pool_string(ctx, 16u + row * 8u + choice, recomp_choice_label(row, choice))) {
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

EE_FUNC(sub_00162170) {
    const uint32_t caller_ra = ctx.gpr[31].u32[0];
    __imp__sub_00162170(ctx);
    const uint32_t font = ctx.gpr[2].u32[0];
    if (font != 0u && !is_glow_font_caller(caller_ra)) {
        if (std::find(g_live_fonts.begin(), g_live_fonts.end(), font) == g_live_fonts.end()) {
            g_live_fonts.push_back(font);
        }
    }
}

EE_FUNC(sub_001464A0) {
    const uint32_t font = ctx.gpr[4].u32[0];
    if (font != 0u) {
        g_live_fonts.erase(std::remove(g_live_fonts.begin(), g_live_fonts.end(), font), g_live_fonts.end());
        if (g_fps_font == font) {
            g_fps_font = 0u;
            g_fps_font_score = INT32_MAX;
        }
    }
    __imp__sub_001464A0(ctx);
}

EE_FUNC(sub_0014DB00) {
    app::menu::SetNativeFpsCounter(true);
    const uint64_t a0 = ctx.gpr[4].u64[0];
    const uint64_t a1 = ctx.gpr[5].u64[0];
    const uint64_t saved_ra = ctx.gpr[31].u64[0];

    const bool show = !app::menu::Open() && app::menu::FpsCounterFlag() && *app::menu::FpsCounterFlag();
    const uint32_t render = static_cast<uint32_t>(a0);
    if (show && render != 0u && ps2::mem::read32(ctx, render + 0x10000u + 1380u) != 0u && !g_live_fonts.empty()) {
        uint8_t* dst = rdram_ptr(ctx, kFpsStrAddr, 32u);
        uint8_t* ref_dst = rdram_ptr(ctx, kFpsRefStrAddr, 16u);
        if (dst && ref_dst) {
            const int rounded = std::max(0, static_cast<int>(app::menu::CurrentFps() + 0.5));
            std::snprintf(reinterpret_cast<char*>(dst), 32u, "FPS %d", rounded);
            std::memcpy(ref_dst, "FPS 60", 7u);

            uint32_t chosen = 0u;
            int32_t chosen_h = 0, chosen_w = 0, chosen_score = INT32_MAX;

            if (g_fps_font != 0u &&
                std::find(g_live_fonts.begin(), g_live_fonts.end(), g_fps_font) != g_live_fonts.end()) {
                int32_t h = 0, w = 0, sc = INT32_MAX;
                if (measure_fps_font(ctx, g_fps_font, kFpsRefStrAddr, h, w, sc)) {
                    chosen = g_fps_font;
                    chosen_h = h;
                    chosen_w = w;
                    chosen_score = sc;
                }
            }

            if (chosen == 0u || chosen_score >= 150) {
                for (uint32_t f : g_live_fonts) {
                    int32_t h = 0, w = 0, sc = INT32_MAX;
                    if (measure_fps_font(ctx, f, kFpsRefStrAddr, h, w, sc) && sc < chosen_score) {
                        chosen = f;
                        chosen_h = h;
                        chosen_w = w;
                        chosen_score = sc;
                    }
                }
                g_fps_font = chosen;
                g_fps_font_score = chosen_score;
            }

            if (chosen != 0u) {
                try_draw_fps_with_font(ctx, chosen, kFpsStrAddr, chosen_h, chosen_w);
            }
        }
    }

    ctx.gpr[4].u64[0] = a0;
    ctx.gpr[5].u64[0] = a1;
    ctx.gpr[31].u64[0] = saved_ra;
    __imp__sub_0014DB00(ctx);
}
