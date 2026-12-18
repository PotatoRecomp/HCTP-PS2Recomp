#include "game/model_replace.h"
#include "game/glb_model.h"
#include "game/mod_packs.h"
#include "game/pach_override.h"
#include "game/rdram.h"
#include "game/roster_table.h"
#include "app/app.h"
#include "core/log.h"
#include "cpu/ee_abi.h"
#include "cpu/ee_ops.h"
#include "hw/gif_gs.h"
#include "hw/gs_worker.h"
#include "kernel/runtime.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hctp {

namespace {

constexpr uint32_t kGsCtxPtrAddr = 0x00524EB0u;
constexpr uint32_t kVpScreenOffset = 0x10490u;

struct ActiveGlbMod {
    std::shared_ptr<GlbModel> model;
    std::string mode;
    std::string attach_bone;
    float scale = 1.0f;
    float offset[3]{0.0f, 0.0f, 0.0f};
};

struct TrackedSkinModel {
    uint8_t base_id = 0;
    uint32_t bone_count = 0;
    std::array<int, static_cast<size_t>(HumanoidBone::Count)> hctp_bone_idx{};
    std::array<std::array<float, 3>, static_cast<size_t>(HumanoidBone::Count)> ps2_bind_pos{};
    std::array<bool, static_cast<size_t>(HumanoidBone::Count)> ps2_has_bind_pos{};
    std::unordered_map<std::string, int> bone_by_name;
    float ps2_min_y = 0.0f;
    float ps2_max_y = 180.0f;
    bool ps2_y_down = false;
    bool ps2_z_neg_forward = false;
};

std::mutex g_glb_mu;
std::unordered_map<uint8_t, ActiveGlbMod> g_active_glbs;
std::unordered_map<std::string, std::shared_ptr<GlbModel>> g_glb_cache;

std::mutex g_skin_mu;
std::unordered_map<uint32_t, TrackedSkinModel> g_skin_models;
std::unordered_map<uint32_t, uint8_t> g_attire_models;

std::unordered_set<uint32_t> g_drawn_this_frame;

struct GlbDrawJob {
    uint32_t skin_self = 0;
    std::shared_ptr<GlbModel> model;
    float vp_screen[16]{};
    std::vector<float> bone_skin_mats;
    std::vector<float> bone_world_mats;
    uint32_t bone_count = 0;
    std::array<int, static_cast<size_t>(HumanoidBone::Count)> hctp_bone_idx{};
    std::array<std::array<float, 3>, static_cast<size_t>(HumanoidBone::Count)> ps2_bind_pos{};
    std::array<bool, static_cast<size_t>(HumanoidBone::Count)> ps2_has_bind_pos{};
    float ps2_min_y = 0.0f;
    float ps2_max_y = 180.0f;
    bool ps2_y_down = false;
    bool ps2_z_neg_forward = false;
    float user_scale = 1.0f;
    float user_offset[3]{0.0f, 0.0f, 0.0f};
    bool attach_mode = false;
    int attach_bone_idx = 0;
};

struct GlbWorkerState {
    std::mutex mu;
    std::condition_variable cv_work;
    std::condition_variable cv_done;
    std::vector<std::thread> threads;
    bool started = false;
    std::deque<GlbDrawJob> queue;
    std::vector<uint32_t> release_skins;
    std::vector<ps2::hw::GsCustomMeshCmd> finished;
    size_t inflight = 0;
    std::unordered_map<uint32_t, std::unique_ptr<GlbSpringState>> spring_states;
};

std::atomic<bool> g_glb_worker_active{false};

// Heap-allocated singleton avoids DLL/SO exit deadlock while joining background threads.
GlbWorkerState& GetGlbWorker() {
    static auto* w = new GlbWorkerState();
    return *w;
}

void GlbWorkerLoop(GlbWorkerState* w) {
    std::vector<ps2::hw::GsCustomMeshCmd> local_cmds;
    for (;;) {
        GlbDrawJob job;
        GlbSpringState* spring_ptr = nullptr;
        {
            std::unique_lock lk(w->mu);
            w->cv_work.wait(lk, [&] { return !w->queue.empty(); });
            job = std::move(w->queue.front());
            w->queue.pop_front();
            if (!job.attach_mode) {
                auto& slot = w->spring_states[job.skin_self];
                if (!slot) slot = std::make_unique<GlbSpringState>();
                spring_ptr = slot.get();
            }
        }

        GlbRenderParams rp{};
        rp.vp_screen = job.vp_screen;
        rp.bone_skin_mats = job.bone_skin_mats.empty() ? nullptr : job.bone_skin_mats.data();
        rp.bone_world_mats = job.bone_world_mats.empty() ? nullptr : job.bone_world_mats.data();
        rp.bone_count = job.bone_count;
        rp.hctp_bone_idx = job.hctp_bone_idx;
        rp.ps2_bind_pos = job.ps2_bind_pos;
        rp.ps2_has_bind_pos = job.ps2_has_bind_pos;
        rp.ps2_min_y = job.ps2_min_y;
        rp.ps2_max_y = job.ps2_max_y;
        rp.ps2_y_down = job.ps2_y_down;
        rp.ps2_z_neg_forward = job.ps2_z_neg_forward;
        rp.user_scale = job.user_scale;
        std::memcpy(rp.user_offset, job.user_offset, sizeof(rp.user_offset));
        rp.attach_mode = job.attach_mode;
        rp.attach_bone_idx = job.attach_bone_idx;
        rp.spring_state = spring_ptr;

        local_cmds.clear();
        if (job.model) {
            BuildGlbDrawCommands(*job.model, rp, local_cmds);
        }

        {
            std::lock_guard lk(w->mu);
            for (auto& cmd : local_cmds) {
                w->finished.push_back(std::move(cmd));
            }
            if (w->inflight > 0) --w->inflight;
            if (w->inflight == 0) w->cv_done.notify_one();
        }
    }
}

void EnqueueGlbJob(GlbDrawJob&& job) {
    GlbWorkerState& w = GetGlbWorker();
    {
        std::lock_guard lk(w.mu);
        if (!w.started) {
            w.started = true;
            const unsigned hw = std::thread::hardware_concurrency();
            const unsigned nthreads = (hw >= 8u) ? 3u : 2u;
            w.threads.reserve(nthreads);
            for (unsigned i = 0; i < nthreads; ++i) {
                w.threads.emplace_back(GlbWorkerLoop, &w);
            }
            g_glb_worker_active.store(true, std::memory_order_release);
        }
        w.queue.push_back(std::move(job));
        ++w.inflight;
    }
    w.cv_work.notify_one();
}

void QueueReleaseSpringState(uint32_t self) {
    if (!g_glb_worker_active.load(std::memory_order_acquire)) return;
    GlbWorkerState& w = GetGlbWorker();
    std::lock_guard lk(w.mu);
    w.release_skins.push_back(self);
}

bool IsAttachMode(const ActiveGlbMod& m) {
    return (m.mode == "attach") || (m.mode != "skinned" && m.model && !m.model->has_skin);
}

std::string LowerAscii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '_') out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

