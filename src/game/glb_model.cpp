#include "game/glb_model.h"
#include "app/app.h"
#include "core/log.h"

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>
#include <stb_image.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace hctp {

namespace {

std::atomic<uint64_t> g_next_glb_tex_id{1};
std::atomic<uint64_t> g_next_glb_model_id{1};

void Mat4Identity(float m[16]) {
    std::memset(m, 0, sizeof(float) * 16);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

void Mat4Mul(float out[16], const float a[16], const float b[16]) {
    float r[16];
    for (int col = 0; col < 4; ++col) {
        const float b0 = b[col * 4 + 0];
        const float b1 = b[col * 4 + 1];
        const float b2 = b[col * 4 + 2];
        const float b3 = b[col * 4 + 3];
        for (int row = 0; row < 4; ++row) {
            r[col * 4 + row] = a[row] * b0 + a[4 + row] * b1 + a[8 + row] * b2 + a[12 + row] * b3;
        }
    }
    std::memcpy(out, r, sizeof(r));
}

void Mat4FromAxisRotPivot(float out[16], const float from_dir[3], const float to_dir[3], const float pivot[3]) {
    Mat4Identity(out);
    const float fl = std::sqrt(from_dir[0] * from_dir[0] + from_dir[1] * from_dir[1] + from_dir[2] * from_dir[2]);
    const float tl = std::sqrt(to_dir[0] * to_dir[0] + to_dir[1] * to_dir[1] + to_dir[2] * to_dir[2]);
    if (fl < 1e-4f || tl < 1e-4f) return;
    const float fx = from_dir[0] / fl, fy = from_dir[1] / fl, fz = from_dir[2] / fl;
    const float tx = to_dir[0] / tl, ty = to_dir[1] / tl, tz = to_dir[2] / tl;
    const float dot = std::clamp(fx * tx + fy * ty + fz * tz, -1.0f, 1.0f);
    if (dot > 0.9995f) return;

    float ax = fy * tz - fz * ty;
    float ay = fz * tx - fx * tz;
    float az = fx * ty - fy * tx;
    const float al = std::sqrt(ax * ax + ay * ay + az * az);
    if (al < 1e-4f) return;
    ax /= al; ay /= al; az /= al;

    const float c = dot;
    const float s = std::sqrt(std::max(0.0f, 1.0f - c * c));
    const float omc = 1.0f - c;
    const float r00 = c + ax * ax * omc,      r01 = ax * ay * omc - az * s, r02 = ax * az * omc + ay * s;
    const float r10 = ay * ax * omc + az * s, r11 = c + ay * ay * omc,      r12 = ay * az * omc - ax * s;
    const float r20 = az * ax * omc - ay * s, r21 = az * ay * omc + ax * s, r22 = c + az * az * omc;

    out[0] = r00; out[4] = r01; out[8]  = r02;
    out[1] = r10; out[5] = r11; out[9]  = r12;
    out[2] = r20; out[6] = r21; out[10] = r22;
    out[12] = pivot[0] - (r00 * pivot[0] + r01 * pivot[1] + r02 * pivot[2]);
    out[13] = pivot[1] - (r10 * pivot[0] + r11 * pivot[1] + r12 * pivot[2]);
    out[14] = pivot[2] - (r20 * pivot[0] + r21 * pivot[1] + r22 * pivot[2]);
}

void Mat3FromTwoUnitDirs(float r[9], const float from[3], const float to[3]) {
    const float dot = std::clamp(from[0] * to[0] + from[1] * to[1] + from[2] * to[2], -1.0f, 1.0f);
    if (dot > 0.9999f) {
        r[0] = 1; r[3] = 0; r[6] = 0;
        r[1] = 0; r[4] = 1; r[7] = 0;
        r[2] = 0; r[5] = 0; r[8] = 1;
        return;
    }
    float ax = from[1] * to[2] - from[2] * to[1];
    float ay = from[2] * to[0] - from[0] * to[2];
    float az = from[0] * to[1] - from[1] * to[0];
    float al = std::sqrt(ax * ax + ay * ay + az * az);
    if (al < 1e-5f) {
        if (std::fabs(from[0]) < 0.9f) { ax = 0; ay = -from[2]; az = from[1]; }
        else { ax = -from[2]; ay = 0; az = from[0]; }
        al = std::sqrt(ax * ax + ay * ay + az * az);
        if (al < 1e-5f) {
            r[0] = 1; r[3] = 0; r[6] = 0;
            r[1] = 0; r[4] = 1; r[7] = 0;
            r[2] = 0; r[5] = 0; r[8] = 1;
            return;
        }
    }
    ax /= al; ay /= al; az /= al;
    const float c = dot;
    const float s = std::sqrt(std::max(0.0f, 1.0f - c * c));
    const float omc = 1.0f - c;
    r[0] = c + ax * ax * omc;      r[3] = ax * ay * omc - az * s; r[6] = ax * az * omc + ay * s;
    r[1] = ay * ax * omc + az * s; r[4] = c + ay * ay * omc;      r[7] = ay * az * omc - ax * s;
    r[2] = az * ax * omc - ay * s; r[5] = az * ay * omc + ax * s; r[8] = c + az * az * omc;
}

void Mat4MulUpper3x3Left(float out[16], const float r[9], const float m[16]) {
    for (int col = 0; col < 3; ++col) {
        const float mx = m[col * 4 + 0];
        const float my = m[col * 4 + 1];
        const float mz = m[col * 4 + 2];
        out[col * 4 + 0] = r[0] * mx + r[3] * my + r[6] * mz;
        out[col * 4 + 1] = r[1] * mx + r[4] * my + r[7] * mz;
        out[col * 4 + 2] = r[2] * mx + r[5] * my + r[8] * mz;
        out[col * 4 + 3] = 0.0f;
    }
    out[15] = 1.0f;
}

SpringKind ClassifySpringBone(const std::string& raw_name) {
    if (raw_name.empty()) return SpringKind::None;
    std::string low;
    low.reserve(raw_name.size());
    for (unsigned char c : raw_name) {
        low.push_back((c < 0x80u) ? static_cast<char>(std::tolower(c)) : static_cast<char>(c));
    }
    auto has = [&](const char* needle) { return low.find(needle) != std::string::npos; };
    if (has("thumb") || has("index") || has("middle") || has("ring") || has("pinky") ||
        has("eye") || has("tooth") || has("nose") || has("jaw") || has("mouth") ||
        has("brow") || has("lip") || has("cheek") || has("bust") || has("handle") ||
        has("\xe7\x9b\xae") || has("\xe3\x81\xbb\xe3\x81\xbb") || has("\xe3\x81\x82\xe3\x81\x94")) {
        return SpringKind::None;
    }
    if (has("skirt") || has("coat") || has("cape") || has("mantle") || has("cloak") ||
        has("dress") || has("robe") || has("hakama") || has("jacket") || has("apron") ||
        has("suso") || has("\xe3\x82\xb9\xe3\x82\xab\xe3\x83\xbc\xe3\x83\x88") ||
        has("\xe3\x83\x9e\xe3\x83\xb3\xe3\x83\x88") || has("\xe8\xa3\xbe")) {
        return SpringKind::Skirt;
    }
    if (has("tail") || has("shippo") || has("\xe5\xb0\xbb\xe5\xb0\xbe") ||
        has("\xe3\x81\x97\xe3\x81\xa3\xe3\x81\xbd")) {
        return SpringKind::Tail;
    }
    if (has("hair") || has("bang") || has("ahoge") || has("braid") || has("kami") ||
        has("\xe9\xab\xaa")) {
        return SpringKind::Hair;
    }
    if (has("ear") || has("mimi") || has("\xe8\x80\xb3")) {
        return SpringKind::Ear;
    }
    if (has("cloth") || has("ribbon") || has("scarf") || has("sleeve") || has("collar") || has("collor") ||
        has("frill") || has("tassel") || has("cord") || has("acc") || has("tie") ||
        has("\xe3\x83\xaa\xe3\x83\x9c\xe3\x83\xb3") || has("\xe8\xa2\x96") || has("\xe7\xb4\x90")) {
        return SpringKind::Cloth;
    }
    return SpringKind::None;
}

inline void TransformPoint(const float m[16], float x, float y, float z, float& ox, float& oy, float& oz) {
    ox = m[0] * x + m[4] * y + m[8] * z + m[12];
    oy = m[1] * x + m[5] * y + m[9] * z + m[13];
    oz = m[2] * x + m[6] * y + m[10] * z + m[14];
}

inline void TransformDir(const float m[16], float x, float y, float z, float& ox, float& oy, float& oz) {
    ox = m[0] * x + m[4] * y + m[8] * z;
    oy = m[1] * x + m[5] * y + m[9] * z;
    oz = m[2] * x + m[6] * y + m[10] * z;
}

void DownscaleBilinear(const uint8_t* src, uint32_t sw, uint32_t sh,
                       std::vector<uint8_t>& dst, uint32_t dw, uint32_t dh) {
    dst.resize(static_cast<size_t>(dw) * dh * 4u);
    const float sx = static_cast<float>(sw) / static_cast<float>(dw);
    const float sy = static_cast<float>(sh) / static_cast<float>(dh);
    for (uint32_t y = 0; y < dh; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f) * sy - 0.5f;
        const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, static_cast<int>(sh - 1u));
        const int y1 = std::min(y0 + 1, static_cast<int>(sh - 1u));
        const float wy = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);
        const uint8_t* r0 = src + static_cast<size_t>(y0) * sw * 4u;
        const uint8_t* r1 = src + static_cast<size_t>(y1) * sw * 4u;
        uint8_t* out = dst.data() + static_cast<size_t>(y) * dw * 4u;
        for (uint32_t x = 0; x < dw; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) * sx - 0.5f;
            const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, static_cast<int>(sw - 1u));
            const int x1 = std::min(x0 + 1, static_cast<int>(sw - 1u));
            const float wx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);
            const uint8_t* p00 = r0 + x0 * 4;
            const uint8_t* p10 = r0 + x1 * 4;
            const uint8_t* p01 = r1 + x0 * 4;
            const uint8_t* p11 = r1 + x1 * 4;
            for (int c = 0; c < 4; ++c) {
                const float top = static_cast<float>(p00[c]) * (1.0f - wx) + static_cast<float>(p10[c]) * wx;
                const float bot = static_cast<float>(p01[c]) * (1.0f - wx) + static_cast<float>(p11[c]) * wx;
                out[x * 4 + c] = static_cast<uint8_t>(std::clamp(static_cast<int>(top * (1.0f - wy) + bot * wy + 0.5f), 0, 255));
            }
        }
    }
}

