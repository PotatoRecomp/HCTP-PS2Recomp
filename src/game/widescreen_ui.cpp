#include "app/app.h"
#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

namespace {

constexpr uint32_t kGsCtxPtrAddr = 0x00524EB0u;
constexpr uint32_t kHudCtrlVtable0 = 0x0047F040u;
constexpr uint32_t kHudCtrlVtable1 = 0x0047F050u;
constexpr uint32_t kMenuEntranceVtable = 0x0047D560u;

std::vector<uint32_t> g_active_nowload;
std::vector<uint32_t> g_active_warnings;
uint32_t g_last_hud = 0u;
uint32_t g_entrance_nameplate = 0u;
thread_local float g_ui_shift_x = 0.0f;
thread_local uint32_t g_active_hud = 0u;
thread_local bool g_in_menubar = false;
thread_local bool g_in_entrance_nameplate = false;

bool hud_ctrl_live(ps2::CpuContext& ctx, uint32_t hud) {
    return hud != 0u &&
           ps2::mem::read32(ctx, hud) == kHudCtrlVtable0 &&
           ps2::mem::read32(ctx, hud + 32u) == kHudCtrlVtable1;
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
    if (!spr) return 0.0f;
    if (!g_active_hud) {
        if (!hud_ctrl_live(ctx, g_last_hud)) return 0.0f;
        const float edge = ui_edge_shift(ctx);
        if (edge == 0.0f) return 0.0f;
        for (uint32_t slot = 0u; slot < 6u; ++slot) {
            if (ps2::mem::read32(ctx, g_last_hud + 3524u + slot * 36u) == spr ||
                g_last_hud + 5280u + (10u + slot) * 256u == spr) {
                return ((slot & 1u) == 0u) ? -edge : edge;
            }
        }
        return 0.0f;
    }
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
        if (g_in_entrance_nameplate) {
            const float right_clip = (ui_disp_width(ctx) - 1.0f) * 16.0f;
            float minx16 = 1e30f;
            for (uint32_t i = 0u; i < 4u; ++i) {
                const float x = std::bit_cast<float>(ps2::mem::read32(ctx, verts + i * 16u));
                if (x < minx16) minx16 = x;
            }
            if (minx16 >= right_clip) {
                for (uint32_t i = 0u; i < 4u; ++i) {
                    const uint32_t a = verts + i * 16u;
                    ps2::mem::write32(ctx, a, 0u);
                    ps2::mem::write32(ctx, a + 4u, 0u);
                }
                return;
            }
        }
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
            float vy[4];
            float minx = 1e9f;
            float maxx = -1e9f;
            for (uint32_t i = 0u; i < 4u; ++i) {
                vx[i] = std::bit_cast<float>(ps2::mem::read32(ctx, verts + i * 16u)) / 16.0f;
                vy[i] = std::bit_cast<float>(ps2::mem::read32(ctx, verts + i * 16u + 4u)) / 16.0f;
                minx = std::min(minx, vx[i]);
                maxx = std::max(maxx, vx[i]);
            }
            float dx[3];
            float dy[3];
            float d2[3];
            for (int j = 0; j < 3; ++j) {
                dx[j] = vx[j + 1] - vx[0];
                dy[j] = vy[j + 1] - vy[0];
                d2[j] = dx[j] * dx[j] + dy[j] * dy[j];
            }
            int diag = 0;
            if (d2[1] > d2[diag]) diag = 1;
            if (d2[2] > d2[diag]) diag = 2;
            int ea = (diag == 0) ? 1 : 0;
            int eb = 3 - diag - ea;
            if (d2[eb] > d2[ea]) std::swap(ea, eb);
            const float len = std::sqrt(d2[ea]);
            const float thick = std::sqrt(d2[eb]);
            if (len >= 280.0f && thick > 1.0f && thick <= 48.0f && len >= thick * 8.0f &&
                std::fabs(dx[ea]) > 0.5f && std::fabs(dy[ea]) > 0.5f) {
                const float target_len = std::max(len, (dw + 2.0f * edge) * 1.4f);
                const float scale = target_len / len;
                if (scale > 1.01f) {
                    const float ux = dx[ea] / len;
                    const float uy = dy[ea] / len;
                    const float cx = 0.25f * (vx[0] + vx[1] + vx[2] + vx[3]);
                    const float cy = 0.25f * (vy[0] + vy[1] + vy[2] + vy[3]);
                    for (uint32_t i = 0u; i < 4u; ++i) {
                        const float rx = vx[i] - cx;
                        const float ry = vy[i] - cy;
                        const float proj = rx * ux + ry * uy;
                        const float add = proj * (scale - 1.0f);
                        ps2::mem::write32(ctx, verts + i * 16u, std::bit_cast<uint32_t>((vx[i] + ux * add) * 16.0f));
                        ps2::mem::write32(ctx, verts + i * 16u + 4u, std::bit_cast<uint32_t>((vy[i] + uy * add) * 16.0f));
                    }
                    return;
                }
            }
            const float span = maxx - minx;
            if (span >= dw * 0.2f && span < dw * 0.9f) {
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
    if (g_in_entrance_nameplate &&
        std::min(std::bit_cast<float>(orig_x0), std::bit_cast<float>(orig_x1)) >=
            (ui_disp_width(ctx) - 1.0f) * 16.0f) {
        return;
    }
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
    if (g_in_entrance_nameplate &&
        std::min(std::bit_cast<float>(orig_x0), std::bit_cast<float>(orig_x1)) >=
            (ui_disp_width(ctx) - 1.0f) * 16.0f) {
        return;
    }
    ps2::mem::write32(ctx, spr + 192u, std::bit_cast<uint32_t>(std::bit_cast<float>(orig_x0) + dx16));
    ps2::mem::write32(ctx, spr + 208u, std::bit_cast<uint32_t>(std::bit_cast<float>(orig_x1) + dx16));
    __imp__sub_0015F450(ctx);
    ps2::mem::write32(ctx, spr + 192u, orig_x0);
    ps2::mem::write32(ctx, spr + 208u, orig_x1);
}

EE_FUNC(sub_0023C740) {
    const uint32_t prev = g_active_hud;
    g_active_hud = ctx.gpr[4].u32[0];
    if (g_active_hud) g_last_hud = g_active_hud;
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
    if (shift == 0.0f && obj && hud_ctrl_live(ctx, g_last_hud)) {
        const float edge = ui_edge_shift(ctx);
        if (edge != 0.0f) {
            for (uint32_t slot = 0u; slot < 6u; ++slot) {
                if (obj == ps2::mem::read32(ctx, g_last_hud + 18020u + slot * 4u) ||
                    obj == ps2::mem::read32(ctx, g_last_hud + 17948u + slot * 4u)) {
                    shift = ((slot & 1u) == 0u) ? -edge : edge;
                    break;
                }
            }
        }
    }
    bool is_entrance_nameplate = false;
    if (shift == 0.0f && obj && obj == g_entrance_nameplate &&
        ps2::mem::read32(ctx, obj) == kMenuEntranceVtable) {
        shift = -ui_edge_shift(ctx);
        is_entrance_nameplate = true;
    }
    if (shift == 0.0f) {
        __imp__sub_00196E20(ctx);
        g_in_menubar = prev_mb;
        return;
    }
    const float prev = g_ui_shift_x;
    const bool prev_entr = g_in_entrance_nameplate;
    g_ui_shift_x = shift;
    g_in_entrance_nameplate = is_entrance_nameplate;
    __imp__sub_00196E20(ctx);
    g_ui_shift_x = prev;
    g_in_entrance_nameplate = prev_entr;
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

EE_FUNC(sub_002CFDD0) {
    const uint32_t entr = ctx.gpr[4].u32[0];
    __imp__sub_002CFDD0(ctx);
    if (entr) {
        g_entrance_nameplate = ps2::mem::read32(ctx, entr + 1476u);
    }
}

EE_FUNC(sub_002CF7F0) {
    const uint32_t entr = ctx.gpr[4].u32[0];
    if (entr && g_entrance_nameplate != 0u &&
        ps2::mem::read32(ctx, entr + 1476u) == g_entrance_nameplate) {
        g_entrance_nameplate = 0u;
    }
    __imp__sub_002CF7F0(ctx);
}

EE_FUNC(sub_002D27D0) {
    const float edge = ui_edge_shift(ctx);
    if (edge == 0.0f) {
        __imp__sub_002D27D0(ctx);
        return;
    }
    const float prev = g_ui_shift_x;
    g_ui_shift_x = -edge;
    __imp__sub_002D27D0(ctx);
    g_ui_shift_x = prev;
}