int ModelIdToBase(uint32_t model_id) {
    if (model_id >= 10000u) return -1;
    const uint32_t dec = model_id / 100u;
    return static_cast<int>(((dec / 10u) << 4) | (dec % 10u));
}

int ResolveAttachBone(const TrackedSkinModel& sm, const std::string& req) {
    const std::string key = LowerAscii(req);
    if (!key.empty()) {
        auto it = sm.bone_by_name.find(key);
        if (it != sm.bone_by_name.end()) return it->second;
        bool matched = false;
        const auto hb = MatchHumanoidBoneName(key, &matched);
        if (matched) {
            const int idx = sm.hctp_bone_idx[static_cast<size_t>(hb)];
            if (idx >= 0) return idx;
        }
    }
    const int head = sm.hctp_bone_idx[static_cast<size_t>(HumanoidBone::Head)];
    if (head >= 0) return head;
    const int hips = sm.hctp_bone_idx[static_cast<size_t>(HumanoidBone::Hips)];
    return hips >= 0 ? hips : 0;
}

void EnsureSkinTracked(ps2::CpuContext& ctx, uint32_t skin_ptr, uint8_t base_id) {
    if (!skin_ptr) return;
    {
        std::lock_guard lk(g_skin_mu);
        auto it = g_skin_models.find(skin_ptr);
        if (it != g_skin_models.end() && it->second.base_id == base_id) return;
    }

    const uint32_t obj = ps2::mem::read32(ctx, skin_ptr + 200u);
    if (!obj || !rdram_ptr(ctx, obj, 40u)) return;
    const uint32_t bone_count = ps2::mem::read32(ctx, obj + 20u);
    const uint32_t bones_ptr = ps2::mem::read32(ctx, obj + 32u);
    const uint32_t inv_bind_ptr = ps2::mem::read32(ctx, skin_ptr + 212u);
    if (bone_count == 0u || bone_count > 256u || !bones_ptr || !inv_bind_ptr) return;
    if (!rdram_ptr(ctx, bones_ptr, bone_count * 80u)) return;
    const auto* inv_binds = reinterpret_cast<const float*>(
        rdram_ptr(ctx, inv_bind_ptr, bone_count * 64u));
    if (!inv_binds) return;

    TrackedSkinModel sm{};
    sm.base_id = base_id;
    sm.bone_count = bone_count;
    sm.hctp_bone_idx.fill(-1);

    float min_y = 1e9f, max_y = -1e9f;
    bool have_y = false;
    float head_y = 0.0f, foot_y = 0.0f;
    bool have_head = false, have_foot = false;
    float ankle_z = 0.0f, toe_z = 0.0f;

    for (uint32_t i = 0; i < bone_count; ++i) {
        const uint8_t* bp = rdram_ptr(ctx, bones_ptr + i * 80u, 16u);
        if (!bp) continue;
        char name_buf[17]{};
        size_t len = 0;
        for (; len < 16u && bp[len] != 0u; ++len) {
            name_buf[len] = static_cast<char>(bp[len]);
        }
        const std::string bname(name_buf, len);
        const std::string lower = LowerAscii(bname);
        if (!lower.empty()) sm.bone_by_name.try_emplace(lower, static_cast<int>(i));

        // Recover bind-pose world position from rigid inverse-bind matrix [R^T, -R^T * p].
        const float* m = inv_binds + static_cast<size_t>(i) * 16u;
        const float bx = -(m[0] * m[12] + m[1] * m[13] + m[2] * m[14]);
        const float by = -(m[4] * m[12] + m[5] * m[13] + m[6] * m[14]);
        const float bz = -(m[8] * m[12] + m[9] * m[13] + m[10] * m[14]);
        if (by > -500.0f && by < 500.0f) {
            min_y = std::min(min_y, by);
            max_y = std::max(max_y, by);
            have_y = true;
        }

        bool matched = false;
        const auto hb = MatchHumanoidBoneName(bname, &matched);
        if (matched) {
            const size_t slot = static_cast<size_t>(hb);
            if (sm.hctp_bone_idx[slot] < 0) {
                sm.hctp_bone_idx[slot] = static_cast<int>(i);
                sm.ps2_bind_pos[slot] = {bx, by, bz};
                sm.ps2_has_bind_pos[slot] = true;
            }
            if (hb == HumanoidBone::Head && !have_head) {
                head_y = by;
                have_head = true;
            } else if ((hb == HumanoidBone::LFoot || hb == HumanoidBone::LToe) && !have_foot) {
                foot_y = by;
                have_foot = true;
            }
            if (hb == HumanoidBone::LFoot) ankle_z = bz;
            else if (hb == HumanoidBone::LToe) toe_z = bz;
        }
    }

    if (have_foot && have_head && std::fabs(head_y - foot_y) > 0.5f) {
        sm.ps2_y_down = (foot_y > head_y);
        const float span = std::fabs(head_y - foot_y);
        if (sm.ps2_y_down) {
            sm.ps2_min_y = foot_y + span * 0.06f;
            sm.ps2_max_y = head_y - span * 0.14f;
        } else {
            sm.ps2_min_y = foot_y - span * 0.06f;
            sm.ps2_max_y = head_y + span * 0.14f;
        }
    } else if (have_y && max_y > min_y + 0.5f) {
        const float span = max_y - min_y;
        sm.ps2_min_y = min_y;
        sm.ps2_max_y = max_y + span * 0.10f;
    } else {
        sm.ps2_min_y = 9.0f;
        sm.ps2_max_y = -9.0f;
        sm.ps2_y_down = true;
    }
    sm.ps2_z_neg_forward = (toe_z < ankle_z);

    LOGD("mods: tracked skin 0x%08X -> %s (0x%02X, bones=%u, y=[%.2f..%.2f])",
         skin_ptr, FindWrestlerNameByBase(base_id), base_id, bone_count, sm.ps2_min_y, sm.ps2_max_y);

    std::lock_guard lk(g_skin_mu);
    g_skin_models[skin_ptr] = std::move(sm);
}