std::shared_ptr<std::vector<uint32_t>> DecodeEmbeddedTexture(const cgltf_image* img, uint32_t& out_w, uint32_t& out_h) {
    out_w = out_h = 0;
    if (!img || !img->buffer_view || !img->buffer_view->buffer || !img->buffer_view->buffer->data) return nullptr;
    const uint8_t* ptr = static_cast<const uint8_t*>(img->buffer_view->buffer->data) + img->buffer_view->offset;
    const size_t sz = img->buffer_view->size;
    if (sz == 0 || sz > 32u * 1024u * 1024u) return nullptr;

    int w = 0, h = 0, comp = 0;
    stbi_uc* px = stbi_load_from_memory(ptr, static_cast<int>(sz), &w, &h, &comp, 4);
    if (!px || w <= 0 || h <= 0) {
        if (px) stbi_image_free(px);
        return nullptr;
    }

    const uint32_t cfg_cap = app::Get().texture_max_size;
    const uint32_t cap = (cfg_cap == 512u || cfg_cap == 1024u) ? cfg_cap : 1024u;
    uint32_t uw = static_cast<uint32_t>(w);
    uint32_t uh = static_cast<uint32_t>(h);
    std::vector<uint8_t> resized;
    const uint8_t* src = px;
    if (uw > cap || uh > cap) {
        const float sc = static_cast<float>(cap) / static_cast<float>(std::max(uw, uh));
        const uint32_t nw = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(static_cast<float>(uw) * sc)));
        const uint32_t nh = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(static_cast<float>(uh) * sc)));
        DownscaleBilinear(px, uw, uh, resized, nw, nh);
        uw = nw;
        uh = nh;
        src = resized.data();
    }

    auto rgba = std::make_shared<std::vector<uint32_t>>(static_cast<size_t>(uw) * uh);
    for (size_t i = 0; i < rgba->size(); ++i) {
        const uint8_t* p = src + i * 4u;
        const uint32_t a_ps2 = (static_cast<uint32_t>(p[3]) * 128u + 127u) / 255u;
        (*rgba)[i] = static_cast<uint32_t>(p[0]) |
                     (static_cast<uint32_t>(p[1]) << 8) |
                     (static_cast<uint32_t>(p[2]) << 16) |
                     (a_ps2 << 24);
    }
    stbi_image_free(px);
    out_w = uw;
    out_h = uh;
    return rgba;
}

std::string NormalizeBoneName(const std::string& raw) {
    std::string s;
    s.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c == ':' || c == '.' || c == '-' || c == ' ') s.push_back('_');
        else s.push_back(static_cast<char>(std::tolower(c)));
    }
    static constexpr const char* kPrefixes[] = {
        "mixamorig_", "mixamorig", "bip01_", "bip001_", "valvebiped_bip01_",
        "j_bip_c_", "def_", "org_", "mch_", "bone_", "sk_", "chr_"
    };
    bool stripped = true;
    while (stripped) {
        stripped = false;
        for (const char* pref : kPrefixes) {
            const size_t n = std::strlen(pref);
            if (s.size() > n && s.compare(0, n, pref) == 0) {
                s.erase(0, n);
                stripped = true;
                break;
            }
        }
        while (!s.empty() && s.front() == '_') s.erase(s.begin());
    }
    return s;
}

bool HasSideLeft(const std::string& s) {
    if (s.find("left") != std::string::npos) return true;
    if (s.rfind("l_", 0) == 0 || s.rfind("j_bip_l_", 0) == 0) return true;
    if (s.size() >= 2 && s.compare(s.size() - 2, 2, "_l") == 0) return true;
    return false;
}

bool HasSideRight(const std::string& s) {
    if (s.find("right") != std::string::npos) return true;
    if (s.rfind("r_", 0) == 0 || s.rfind("j_bip_r_", 0) == 0) return true;
    if (s.size() >= 2 && s.compare(s.size() - 2, 2, "_r") == 0) return true;
    return false;
}

int ParseFingerPhalanx(const std::string& s) {
    if (s.find("tip") != std::string::npos || s.find("end") != std::string::npos) return -1;
    if (s.find("proximal") != std::string::npos || s.find("metacarpal") != std::string::npos) return 0;
    if (s.find("intermediate") != std::string::npos || s.find("medial") != std::string::npos) return 1;
    if (s.find("distal") != std::string::npos) return 2;
    int val = -1;
    for (size_t i = s.size(); i > 0; --i) {
        if (std::isdigit(static_cast<unsigned char>(s[i - 1]))) {
            size_t j = i;
            while (j > 0 && std::isdigit(static_cast<unsigned char>(s[j - 1]))) --j;
            val = std::atoi(s.substr(j, i - j).c_str());
            break;
        }
    }
    if (val >= 1 && val <= 3) return val - 1;
    return -1;
}

inline bool IsLeftFinger(HumanoidBone b) {
    return b >= HumanoidBone::LThumb1 && b <= HumanoidBone::LPinky3;
}

inline bool IsRightFinger(HumanoidBone b) {
    return b >= HumanoidBone::RThumb1 && b <= HumanoidBone::RPinky3;
}

}  // namespace

HumanoidBone MatchHumanoidBoneName(const std::string& raw_name, bool* matched) {
    auto ret = [&](HumanoidBone b) {
        if (matched) *matched = true;
        return b;
    };
    const std::string s = NormalizeBoneName(raw_name);
    if (s.empty()) {
        if (matched) *matched = false;
        return HumanoidBone::Hips;
    }

    // Native HCTP skeleton names (root = pelvis/hips, koshi = waist/spine, mune = chest)
    if (s == "root") return ret(HumanoidBone::Hips);
    if (s == "koshi") return ret(HumanoidBone::Spine);
    if (s == "mune") return ret(HumanoidBone::Chest);
    if (s == "kubi") return ret(HumanoidBone::Neck);
    if (s == "atama") return ret(HumanoidBone::Head);
    if (s == "l_sakotsu") return ret(HumanoidBone::LShoulder);
    if (s == "l_ninoude" || s == "l_ninoude_x") return ret(HumanoidBone::LArm);
    if (s == "l_kote" || s == "l_kote_x") return ret(HumanoidBone::LForeArm);
    if (s == "l_te") return ret(HumanoidBone::LHand);
    if (s == "r_sakotsu") return ret(HumanoidBone::RShoulder);
    if (s == "r_ninoude" || s == "r_ninoude_x") return ret(HumanoidBone::RArm);
    if (s == "r_kote" || s == "r_kote_x") return ret(HumanoidBone::RForeArm);
    if (s == "r_te") return ret(HumanoidBone::RHand);
    if (s == "l_momo") return ret(HumanoidBone::LUpLeg);
    if (s == "l_sune") return ret(HumanoidBone::LLeg);
    if (s == "l_ashi") return ret(HumanoidBone::LFoot);
    if (s == "l_tsumasaki") return ret(HumanoidBone::LToe);
    if (s == "r_momo") return ret(HumanoidBone::RUpLeg);
    if (s == "r_sune") return ret(HumanoidBone::RLeg);
    if (s == "r_ashi") return ret(HumanoidBone::RFoot);
    if (s == "r_tsumasaki") return ret(HumanoidBone::RToe);
    if (s.size() == 8 && (s.compare(0, 6, "l_yubi") == 0 || s.compare(0, 6, "r_yubi") == 0)) {
        const int finger = s[6] - '0';
        const int seg = s[7] - '0';
        if (finger >= 0 && finger <= 4 && seg >= 0 && seg <= 2) {
            const auto base = (s[0] == 'l') ? HumanoidBone::LThumb1 : HumanoidBone::RThumb1;
            return ret(static_cast<HumanoidBone>(static_cast<uint8_t>(base) + finger * 3 + seg));
        }
    }

    // Mixamo / Humanoid / VRM / Blender
    const bool is_l = HasSideLeft(s);
    const bool is_r = HasSideRight(s);

    if (s == "hips" || s == "pelvis" || s == "hip" || s == "waist") return ret(HumanoidBone::Hips);
    if (s == "head" || s.find("head") == 0) return ret(HumanoidBone::Head);
    if (s == "neck" || s.find("neck") != std::string::npos) return ret(HumanoidBone::Neck);
    if (s.find("chest") != std::string::npos || s == "spine1" || s == "spine2" || s == "spine_1" ||
        s == "spine_2" || s == "spine_02" || s == "spine_03" || s == "torso") {
        return ret(HumanoidBone::Chest);
    }
    if (s.find("spine") != std::string::npos) return ret(HumanoidBone::Spine);

    if (is_l || is_r) {
        const bool is_face_or_acc =
            s.find("eye") != std::string::npos || s.find("mouth") != std::string::npos ||
            s.find("brow") != std::string::npos || s.find("lip") != std::string::npos ||
            s.find("cheek") != std::string::npos || s.find("ear") != std::string::npos ||
            s.find("sp_") != std::string::npos || s.find("acc") != std::string::npos;
        if (!is_face_or_acc) {
            int finger = -1;
            if (s.find("thumb") != std::string::npos) finger = 0;
            else if (s.find("index") != std::string::npos) finger = 1;
            else if (s.find("middle") != std::string::npos) finger = 2;
            else if (s.find("ring") != std::string::npos) finger = 3;
            else if (s.find("pinky") != std::string::npos || s.find("little") != std::string::npos) finger = 4;
            if (finger >= 0) {
                const int seg = ParseFingerPhalanx(s);
                if (seg >= 0 && seg <= 2) {
                    const auto base = is_l ? HumanoidBone::LThumb1 : HumanoidBone::RThumb1;
                    return ret(static_cast<HumanoidBone>(static_cast<uint8_t>(base) + finger * 3 + seg));
                }
                if (matched) *matched = false;
                return is_l ? HumanoidBone::LHand : HumanoidBone::RHand;
            }
        }
        if (s.find("clavicle") != std::string::npos || s.find("shoulder") != std::string::npos) {
            return ret(is_l ? HumanoidBone::LShoulder : HumanoidBone::RShoulder);
        }
        if (s.find("forearm") != std::string::npos || s.find("lowerarm") != std::string::npos ||
            s.find("lower_arm") != std::string::npos || s.find("elbow") != std::string::npos) {
            return ret(is_l ? HumanoidBone::LForeArm : HumanoidBone::RForeArm);
        }
        if (s.find("hand") != std::string::npos || s.find("wrist") != std::string::npos) {
            if (s.find("thumb") == std::string::npos && s.find("index") == std::string::npos &&
                s.find("middle") == std::string::npos && s.find("ring") == std::string::npos &&
                s.find("pinky") == std::string::npos) {
                return ret(is_l ? HumanoidBone::LHand : HumanoidBone::RHand);
            }
        }
        if (s.find("upperarm") != std::string::npos || s.find("upper_arm") != std::string::npos ||
            s.find("arm") != std::string::npos) {
            return ret(is_l ? HumanoidBone::LArm : HumanoidBone::RArm);
        }
        if (s.find("upleg") != std::string::npos || s.find("up_leg") != std::string::npos ||
            s.find("upperleg") != std::string::npos || s.find("upper_leg") != std::string::npos ||
            s.find("thigh") != std::string::npos) {
            return ret(is_l ? HumanoidBone::LUpLeg : HumanoidBone::RUpLeg);
        }
        if (s.find("toe") != std::string::npos) {
            return ret(is_l ? HumanoidBone::LToe : HumanoidBone::RToe);
        }
        if (s.find("foot") != std::string::npos || s.find("ankle") != std::string::npos) {
            return ret(is_l ? HumanoidBone::LFoot : HumanoidBone::RFoot);
        }
        if (s.find("leg") != std::string::npos || s.find("calf") != std::string::npos ||
            s.find("shin") != std::string::npos || s.find("knee") != std::string::npos) {
            return ret(is_l ? HumanoidBone::LLeg : HumanoidBone::RLeg);
        }
    }

    if (matched) *matched = false;
    return HumanoidBone::Hips;
}

