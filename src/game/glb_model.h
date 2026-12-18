#pragma once

#include "hw/gs_hw_stream.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hctp {

enum class HumanoidBone : uint8_t {
    Root = 0,
    Hips,
    Spine,
    Chest,
    Neck,
    Head,
    LShoulder,
    LArm,
    LForeArm,
    LHand,
    RShoulder,
    RArm,
    RForeArm,
    RHand,
    LUpLeg,
    LLeg,
    LFoot,
    LToe,
    RUpLeg,
    RLeg,
    RFoot,
    RToe,
    LThumb1,
    LThumb2,
    LThumb3,
    LIndex1,
    LIndex2,
    LIndex3,
    LMiddle1,
    LMiddle2,
    LMiddle3,
    LRing1,
    LRing2,
    LRing3,
    LPinky1,
    LPinky2,
    LPinky3,
    RThumb1,
    RThumb2,
    RThumb3,
    RIndex1,
    RIndex2,
    RIndex3,
    RMiddle1,
    RMiddle2,
    RMiddle3,
    RRing1,
    RRing2,
    RRing3,
    RPinky1,
    RPinky2,
    RPinky3,
    Count
};

struct GlbVertex {
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    float nx = 0.0f, ny = 1.0f, nz = 0.0f;
    float u = 0.0f, v = 0.0f;
    uint16_t joints[4]{0, 0, 0, 0};
    float weights[4]{1.0f, 0.0f, 0.0f, 0.0f};
};

struct GlbMaterial {
    uint64_t tex_key = 0;
    uint32_t tex_w = 0;
    uint32_t tex_h = 0;
    std::shared_ptr<const std::vector<uint32_t>> tex_rgba;
    float base_color[4]{1.0f, 1.0f, 1.0f, 1.0f};
    bool alpha_blend = false;
    bool alpha_test = false;
    bool double_sided = false;
};

struct GlbSubmesh {
    uint32_t material_idx = 0;
    std::vector<GlbVertex> vertices;
    std::vector<uint32_t> indices;
};

enum class SpringKind : uint8_t {
    None = 0,
    Hair,
    Skirt,
    Tail,
    Cloth,
    Ear,
};

struct GlbJoint {
    std::string name;
    int parent = -1;
    HumanoidBone mapped_bone = HumanoidBone::Hips;
    bool mapped_direct = false;
    bool no_backface_cull = false;
    SpringKind spring_kind = SpringKind::None;
    uint8_t chain_depth = 0;
    int primary_child = -1;
    int ring_neighbors[2]{-1, -1};
    float ring_rest_dist[2]{0.0f, 0.0f};
    float bind_world[16]{};
};

struct GlbModel {
    std::vector<GlbMaterial> materials;
    std::vector<GlbSubmesh> submeshes;
    std::vector<GlbJoint> joints;
    std::vector<uint32_t> spring_order;
    std::vector<uint32_t> spring_leaves;
    uint64_t model_uid = 0;
    bool has_skin = false;
    float min_y = 0.0f;
    float max_y = 1.0f;
    float center_x = 0.0f;
    float center_z = 0.0f;
};

struct GlbSpringState {
    uint64_t model_uid = 0;
    bool initialized = false;
    float last_hips[3]{0.0f, 0.0f, 0.0f};
    float last_head[3]{0.0f, 0.0f, 0.0f};
    std::vector<std::array<float, 3>> tail_pos;
    std::vector<std::array<float, 3>> prev_tail;
};

struct GlbRenderParams {
    const float* vp_screen = nullptr;
    const float* bone_skin_mats = nullptr;   // bone_count * 16 floats (world * inv_bind)
    const float* bone_world_mats = nullptr;  // bone_count * 16 floats (world)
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
    GlbSpringState* spring_state = nullptr;
};

bool LoadGlbFromMemory(const uint8_t* bytes, size_t size, GlbModel& out);
HumanoidBone MatchHumanoidBoneName(const std::string& raw_name, bool* matched = nullptr);

void BuildGlbDrawCommands(const GlbModel& model, const GlbRenderParams& params,
                          std::vector<ps2::hw::GsCustomMeshCmd>& out_cmds);

}  // namespace hctp