enum class DrawAction { PassThrough, Skip, Replace };

DrawAction ResolveDrawMod(uint32_t self, TrackedSkinModel& out_sm, ActiveGlbMod& out_mod) {
    int attire_base = -1;
    bool tracked = false;
    {
        std::lock_guard lk(g_skin_mu);
        if (auto ait = g_attire_models.find(self); ait != g_attire_models.end()) {
            attire_base = ait->second;
        } else if (auto sit = g_skin_models.find(self); sit != g_skin_models.end()) {
            out_sm = sit->second;
            tracked = true;
        }
    }

    if (attire_base >= 0) {
        std::lock_guard lk(g_glb_mu);
        auto git = g_active_glbs.find(static_cast<uint8_t>(attire_base));
        if (git != g_active_glbs.end() && git->second.model && !IsAttachMode(git->second)) {
            return DrawAction::Skip;
        }
        return DrawAction::PassThrough;
    }
    if (!tracked) return DrawAction::PassThrough;

    std::lock_guard lk(g_glb_mu);
    auto git = g_active_glbs.find(out_sm.base_id);
    if (git == g_active_glbs.end() || !git->second.model) return DrawAction::PassThrough;
    out_mod = git->second;
    return DrawAction::Replace;
}

void FlushPendingMeshes(ps2::CpuContext& ctx) {
    g_drawn_this_frame.clear();
    if (!g_glb_worker_active.load(std::memory_order_acquire)) return;

    std::vector<ps2::hw::GsCustomMeshCmd> ready;
    {
        GlbWorkerState& w = GetGlbWorker();
        std::unique_lock lk(w.mu);
        if (w.inflight > 0) {
            w.cv_done.wait(lk, [&] { return w.inflight == 0; });
        }
        if (!w.release_skins.empty()) {
            for (const uint32_t s : w.release_skins) w.spring_states.erase(s);
            w.release_skins.clear();
        }
        if (w.finished.empty()) return;
        ready.swap(w.finished);
    }

    if (!ctx.rt) return;
    if (ctx.rt->gs_worker) {
        for (auto& cmd : ready) {
            ctx.rt->gs_worker->push_custom_mesh(std::move(cmd));
        }
    } else if (ctx.rt->gif_gs) {
        for (const auto& cmd : ready) {
            ctx.rt->gif_gs->push_custom_mesh(cmd);
        }
    }
}

}  // namespace