bool LoadGlbFromMemory(const uint8_t* bytes, size_t size, GlbModel& out) {
    out = GlbModel{};
    if (!bytes || size < 12u) return false;

    cgltf_options opts{};
    cgltf_data* data = nullptr;
    if (cgltf_parse(&opts, bytes, size, &data) != cgltf_result_success || !data) {
        return false;
    }
    if (cgltf_load_buffers(&opts, data, nullptr) != cgltf_result_success) {
        cgltf_free(data);
        return false;
    }

    // Build material table (index 0 = fallback white material)
    GlbMaterial default_mat{};
    out.materials.push_back(default_mat);
    std::unordered_map<const cgltf_material*, uint32_t> mat_map;
    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material& m = data->materials[i];
        GlbMaterial gm{};
        if (m.has_pbr_metallic_roughness) {
            for (int c = 0; c < 4; ++c) gm.base_color[c] = m.pbr_metallic_roughness.base_color_factor[c];
            if (m.pbr_metallic_roughness.base_color_texture.texture &&
                m.pbr_metallic_roughness.base_color_texture.texture->image) {
                gm.tex_rgba = DecodeEmbeddedTexture(
                    m.pbr_metallic_roughness.base_color_texture.texture->image, gm.tex_w, gm.tex_h);
                if (gm.tex_rgba && gm.tex_w > 0 && gm.tex_h > 0) {
                    gm.tex_key = 0x8000000000000000ull | g_next_glb_tex_id.fetch_add(1, std::memory_order_relaxed);
                }
            }
        }
        gm.alpha_blend = (m.alpha_mode == cgltf_alpha_mode_blend);
        gm.alpha_test = (m.alpha_mode == cgltf_alpha_mode_mask);
        gm.double_sided = m.double_sided != 0;
        mat_map[&m] = static_cast<uint32_t>(out.materials.size());
        out.materials.push_back(std::move(gm));
    }

    const cgltf_skin* active_skin = (data->skins_count > 0) ? &data->skins[0] : nullptr;
    if (active_skin && active_skin->joints_count > 0) {
        out.has_skin = true;
        out.joints.resize(active_skin->joints_count);
        std::unordered_map<const cgltf_node*, int> node_to_joint;
        for (cgltf_size j = 0; j < active_skin->joints_count; ++j) {
            node_to_joint[active_skin->joints[j]] = static_cast<int>(j);
        }
        for (cgltf_size j = 0; j < active_skin->joints_count; ++j) {
            const cgltf_node* jn = active_skin->joints[j];
            GlbJoint& gj = out.joints[j];
            gj.name = jn && jn->name ? jn->name : "";
            gj.parent = -1;
            if (jn && jn->parent) {
                auto it = node_to_joint.find(jn->parent);
                if (it != node_to_joint.end()) gj.parent = it->second;
            }
            if (jn) cgltf_node_transform_world(jn, gj.bind_world);
            else Mat4Identity(gj.bind_world);
            gj.mapped_bone = MatchHumanoidBoneName(gj.name, &gj.mapped_direct);
        }
        // Unmapped child joints (fingers, hair, accessories) inherit their nearest mapped ancestor bone.
        for (size_t j = 0; j < out.joints.size(); ++j) {
            if (out.joints[j].mapped_direct) continue;
            int cur = out.joints[j].parent;
            int guard = 64;
            while (cur >= 0 && guard-- > 0) {
                if (out.joints[cur].mapped_direct) {
                    out.joints[j].mapped_bone = out.joints[cur].mapped_bone;
                    break;
                }
                cur = out.joints[cur].parent;
            }
        }
    }

    float min_x = 1e9f, max_x = -1e9f, min_y = 1e9f, max_y = -1e9f, min_z = 1e9f, max_z = -1e9f;
    bool any_vtx = false;

    for (cgltf_size ni = 0; ni < data->nodes_count; ++ni) {
        const cgltf_node& node = data->nodes[ni];
        if (!node.mesh) continue;
        float node_world[16];
        cgltf_node_transform_world(&node, node_world);
        const bool skinned_node = (node.skin != nullptr && node.skin == active_skin);

        const cgltf_mesh& mesh = *node.mesh;
        for (cgltf_size pi = 0; pi < mesh.primitives_count; ++pi) {
            const cgltf_primitive& prim = mesh.primitives[pi];
            if (prim.type != cgltf_primitive_type_triangles) continue;

            const cgltf_accessor* acc_pos = nullptr;
            const cgltf_accessor* acc_norm = nullptr;
            const cgltf_accessor* acc_uv = nullptr;
            const cgltf_accessor* acc_joints = nullptr;
            const cgltf_accessor* acc_weights = nullptr;

            for (cgltf_size ai = 0; ai < prim.attributes_count; ++ai) {
                const cgltf_attribute& attr = prim.attributes[ai];
                if (attr.type == cgltf_attribute_type_position) acc_pos = attr.data;
                else if (attr.type == cgltf_attribute_type_normal) acc_norm = attr.data;
                else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) acc_uv = attr.data;
                else if (attr.type == cgltf_attribute_type_joints && attr.index == 0) acc_joints = attr.data;
                else if (attr.type == cgltf_attribute_type_weights && attr.index == 0) acc_weights = attr.data;
            }
            if (!acc_pos || acc_pos->count == 0) continue;

            GlbSubmesh sub{};
            auto mit = prim.material ? mat_map.find(prim.material) : mat_map.end();
            sub.material_idx = (mit != mat_map.end()) ? mit->second : 0u;

            std::vector<uint32_t> used_orig_verts;
            if (prim.indices) {
                const size_t icnt = prim.indices->count;
                if (icnt < 3u) continue;
                sub.indices.resize(icnt);
                std::vector<uint32_t> remap(acc_pos->count, UINT32_MAX);
                used_orig_verts.reserve(std::min<size_t>(acc_pos->count, icnt));
                for (size_t ii = 0; ii < icnt; ++ii) {
                    const uint32_t raw_idx = static_cast<uint32_t>(cgltf_accessor_read_index(prim.indices, ii));
                    const uint32_t safe_idx = (raw_idx < acc_pos->count) ? raw_idx : 0u;
                    uint32_t mapped = remap[safe_idx];
                    if (mapped == UINT32_MAX) {
                        mapped = static_cast<uint32_t>(used_orig_verts.size());
                        remap[safe_idx] = mapped;
                        used_orig_verts.push_back(safe_idx);
                    }
                    sub.indices[ii] = mapped;
                }
            } else {
                if (acc_pos->count < 3u) continue;
                used_orig_verts.resize(acc_pos->count);
                sub.indices.resize(acc_pos->count);
                for (size_t ii = 0; ii < acc_pos->count; ++ii) {
                    used_orig_verts[ii] = static_cast<uint32_t>(ii);
                    sub.indices[ii] = static_cast<uint32_t>(ii);
                }
            }

            sub.vertices.resize(used_orig_verts.size());
            for (size_t ci = 0; ci < used_orig_verts.size(); ++ci) {
                const cgltf_size vi = used_orig_verts[ci];
                GlbVertex& v = sub.vertices[ci];
                float p[3]{0, 0, 0};
                cgltf_accessor_read_float(acc_pos, vi, p, 3);
                if (!skinned_node) {
                    TransformPoint(node_world, p[0], p[1], p[2], v.px, v.py, v.pz);
                } else {
                    v.px = p[0];
                    v.py = p[1];
                    v.pz = p[2];
                }
                min_x = std::min(min_x, v.px);
                max_x = std::max(max_x, v.px);
                min_y = std::min(min_y, v.py);
                max_y = std::max(max_y, v.py);
                min_z = std::min(min_z, v.pz);
                max_z = std::max(max_z, v.pz);
                any_vtx = true;

                if (acc_norm) {
                    float n[3]{0, 1, 0};
                    cgltf_accessor_read_float(acc_norm, vi, n, 3);
                    if (!skinned_node) {
                        TransformDir(node_world, n[0], n[1], n[2], v.nx, v.ny, v.nz);
                    } else {
                        v.nx = n[0];
                        v.ny = n[1];
                        v.nz = n[2];
                    }
                    const float len = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                    if (len > 1e-5f) {
                        v.nx /= len;
                        v.ny /= len;
                        v.nz /= len;
                    }
                }
                if (acc_uv) {
                    float uv[2]{0, 0};
                    cgltf_accessor_read_float(acc_uv, vi, uv, 2);
                    v.u = uv[0];
                    v.v = uv[1];
                }
                if (skinned_node && acc_joints && acc_weights) {
                    cgltf_uint jv[4]{0, 0, 0, 0};
                    float wv[4]{1, 0, 0, 0};
                    cgltf_accessor_read_uint(acc_joints, vi, jv, 4);
                    cgltf_accessor_read_float(acc_weights, vi, wv, 4);
                    float wsum = wv[0] + wv[1] + wv[2] + wv[3];
                    if (wsum < 1e-5f) {
                        wv[0] = 1.0f;
                        wv[1] = wv[2] = wv[3] = 0.0f;
                        wsum = 1.0f;
                    }
                    const uint32_t max_j = static_cast<uint32_t>(std::max<size_t>(1, out.joints.size()));
                    int order[4]{0, 1, 2, 3};
                    std::sort(order, order + 4, [&](int a, int b) { return wv[a] > wv[b]; });
                    float nw[4]{0, 0, 0, 0};
                    float nwsum = 0.0f;
                    for (int k = 0; k < 4; ++k) {
                        const int src_k = order[k];
                        v.joints[k] = static_cast<uint16_t>(jv[src_k] < max_j ? jv[src_k] : 0u);
                        const float wk = wv[src_k] / wsum;
                        if (k == 0 || wk >= 0.02f) {
                            nw[k] = wk;
                            nwsum += wk;
                        }
                    }
                    if (nwsum > 1e-5f) {
                        for (int k = 0; k < 4; ++k) nw[k] /= nwsum;
                    } else {
                        nw[0] = 1.0f;
                    }
                    if (nw[0] >= 0.96f) {
                        v.weights[0] = 1.0f;
                        v.weights[1] = v.weights[2] = v.weights[3] = 0.0f;
                    } else {
                        for (int k = 0; k < 4; ++k) v.weights[k] = nw[k];
                    }
                }
            }

            bool is_dup = false;
            const GlbMaterial& cur_mat = out.materials[sub.material_idx < out.materials.size() ? sub.material_idx : 0u];
            for (const auto& prev : out.submeshes) {
                const GlbMaterial& pm = out.materials[prev.material_idx < out.materials.size() ? prev.material_idx : 0u];
                if (prev.vertices.size() == sub.vertices.size() &&
                    prev.indices.size() == sub.indices.size() &&
                    pm.double_sided == cur_mat.double_sided &&
                    pm.alpha_blend == cur_mat.alpha_blend &&
                    !sub.vertices.empty() &&
                    prev.vertices.front().px == sub.vertices.front().px &&
                    prev.vertices.front().py == sub.vertices.front().py &&
                    prev.vertices.back().px == sub.vertices.back().px &&
                    prev.vertices.back().py == sub.vertices.back().py &&
                    prev.indices == sub.indices) {
                    is_dup = true;
                    break;
                }
            }
            if (!is_dup && sub.indices.size() >= 3u) {
                out.submeshes.push_back(std::move(sub));
            }
        }
    }

    cgltf_free(data);

    if (!any_vtx || out.submeshes.empty()) return false;
    out.min_y = min_y;
    out.max_y = max_y;
    out.center_x = 0.5f * (min_x + max_x);
    out.center_z = 0.5f * (min_z + max_z);
    out.model_uid = g_next_glb_model_id.fetch_add(1, std::memory_order_relaxed);

    if (out.has_skin && !out.joints.empty()) {
        const float glb_h = std::max(1e-3f, out.max_y - out.min_y);
        const float min_seg2 = (glb_h * 0.008f) * (glb_h * 0.008f);

        for (size_t j = 0; j < out.joints.size(); ++j) {
            if (!out.joints[j].mapped_direct) {
                out.joints[j].spring_kind = ClassifySpringBone(out.joints[j].name);
            }
        }
        for (int pass = 0; pass < 8; ++pass) {
            bool changed = false;
            for (size_t j = 0; j < out.joints.size(); ++j) {
                if (out.joints[j].mapped_direct || out.joints[j].spring_kind != SpringKind::None) continue;
                const int p = out.joints[j].parent;
                if (p >= 0 && static_cast<size_t>(p) < out.joints.size() &&
                    out.joints[p].spring_kind != SpringKind::None) {
                    out.joints[j].spring_kind = out.joints[p].spring_kind;
                    changed = true;
                }
            }
            if (!changed) break;
        }
        for (auto& gj : out.joints) {
            if (gj.spring_kind == SpringKind::Skirt || gj.spring_kind == SpringKind::Cloth) {
                gj.no_backface_cull = true;
            }
        }
        for (size_t j = 0; j < out.joints.size(); ++j) {
            if (out.joints[j].spring_kind == SpringKind::None) continue;
            const int p = out.joints[j].parent;
            if (p >= 0 && static_cast<size_t>(p) < out.joints.size() &&
                out.joints[p].spring_kind != SpringKind::None && out.joints[p].primary_child < 0) {
                const float dx = out.joints[j].bind_world[12] - out.joints[p].bind_world[12];
                const float dy = out.joints[j].bind_world[13] - out.joints[p].bind_world[13];
                const float dz = out.joints[j].bind_world[14] - out.joints[p].bind_world[14];
                if (dx * dx + dy * dy + dz * dz > min_seg2) {
                    out.joints[p].primary_child = static_cast<int>(j);
                }
            }
        }
        for (size_t j = 0; j < out.joints.size(); ++j) {
            GlbJoint& gj = out.joints[j];
            if (gj.spring_kind == SpringKind::None) continue;
            if (gj.primary_child < 0) {
                const int p = gj.parent;
                const bool parent_is_active_spring =
                    (p >= 0 && static_cast<size_t>(p) < out.joints.size() &&
                     out.joints[p].spring_kind != SpringKind::None &&
                     out.joints[p].primary_child >= 0);
                if (parent_is_active_spring) {
                    out.spring_leaves.push_back(static_cast<uint32_t>(j));
                }
                gj.spring_kind = SpringKind::None;
            }
        }
        std::vector<uint8_t> visited(out.joints.size(), 0u);
        auto emit_topo = [&](auto&& self, size_t j, int depth) -> void {
            if (visited[j] || depth > 64) return;
            visited[j] = 1u;
            const int p = out.joints[j].parent;
            if (p >= 0 && static_cast<size_t>(p) < out.joints.size() &&
                out.joints[p].spring_kind != SpringKind::None) {
                self(self, static_cast<size_t>(p), depth + 1);
                out.joints[j].chain_depth = static_cast<uint8_t>(std::min<int>(255, out.joints[p].chain_depth + 1));
            } else {
                out.joints[j].chain_depth = 0;
            }
            out.spring_order.push_back(static_cast<uint32_t>(j));
        };
        for (size_t j = 0; j < out.joints.size(); ++j) {
            if (out.joints[j].spring_kind != SpringKind::None) emit_topo(emit_topo, j, 0);
        }
        std::stable_sort(out.spring_order.begin(), out.spring_order.end(), [&](uint32_t a, uint32_t b) {
            return out.joints[a].chain_depth < out.joints[b].chain_depth;
        });

        for (uint32_t ja : out.spring_order) {
            GlbJoint& ga = out.joints[ja];
            if (ga.spring_kind != SpringKind::Skirt || ga.primary_child < 0) continue;
            const GlbJoint& ta = out.joints[ga.primary_child];
            int best0 = -1, best1 = -1;
            float d0 = 1e9f, d1 = 1e9f;
            for (uint32_t jb : out.spring_order) {
                if (jb == ja) continue;
                const GlbJoint& gb = out.joints[jb];
                if (gb.spring_kind != SpringKind::Skirt || gb.chain_depth != ga.chain_depth || gb.primary_child < 0) {
                    continue;
                }
                const GlbJoint& tb = out.joints[gb.primary_child];
                const float dx = ta.bind_world[12] - tb.bind_world[12];
                const float dy = ta.bind_world[13] - tb.bind_world[13];
                const float dz = ta.bind_world[14] - tb.bind_world[14];
                const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dist > glb_h * 0.28f || dist < 1e-4f) continue;
                if (dist < d0) {
                    d1 = d0; best1 = best0;
                    d0 = dist; best0 = static_cast<int>(jb);
                } else if (dist < d1) {
                    d1 = dist; best1 = static_cast<int>(jb);
                }
            }
            ga.ring_neighbors[0] = best0;
            ga.ring_neighbors[1] = best1;
            ga.ring_rest_dist[0] = (best0 >= 0) ? d0 : 0.0f;
            ga.ring_rest_dist[1] = (best1 >= 0) ? d1 : 0.0f;
        }
    }

    size_t total_vtx = 0, total_tri = 0;
    for (const auto& s : out.submeshes) {
        total_vtx += s.vertices.size();
        total_tri += s.indices.size() / 3u;
    }
    LOGR("glb: loaded %zu submesh(es), %zu vtx, %zu tri, %zu mat(s), %zu joint(s) (%zu spring segs), height=%.3f",
         out.submeshes.size(), total_vtx, total_tri, out.materials.size(), out.joints.size(),
         out.spring_order.size(), max_y - min_y);
    return true;
}

