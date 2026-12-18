# Shader Guide — WWE SmackDown! Here Comes the Pain

[Bahasa Indonesia](#bahasa-indonesia) | [English](#english)

---

<a id="bahasa-indonesia"></a>
## Bahasa Indonesia

### 1. Lokasi & Format Pack

Letakkan shader pack di folder `shaders/`:
- **Android:** `/storage/emulated/0/HCTP/shaders/` (atau lewat tombol **INSTALL** di tab **Shaders**)
- **PC (Windows):** `<folder HCTP.exe>/shaders/`

Format yang didukung:
- File `.zip` berisi `shader.toml` + file shader (`.spv`, `.hlsl`, `.png`)
- Subfolder berisi `shader.toml` + file pendukung
- File `.toml` lepas

Aktifkan dari menu **Settings → Shaders** (Android) atau **F10 → SHADERS** (PC). Perubahan berlaku langsung tanpa restart.

### 2. Multi-Pass & Depth-Aware Custom Shaders (`[shader]` + `[[pass]]`)

Satu pack dapat menjalankan hingga **8 pass berurutan** (`.spv` untuk Vulkan Android/PC, `.hlsl` untuk PC D3D11/D3D12) dengan akses ke **3D Hardware Depth Buffer PS2 (`uDepth`)** dan target perantara HDR `rgba16f` — cocok untuk MXAO/HBAO, SSGI/RTGI, rim/specular lighting, multi-mip HDR bloom, DoF, SSR, atau cel-shading.

```toml
name = "Next-Gen Remaster"
author = "Nama"
version = "1.0"
description = "Depth MXAO, SSGI bounce, 3D rim/spec & HDR bloom"

[shader]
uses_depth = true          # aktifkan binding uDepth (3D Z-buffer PS2)
tex1 = "noise.png"         # opsional, bisa dipakai via input1/input2 = "tex1"
tex2 = "lut.png"           # opsional, bisa dipakai via input1/input2 = "tex2"
params = [0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]

[[pass]]
name = "ao_gi"
vulkan = "ao_gi.spv"
hlsl = "ao_gi.hlsl"
scale = 0.5                # resolusi relatif terhadap game (0.0625 .. 1.0)
format = "rgba16f"         # "rgba8" (default) atau "rgba16f" (HDR linear)
input0 = "scene"           # "prev", "scene", "tex1", "tex2", "none", atau nama pass sebelumnya
params = [22.0, 0.10, 1.35, 0.85, 0.0, 0.0, 0.0, 0.0]

[[pass]]
name = "composite"
vulkan = "composite.spv"
hlsl = "composite.hlsl"
scale = 1.0
format = "rgba8"
input0 = "scene"
input1 = "ao_gi"
```

Pack 1-pass sederhana tetap dapat menggunakan `[custom]` (`vulkan`, `hlsl`, `hlsl_entry`, `uses_depth`, `tex1`, `tex2`, `params`).

#### Interface Vulkan GLSL 450 (compile ke `.spv` dengan `glslc -fshader-stage=frag -O shader.frag -o shader.spv`):

```glsl
#version 450
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oColor;
layout(set = 0, binding = 0) uniform sampler2D uTex0;
layout(set = 0, binding = 1) uniform sampler2D uTex1;
layout(set = 0, binding = 2) uniform sampler2D uTex2;
layout(set = 0, binding = 3) uniform sampler2D uDepth; // reverse-Z PS2: 1.0 = dekat, 0.0 = jauh/kosong

layout(push_constant) uniform ShaderPC {
    vec4 metrics;  // (1/dst_w, 1/dst_h, scene_w, scene_h)
    vec4 viewport; // (dst_w, dst_h, time_sec, frame)
    vec4 p0;       // params[0..3]
    vec4 p1;       // params[4..7]
    vec4 extra;    // (has_depth, pass_index, 1/in0_w, 1/in0_h)
} pc;

void main() {
    vec3 col = texture(uTex0, vUV).rgb;
    float rawZ = texture(uDepth, vUV).r;
    oColor = vec4(col, 1.0);
}
```

#### Interface HLSL (`ps_5_0`, PC D3D11 & D3D12):

```hlsl
cbuffer ShaderCB : register(b0) {
    float4 metrics;  // (1/dst_w, 1/dst_h, scene_w, scene_h)
    float4 viewport; // (dst_w, dst_h, time_sec, frame)
    float4 p0;       // params[0..3]
    float4 p1;       // params[4..7]
    float4 extra;    // (has_depth, pass_index, 1/in0_w, 1/in0_h)
};
Texture2D uTex0 : register(t0);
Texture2D uTex1 : register(t1);
Texture2D uTex2 : register(t2);
Texture2D uDepth : register(t3);
SamplerState sLinear : register(s0);
SamplerState sPoint : register(s1);

struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

float4 PSMain(VSOut i) : SV_Target {
    return uTex0.Sample(sLinear, i.uv);
}
```

### 3. Mode Post-FX Preset (`[postfx]`)

Opsional untuk preset warna/LUT cepat tanpa file shader terpisah (`tonemap`, `exposure`, `contrast`, `saturation`, `vibrance`, `temperature`, `tint`, `gamma`, `shadows`, `highlights`, `bloom_strength`, `bloom_threshold`, `bloom_radius`, `bloom_tint`, `chromatic_aberration`, `vignette`, `grain`, `lut`, `lut_strength`).

---

<a id="english"></a>
## English

### 1. Location & Pack Formats

Place shader packs in the `shaders/` directory:
- **Android:** `/storage/emulated/0/HCTP/shaders/` (or use **INSTALL** in the **Shaders** tab)
- **PC (Windows):** `<HCTP.exe folder>/shaders/`

Supported formats:
- `.zip` archive containing `shader.toml` + shader files (`.spv`, `.hlsl`, `.png`)
- Subfolder containing `shader.toml` + assets
- Standalone `.toml` file

Select a pack in **Settings → Shaders** (Android) or **F10 → SHADERS** (PC). Changes apply live without restarting.

### 2. Multi-Pass & Depth-Aware Custom Shaders (`[shader]` + `[[pass]]`)

A pack can run up to **8 chained passes** (`.spv` for Vulkan on Android/PC, `.hlsl` `ps_5_0` for PC D3D11/D3D12) with access to the **PS2 3D hardware depth buffer (`uDepth`)** and `rgba16f` HDR intermediate targets:
- `uses_depth = true`: preserves and binds the PS2 reverse-Z depth buffer (`1.0` = near, `0.0` = far/cleared) at `binding = 3` (Vulkan) / `t3` (HLSL).
- `scale`: pass resolution relative to scene size (`0.0625 .. 1.0`).
- `format`: `"rgba8"` (default) or `"rgba16f"` (linear HDR).
- `input0`, `input1`, `input2`: `"prev"`, `"scene"`, `"tex1"`, `"tex2"`, `"none"`, or any earlier pass `name`.
- `params`: up to 8 floats per pass, exposed alongside `metrics`, `viewport`, and `extra` (`has_depth, pass_index, 1/in0_w, 1/in0_h`).
- Single-pass `[custom]` packs remain supported.

### 3. Post-FX Preset (`[postfx]`)

Optional built-in grading/LUT preset (`tonemap`, `exposure`, `contrast`, `saturation`, `vibrance`, `temperature`, `tint`, `gamma`, `shadows`, `highlights`, `bloom_*`, `chromatic_aberration`, `vignette`, `grain`, `lut`, `lut_strength`).