void OnModPacksChanged() {
    RefreshPachOverrides();

    const auto packs = ListModPacks();
    const uint32_t tex_cap = app::Get().texture_max_size;
    std::unordered_map<uint8_t, ActiveGlbMod> next_glbs;
    std::unordered_map<std::string, std::shared_ptr<GlbModel>> next_cache;

    for (const auto& p : packs) {
        if (!p.enabled || p.model_kind != ModelPackKind::Glb) continue;
        if (p.model_entry.empty() || p.model_target.empty()) continue;
        const int base = FindWrestlerBaseById(p.model_target);
        if (base < 0) continue;
        const uint8_t base_id = static_cast<uint8_t>(base);
        if (next_glbs.count(base_id)) continue;

        const std::string cache_key = p.id + "|" + p.model_entry + "|" +
                                      std::to_string(p.file_stamp) + "|" + std::to_string(tex_cap);
        std::shared_ptr<GlbModel> model;
        {
            std::lock_guard lk(g_glb_mu);
            auto it = g_glb_cache.find(cache_key);
            if (it != g_glb_cache.end()) model = it->second;
        }
        if (!model) {
            std::vector<uint8_t> bytes;
            if (!ExtractModPackEntry(p.id, p.model_entry, bytes) || bytes.empty()) {
                LOGW("mods: failed to extract GLB '%s' from pack '%s'",
                     p.model_entry.c_str(), p.name.c_str());
                continue;
            }
            auto loaded = std::make_shared<GlbModel>();
            if (!LoadGlbFromMemory(bytes.data(), bytes.size(), *loaded)) {
                LOGW("mods: failed to load GLB '%s' from pack '%s'",
                     p.model_entry.c_str(), p.name.c_str());
                continue;
            }
            model = std::move(loaded);
        }
        next_cache[cache_key] = model;

        ActiveGlbMod m{};
        m.model = std::move(model);
        m.mode = p.model_mode;
        m.attach_bone = p.model_attach_bone;
        m.scale = p.model_scale;
        std::memcpy(m.offset, p.model_offset, sizeof(m.offset));
        next_glbs[base_id] = std::move(m);
        LOGR("mods: GLB '%s' -> %s (0x%02X, mode=%s)",
             p.name.c_str(), FindWrestlerNameByBase(base_id), base_id,
             p.model_mode.empty() ? "auto" : p.model_mode.c_str());
    }

    std::lock_guard lk(g_glb_mu);
    g_active_glbs = std::move(next_glbs);
    g_glb_cache = std::move(next_cache);
}

}  // namespace hctp