namespace {

struct JointLight {
    float kx, ky, kz;
    float fx, fy, fz;
};

struct ProjVtx {
    float sx, sy, sz, q;
    float u, v;
    float r, g, b, a;
    bool valid;
    bool no_cull;
};

JointLight MakeJointLight(const float m[16], const float w_key[3], const float w_fill[3]) {
    const float inv_s = 1.0f / std::max(1e-4f, std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]));
    return JointLight{
        (m[0] * w_key[0]  + m[1] * w_key[1]  + m[2] * w_key[2])  * inv_s,
        (m[4] * w_key[0]  + m[5] * w_key[1]  + m[6] * w_key[2])  * inv_s,
        (m[8] * w_key[0]  + m[9] * w_key[1]  + m[10] * w_key[2]) * inv_s,
        (m[0] * w_fill[0] + m[1] * w_fill[1] + m[2] * w_fill[2]) * inv_s,
        (m[4] * w_fill[0] + m[5] * w_fill[1] + m[6] * w_fill[2]) * inv_s,
        (m[8] * w_fill[0] + m[9] * w_fill[1] + m[10] * w_fill[2]) * inv_s,
    };
}

void ComputeGlbJointTransforms(const GlbModel& model, const GlbRenderParams& params,
                               std::vector<float>& vp_joints, std::vector<JointLight>& joint_lights) {
    const float glb_h = std::max(1e-4f, model.max_y - model.min_y);
    const float ps2_h = std::max(0.5f, std::fabs(params.ps2_max_y - params.ps2_min_y));
    const float auto_scale = (params.attach_mode ? (ps2_h * 0.16f / glb_h) : (ps2_h / glb_h)) * params.user_scale;
    const float sy = params.ps2_y_down ? -auto_scale : auto_scale;
    const float sz = params.ps2_z_neg_forward ? -auto_scale : auto_scale;

    float align_m[16];
    Mat4Identity(align_m);
    align_m[0] = auto_scale;
    align_m[5] = sy;
    align_m[10] = sz;
    align_m[12] = -model.center_x * auto_scale + params.user_offset[0];
    if (params.attach_mode) {
        const float cy = 0.5f * (model.min_y + model.max_y);
        align_m[13] = -cy * sy + (params.ps2_y_down ? -params.user_offset[1] : params.user_offset[1]);
        align_m[14] = -model.center_z * sz + (params.ps2_z_neg_forward ? -params.user_offset[2] : params.user_offset[2]);
    } else {
        align_m[13] = (params.ps2_min_y - model.min_y * sy) + params.user_offset[1];
        align_m[14] = -model.center_z * sz + params.user_offset[2];
    }

    const float up_sign = params.ps2_y_down ? -1.0f : 1.0f;
    const float w_key[3]  = { 0.30f,  0.85f * up_sign,  0.43f};
    const float w_fill[3] = {-0.40f,  0.35f * up_sign, -0.50f};
    const float* vp = params.vp_screen;

    if (params.attach_mode) {
        float attach_mat[16];
        const float* bw = params.bone_world_mats + static_cast<size_t>(params.attach_bone_idx) * 16u;
        Mat4Mul(attach_mat, bw, align_m);
        vp_joints.resize(16u);
        Mat4Mul(vp_joints.data(), vp, attach_mat);
        joint_lights.resize(1u);
        joint_lights[0] = MakeJointLight(attach_mat, w_key, w_fill);
        return;
    }

    // Align A-pose glTF arms onto HCTP T-pose around shoulder pivots.
    float glb_ps2_pos[static_cast<size_t>(HumanoidBone::Count)][3]{};
    bool glb_has_pos[static_cast<size_t>(HumanoidBone::Count)]{};
    for (const auto& gj : model.joints) {
        if (!gj.mapped_direct) continue;
        const size_t slot = static_cast<size_t>(gj.mapped_bone);
        if (slot < static_cast<size_t>(HumanoidBone::Count) && !glb_has_pos[slot]) {
            TransformPoint(align_m, gj.bind_world[12], gj.bind_world[13], gj.bind_world[14],
                           glb_ps2_pos[slot][0], glb_ps2_pos[slot][1], glb_ps2_pos[slot][2]);
            glb_has_pos[slot] = true;
        }
    }

    float l_arm_fix[16], r_arm_fix[16];
    Mat4Identity(l_arm_fix);
    Mat4Identity(r_arm_fix);
    auto build_arm_fix = [&](HumanoidBone upper, HumanoidBone lower, float out_m[16]) {
        const size_t u = static_cast<size_t>(upper);
        const size_t l = static_cast<size_t>(lower);
        if (!glb_has_pos[u] || !glb_has_pos[l] || !params.ps2_has_bind_pos[u] || !params.ps2_has_bind_pos[l]) return;
        const float gdir[3] = {
            glb_ps2_pos[l][0] - glb_ps2_pos[u][0],
            glb_ps2_pos[l][1] - glb_ps2_pos[u][1],
            glb_ps2_pos[l][2] - glb_ps2_pos[u][2],
        };
        const float pdir[3] = {
            params.ps2_bind_pos[l][0] - params.ps2_bind_pos[u][0],
            params.ps2_bind_pos[l][1] - params.ps2_bind_pos[u][1],
            params.ps2_bind_pos[l][2] - params.ps2_bind_pos[u][2],
        };
        Mat4FromAxisRotPivot(out_m, gdir, pdir, glb_ps2_pos[u]);
    };
    build_arm_fix(HumanoidBone::LArm, HumanoidBone::LForeArm, l_arm_fix);
    build_arm_fix(HumanoidBone::RArm, HumanoidBone::RForeArm, r_arm_fix);

    float l_align[16], r_align[16];
    Mat4Mul(l_align, l_arm_fix, align_m);
    Mat4Mul(r_align, r_arm_fix, align_m);

    const int fallback_bone = (params.hctp_bone_idx[static_cast<size_t>(HumanoidBone::Hips)] >= 0)
        ? params.hctp_bone_idx[static_cast<size_t>(HumanoidBone::Hips)] : 0;
    const size_t nj = std::max<size_t>(1u, model.joints.size());
    vp_joints.resize(nj * 16u);
    joint_lights.resize(nj);

    // FK retargeting onto the GLB's own joint hierarchy/proportions.
    thread_local std::vector<int> mapped_pb;
    thread_local std::vector<const float*> joint_align;
    thread_local std::vector<std::array<float, 3>> rest_pos;
    thread_local std::vector<std::array<float, 3>> anim_pos;
    thread_local std::vector<float> retarget_mats;
    thread_local std::vector<uint8_t> solved;
    mapped_pb.resize(nj);
    joint_align.resize(nj);
    rest_pos.resize(nj);
    anim_pos.resize(nj);
    retarget_mats.resize(nj * 16u);
    solved.assign(nj, 0u);

    std::array<int, static_cast<size_t>(HumanoidBone::Count)> hb_joint{};
    hb_joint.fill(-1);

    for (size_t j = 0; j < nj; ++j) {
        int pb = fallback_bone;
        const float* ua = align_m;
        if (j < model.joints.size()) {
            const HumanoidBone hb = model.joints[j].mapped_bone;
            const size_t slot = static_cast<size_t>(hb);
            if (model.joints[j].mapped_direct && slot < hb_joint.size() && hb_joint[slot] < 0) {
                hb_joint[slot] = static_cast<int>(j);
            }
            if (slot < params.hctp_bone_idx.size() && params.hctp_bone_idx[slot] >= 0) {
                pb = params.hctp_bone_idx[slot];
            } else if (IsLeftFinger(hb) && params.hctp_bone_idx[static_cast<size_t>(HumanoidBone::LHand)] >= 0) {
                pb = params.hctp_bone_idx[static_cast<size_t>(HumanoidBone::LHand)];
            } else if (IsRightFinger(hb) && params.hctp_bone_idx[static_cast<size_t>(HumanoidBone::RHand)] >= 0) {
                pb = params.hctp_bone_idx[static_cast<size_t>(HumanoidBone::RHand)];
            }
            if (hb == HumanoidBone::LArm || hb == HumanoidBone::LForeArm || hb == HumanoidBone::LHand || IsLeftFinger(hb)) {
                ua = l_align;
            } else if (hb == HumanoidBone::RArm || hb == HumanoidBone::RForeArm || hb == HumanoidBone::RHand || IsRightFinger(hb)) {
                ua = r_align;
            }
            TransformPoint(ua, model.joints[j].bind_world[12], model.joints[j].bind_world[13],
                           model.joints[j].bind_world[14], rest_pos[j][0], rest_pos[j][1], rest_pos[j][2]);
        } else {
            rest_pos[j] = {0.0f, 0.0f, 0.0f};
        }
        if (pb < 0 || static_cast<uint32_t>(pb) >= params.bone_count) pb = 0;
        mapped_pb[j] = pb;
        joint_align[j] = ua;
    }

    auto solve_joint = [&](auto&& self, size_t j, int depth) -> void {
        if (solved[j]) return;
        solved[j] = 1u;
        const int parent = (j < model.joints.size()) ? model.joints[j].parent : -1;
        if (parent < 0 || static_cast<size_t>(parent) >= nj || depth > 64) {
            const float* sm = params.bone_skin_mats + static_cast<size_t>(mapped_pb[j]) * 16u;
            TransformPoint(sm, rest_pos[j][0], rest_pos[j][1], rest_pos[j][2],
                           anim_pos[j][0], anim_pos[j][1], anim_pos[j][2]);
            return;
        }
        const size_t p = static_cast<size_t>(parent);
        self(self, p, depth + 1);
        const float* psm = params.bone_skin_mats + static_cast<size_t>(mapped_pb[p]) * 16u;
        float rx, ry, rz;
        TransformDir(psm, rest_pos[j][0] - rest_pos[p][0], rest_pos[j][1] - rest_pos[p][1],
                     rest_pos[j][2] - rest_pos[p][2], rx, ry, rz);
        anim_pos[j] = {anim_pos[p][0] + rx, anim_pos[p][1] + ry, anim_pos[p][2] + rz};
    };

    for (size_t j = 0; j < nj; ++j) {
        solve_joint(solve_joint, j, 0);
        const float* sm = params.bone_skin_mats + static_cast<size_t>(mapped_pb[j]) * 16u;
        float* retarget = retarget_mats.data() + j * 16u;
        std::memcpy(retarget, sm, sizeof(float) * 16u);
        float rpx, rpy, rpz;
        TransformDir(sm, rest_pos[j][0], rest_pos[j][1], rest_pos[j][2], rpx, rpy, rpz);
        retarget[12] = anim_pos[j][0] - rpx;
        retarget[13] = anim_pos[j][1] - rpy;
        retarget[14] = anim_pos[j][2] - rpz;
        retarget[3] = retarget[7] = retarget[11] = 0.0f;
        retarget[15] = 1.0f;
    }

    if (!model.spring_order.empty() && params.spring_state) {
        struct Capsule {
            float ax, ay, az;
            float bx, by, bz;
            float rax, ray, raz;
            float rbx, rby, rbz;
            float r;
            uint8_t mask;
            bool clamp_rest;
        };
        constexpr uint8_t kColSkirt = 1u << 0;
        constexpr uint8_t kColTail  = 1u << 1;
        constexpr uint8_t kColHair  = 1u << 2;
        constexpr uint8_t kColCloth = 1u << 3;

        Capsule caps[10];
        size_t ncaps = 0;
        auto add_cap = [&](HumanoidBone a, HumanoidBone b, float r, uint8_t mask, bool clamp_rest) {
            const int ja = hb_joint[static_cast<size_t>(a)];
            const int jb = hb_joint[static_cast<size_t>(b)];
            if (ja < 0 || jb < 0 || ncaps >= std::size(caps)) return;
            caps[ncaps++] = Capsule{
                anim_pos[ja][0], anim_pos[ja][1], anim_pos[ja][2],
                anim_pos[jb][0], anim_pos[jb][1], anim_pos[jb][2],
                rest_pos[ja][0], rest_pos[ja][1], rest_pos[ja][2],
                rest_pos[jb][0], rest_pos[jb][1], rest_pos[jb][2],
                r, mask, clamp_rest
            };
        };
        add_cap(HumanoidBone::Hips, HumanoidBone::Spine, 0.058f * ps2_h, kColSkirt | kColTail | kColCloth, true);
        add_cap(HumanoidBone::Spine, HumanoidBone::Neck, 0.072f * ps2_h, kColSkirt | kColHair | kColTail | kColCloth, true);
        if (const int jh = hb_joint[static_cast<size_t>(HumanoidBone::Head)]; jh >= 0 && ncaps < std::size(caps)) {
            const float up_off = 0.055f * ps2_h * up_sign;
            float ux = 0.0f, uy = up_off, uz = 0.0f;
            TransformDir(retarget_mats.data() + static_cast<size_t>(jh) * 16u, 0.0f, up_off, 0.0f, ux, uy, uz);
            caps[ncaps++] = Capsule{
                anim_pos[jh][0], anim_pos[jh][1], anim_pos[jh][2],
                anim_pos[jh][0] + ux, anim_pos[jh][1] + uy, anim_pos[jh][2] + uz,
                rest_pos[jh][0], rest_pos[jh][1], rest_pos[jh][2],
                rest_pos[jh][0], rest_pos[jh][1] + up_off, rest_pos[jh][2],
                0.062f * ps2_h, kColHair, true
            };
        }
        add_cap(HumanoidBone::LUpLeg, HumanoidBone::LLeg, 0.044f * ps2_h, kColSkirt | kColTail | kColCloth, true);
        add_cap(HumanoidBone::RUpLeg, HumanoidBone::RLeg, 0.044f * ps2_h, kColSkirt | kColTail | kColCloth, true);
        add_cap(HumanoidBone::LLeg, HumanoidBone::LFoot, 0.036f * ps2_h, kColSkirt | kColCloth, true);
        add_cap(HumanoidBone::RLeg, HumanoidBone::RFoot, 0.036f * ps2_h, kColSkirt | kColCloth, true);
        add_cap(HumanoidBone::LArm, HumanoidBone::LForeArm, 0.036f * ps2_h, kColHair | kColCloth, true);
        add_cap(HumanoidBone::RArm, HumanoidBone::RForeArm, 0.036f * ps2_h, kColHair | kColCloth, true);

        auto closest_on_seg = [](float px, float py, float pz,
                                 float ax, float ay, float az,
                                 float bx, float by, float bz,
                                 float& qx, float& qy, float& qz) {
            const float abx = bx - ax, aby = by - ay, abz = bz - az;
            const float ab2 = abx * abx + aby * aby + abz * abz;
            float t = 0.0f;
            if (ab2 > 1e-6f) {
                t = std::clamp(((px - ax) * abx + (py - ay) * aby + (pz - az) * abz) / ab2, 0.0f, 1.0f);
            }
            qx = ax + abx * t;
            qy = ay + aby * t;
            qz = az + abz * t;
        };

        const int j_hips = (hb_joint[static_cast<size_t>(HumanoidBone::Hips)] >= 0)
            ? hb_joint[static_cast<size_t>(HumanoidBone::Hips)] : 0;
        const int j_head = (hb_joint[static_cast<size_t>(HumanoidBone::Head)] >= 0)
            ? hb_joint[static_cast<size_t>(HumanoidBone::Head)] : j_hips;
        const auto& hips_now = anim_pos[static_cast<size_t>(j_hips)];
        const auto& head_now = anim_pos[static_cast<size_t>(j_head)];
        GlbSpringState& st = *params.spring_state;
        const float dhx = hips_now[0] - st.last_hips[0];
        const float dhy = hips_now[1] - st.last_hips[1];
        const float dhz = hips_now[2] - st.last_hips[2];
        const float dhead_x = head_now[0] - st.last_head[0];
        const float dhead_y = head_now[1] - st.last_head[1];
        const float dhead_z = head_now[2] - st.last_head[2];
        const bool reset_spring = !st.initialized || st.model_uid != model.model_uid ||
                                  st.tail_pos.size() != nj ||
                                  (dhx * dhx + dhy * dhy + dhz * dhz) > (ps2_h * ps2_h * 0.25f);
        if (reset_spring) {
            st.model_uid = model.model_uid;
            st.initialized = true;
            st.tail_pos.assign(nj, {0.0f, 0.0f, 0.0f});
            st.prev_tail.assign(nj, {0.0f, 0.0f, 0.0f});
        }
        st.last_hips[0] = hips_now[0];
        st.last_hips[1] = hips_now[1];
        st.last_hips[2] = hips_now[2];
        st.last_head[0] = head_now[0];
        st.last_head[1] = head_now[1];
        st.last_head[2] = head_now[2];

        const float grav_dir_y = params.ps2_y_down ? 1.0f : -1.0f;
        const float bone_pad = 0.006f * ps2_h;

        thread_local std::vector<std::array<float, 3>> sp_pivot;
        thread_local std::vector<std::array<float, 3>> sp_urest;
        thread_local std::vector<float> sp_len;
        thread_local std::vector<float> sp_cosmax;
        thread_local std::vector<uint8_t> sp_mask;
        thread_local std::vector<std::array<float, 3>> sp_rtip;
        sp_pivot.resize(nj);
        sp_urest.resize(nj);
        sp_len.assign(nj, 0.0f);
        sp_cosmax.assign(nj, 0.5f);
        sp_mask.assign(nj, 0u);
        sp_rtip.resize(nj);

        auto project_and_collide = [&](size_t j, float& nx, float& ny, float& nz, float& push_x, float& push_y, float& push_z) {
            const auto& P = sp_pivot[j];
            const float dr_len = sp_len[j];
            const uint8_t col_mask = sp_mask[j];
            const auto& rtip = sp_rtip[j];
            auto proj_len = [&]() {
                const float dx = nx - P[0], dy = ny - P[1], dz = nz - P[2];
                const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (d > 1e-5f) {
                    const float sc = dr_len / d;
                    nx = P[0] + dx * sc;
                    ny = P[1] + dy * sc;
                    nz = P[2] + dz * sc;
                }
            };
            proj_len();
            if (col_mask != 0u) {
                const float ox = nx, oy = ny, oz = nz;
                for (int iter = 0; iter < 2; ++iter) {
                    bool hit = false;
                    for (size_t ci = 0; ci < ncaps; ++ci) {
                        const Capsule& cap = caps[ci];
                        if ((cap.mask & col_mask) == 0u) continue;
                        const float base_r = cap.r + bone_pad;

                        for (int pt = 0; pt < 2; ++pt) {
                            float eff_r = base_r;
                            if (cap.clamp_rest) {
                                const float rx = (pt == 0) ? rtip[0] : 0.5f * (rest_pos[j][0] + rtip[0]);
                                const float ry = (pt == 0) ? rtip[1] : 0.5f * (rest_pos[j][1] + rtip[1]);
                                const float rz = (pt == 0) ? rtip[2] : 0.5f * (rest_pos[j][2] + rtip[2]);
                                float rqx, rqy, rqz;
                                closest_on_seg(rx, ry, rz, cap.rax, cap.ray, cap.raz,
                                               cap.rbx, cap.rby, cap.rbz, rqx, rqy, rqz);
                                const float rdx = rx - rqx, rdy = ry - rqy, rdz = rz - rqz;
                                const float rdist = std::sqrt(rdx * rdx + rdy * rdy + rdz * rdz);
                                eff_r = std::min(eff_r, rdist * 0.92f);
                            }
                            if (eff_r <= 1e-4f) continue;

                            const float tx = (pt == 0) ? nx : 0.5f * (P[0] + nx);
                            const float ty = (pt == 0) ? ny : 0.5f * (P[1] + ny);
                            const float tz = (pt == 0) ? nz : 0.5f * (P[2] + nz);
                            float qx, qy, qz;
                            closest_on_seg(tx, ty, tz, cap.ax, cap.ay, cap.az,
                                           cap.bx, cap.by, cap.bz, qx, qy, qz);
                            float dx = tx - qx, dy = ty - qy, dz = tz - qz;
                            float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                            if (dist < eff_r) {
                                if (dist < 1e-4f) {
                                    dx = P[0] - hips_now[0];
                                    dy = 0.0f;
                                    dz = P[2] - hips_now[2];
                                    dist = std::sqrt(dx * dx + dz * dz);
                                    if (dist < 1e-4f) { dx = 0.0f; dz = 1.0f; dist = 1.0f; }
                                }
                                const float push = (eff_r - dist) * (pt == 0 ? 1.0f : 0.65f);
                                nx += (dx / dist) * push;
                                ny += (dy / dist) * push;
                                nz += (dz / dist) * push;
                                hit = true;
                            }
                        }
                    }
                    if (!hit) break;
                    proj_len();
                }
                push_x = nx - ox;
                push_y = ny - oy;
                push_z = nz - oz;
            }
            const auto& u_rest = sp_urest[j];
            const float cos_max = sp_cosmax[j];
            float u_cur[3] = {(nx - P[0]) / dr_len, (ny - P[1]) / dr_len, (nz - P[2]) / dr_len};
            const float ddot = std::clamp(u_cur[0] * u_rest[0] + u_cur[1] * u_rest[1] + u_cur[2] * u_rest[2], -1.0f, 1.0f);
            if (ddot < cos_max) {
                float tx = u_cur[0] - u_rest[0] * ddot;
                float ty = u_cur[1] - u_rest[1] * ddot;
                float tz = u_cur[2] - u_rest[2] * ddot;
                const float tl = std::sqrt(tx * tx + ty * ty + tz * tz);
                if (tl > 1e-5f) {
                    const float sin_max = std::sqrt(std::max(0.0f, 1.0f - cos_max * cos_max));
                    nx = P[0] + (u_rest[0] * cos_max + (tx / tl) * sin_max) * dr_len;
                    ny = P[1] + (u_rest[1] * cos_max + (ty / tl) * sin_max) * dr_len;
                    nz = P[2] + (u_rest[2] * cos_max + (tz / tl) * sin_max) * dr_len;
                }
            }
        };

        auto finalize_joint = [&](size_t j) {
            const int p = model.joints[j].parent;
            if (p < 0 || static_cast<size_t>(p) >= nj || sp_len[j] < 1e-4f) return;
            const float* pm = retarget_mats.data() + static_cast<size_t>(p) * 16u;
            const auto& P = sp_pivot[j];
            const auto& T = st.tail_pos[j];
            const float dr_len = sp_len[j];
            const float u_final[3] = {(T[0] - P[0]) / dr_len, (T[1] - P[1]) / dr_len, (T[2] - P[2]) / dr_len};
            float r_delta[9];
            Mat3FromTwoUnitDirs(r_delta, sp_urest[j].data(), u_final);
            float* jm = retarget_mats.data() + j * 16u;
            Mat4MulUpper3x3Left(jm, r_delta, pm);
            float rpx, rpy, rpz;
            TransformDir(jm, rest_pos[j][0], rest_pos[j][1], rest_pos[j][2], rpx, rpy, rpz);
            jm[12] = P[0] - rpx;
            jm[13] = P[1] - rpy;
            jm[14] = P[2] - rpz;
            jm[3] = jm[7] = jm[11] = 0.0f;
            jm[15] = 1.0f;
        };

        size_t idx = 0;
        while (idx < model.spring_order.size()) {
            const uint8_t tier = model.joints[model.spring_order[idx]].chain_depth;
            const size_t tier_start = idx;
            while (idx < model.spring_order.size() && model.joints[model.spring_order[idx]].chain_depth == tier) {
                const size_t j = static_cast<size_t>(model.spring_order[idx]);
                const GlbJoint& gj = model.joints[j];
                const int p = gj.parent;
                ++idx;
                if (p < 0 || static_cast<size_t>(p) >= nj || gj.primary_child < 0) continue;
                const float* pm = retarget_mats.data() + static_cast<size_t>(p) * 16u;

                float px, py, pz;
                TransformPoint(pm, rest_pos[j][0], rest_pos[j][1], rest_pos[j][2], px, py, pz);
                anim_pos[j] = {px, py, pz};
                sp_pivot[j] = {px, py, pz};

                const size_t ch = static_cast<size_t>(gj.primary_child);
                sp_rtip[j] = rest_pos[ch];
                const float srx = rest_pos[ch][0] - rest_pos[j][0];
                const float sry = rest_pos[ch][1] - rest_pos[j][1];
                const float srz = rest_pos[ch][2] - rest_pos[j][2];

                float drx, dry, drz;
                TransformDir(pm, srx, sry, srz, drx, dry, drz);
                const float dr_len = std::sqrt(drx * drx + dry * dry + drz * drz);
                float* jm = retarget_mats.data() + j * 16u;
                if (dr_len < 1e-4f) {
                    std::memcpy(jm, pm, sizeof(float) * 16u);
                    continue;
                }
                sp_len[j] = dr_len;
                sp_urest[j] = {drx / dr_len, dry / dr_len, drz / dr_len};
                const float trx = px + drx;
                const float try_ = py + dry;
                const float trz = pz + drz;

                const float depth_soft = std::max(0.55f, 1.0f - 0.14f * static_cast<float>(tier));
                float stiffness = 0.065f, drag = 0.62f, grav = 0.008f * ps2_h, cos_max = 0.65f, inertia = 0.28f;
                uint8_t col_mask = 0u;
                bool use_head_ref = false;
                switch (gj.spring_kind) {
                    case SpringKind::Hair:
                        stiffness = 0.065f * depth_soft; drag = 0.58f; grav = 0.009f * ps2_h;
                        cos_max = (tier == 0) ? 0.78f : 0.62f; inertia = 0.34f; col_mask = kColHair; use_head_ref = true;
                        break;
                    case SpringKind::Skirt:
                        stiffness = 0.110f * depth_soft; drag = 0.68f; grav = 0.014f * ps2_h;
                        cos_max = (tier == 0) ? 0.48f : 0.35f; inertia = 0.22f; col_mask = kColSkirt;
                        break;
                    case SpringKind::Tail:
                        stiffness = 0.050f * depth_soft; drag = 0.52f; grav = 0.012f * ps2_h;
                        cos_max = (tier == 0) ? 0.70f : 0.50f; inertia = 0.36f; col_mask = kColTail;
                        break;
                    case SpringKind::Cloth:
                        stiffness = 0.075f * depth_soft; drag = 0.64f; grav = 0.008f * ps2_h;
                        cos_max = 0.72f; inertia = 0.22f; col_mask = kColCloth;
                        break;
                    case SpringKind::Ear:
                        stiffness = 0.120f; drag = 0.70f; grav = 0.003f * ps2_h;
                        cos_max = 0.90f; inertia = 0.16f; col_mask = 0u; use_head_ref = true;
                        break;
                    default:
                        break;
                }
                sp_cosmax[j] = cos_max;
                sp_mask[j] = col_mask;

                if (reset_spring) {
                    st.tail_pos[j] = {trx, try_, trz};
                    st.prev_tail[j] = {trx, try_, trz};
                } else {
                    const float ref_dx = use_head_ref ? dhead_x : dhx;
                    const float ref_dy = use_head_ref ? dhead_y : dhy;
                    const float ref_dz = use_head_ref ? dhead_z : dhz;
                    const float keep_move = 1.0f - inertia;
                    const float cur_x = st.tail_pos[j][0] + ref_dx * keep_move;
                    const float cur_y = st.tail_pos[j][1] + ref_dy * keep_move;
                    const float cur_z = st.tail_pos[j][2] + ref_dz * keep_move;
                    const float prv_x = st.prev_tail[j][0] + ref_dx * keep_move;
                    const float prv_y = st.prev_tail[j][1] + ref_dy * keep_move;
                    const float prv_z = st.prev_tail[j][2] + ref_dz * keep_move;

                    float vx = (cur_x - prv_x) * (1.0f - drag);
                    float vy = (cur_y - prv_y) * (1.0f - drag);
                    float vz = (cur_z - prv_z) * (1.0f - drag);
                    const float vlen = std::sqrt(vx * vx + vy * vy + vz * vz);
                    const float vmax = dr_len * 0.35f;
                    if (vlen > vmax && vlen > 1e-5f) {
                        const float sc = vmax / vlen;
                        vx *= sc; vy *= sc; vz *= sc;
                    }
                    float nx = cur_x + vx + (trx - cur_x) * stiffness;
                    float ny = cur_y + vy + (try_ - cur_y) * stiffness + grav * grav_dir_y;
                    float nz = cur_z + vz + (trz - cur_z) * stiffness;

                    float push_x = 0.0f, push_y = 0.0f, push_z = 0.0f;
                    project_and_collide(j, nx, ny, nz, push_x, push_y, push_z);

                    // Absorb collider push into prev_tail so skirts slide instead of bouncing.
                    st.prev_tail[j] = {cur_x + push_x * 0.90f, cur_y + push_y * 0.90f, cur_z + push_z * 0.90f};
                    st.tail_pos[j] = {nx, ny, nz};
                }
            }

            if (!reset_spring) {
                const float scale_abs = std::fabs(auto_scale);
                for (size_t k = tier_start; k < idx; ++k) {
                    const size_t j = static_cast<size_t>(model.spring_order[k]);
                    const GlbJoint& gj = model.joints[j];
                    if (gj.spring_kind != SpringKind::Skirt || sp_len[j] < 1e-4f) continue;
                    float nx = st.tail_pos[j][0], ny = st.tail_pos[j][1], nz = st.tail_pos[j][2];
                    bool moved = false;
                    for (int ni = 0; ni < 2; ++ni) {
                        const int nb = gj.ring_neighbors[ni];
                        if (nb < 0 || static_cast<size_t>(nb) >= nj || sp_len[nb] < 1e-4f) continue;
                        const float rest_d = gj.ring_rest_dist[ni] * scale_abs;
                        const float dx = st.tail_pos[nb][0] - nx;
                        const float dy = st.tail_pos[nb][1] - ny;
                        const float dz = st.tail_pos[nb][2] - nz;
                        const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                        if (d > rest_d * 1.12f && d > 1e-4f) {
                            const float corr = (d - rest_d * 1.12f) * 0.35f / d;
                            nx += dx * corr; ny += dy * corr; nz += dz * corr;
                            moved = true;
                        } else if (d < rest_d * 0.82f && d > 1e-4f) {
                            const float corr = (rest_d * 0.82f - d) * 0.35f / d;
                            nx -= dx * corr; ny -= dy * corr; nz -= dz * corr;
                            moved = true;
                        }
                    }
                    if (moved) {
                        float px_d = 0.0f, py_d = 0.0f, pz_d = 0.0f;
                        project_and_collide(j, nx, ny, nz, px_d, py_d, pz_d);
                        st.prev_tail[j][0] += (nx - st.tail_pos[j][0]) * 0.85f;
                        st.prev_tail[j][1] += (ny - st.tail_pos[j][1]) * 0.85f;
                        st.prev_tail[j][2] += (nz - st.tail_pos[j][2]) * 0.85f;
                        st.tail_pos[j] = {nx, ny, nz};
                    }
                }
            }

            for (size_t k = tier_start; k < idx; ++k) {
                finalize_joint(static_cast<size_t>(model.spring_order[k]));
            }
        }

        for (const uint32_t lu : model.spring_leaves) {
            const size_t j = static_cast<size_t>(lu);
            const int p = model.joints[j].parent;
            if (p >= 0 && static_cast<size_t>(p) < nj) {
                std::memcpy(retarget_mats.data() + j * 16u,
                            retarget_mats.data() + static_cast<size_t>(p) * 16u,
                            sizeof(float) * 16u);
            }
        }
    }

    for (size_t j = 0; j < nj; ++j) {
        float jm[16];
        Mat4Mul(jm, retarget_mats.data() + j * 16u, joint_align[j]);
        Mat4Mul(vp_joints.data() + j * 16u, vp, jm);
        joint_lights[j] = MakeJointLight(jm, w_key, w_fill);
    }
}

