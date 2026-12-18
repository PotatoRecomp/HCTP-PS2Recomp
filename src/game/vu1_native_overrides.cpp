#include "cpu/vu_native.h"
#include "hw/vu_program.h"

#include <cmath>
#include <cstdlib>

namespace hctp {

namespace {

using namespace ps2::vu::nat;
using ps2::vu::f_to_u32;
using ps2::vu::u32_to_f;
using ps2::vu::vu_clamp;

constexpr uint32_t kVu1DataMask = 0x3FF0u;
constexpr uint32_t kFloat255 = 0x437F0000u;

#define HCTP_VU_INLINE inline __attribute__((always_inline))

HCTP_VU_INLINE bool vu_verify_mode() {
#if defined(HCTP_VU_VERIFY_REGS)
    return true;
#else
    static const bool enabled = []() {
        const char* v = std::getenv("PS2_VU_VERIFY");
        return v && *v && *v != '0';
    }();
    return enabled;
#endif
}

HCTP_VU_INLINE F ldf(const uint8_t* data, uint32_t qw_addr) {
    F v;
    std::memcpy(&v, data + ((qw_addr * 16u) & kVu1DataMask), 16);
    return v;
}

HCTP_VU_INLINE void stf(uint8_t* data, uint32_t qw_addr, F v) {
    std::memcpy(data + ((qw_addr * 16u) & kVu1DataMask), &v, 16);
}

HCTP_VU_INLINE F getf(const ps2::R128& r) {
    F v;
    std::memcpy(&v, &r, 16);
    return v;
}

HCTP_VU_INLINE void putf(ps2::R128& r, F v) { std::memcpy(&r, &v, 16); }

template <int L>
HCTP_VU_INLINE F bcf(F v) {
    return __builtin_shufflevector(v, v, L, L, L, L);
}

HCTP_VU_INLINE F shuf_yzx(F v) { return __builtin_shufflevector(v, v, 1, 2, 0, 3); }
HCTP_VU_INLINE F shuf_zxy(F v) { return __builtin_shufflevector(v, v, 2, 0, 1, 3); }

HCTP_VU_INLINE F fmin_v(F a, F b) { return __builtin_elementwise_min(a, b); }
HCTP_VU_INLINE F fmax_v(F a, F b) { return __builtin_elementwise_max(a, b); }

template <unsigned M>
HCTP_VU_INLINE F mergef(F old, F v) {
    return f(merge<M>(u(old), u(v)));
}

HCTP_VU_INLINE U ftoi_fast(F v, float scale) {
    const F s = v * scale;
#if defined(__aarch64__)
    U out;
    __asm__("fcvtzs %0.4s, %1.4s" : "=w"(out) : "w"(s));
    return out;
#else
    const U hi = __builtin_bit_cast(U, static_cast<I>(s >= 2147483648.0f));
    const U lo = __builtin_bit_cast(U, static_cast<I>(s < -2147483648.0f));
    const U out = hi | lo;
    const U t = __builtin_bit_cast(U, __builtin_convertvector(f(u(s) & ~out), I));
    return (t & ~out) | (hi & 0x7FFFFFFFu) | (lo & 0x80000000u);
#endif
}

HCTP_VU_INLINE float vu_rcp_finite(float den) {
    if (den == 0.0f) [[unlikely]] {
        return u32_to_f((f_to_u32(den) & 0x80000000u) | 0x7F7FFFFFu);
    }
    return vu_clamp(1.0f / den);
}

struct StripState {
    F vf3, vf4, vf5, vf6, vf8, vf9, vf10, vf11, vf16, vf17, vf18, vf20, acc;
    U vf12, vf13, vf14, vf19;
    uint32_t vi1, vi2, vi3, vi4, vi5, vi6, vi7, vi9, vi10, vi11, vi12, vi13, vi14;
};

template <bool kPerspectiveClip>
inline void commit_strip_regs(ps2::vu::State& vs, ps2::vu::Run& vr, const StripState& s) {
    putf(vs.vf[3], s.vf3);
    putf(vs.vf[4], s.vf4);
    putf(vs.vf[5], s.vf5);
    putf(vs.vf[6], s.vf6);
    putf(vs.vf[8], s.vf8);
    putf(vs.vf[9], s.vf9);
    putf(vs.vf[10], s.vf10);
    putf(vs.vf[11], s.vf11);
    put(vs.vf[12], s.vf12);
    put(vs.vf[13], s.vf13);
    put(vs.vf[14], s.vf14);
    putf(vs.vf[16], s.vf16);
    putf(vs.vf[17], s.vf17);
    putf(vs.vf[18], s.vf18);
    put(vs.vf[19], s.vf19);
    putf(vs.vf[20], s.vf20);
    vs.vi[1] = s.vi1;
    vs.vi[2] = s.vi2;
    vs.vi[3] = s.vi3;
    vs.vi[4] = s.vi4;
    vs.vi[5] = s.vi5;
    vs.vi[6] = s.vi6;
    vs.vi[7] = s.vi7;
    vs.vi[9] = s.vi9;
    vs.vi[10] = s.vi10;
    vs.vi[11] = s.vi11;
    if constexpr (kPerspectiveClip) {
        vs.vi[12] = s.vi12;
        vs.vi[13] = s.vi13;
        vs.vi[14] = s.vi14;
    }
    putf(*vs.acc, s.acc);
    vs.vi[21] = kFloat255;
    vr.pipe_idx = 0;
}

[[gnu::noinline]] bool bail_near_clip(ps2::vu::State& vs, ps2::vu::Run& vr, StripState& s, F vf29) {
    uint8_t* const data = vs.data;
    const uint32_t idx0 = ld(data, kVu1DataMask, (s.vi7 - 6u) & 0xFFFFu)[3] & 0xFFFFu;
    const uint32_t idx_a = ld(data, kVu1DataMask, (s.vi7 - 4u) & 0xFFFFu)[3] & 0xFFFFu;
    const uint32_t idx_b = ld(data, kVu1DataMask, (s.vi7 - 2u) & 0xFFFFu)[3] & 0xFFFFu;
    const U col0 = itof0(ld(data, kVu1DataMask, (s.vi11 - 8u) & 0xFFFFu));
    const U col_a = itof0(ld(data, kVu1DataMask, (s.vi11 - 5u) & 0xFFFFu));
    const U col_b = itof0(ld(data, kVu1DataMask, (s.vi11 - 2u) & 0xFFFFu));
    const F uv0 = ldf(data, (s.vi7 - 6u) & 0xFFFFu);
    const F uv_a = ldf(data, (s.vi7 - 4u) & 0xFFFFu);
    const F uv_b = ldf(data, (s.vi7 - 2u) & 0xFFFFu);

    const U vf23 = col0;
    const U vf24 = (s.vi4 == 0u) ? col_a : col_b;
    const U vf25 = (s.vi4 == 0u) ? col_b : col_a;
    F vf26 = uv0;
    F vf27 = (s.vi4 == 0u) ? uv_a : uv_b;
    F vf28 = (s.vi4 == 0u) ? uv_b : uv_a;
    s.vi1 = idx0;
    s.vi2 = (s.vi4 == 0u) ? idx_a : idx_b;
    s.vi3 = (s.vi4 == 0u) ? idx_b : idx_a;

    st<8>(data, kVu1DataMask, s.vi14, splat(s.vi12 & 0xFFFFu));
    s.vi14 = (s.vi14 + 1u) & 0xFFFFu;
    vf26 = mergef<12>(vf26, vf26 + vf29);
    vf27 = mergef<12>(vf27, vf27 + vf29);
    vf28 = mergef<12>(vf28, vf28 + vf29);

    s.vf20 = ldf(data, s.vi1);
    const F vf21 = ldf(data, s.vi2);
    const F vf22 = ldf(data, s.vi3);
    s.vi12 = 0x0294u;
    s.vi13 = 0x05DAu;

    putf(vs.vf[21], vf21);
    putf(vs.vf[22], vf22);
    put(vs.vf[23], vf23);
    put(vs.vf[24], vf24);
    put(vs.vf[25], vf25);
    putf(vs.vf[26], vf26);
    putf(vs.vf[27], vf27);
    putf(vs.vf[28], vf28);
    commit_strip_regs<true>(vs, vr, s);
    vr.pc = 0x0294u * 8u;
    vr.branch_pending = false;
    vr.ending = false;
    return false;
}

[[gnu::noinline]] bool bail_xy_clip(ps2::vu::State& vs, ps2::vu::Run& vr, StripState& s) {
    uint8_t* const data = vs.data;
    const uint32_t idx0 = ld(data, kVu1DataMask, (s.vi7 - 6u) & 0xFFFFu)[3] & 0xFFFFu;
    const uint32_t idx1 = ld(data, kVu1DataMask, (s.vi7 - 4u) & 0xFFFFu)[3] & 0xFFFFu;
    const uint32_t idx2 = ld(data, kVu1DataMask, (s.vi7 - 2u) & 0xFFFFu)[3] & 0xFFFFu;
    s.vf20 = ldf(data, (idx0 + 320u) & 0xFFFFu);
    const F vf23 = ldf(data, (idx1 + 320u) & 0xFFFFu);
    const F vf26 = ldf(data, (idx2 + 320u) & 0xFFFFu);
    const U vf21 = itof0(ld(data, kVu1DataMask, (s.vi11 - 8u) & 0xFFFFu));
    const U vf24 = itof0(ld(data, kVu1DataMask, (s.vi11 - 5u) & 0xFFFFu));
    const U vf27 = itof0(ld(data, kVu1DataMask, (s.vi11 - 2u) & 0xFFFFu));
    const U vf22 = ld(data, kVu1DataMask, (s.vi11 - 9u) & 0xFFFFu);
    const U vf25 = ld(data, kVu1DataMask, (s.vi11 - 6u) & 0xFFFFu);
    const U vf28 = ld(data, kVu1DataMask, (s.vi11 - 3u) & 0xFFFFu);
    s.vi1 = 0x03ACu;
    s.vi2 = idx1;
    s.vi3 = 0u;
    s.vi13 = 0x05EEu;

    put(vs.vf[21], vf21);
    put(vs.vf[22], vf22);
    putf(vs.vf[23], vf23);
    put(vs.vf[24], vf24);
    put(vs.vf[25], vf25);
    putf(vs.vf[26], vf26);
    put(vs.vf[27], vf27);
    put(vs.vf[28], vf28);
    commit_strip_regs<true>(vs, vr, s);
    vr.pc = 0x03ACu * 8u;
    vr.branch_pending = false;
    vr.ending = false;
    return false;
}

enum class StripPrologue : uint8_t { None, SetupPersp, SetupNonPersp };

template <bool kPerspectiveClip, StripPrologue kPrologue>
bool run_yukes_strip_pass(ps2::vu::State& vs, ps2::vu::Run& vr) {
    if (vs.q_delay != 0 || vs.p_delay != 0 || vs.xgkick_pending != 0) [[unlikely]] return false;

    uint8_t* const data = vs.data;
    const uint32_t top = vs.top & 0x3FFu;
    const U giftag = ld(data, kVu1DataMask, top);
    const uint32_t nloop = giftag[0] & 0x7FFFu;
    if (nloop < 3u || nloop > 1024u) [[unlikely]] return false;

    const F vf0 = getf(vs.vf[0]);
    const F vf0_w = bcf<3>(vf0);

    F vf1 = getf(vs.vf[1]);
    F vf2 = getf(vs.vf[2]);
    F vf11 = getf(vs.vf[11]);
    F vf15 = getf(vs.vf[15]);
    F vf29 = getf(vs.vf[29]);
    uint32_t vi8 = vs.vi[8];
    uint32_t vi12 = vs.vi[12];
    uint32_t vi14 = vs.vi[14];

    if constexpr (kPrologue == StripPrologue::SetupPersp) {
        vi14 = 0x0338u;
        vf1 = ldf(data, 0x03EEu);
        vf2 = ldf(data, 0x03EFu);
        const F global_amb = ldf(data, 0x03FBu);
        const U clip_cfg_u = ld(data, kVu1DataMask, 0x03F0u);
        const F uv_off = ldf(data, 0x03F1u);

        vf15 = mergef<12>(vf15, f(clip_cfg_u));
        vf1 = mergef<14>(vf1, vf1 * 255.0f);
        vf15 = mergef<1>(vf15, vf0 * 2047.0f);
        vi8 = clip_cfg_u[1] & 0xFFFFu;
        vf29 = mergef<12>(vf29, uv_off);
        vf2 = vf2 * global_amb;
        vf15 = mergef<2>(vf15, vf0 - 2048.0f);
        vf1 = mergef<1>(vf1, vf1 * 128.0f);
        vf15 = mergef<8>(vf15, vf15 - bcf<3>(vf15));
        vf11 = mergef<1>(vf11, vf0 * 1024.0f);
        vi12 = clip_cfg_u[2] & 0xFFFFu;

        putf(vs.vf[1], vf1);
        putf(vs.vf[2], vf2);
        putf(vs.vf[11], vf11);
        putf(vs.vf[15], vf15);
        putf(vs.vf[29], vf29);
        vs.vi[8] = vi8;
        vs.vi[12] = vi12;
        vs.vi[14] = vi14;
    } else if constexpr (kPrologue == StripPrologue::SetupNonPersp) {
        const U v30_in = get(vs.vf[30]);
        const U v0_u = u(vf0);
        const U v30_out{v30_in[3], v0_u[3], v0_u[3], v30_in[2]};
        put(vs.vf[30], v30_out);
        put(vs.vf[31], ld(data, kVu1DataMask, 1011u));

        vi14 = 0x0338u;
        vf1 = ldf(data, 0x03EEu);
        vf2 = ldf(data, 0x03EFu);
        const F global_amb = ldf(data, 0x03FBu);
        const U clip_cfg_u = ld(data, kVu1DataMask, 0x03F0u);
        const F uv_off = ldf(data, 0x03F1u);

        vf15 = mergef<12>(vf15, f(clip_cfg_u));
        vf15 = mergef<1>(vf15, vf0 * 2047.0f);
        vi8 = clip_cfg_u[1] & 0xFFFFu;
        vf29 = mergef<12>(vf29, uv_off);
        vf2 = vf2 * global_amb;
        vf2 = mergef<1>(vf2, vf0 - vf0_w);
        vf15 = mergef<2>(vf15, vf0 - 2048.0f);
        vf15 = mergef<8>(vf15, vf15 - bcf<3>(vf15));
        vf11 = mergef<1>(vf11, vf0 * 1024.0f);
        vi12 = clip_cfg_u[2] & 0xFFFFu;

        putf(vs.vf[1], vf1);
        putf(vs.vf[2], vf2);
        putf(vs.vf[11], vf11);
        putf(vs.vf[15], vf15);
        putf(vs.vf[29], vf29);
        vs.vi[8] = vi8;
        vs.vi[12] = vi12;
        vs.vi[14] = vi14;
    }

    const bool verify = vu_verify_mode();
    const F vf15_z = bcf<2>(vf15);
    const F vf15_x = bcf<0>(vf15);
    const F vf10{255.0f, 255.0f, 255.0f, 255.0f};
    const float w11 = std::fabs(vf11[3]);
    const float w15 = std::fabs(vf15[3]);

    uint32_t in_ptr = (top + 1u) & 0xFFFFu;
    uint32_t out_ptr = (top + 0x21u) & 0xFFFFu;
    st<15>(data, kVu1DataMask, out_ptr, giftag);
    out_ptr = (out_ptr + 1u) & 0xFFFFu;

    uint32_t vi1 = 0u;
    uint32_t vi2 = 0u;
    uint32_t vi3 = 0u;
    uint32_t vi4 = 0u;
    uint32_t vi5 = 0u;
    uint32_t vi6 = nloop;
    uint32_t vi9 = 0u;
    uint32_t vi10 = 0u;
    const uint32_t vi13 = verify ? vs.vi[13] : 0u;

    F vf3{}, vf4{}, vf6{}, vf8{}, vf9{}, vf16{}, vf17{}, vf18{}, vf20{}, acc{};
    U vf12{}, vf13{}, vf14{};
    F vf5 = vf0;
    if (verify) [[unlikely]] {
        vf5 = mergef<1>(getf(vs.vf[5]), vf0 * vf0_w);
        vf17 = getf(vs.vf[17]);
        vf18 = getf(vs.vf[18]);
    }

    auto load_and_shade = [&](uint32_t& b_near, uint32_t& b_guard, uint32_t& b_outer) {
        const U raw3 = ld(data, kVu1DataMask, in_ptr);
        vf3 = f(raw3);
        vf4 = ldf(data, (in_ptr + 1u) & 0xFFFFu);
        const uint32_t idx = raw3[3] & 0xFFFFu;
        in_ptr = (in_ptr + 2u) & 0xFFFFu;

        vf6 = ldf(data, (idx + 320u) & 0xFFFFu);
        if constexpr (kPerspectiveClip) {
            vf5 = mergef<14>(vf5, ldf(data, (idx + 480u) & 0xFFFFu));
        } else {
            vf5 = ldf(data, (idx + 480u) & 0xFFFFu);
        }
        vf11 = mergef<2>(vf11, ldf(data, idx));
        vf20 = ldf(data, (idx + 160u) & 0xFFFFu);

        vf8 = vf4 * vf1;
        vf3 = mergef<12>(vf3, vf3 + vf29);
        vf11 = mergef<12>(vf11, vf6 + vf15_z);
        acc = vf8 * vf5;
        vf9 = acc + (vf4 * vf2);
        vf11 = mergef<2>(vf11, vf11 + vf15_x);

        if constexpr (kPerspectiveClip) {
            vf13 = u(vf3 * bcf<3>(vf20));
        } else {
            vf13 = u(vf3 * vf0_w);
        }
        vf14 = ftoi_fast(vf6, 16.0f);
        vf9 = fmin_v(vf9, vf10);
        vf12 = ftoi_fast(vf9, 1.0f);

        const float ax = std::fabs(vf11[0]);
        const float ay = std::fabs(vf11[1]);
        b_near = (vf11[2] < -w15) ? 1u : 0u;
        b_guard = (ax > w15 || ay > w15) ? 1u : 0u;
        b_outer = (ax > w11 || ay > w11) ? 1u : 0u;
    };

    uint32_t b_near = 0u, b_guard = 0u, b_outer = 0u;

    load_and_shade(b_near, b_guard, b_outer);
    vf16 = vf6 * vf0_w;
    st<15>(data, kVu1DataMask, out_ptr, vf13);
    out_ptr = (out_ptr + 1u) & 0xFFFFu;
    st<15>(data, kVu1DataMask, out_ptr, vf12);
    out_ptr = (out_ptr + 1u) & 0xFFFFu;
    st<15>(data, kVu1DataMask, out_ptr, vf14);
    out_ptr = (out_ptr + 1u) & 0xFFFFu;
    vi5 = b_near;
    vi9 = b_guard;
    vi10 = b_outer;

    load_and_shade(b_near, b_guard, b_outer);
    vf17 = mergef<14>(vf17, vf16 - vf6);
    vf16 = vf6 * vf0_w;
    st<15>(data, kVu1DataMask, out_ptr, vf13);
    out_ptr = (out_ptr + 1u) & 0xFFFFu;
    st<15>(data, kVu1DataMask, out_ptr, vf12);
    out_ptr = (out_ptr + 1u) & 0xFFFFu;
    st<15>(data, kVu1DataMask, out_ptr, vf14);
    out_ptr = (out_ptr + 1u) & 0xFFFFu;
    vi5 = (vi5 << 1) | b_near;
    vi9 = (vi9 << 1) | b_guard;
    vi10 = (vi10 << 1) | b_outer;

    vi6 = (vi6 - 2u) & 0xFFFFu;

    while (vi6 != 0u) {
        load_and_shade(b_near, b_guard, b_outer);

        vi5 = ((vi5 << 1) & 7u) | b_near;
        vi9 = ((vi9 << 1) & 7u) | b_guard;
        vi10 = (vi10 << 1) & 7u;

        st<15>(data, kVu1DataMask, out_ptr, vf13);
        out_ptr = (out_ptr + 1u) & 0xFFFFu;

        vf18 = mergef<14>(vf18, vf16 - vf6);

        uint32_t cross_z_bits = 0u;
        const bool need_full_cross = (kPerspectiveClip && (vi5 != 0u || vi9 != 0u)) || (verify && vi6 == 1u);
        if (need_full_cross) [[unlikely]] {
            acc = mergef<14>(acc, shuf_yzx(vf17) * shuf_zxy(vf18));
            vf20 = mergef<14>(vf20, acc - (shuf_yzx(vf18) * shuf_zxy(vf17)));
            cross_z_bits = u(vf20)[2];
        } else {
            const float cz = (vf17[0] * vf18[1]) - (vf18[0] * vf17[1]);
            cross_z_bits = f_to_u32(cz);
        }

        vi2 = 7u;
        bool cull = false;

        if (vi5 != 0u) [[unlikely]] {
            st<15>(data, kVu1DataMask, out_ptr, vf12);
            out_ptr = (out_ptr + 1u) & 0xFFFFu;
            st<15>(data, kVu1DataMask, out_ptr, vf14);
            out_ptr = (out_ptr + 1u) & 0xFFFFu;
            vi3 = 0x20u;

            if constexpr (kPerspectiveClip) {
                vf16 = vf6 * vf0_w;
                vf17 = vf18 * vf0_w;
                vi10 |= b_outer;

                if (vi5 != 7u && vi12 != 0u) [[unlikely]] {
                    StripState ss{vf3, vf4, vf5, vf6, vf8, vf9, vf10, vf11, vf16, vf17, vf18, vf20, acc,
                                  vf12, vf13, vf14, giftag,
                                  vi1, vi2, vi3, vi4, vi5, vi6, in_ptr, vi9, vi10, out_ptr,
                                  vi12, vi13, vi14};
                    return bail_near_clip(vs, vr, ss, vf29);
                }
            }
            cull = true;
        } else {
            vf16 = vf6 * vf0_w;
            vf17 = vf18 * vf0_w;
            vi10 |= b_outer;

            const uint32_t cross_neg = (cross_z_bits & 0x80000000u) ? 0x20u : 0u;
            vi3 = ((cross_neg + vi4) & vi8) & 0xFFFFu;

            st<15>(data, kVu1DataMask, out_ptr, vf12);
            out_ptr = (out_ptr + 1u) & 0xFFFFu;
            st<15>(data, kVu1DataMask, out_ptr, vf14);
            out_ptr = (out_ptr + 1u) & 0xFFFFu;

            if (vi3 != 0u) {
                cull = true;
            } else if (vi9 != 0u) [[unlikely]] {
                if constexpr (kPerspectiveClip) {
                    if (vi10 != 7u) [[unlikely]] {
                        StripState ss{vf3, vf4, vf5, vf6, vf8, vf9, vf10, vf11, vf16, vf17, vf18, vf20, acc,
                                      vf12, vf13, vf14, giftag,
                                      vi1, vi2, vi3, vi4, vi5, vi6, in_ptr, vi9, vi10, out_ptr,
                                      vi12, vi13, vi14};
                        return bail_xy_clip(vs, vr, ss);
                    }
                }
                cull = true;
            }
        }

        if (cull) {
            vi2 = vf14[3] & 0xFFFFu;
            vi3 = (0x8000u | vi2) & 0xFFFFu;
            st<1>(data, kVu1DataMask, (out_ptr - 1u) & 0xFFFFu, splat(vi3));
        }

        vi6 = (vi6 - 1u) & 0xFFFFu;
        vi1 = 0x20u;
        vi4 = (0x20u - vi4) & 0xFFFFu;
    }

    vi5 = (top + 0x21u) & 0xFFFFu;
    vs.xgkick_addr = (vi5 & 0x3FFu) * 16u;
    vs.xgkick_pending = 0u;
    ps2_vu_xgkick(&vs);

    constexpr uint32_t kExitPc = kPerspectiveClip ? 0x3010u : 0x2E30u;
    if (verify) [[unlikely]] {
        StripState ss{vf3, vf4, vf5, vf6, vf8, vf9, vf10, vf11, vf16, vf17, vf18, vf20, acc,
                      vf12, vf13, vf14, giftag,
                      vi1, vi2, vi3, vi4, vi5, vi6, in_ptr, vi9, vi10, out_ptr,
                      vi12, vi13, vi14};
        commit_strip_regs<kPerspectiveClip>(vs, vr, ss);
    } else {
        vs.vi[21] = kFloat255;
    }
    vs.vi[26] = (kExitPc >> 3) & 0x7FFu;
    vr.pc = kExitPc;
    const uint32_t est_cycles = (kPrologue != StripPrologue::None ? 15u : 0u) + 75u + (nloop - 2u) * 42u;
    vr.cycles += est_cycles;
    vr.steps += est_cycles;
    return true;
}

#undef HCTP_VU_INLINE

}

VU1_PROG(0x1bf62ac369411bfb, 0x0000u) {
    if (vs.q_delay != 0 || vs.p_delay != 0 || vs.xgkick_pending != 0) [[unlikely]] return false;
    uint8_t* const data = vs.data;
    put(vs.vf[13], ld(data, kVu1DataMask, 0x03F8u));
    put(vs.vf[14], ld(data, kVu1DataMask, 0x03F9u));
    put(vs.vf[15], ld(data, kVu1DataMask, 0x03FAu));
    put(vs.vf[16], ld(data, kVu1DataMask, 0x03FBu));
    put(vs.vf[26], ld(data, kVu1DataMask, 0x03FCu));
    put(vs.vf[27], ld(data, kVu1DataMask, 0x03FDu));
    put(vs.vf[28], ld(data, kVu1DataMask, 0x03FEu));
    put(vs.vf[29], ld(data, kVu1DataMask, 0x03FFu));
    vs.vi[15] = 0u;
    vs.vi[10] = 0x0400u;
    vs.vi[26] = 0x0060u >> 3;
    vr.pc = 0x0060u;
    vr.cycles += 12u;
    vr.steps += 12u;
    return true;
}

VU1_PROG(0x0aafbab29c07b973, 0x2A00u) {
    if (vs.q_delay != 0 || vs.p_delay != 0 || vs.xgkick_pending != 0) [[unlikely]] return false;
    vs.vi[26] = 0x2A18u >> 3;
    vr.pc = 0x2A18u;
    vr.cycles += 3u;
    vr.steps += 3u;
    return true;
}

VU1_PROG(0x1253b6876e55c028, 0x2A00u) {
    if (vs.q_delay != 0 || vs.p_delay != 0 || vs.xgkick_pending != 0) [[unlikely]] return false;
    vs.vf[30] = vs.vf[0];
    vs.vi[26] = 0x2A10u >> 3;
    vr.pc = 0x2A10u;
    vr.cycles += 2u;
    vr.steps += 2u;
    return true;
}

VU1_PROG(0x4aba174cbbe32b97, 0x0FA0u) {
    if (vs.q_delay != 0 || vs.p_delay != 0 || vs.xgkick_pending != 0) [[unlikely]] return false;

    uint8_t* const data = vs.data;
    const U hdr_u = ld(data, kVu1DataMask, 800u);
    const uint32_t count = hdr_u[0] & 0xFFFFu;
    if (count == 0u || count > 256u) [[unlikely]] return false;
    const uint32_t base = hdr_u[1] & 0xFFFFu;

    const F vf0 = getf(vs.vf[0]);
    const F zero = bcf<0>(vf0);

    const F vf1 = ldf(data, 0x0321u);
    const F vf2 = ldf(data, 0x0322u);
    const F vf3 = ldf(data, 0x0323u);
    const F vf4 = ldf(data, 0x0324u);
    const F l0 = ldf(data, 0x03F4u);
    const F l1 = ldf(data, 0x03F5u);
    const F l2 = ldf(data, 0x03F6u);

    const F lm0 = ((l0 * bcf<0>(vf1) + l1 * bcf<1>(vf1)) + l2 * bcf<2>(vf1)) + zero;
    const F lm1 = ((l0 * bcf<0>(vf2) + l1 * bcf<1>(vf2)) + l2 * bcf<2>(vf2)) + zero;
    const F lm2 = ((l0 * bcf<0>(vf3) + l1 * bcf<1>(vf3)) + l2 * bcf<2>(vf3)) + zero;

    const F vp0 = getf(vs.vf[26]);
    const F vp1 = getf(vs.vf[27]);
    const F vp2 = getf(vs.vf[28]);
    const F vp3 = getf(vs.vf[29]);
    const F mvp0 = ((vp0 * bcf<0>(vf1) + vp1 * bcf<1>(vf1)) + vp2 * bcf<2>(vf1)) + vp3 * bcf<3>(vf1);
    const F mvp1 = ((vp0 * bcf<0>(vf2) + vp1 * bcf<1>(vf2)) + vp2 * bcf<2>(vf2)) + vp3 * bcf<3>(vf2);
    const F mvp2 = ((vp0 * bcf<0>(vf3) + vp1 * bcf<1>(vf3)) + vp2 * bcf<2>(vf3)) + vp3 * bcf<3>(vf3);
    const F mvp3 = ((vp0 * bcf<0>(vf4) + vp1 * bcf<1>(vf4)) + vp2 * bcf<2>(vf4)) + vp3 * bcf<3>(vf4);

    const F lc0 = getf(vs.vf[13]);
    const F lc1 = getf(vs.vf[14]);
    const F lc2 = getf(vs.vf[15]);
    const F vf30 = mergef<3>(getf(vs.vf[30]), f(hdr_u));
    const float fog_a = vf30[2];
    const float fog_b = vf30[3];

    uint32_t in_pos = base;
    uint32_t in_nrm = (base + 0x00A0u) & 0xFFFFu;
    uint32_t out_wpos = base;
    uint32_t out_wnrm = (base + 0x00A0u) & 0xFFFFu;
    uint32_t out_scr = (base + 0x0140u) & 0xFFFFu;
    uint32_t out_dif = (base + 0x01E0u) & 0xFFFFu;

    F vf17 = ldf(data, in_pos);
    in_pos = (in_pos + 1u) & 0xFFFFu;
    F vf24 = ldf(data, in_nrm);
    in_nrm = (in_nrm + 1u) & 0xFFFFu;

    const bool verify = vu_verify_mode();
    F vf12{}, vf16{}, vf23{}, vf25{}, acc{};
    if (verify) [[unlikely]] {
        vf12 = getf(vs.vf[12]);
        vf16 = getf(vs.vf[16]);
        vf23 = getf(vs.vf[23]);
        vf25 = getf(vs.vf[25]);
        acc = getf(*vs.acc);
    }
    float rq_f = 0.0f;

    for (uint32_t i = 0u; i < count; ++i) {
        vf23 = ((mvp0 * bcf<0>(vf17) + mvp1 * bcf<1>(vf17)) + mvp2 * bcf<2>(vf17)) + mvp3 * bcf<3>(vf17);
        vf25 = mergef<14>(vf25, (lm0 * bcf<0>(vf24) + lm1 * bcf<1>(vf24)) + lm2 * bcf<2>(vf24));
        rq_f = vu_rcp_finite(vf23[3]);
        vf12 = ((vf1 * bcf<0>(vf17) + vf2 * bcf<1>(vf17)) + vf3 * bcf<2>(vf17)) + vf4 * bcf<3>(vf17);

        float fog = fog_a + vf23[3] * fog_b;
        fog = fog < 0.0f ? 0.0f : (fog > 255.0f ? 255.0f : fog);
        vf25 = fmax_v(vf25, zero);

        vf16 = mergef<14>(vf16, (vf1 * bcf<0>(vf24) + vf2 * bcf<1>(vf24)) + vf3 * bcf<2>(vf24));
        vf23 = vf23 * rq_f;
        vf23[3] = fog;
        vf16[3] = rq_f;

        vf17 = ldf(data, in_pos);
        in_pos = (in_pos + 1u) & 0xFFFFu;
        vf24 = mergef<14>(vf24, ldf(data, in_nrm));
        in_nrm = (in_nrm + 1u) & 0xFFFFu;

        acc = lc0 * bcf<0>(vf25) + lc1 * bcf<1>(vf25);
        vf25 = acc + lc2 * bcf<2>(vf25);

        stf(data, out_scr, vf23);
        out_scr = (out_scr + 1u) & 0xFFFFu;
        stf(data, out_wnrm, vf16);
        out_wnrm = (out_wnrm + 1u) & 0xFFFFu;
        stf(data, out_wpos, vf12);
        out_wpos = (out_wpos + 1u) & 0xFFFFu;
        stf(data, out_dif, vf25);
        out_dif = (out_dif + 1u) & 0xFFFFu;
    }

    putf(vs.vf[30], vf30);
    const uint32_t rq = f_to_u32(rq_f);
    if (verify) [[unlikely]] {
        putf(vs.vf[1], vf1);
        putf(vs.vf[2], vf2);
        putf(vs.vf[3], vf3);
        putf(vs.vf[4], vf4);
        putf(vs.vf[5], mvp0);
        putf(vs.vf[6], mvp1);
        putf(vs.vf[7], mvp2);
        putf(vs.vf[8], mvp3);
        putf(vs.vf[9], lm0);
        putf(vs.vf[10], lm1);
        putf(vs.vf[11], lm2);
        putf(vs.vf[12], vf12);
        putf(vs.vf[16], vf16);
        putf(vs.vf[17], vf17);
        putf(vs.vf[23], vf23);
        putf(vs.vf[24], vf24);
        putf(vs.vf[25], vf25);
        putf(*vs.acc, acc);
        vs.vi[1] = 0x0325u;
        vs.vi[2] = in_pos;
        vs.vi[4] = in_nrm;
        vs.vi[5] = 0u;
        vs.vi[6] = out_wpos;
        vs.vi[7] = out_wnrm;
        vs.vi[8] = out_scr;
        vs.vi[9] = out_dif;
        vs.vi[10] = 0x03F8u;
        vs.vi[11] = base;
    }
    vs.vi[21] = kFloat255;
    vs.vi[22] = rq;
    vs.q_pending = rq;
    vs.q_delay = 0;
    vs.vi[26] = 0x1280u >> 3;

    const uint32_t total_steps = 68u + (count - 1u) * 24u;
    vr.cycles += total_steps;
    vr.steps += total_steps;
    vr.pc = 0x1280u;
    return true;
}

VU1_PROG(0x4a0f04f2032f52a0, 0x0AA0u) {
    if (vs.q_delay != 0 || vs.p_delay != 0 || vs.xgkick_pending != 0) [[unlikely]] return false;

    uint8_t* const data = vs.data;
    const U hdr_u = ld(data, kVu1DataMask, 800u);
    const uint32_t count = hdr_u[0] & 0xFFFFu;
    if (count == 0u || count > 256u) [[unlikely]] return false;
    const uint32_t base = hdr_u[1] & 0xFFFFu;

    const F vf0 = getf(vs.vf[0]);
    const F zero = bcf<0>(vf0);

    const F m0_0 = ldf(data, 0x0321u);
    const F m0_1 = ldf(data, 0x0322u);
    const F m0_2 = ldf(data, 0x0323u);
    const F m0_3 = ldf(data, 0x0324u);
    const F m1_0 = ldf(data, 0x0325u);
    const F m1_1 = ldf(data, 0x0326u);
    const F m1_2 = ldf(data, 0x0327u);
    const F m1_3 = ldf(data, 0x0328u);

    const F l0 = ldf(data, 0x03F4u);
    const F l1 = ldf(data, 0x03F5u);
    const F l2 = ldf(data, 0x03F6u);
    const F l3 = ldf(data, 0x03F7u);

    const F vp0 = getf(vs.vf[26]);
    const F vp1 = getf(vs.vf[27]);
    const F vp2 = getf(vs.vf[28]);
    const F vp3 = getf(vs.vf[29]);
    const F lc0 = getf(vs.vf[13]);
    const F lc1 = getf(vs.vf[14]);
    const F lc2 = getf(vs.vf[15]);

    const F vf30 = mergef<3>(getf(vs.vf[30]), f(hdr_u));
    const float fog_a = vf30[2];
    const float fog_b = vf30[3];
    const uint32_t skip_norm = ld(data, kVu1DataMask, 1010u)[0] & 0xFFFFu;

    uint32_t in_pos = base;
    uint32_t in_wgt = (base + 0x0280u) & 0xFFFFu;
    uint32_t in_nrm = (base + 0x00A0u) & 0xFFFFu;
    uint32_t out_wpos = base;
    uint32_t out_wnrm = (base + 0x00A0u) & 0xFFFFu;
    uint32_t out_scr = (base + 0x0140u) & 0xFFFFu;
    uint32_t out_dif = (base + 0x01E0u) & 0xFFFFu;

    F vf17 = ldf(data, in_pos);
    in_pos = (in_pos + 1u) & 0xFFFFu;
    F vf18 = ldf(data, in_wgt);
    in_wgt = (in_wgt + 1u) & 0xFFFFu;

    const bool verify = vu_verify_mode();
    F vf19{}, vf20{}, vf21{}, vf22{}, vf23{}, vf24{}, vf25{}, vf31{}, acc{};
    if (verify) [[unlikely]] {
        vf24 = getf(vs.vf[24]);
        vf25 = getf(vs.vf[25]);
        vf31 = getf(vs.vf[31]);
        acc = getf(*vs.acc);
    }
    float rq_f = 0.0f;

    for (uint32_t i = 0u; i < count; ++i) {
        vf19 = ((m0_0 * bcf<0>(vf17) + m0_1 * bcf<1>(vf17)) + m0_2 * bcf<2>(vf17)) + m0_3 * bcf<3>(vf17);
        vf24 = mergef<14>(vf24, ldf(data, in_nrm));
        in_nrm = (in_nrm + 1u) & 0xFFFFu;
        vf20 = ((m1_0 * bcf<0>(vf17) + m1_1 * bcf<1>(vf17)) + m1_2 * bcf<2>(vf17)) + m1_3 * bcf<3>(vf17);

        vf21 = (m0_0 * bcf<0>(vf24) + m0_1 * bcf<1>(vf24)) + m0_2 * bcf<2>(vf24);
        const F w0 = bcf<0>(vf18);
        const F w1 = bcf<1>(vf18);
        vf17 = vf19 * w0 + vf20 * w1;
        vf22 = (m1_0 * bcf<0>(vf24) + m1_1 * bcf<1>(vf24)) + m1_2 * bcf<2>(vf24);

        stf(data, out_wpos, vf17);
        out_wpos = (out_wpos + 1u) & 0xFFFFu;

        vf23 = ((vp0 * bcf<0>(vf17) + vp1 * bcf<1>(vf17)) + vp2 * bcf<2>(vf17)) + vp3 * bcf<3>(vf17);
        vf24 = mergef<14>(vf24, vf21 * w0 + vf22 * w1);

        if (skip_norm == 0u) {
            const F sq = vf24 * vf24;
            vf31 = mergef<14>(vf31, sq);
            const float len2 = (sq[0] + sq[1]) + sq[2];
            const float len = std::sqrt(std::fabs(len2));
            vf31[0] = len;
            const float inv_len = vu_rcp_finite(len);
            vf24 = mergef<14>(vf24, vf24 * inv_len);
        }

        float fog = fog_a + vf23[3] * fog_b;
        fog = fog < 0.0f ? 0.0f : (fog > 255.0f ? 255.0f : fog);
        rq_f = vu_rcp_finite(vf23[3]);

        vf25 = mergef<14>(vf25, (l0 * bcf<0>(vf24) + l1 * bcf<1>(vf24)) + l2 * bcf<2>(vf24));
        vf25 = fmax_v(vf25, zero);

        vf17 = ldf(data, in_pos);
        in_pos = (in_pos + 1u) & 0xFFFFu;
        vf18 = ldf(data, in_wgt);
        in_wgt = (in_wgt + 1u) & 0xFFFFu;

        vf23 = vf23 * rq_f;
        vf23[3] = fog;
        vf24[3] = rq_f;

        acc = lc0 * bcf<0>(vf25) + lc1 * bcf<1>(vf25);
        vf25 = acc + lc2 * bcf<2>(vf25);

        stf(data, out_wnrm, vf24);
        out_wnrm = (out_wnrm + 1u) & 0xFFFFu;
        stf(data, out_scr, vf23);
        out_scr = (out_scr + 1u) & 0xFFFFu;
        stf(data, out_dif, vf25);
        out_dif = (out_dif + 1u) & 0xFFFFu;
    }

    putf(vs.vf[30], vf30);
    const uint32_t rq = f_to_u32(rq_f);
    if (verify) [[unlikely]] {
        putf(vs.vf[1], m0_0);
        putf(vs.vf[2], m0_1);
        putf(vs.vf[3], m0_2);
        putf(vs.vf[4], m0_3);
        putf(vs.vf[5], m1_0);
        putf(vs.vf[6], m1_1);
        putf(vs.vf[7], m1_2);
        putf(vs.vf[8], m1_3);
        putf(vs.vf[9], l0);
        putf(vs.vf[10], l1);
        putf(vs.vf[11], l2);
        putf(vs.vf[12], l3);
        putf(vs.vf[17], vf17);
        putf(vs.vf[18], vf18);
        putf(vs.vf[19], vf19);
        putf(vs.vf[20], vf20);
        putf(vs.vf[21], vf21);
        putf(vs.vf[22], vf22);
        putf(vs.vf[23], vf23);
        putf(vs.vf[24], vf24);
        putf(vs.vf[25], vf25);
        putf(vs.vf[31], vf31);
        putf(*vs.acc, acc);
        vs.vi[1] = 0x0329u;
        vs.vi[2] = in_pos;
        vs.vi[3] = in_wgt;
        vs.vi[4] = in_nrm;
        vs.vi[5] = 0u;
        vs.vi[6] = out_wpos;
        vs.vi[7] = out_wnrm;
        vs.vi[8] = out_scr;
        vs.vi[9] = out_dif;
        vs.vi[10] = 0x03F8u;
        vs.vi[11] = base;
        vs.vi[12] = skip_norm;
    }
    vs.vi[21] = kFloat255;
    vs.vi[22] = rq;
    vs.q_pending = rq;
    vs.q_delay = 0;
    vs.vi[26] = 0x0EA8u >> 3;

    const uint32_t total_steps = 74u + (count - 1u) * (skip_norm ? 37u : 55u);
    vr.cycles += total_steps;
    vr.steps += total_steps;
    vr.pc = 0x0EA8u;
    return true;
}

VU1_PROG(0x5dd7b97dc4824052, 0x05A0u) {
    if (vs.q_delay != 0 || vs.p_delay != 0 || vs.xgkick_pending != 0) [[unlikely]] return false;

    uint8_t* const data = vs.data;
    const uint32_t skip_norm = ld(data, kVu1DataMask, 1010u)[0] & 0xFFFFu;
    const U hdr_u = ld(data, kVu1DataMask, 800u);
    const uint32_t count = hdr_u[0] & 0xFFFFu;
    if (count == 0u || count > 256u) [[unlikely]] return false;
    const uint32_t base = hdr_u[1] & 0xFFFFu;

    const F vf0 = getf(vs.vf[0]);
    const F zero = bcf<0>(vf0);

    const F m0_0 = ldf(data, 0x0321u);
    const F m0_1 = ldf(data, 0x0322u);
    const F m0_2 = ldf(data, 0x0323u);
    const F m0_3 = ldf(data, 0x0324u);
    const F m1_0 = ldf(data, 0x0325u);
    const F m1_1 = ldf(data, 0x0326u);
    const F m1_2 = ldf(data, 0x0327u);
    const F m1_3 = ldf(data, 0x0328u);
    const F m2_0 = ldf(data, 0x0329u);
    const F m2_1 = ldf(data, 0x032Au);
    const F m2_2 = ldf(data, 0x032Bu);
    const F m2_3 = ldf(data, 0x032Cu);

    const F l0 = ldf(data, 0x03F4u);
    const F l1 = ldf(data, 0x03F5u);
    const F l2 = ldf(data, 0x03F6u);
    const F l3 = ldf(data, 0x03F7u);

    const F vp0 = getf(vs.vf[26]);
    const F vp1 = getf(vs.vf[27]);
    const F vp2 = getf(vs.vf[28]);
    const F vp3 = getf(vs.vf[29]);
    const F lc0 = getf(vs.vf[13]);
    const F lc1 = getf(vs.vf[14]);
    const F lc2 = getf(vs.vf[15]);

    const F vf30 = mergef<3>(getf(vs.vf[30]), f(hdr_u));
    const float fog_a = vf30[2];
    const float fog_b = vf30[3];

    uint32_t in_pos = base;
    uint32_t in_wgt = (base + 0x0280u) & 0xFFFFu;
    uint32_t in_nrm = (base + 0x00A0u) & 0xFFFFu;
    uint32_t out_wpos = base;
    uint32_t out_wnrm = (base + 0x00A0u) & 0xFFFFu;
    uint32_t out_scr = (base + 0x0140u) & 0xFFFFu;
    uint32_t out_dif = (base + 0x01E0u) & 0xFFFFu;

    F vf17 = ldf(data, in_pos);
    in_pos = (in_pos + 1u) & 0xFFFFu;

    const bool verify = vu_verify_mode();
    F vf18{}, vf19{}, vf20{}, vf21{}, vf22{}, vf23{}, vf24{}, vf25{}, vf31{}, acc{};
    if (verify) [[unlikely]] {
        vf24 = getf(vs.vf[24]);
        vf25 = getf(vs.vf[25]);
        vf31 = getf(vs.vf[31]);
        acc = getf(*vs.acc);
    }
    float rq_f = 0.0f;

    for (uint32_t i = 0u; i < count; ++i) {
        const F p0 = ((m0_0 * bcf<0>(vf17) + m0_1 * bcf<1>(vf17)) + m0_2 * bcf<2>(vf17)) + m0_3 * bcf<3>(vf17);
        vf21 = ((m1_0 * bcf<0>(vf17) + m1_1 * bcf<1>(vf17)) + m1_2 * bcf<2>(vf17)) + m1_3 * bcf<3>(vf17);
        vf22 = ((m2_0 * bcf<0>(vf17) + m2_1 * bcf<1>(vf17)) + m2_2 * bcf<2>(vf17)) + m2_3 * bcf<3>(vf17);

        vf24 = mergef<14>(vf24, ldf(data, in_nrm));
        in_nrm = (in_nrm + 1u) & 0xFFFFu;
        vf31 = ldf(data, in_wgt);
        in_wgt = (in_wgt + 1u) & 0xFFFFu;

        vf18 = (m0_0 * bcf<0>(vf24) + m0_1 * bcf<1>(vf24)) + m0_2 * bcf<2>(vf24);
        const F w0 = bcf<0>(vf31);
        const F w1 = bcf<1>(vf31);
        const F w2 = bcf<2>(vf31);
        vf17 = (p0 * w0 + vf21 * w1) + vf22 * w2;
        vf19 = (m1_0 * bcf<0>(vf24) + m1_1 * bcf<1>(vf24)) + m1_2 * bcf<2>(vf24);
        vf20 = (m2_0 * bcf<0>(vf24) + m2_1 * bcf<1>(vf24)) + m2_2 * bcf<2>(vf24);

        stf(data, out_wpos, vf17);
        out_wpos = (out_wpos + 1u) & 0xFFFFu;

        vf23 = ((vp0 * bcf<0>(vf17) + vp1 * bcf<1>(vf17)) + vp2 * bcf<2>(vf17)) + vp3 * bcf<3>(vf17);
        vf24 = mergef<14>(vf24, (vf18 * w0 + vf19 * w1) + vf20 * w2);

        if (skip_norm == 0u) {
            const F sq = vf24 * vf24;
            vf18 = mergef<14>(vf18, sq);
            const float len2 = (sq[0] + sq[1]) + sq[2];
            const float len = std::sqrt(std::fabs(len2));
            vf18[0] = len;
            const float inv_len = vu_rcp_finite(len);
            vf24 = mergef<14>(vf24, vf24 * inv_len);
        }

        float fog = fog_a + vf23[3] * fog_b;
        fog = fog < 0.0f ? 0.0f : (fog > 255.0f ? 255.0f : fog);
        rq_f = vu_rcp_finite(vf23[3]);

        vf25 = mergef<14>(vf25, (l0 * bcf<0>(vf24) + l1 * bcf<1>(vf24)) + l2 * bcf<2>(vf24));
        vf25 = fmax_v(vf25, zero);

        vf17 = ldf(data, in_pos);
        in_pos = (in_pos + 1u) & 0xFFFFu;

        vf23 = vf23 * rq_f;
        vf23[3] = fog;
        vf24[3] = rq_f;

        acc = lc0 * bcf<0>(vf25) + lc1 * bcf<1>(vf25);
        vf25 = acc + lc2 * bcf<2>(vf25);

        stf(data, out_wnrm, vf24);
        out_wnrm = (out_wnrm + 1u) & 0xFFFFu;
        stf(data, out_scr, vf23);
        out_scr = (out_scr + 1u) & 0xFFFFu;
        stf(data, out_dif, vf25);
        out_dif = (out_dif + 1u) & 0xFFFFu;
    }

    putf(vs.vf[30], vf30);
    const uint32_t rq = f_to_u32(rq_f);
    if (verify) [[unlikely]] {
        putf(vs.vf[1], m0_0);
        putf(vs.vf[2], m0_1);
        putf(vs.vf[3], m0_2);
        putf(vs.vf[4], m0_3);
        putf(vs.vf[5], m1_0);
        putf(vs.vf[6], m1_1);
        putf(vs.vf[7], m1_2);
        putf(vs.vf[8], m1_3);
        putf(vs.vf[9], l0);
        putf(vs.vf[10], l1);
        putf(vs.vf[11], l2);
        putf(vs.vf[12], l3);
        putf(vs.vf[17], vf17);
        putf(vs.vf[18], vf18);
        putf(vs.vf[19], vf19);
        putf(vs.vf[20], vf20);
        putf(vs.vf[21], vf21);
        putf(vs.vf[22], vf22);
        putf(vs.vf[23], vf23);
        putf(vs.vf[24], vf24);
        putf(vs.vf[25], vf25);
        putf(vs.vf[31], vf31);
        putf(*vs.acc, acc);
        vs.vi[1] = 0x0321u;
        vs.vi[2] = in_pos;
        vs.vi[3] = in_wgt;
        vs.vi[4] = in_nrm;
        vs.vi[5] = 0u;
        vs.vi[6] = out_wpos;
        vs.vi[7] = out_wnrm;
        vs.vi[8] = out_scr;
        vs.vi[9] = out_dif;
        vs.vi[10] = 0x03F8u;
        vs.vi[11] = base;
        vs.vi[12] = skip_norm;
    }
    vs.vi[21] = kFloat255;
    vs.vi[22] = rq;
    vs.q_pending = rq;
    vs.q_delay = 0;
    vs.vi[26] = 0x0A40u >> 3;

    const uint32_t total_steps = (skip_norm ? 65u : 83u) + (count - 1u) * (skip_norm ? 46u : 64u);
    vr.cycles += total_steps;
    vr.steps += total_steps;
    vr.pc = 0x0A40u;
    return true;
}

VU1_PROG(0xde0edc6452f8fe42, 0x2E30u) {
    return hctp::run_yukes_strip_pass<false, hctp::StripPrologue::None>(vs, vr);
}

VU1_PROG(0x6d2fe6db2f6290c2, 0x2A10u) {
    return hctp::run_yukes_strip_pass<false, hctp::StripPrologue::SetupNonPersp>(vs, vr);
}

VU1_PROG(0xd97ac4a5ab0b7f11, 0x3010u) {
    return hctp::run_yukes_strip_pass<true, hctp::StripPrologue::None>(vs, vr);
}

VU1_PROG(0x83175998e4c9b10c, 0x2A18u) {
    return hctp::run_yukes_strip_pass<true, hctp::StripPrologue::SetupPersp>(vs, vr);
}

}