// CChar::Draw()
EE_FUNC(sub_001BB200) {
    const uint32_t cchar = ctx.gpr[4].u32[0];
    if (cchar && hctp::rdram_ptr(ctx, cchar, 1296u)) {
        const uint32_t model_id = ps2::mem::read32(ctx, cchar + 48u);
        const int base = hctp::ModelIdToBase(model_id);
        if (base >= 0) {
            const uint8_t base_id = static_cast<uint8_t>(base);
            const uint32_t main_skin = ps2::mem::read32(ctx, cchar + 52u);
            hctp::EnsureSkinTracked(ctx, main_skin, base_id);

            const uint32_t attire0 = ps2::mem::read32(ctx, cchar + 1284u);
            const uint32_t attire1 = ps2::mem::read32(ctx, cchar + 1288u);
            if (attire0 || attire1) {
                std::lock_guard lk(hctp::g_skin_mu);
                if (attire0) hctp::g_attire_models[attire0] = base_id;
                if (attire1) hctp::g_attire_models[attire1] = base_id;
            }
        }
    }
    __imp__sub_001BB200(ctx);
}

// CSkinModel::Release()
EE_FUNC(sub_00150280) {
    const uint32_t self = ctx.gpr[4].u32[0];
    {
        std::lock_guard lk(hctp::g_skin_mu);
        hctp::g_skin_models.erase(self);
        hctp::g_attire_models.erase(self);
    }
    hctp::QueueReleaseSpringState(self);
    __imp__sub_00150280(ctx);
}