#if defined(__aarch64__)
inline float32x4_t TransformPosNeon(const float* m, float px, float py, float pz) {
    float32x4_t acc = vld1q_f32(m + 12);
    acc = vfmaq_n_f32(acc, vld1q_f32(m + 0), px);
    acc = vfmaq_n_f32(acc, vld1q_f32(m + 4), py);
    acc = vfmaq_n_f32(acc, vld1q_f32(m + 8), pz);
    return acc;
}
#endif

void ProjectAndEmitSubmesh(const GlbSubmesh& sub, const GlbMaterial& mat,
                           const GlbJoint* joints_base,
                           const float* vpj_base, const JointLight* jl_base,
                           bool rigid_mesh, std::vector<ProjVtx>& proj,
                           std::vector<ps2::hw::GsCustomMeshCmd>& out_cmds) {
    const size_t nv = sub.vertices.size();
    proj.resize(nv);

    // PS2 GS TFX=MODULATE treats 0.502 (128/255) as 1.0x neutral brightness.
    const float mod_scale = (mat.tex_key != 0) ? 0.502f : 1.0f;
    const float br = mat.base_color[0] * mod_scale;
    const float bg = mat.base_color[1] * mod_scale;
    const float bb = mat.base_color[2] * mod_scale;
    const float ba = std::clamp(mat.base_color[3] * 0.502f, 0.0f, 1.0f);

    const GlbVertex* const gvs = sub.vertices.data();
    ProjVtx* const pvs = proj.data();

    for (size_t i = 0; i < nv; ++i) {
        const GlbVertex& gv = gvs[i];
        float cx, cy, cz, cw;
        uint32_t main_j = 0;

#if defined(__aarch64__)
        float32x4_t clip;
        if (rigid_mesh) {
            clip = TransformPosNeon(vpj_base, gv.px, gv.py, gv.pz);
        } else if (gv.weights[0] >= 0.999f) {
            main_j = gv.joints[0];
            clip = TransformPosNeon(vpj_base + static_cast<size_t>(main_j) * 16u, gv.px, gv.py, gv.pz);
        } else if (gv.weights[2] <= 1e-5f) {
            main_j = gv.joints[0];
            const float32x4_t c0 = TransformPosNeon(vpj_base + static_cast<size_t>(main_j) * 16u, gv.px, gv.py, gv.pz);
            const float32x4_t c1 = TransformPosNeon(vpj_base + static_cast<size_t>(gv.joints[1]) * 16u, gv.px, gv.py, gv.pz);
            clip = vfmaq_n_f32(vmulq_n_f32(c0, gv.weights[0]), c1, gv.weights[1]);
        } else {
            main_j = gv.joints[0];
            const float32x4_t c0 = TransformPosNeon(vpj_base + static_cast<size_t>(main_j) * 16u, gv.px, gv.py, gv.pz);
            const float32x4_t c1 = TransformPosNeon(vpj_base + static_cast<size_t>(gv.joints[1]) * 16u, gv.px, gv.py, gv.pz);
            const float32x4_t c2 = TransformPosNeon(vpj_base + static_cast<size_t>(gv.joints[2]) * 16u, gv.px, gv.py, gv.pz);
            clip = vfmaq_n_f32(vfmaq_n_f32(vmulq_n_f32(c0, gv.weights[0]), c1, gv.weights[1]), c2, gv.weights[2]);
            if (gv.weights[3] > 1e-5f) {
                const float32x4_t c3 = TransformPosNeon(vpj_base + static_cast<size_t>(gv.joints[3]) * 16u, gv.px, gv.py, gv.pz);
                clip = vfmaq_n_f32(clip, c3, gv.weights[3]);
            }
        }
        cw = vgetq_lane_f32(clip, 3);
        ProjVtx& pv = pvs[i];
        if (cw <= 1e-3f) {
            pv.valid = false;
            continue;
        }
        const float inv_w = 1.0f / cw;
        const float32x4_t ndc = vmulq_n_f32(clip, inv_w);
        cx = vgetq_lane_f32(ndc, 0);
        cy = vgetq_lane_f32(ndc, 1);
        cz = vgetq_lane_f32(ndc, 2);
        pv.sx = cx;
        pv.sy = cy;
        pv.sz = cz;
#else
        if (rigid_mesh) {
            cx = vpj_base[0] * gv.px + vpj_base[4] * gv.py + vpj_base[8]  * gv.pz + vpj_base[12];
            cy = vpj_base[1] * gv.px + vpj_base[5] * gv.py + vpj_base[9]  * gv.pz + vpj_base[13];
            cz = vpj_base[2] * gv.px + vpj_base[6] * gv.py + vpj_base[10] * gv.pz + vpj_base[14];
            cw = vpj_base[3] * gv.px + vpj_base[7] * gv.py + vpj_base[11] * gv.pz + vpj_base[15];
        } else if (gv.weights[0] >= 0.999f) {
            main_j = gv.joints[0];
            const float* m = vpj_base + static_cast<size_t>(main_j) * 16u;
            cx = m[0] * gv.px + m[4] * gv.py + m[8]  * gv.pz + m[12];
            cy = m[1] * gv.px + m[5] * gv.py + m[9]  * gv.pz + m[13];
            cz = m[2] * gv.px + m[6] * gv.py + m[10] * gv.pz + m[14];
            cw = m[3] * gv.px + m[7] * gv.py + m[11] * gv.pz + m[15];
        } else if (gv.weights[2] <= 1e-5f) {
            main_j = gv.joints[0];
            const float* m0 = vpj_base + static_cast<size_t>(main_j) * 16u;
            const float* m1 = vpj_base + static_cast<size_t>(gv.joints[1]) * 16u;
            const float w0 = gv.weights[0], w1 = gv.weights[1];
            cx = (m0[0] * gv.px + m0[4] * gv.py + m0[8]  * gv.pz + m0[12]) * w0 +
                 (m1[0] * gv.px + m1[4] * gv.py + m1[8]  * gv.pz + m1[12]) * w1;
            cy = (m0[1] * gv.px + m0[5] * gv.py + m0[9]  * gv.pz + m0[13]) * w0 +
                 (m1[1] * gv.px + m1[5] * gv.py + m1[9]  * gv.pz + m1[13]) * w1;
            cz = (m0[2] * gv.px + m0[6] * gv.py + m0[10] * gv.pz + m0[14]) * w0 +
                 (m1[2] * gv.px + m1[6] * gv.py + m1[10] * gv.pz + m1[14]) * w1;
            cw = (m0[3] * gv.px + m0[7] * gv.py + m0[11] * gv.pz + m0[15]) * w0 +
                 (m1[3] * gv.px + m1[7] * gv.py + m1[11] * gv.pz + m1[15]) * w1;
        } else {
            main_j = gv.joints[0];
            cx = cy = cz = cw = 0.0f;
            for (int k = 0; k < 4; ++k) {
                const float w = gv.weights[k];
                if (w <= 1e-5f) break;
                const float* m = vpj_base + static_cast<size_t>(gv.joints[k]) * 16u;
                cx += (m[0] * gv.px + m[4] * gv.py + m[8]  * gv.pz + m[12]) * w;
                cy += (m[1] * gv.px + m[5] * gv.py + m[9]  * gv.pz + m[13]) * w;
                cz += (m[2] * gv.px + m[6] * gv.py + m[10] * gv.pz + m[14]) * w;
                cw += (m[3] * gv.px + m[7] * gv.py + m[11] * gv.pz + m[15]) * w;
            }
        }

        ProjVtx& pv = pvs[i];
        if (cw <= 1e-3f) {
            pv.valid = false;
            continue;
        }
        const float inv_w = 1.0f / cw;
        pv.sx = cx * inv_w;
        pv.sy = cy * inv_w;
        pv.sz = cz * inv_w;
#endif
        pv.q = inv_w;
        pv.u = gv.u * inv_w;
        pv.v = gv.v * inv_w;

        const JointLight& jl = jl_base[main_j];
        const float ndl = gv.nx * jl.kx + gv.ny * jl.ky + gv.nz * jl.kz;
        const float wrap = std::clamp(0.5f * ndl + 0.5f, 0.0f, 1.0f);
        const float key = wrap * wrap * (1.25f - 0.25f * wrap);
        const float fill = std::max(0.0f, gv.nx * jl.fx + gv.ny * jl.fy + gv.nz * jl.fz);
        const float up_rim = std::max(0.0f, 1.0f - std::fabs(ndl));
        const float rim = up_rim * up_rim * 0.14f;
        const float lr = std::min(1.22f, 0.36f + 0.74f * key + 0.16f * fill + rim * 1.05f);
        const float lg = std::min(1.22f, 0.33f + 0.71f * key + 0.15f * fill + rim * 1.00f);
        const float lb = std::min(1.22f, 0.40f + 0.64f * key + 0.19f * fill + rim * 0.95f);
        pv.r = std::min(1.0f, br * lr);
        pv.g = std::min(1.0f, bg * lg);
        pv.b = std::min(1.0f, bb * lb);
        pv.a = ba;
        pv.valid = true;
        pv.no_cull = (!rigid_mesh && joints_base && joints_base[main_j].no_backface_cull);
    }

    ps2::hw::GsCustomMeshCmd cmd{};
    cmd.tex_key = mat.tex_key;
    cmd.tex_w = mat.tex_w;
    cmd.tex_h = mat.tex_h;
    cmd.tex_rgba = mat.tex_rgba;
    cmd.alpha_blend = mat.alpha_blend;
    cmd.alpha_test = mat.alpha_test;
    const size_t ntris = sub.indices.size() / 3u;
    const bool cull_back = !mat.double_sided;
    cmd.verts.reserve(cull_back ? ((ntris * 2u) / 3u + 16u) * 3u : sub.indices.size());

    const uint32_t* const idxs = sub.indices.data();
    for (size_t t = 0; t < ntris; ++t) {
        const ProjVtx& v0 = pvs[idxs[t * 3u + 0u]];
        const ProjVtx& v1 = pvs[idxs[t * 3u + 1u]];
        const ProjVtx& v2 = pvs[idxs[t * 3u + 2u]];
        if (!v0.valid || !v1.valid || !v2.valid) continue;
        if (cull_back && !(v0.no_cull || v1.no_cull || v2.no_cull)) {
            const float area = (v1.sx - v0.sx) * (v2.sy - v0.sy) - (v1.sy - v0.sy) * (v2.sx - v0.sx);
            if (area >= 0.0f) continue;
        }
        cmd.verts.push_back(ps2::hw::GsHwVertex{v0.sx, v0.sy, v0.sz, v0.u, v0.v, v0.q, v0.r, v0.g, v0.b, v0.a});
        cmd.verts.push_back(ps2::hw::GsHwVertex{v1.sx, v1.sy, v1.sz, v1.u, v1.v, v1.q, v1.r, v1.g, v1.b, v1.a});
        cmd.verts.push_back(ps2::hw::GsHwVertex{v2.sx, v2.sy, v2.sz, v2.u, v2.v, v2.q, v2.r, v2.g, v2.b, v2.a});
    }

    if (cmd.verts.size() >= 3u) {
        out_cmds.push_back(std::move(cmd));
    }
}

}  // namespace