// CSkinModel::DrawChar(int, int, int)
EE_FUNC(sub_00155DC0) {
    const uint32_t self = ctx.gpr[4].u32[0];
    hctp::TrackedSkinModel sm_copy;
    hctp::ActiveGlbMod active_mod;
    const hctp::DrawAction action = hctp::ResolveDrawMod(self, sm_copy, active_mod);
    if (action == hctp::DrawAction::PassThrough) {
        __imp__sub_00155DC0(ctx);
        return;
    }
    if (action == hctp::DrawAction::Skip) {
        ctx.gpr[2].u64[0] = 1ull;
        return;
    }

    const bool attach_mode = hctp::IsAttachMode(active_mod);
    if (hctp::g_drawn_this_frame.count(self)) {
        if (attach_mode) __imp__sub_00155DC0(ctx);
        else ctx.gpr[2].u64[0] = 1ull;
        return;
    }

    const uint32_t g_ctx = ps2::mem::read32(ctx, hctp::kGsCtxPtrAddr);
    const auto* vp_screen = g_ctx
        ? reinterpret_cast<const float*>(hctp::rdram_ptr(ctx, g_ctx + hctp::kVpScreenOffset, 64u))
        : nullptr;
    const uint32_t world_ptr = ps2::mem::read32(ctx, self + 208u);
    const uint32_t skin_ptr = ps2::mem::read32(ctx, self + 216u);
    const auto* world_mats = world_ptr
        ? reinterpret_cast<const float*>(hctp::rdram_ptr(ctx, world_ptr, sm_copy.bone_count * 64u))
        : nullptr;
    const auto* skin_mats = skin_ptr
        ? reinterpret_cast<const float*>(hctp::rdram_ptr(ctx, skin_ptr, sm_copy.bone_count * 64u))
        : nullptr;

    if (!vp_screen || !world_mats || !skin_mats) {
        __imp__sub_00155DC0(ctx);
        return;
    }

    hctp::GlbDrawJob job{};
    job.skin_self = self;
    job.model = std::move(active_mod.model);
    std::memcpy(job.vp_screen, vp_screen, sizeof(job.vp_screen));
    const size_t mat_floats = static_cast<size_t>(sm_copy.bone_count) * 16u;
    if (!attach_mode) {
        job.bone_skin_mats.assign(skin_mats, skin_mats + mat_floats);
    } else {
        job.bone_world_mats.assign(world_mats, world_mats + mat_floats);
    }
    job.bone_count = sm_copy.bone_count;
    job.hctp_bone_idx = sm_copy.hctp_bone_idx;
    job.ps2_bind_pos = sm_copy.ps2_bind_pos;
    job.ps2_has_bind_pos = sm_copy.ps2_has_bind_pos;
    job.ps2_min_y = sm_copy.ps2_min_y;
    job.ps2_max_y = sm_copy.ps2_max_y;
    job.ps2_y_down = sm_copy.ps2_y_down;
    job.ps2_z_neg_forward = sm_copy.ps2_z_neg_forward;
    job.user_scale = active_mod.scale;
    std::memcpy(job.user_offset, active_mod.offset, sizeof(job.user_offset));
    job.attach_mode = attach_mode;
    job.attach_bone_idx = attach_mode ? hctp::ResolveAttachBone(sm_copy, active_mod.attach_bone) : 0;

    hctp::g_drawn_this_frame.insert(self);
    hctp::EnqueueGlbJob(std::move(job));

    if (attach_mode) __imp__sub_00155DC0(ctx);
    else ctx.gpr[2].u64[0] = 1ull;
}

// CRender::Synch(int)
EE_FUNC(sub_0014DB00) {
    __imp__sub_0014DB00(ctx);
    hctp::FlushPendingMeshes(ctx);
}