void BuildGlbDrawCommands(const GlbModel& model, const GlbRenderParams& params,
                          std::vector<ps2::hw::GsCustomMeshCmd>& out_cmds) {
    out_cmds.clear();
    if (!params.vp_screen || model.submeshes.empty()) return;
    if (params.attach_mode && (!params.bone_world_mats || params.attach_bone_idx < 0 ||
                               static_cast<uint32_t>(params.attach_bone_idx) >= params.bone_count)) {
        return;
    }
    if (!params.attach_mode && (!params.bone_skin_mats || params.bone_count == 0)) return;

    thread_local std::vector<float> vp_joints;
    thread_local std::vector<JointLight> joint_lights;
    thread_local std::vector<ProjVtx> proj;

    ComputeGlbJointTransforms(model, params, vp_joints, joint_lights);

    const bool rigid_mesh = params.attach_mode || !model.has_skin;
    const GlbJoint* const joints_base = model.joints.empty() ? nullptr : model.joints.data();
    for (const GlbSubmesh& sub : model.submeshes) {
        const GlbMaterial& mat = model.materials[sub.material_idx < model.materials.size() ? sub.material_idx : 0u];
        ProjectAndEmitSubmesh(sub, mat, joints_base, vp_joints.data(), joint_lights.data(), rigid_mesh, proj, out_cmds);
    }
}

}  // namespace hctp
