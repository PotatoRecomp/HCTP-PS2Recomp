# Modding Guide — WWE SmackDown! Here Comes the Pain

[Bahasa Indonesia](#bahasa-indonesia) | [English](#english)

---

<a id="bahasa-indonesia"></a>
## Bahasa Indonesia

### 1. Jenis Mod yang Didukung

| Jenis | Isi di dalam `.zip` | Fungsi |
|---|---|---|
| **Texture Pack** | `textures/*.png` atau `*.png` | Mengganti tekstur pegulat, arena, sabuk, UI |
| **3D Model PS2** | `*.pach` / `*.pac` | Mengganti model pegulat asli PS2 (`CH.PAC` / `CH2.PAC`) |
| **3D Model Modern** | `*.glb` / `*.gltf` / `*.vrm` | Mengganti pegulat (`skinned`) atau menempel prop 3D (`attach`) |
| **File Override ISO/CHD** | `mods/<PATH_DI_ISO>` | Mengganti file di dalam `.iso` / `.chd` (`PAC/*`, `MUSIC/*`, dll.) |

### 2. Lokasi Folder & Install

- **Android:** `/storage/emulated/0/HCTP/`
- **PC (Windows):** folder yang sama dengan `HCTP.exe`

Struktur subfolder:
- `textures/packs/` — mod pack `.zip`
- `textures/replacement/` — tekstur `.png` lepas
- `textures/dumps/` — hasil dump & snapshot tekstur
- `mods/` — file override ISO/CHD lepas

Cara install:
1. Buka **Settings → MODS** (PC: `Esc` → **MODS**).
2. Di Android tekan **INSTALL** untuk memilih `.zip`, atau salin `.zip` ke `textures/packs/` lalu tekan **RELOAD**.
3. Gunakan **ON/OFF** untuk mengaktifkan pack dan **▲ / ▼** untuk mengatur prioritas.
4. Untuk pack 3D (`.pach` / `.glb` / `.vrm`), tekan **Replace: \<Pegulat\> ▾** (PC: **REPLACE TARGET**) untuk memilih target pegulat. Pilihan tersimpan di `settings.toml` (`[mod_targets]`).

### 3. Struktur `.zip` & `pack.toml`

`pack.toml` bersifat opsional; tanpa `pack.toml`, nama file `.zip` digunakan dan file `.glb`/`.gltf`/`.vrm`/`.pach`/`.pac` terdeteksi otomatis.

**Texture Pack (`.png`)**
```text
My_Pack.zip
├── pack.toml
└── textures/
    └── 0123456789abcdef_kao.png
```
```toml
name = "My Texture Pack"
author = "Author"
version = "1.0"
game = "SLUS_207.87"
```
Nama file tekstur harus diawali **16 digit hex hash** hasil dump/snapshot; suffix `_<label>` opsional.

**3D Model PS2 (`.pach` / `.pac`)**
```toml
name = "Custom Wrestler"
author = "Author"
version = "1.0"
game = "SLUS_207.87"

[model]
file = "model.pach"
default_target = "tajiri"
```

**3D Model Karakter (`.glb` / `.gltf` / `.vrm`)**
```toml
name = "My Character"
author = "Author"
version = "1.0"
game = "SLUS_207.87"

[model]
file = "model.glb"
mode = "skinned"
scale = 1.0
default_target = "trish_stratus"
```
Mendukung penamaan tulang Mixamo (`mixamorig:*`), VRM/Humanoid (`J_Bip_*`), Blender (`*.L`/`*.R`), dan HCTP (`root`, `koshi`, `mune`, `kubi`, `atama`, `l_ninoude`, `l_kote`, `l_te`, `l_yubi00`–`42`, `l_momo`, `l_sune`, `l_ashi`, dll.) termasuk 30 bone jari serta rantai tulang sekunder (`hair`, `skirt`, `coat`, `cape`, `tail`, `ribbon`, `cloth`) untuk simulasi fisik otomatis.

**3D Prop Tanpa Rig (`mode = "attach"`)**
```toml
name = "Gold Crown"
author = "Author"
version = "1.0"
game = "SLUS_207.87"

[model]
file = "crown.glb"
mode = "attach"
attach_bone = "head"
scale = 1.25
offset = [0.0, 14.0, 0.0]
default_target = "tajiri"
```

**File Override ISO/CHD (`mods/`)**
```text
My_Mod.zip
├── pack.toml
└── mods/
    └── PAC/
        └── BG00.PAC
```

### 4. Dump Tekstur

1. Buka layar/match yang menampilkan tekstur target.
2. Masuk ke **Settings → MODS**, lalu tekan **SNAPSHOT** (PC: **SNAPSHOT ON-SCREEN**).
3. Tekstur aktif tersimpan di `textures/dumps/snap_<timestamp>/` dengan format `<16-hex>_<label>.png` beserta `index.txt`.
4. Edit file `.png`, lalu pasang lewat `.zip` (`textures/`) atau `textures/replacement/`.

---

<a id="english"></a>
## English

### 1. Supported Mod Types

| Type | Contents inside `.zip` | Purpose |
|---|---|---|
| **Texture Pack** | `textures/*.png` or `*.png` | Replace wrestler, arena, belt, and UI textures |
| **PS2 3D Model** | `*.pach` / `*.pac` | Swap native PS2 wrestler models (`CH.PAC` / `CH2.PAC`) |
| **Modern 3D Model** | `*.glb` / `*.gltf` / `*.vrm` | Replace wrestlers (`skinned`) or attach rigid 3D props (`attach`) |
| **ISO/CHD File Override** | `mods/<ISO_PATH>` | Override files inside `.iso` / `.chd` (`PAC/*`, `MUSIC/*`, etc.) |

### 2. Folders & Installation

- **Android:** `/storage/emulated/0/HCTP/`
- **PC (Windows):** next to `HCTP.exe`

Subfolders:
- `textures/packs/` — `.zip` mod packs
- `textures/replacement/` — loose `.png` textures
- `textures/dumps/` — dumped and snapshot textures
- `mods/` — loose ISO/CHD file overrides

Installation:
1. Open **Settings → MODS** (PC: `Esc` → **MODS**).
2. On Android tap **INSTALL** to pick a `.zip`, or copy it to `textures/packs/` and tap **RELOAD**.
3. Use **ON/OFF** to toggle packs and **▲ / ▼** to change priority order.
4. For 3D model packs (`.pach` / `.glb` / `.vrm`), tap **Replace: \<Wrestler\> ▾** (PC: **REPLACE TARGET**) to choose the target wrestler. Stored in `settings.toml` (`[mod_targets]`).

### 3. `.zip` Layout & `pack.toml`

`pack.toml` is optional; without it, the `.zip` filename is used and `.glb`/`.gltf`/`.vrm`/`.pach`/`.pac` entries are auto-detected.

**Texture Pack (`.png`)**
```text
My_Pack.zip
├── pack.toml
└── textures/
    └── 0123456789abcdef_kao.png
```
```toml
name = "My Texture Pack"
author = "Author"
version = "1.0"
game = "SLUS_207.87"
```
Texture filenames must start with the **16-hex hash** from dump/snapshot; the `_<label>` suffix is optional.

**PS2 3D Model (`.pach` / `.pac`)**
```toml
name = "Custom Wrestler"
author = "Author"
version = "1.0"
game = "SLUS_207.87"

[model]
file = "model.pach"
default_target = "tajiri"
```

**Rigged 3D Character (`.glb` / `.gltf` / `.vrm`)**
```toml
name = "My Character"
author = "Author"
version = "1.0"
game = "SLUS_207.87"

[model]
file = "model.glb"
mode = "skinned"
scale = 1.0
default_target = "trish_stratus"
```
Supports Mixamo (`mixamorig:*`), VRM/Humanoid (`J_Bip_*`), Blender (`*.L`/`*.R`), and native HCTP bone names (`root`, `koshi`, `mune`, `kubi`, `atama`, `l_ninoude`, `l_kote`, `l_te`, `l_yubi00`–`42`, `l_momo`, `l_sune`, `l_ashi`, etc.), including all 30 finger bones and secondary bone chains (`hair`, `skirt`, `coat`, `cape`, `tail`, `ribbon`, `cloth`) for automatic physics.

**Unrigged 3D Prop (`mode = "attach"`)**
```toml
name = "Gold Crown"
author = "Author"
version = "1.0"
game = "SLUS_207.87"

[model]
file = "crown.glb"
mode = "attach"
attach_bone = "head"
scale = 1.25
offset = [0.0, 14.0, 0.0]
default_target = "tajiri"
```

**ISO/CHD File Override (`mods/`)**
```text
My_Mod.zip
├── pack.toml
└── mods/
    └── PAC/
        └── BG00.PAC
```

### 4. Dumping Textures

1. Enter a screen or match showing the target textures.
2. Open **Settings → MODS** and select **SNAPSHOT** (PC: **SNAPSHOT ON-SCREEN**).
3. Active textures are saved to `textures/dumps/snap_<timestamp>/` as `<16-hex>_<label>.png` along with `index.txt`.
4. Edit the PNGs and install via a `.zip` (`textures/`) or `textures/replacement/`.

---

## Wrestler Target IDs (`default_target` / `[mod_targets]`)

| Base ID | `target` Slug | Wrestler | Base ID | `target` Slug | Wrestler |
|---|---|---|---|---|---|
| `0x00` | `the_rock` | The Rock | `0x46` | `goldust` | Goldust |
| `0x01` | `stone_cold` | Stone Cold Steve Austin | `0x47` | `goldberg` | Goldberg |
| `0x02` | `triple_h` | Triple H | `0x48` | `sable` | Sable |
| `0x03` | `undertaker` | Undertaker | `0x50` | `stephanie_mcmahon` | Stephanie McMahon |
| `0x04` | `rob_van_dam` | Rob Van Dam | `0x52` | `jim_ross` | Jim Ross |
| `0x05` | `kurt_angle` | Kurt Angle | `0x53` | `jerry_lawler` | Jerry Lawler |
| `0x06` | `chris_jericho` | Chris Jericho | `0x55` | `linda_mcmahon` | Linda McMahon |
| `0x07` | `kane` | Kane | `0x56` | `sean_ohaire` | Sean O'Haire |
| `0x08` | `booker_t` | Booker T | `0x58` | `sgt_slaughter` | Sgt. Slaughter |
| `0x09` | `chris_benoit` | Chris Benoit | `0x59` | `rodney_mack` | Rodney Mack |
| `0x10` | `edge` | Edge | `0x60` | `batista` | Batista |
| `0x11` | `christian` | Christian | `0x61` | `ric_flair` | Ric Flair |
| `0x12` | `matt_hardy` | Matt Hardy | `0x62` | `val_venis` | Val Venis |
| `0x14` | `lita` | Lita | `0x63` | `the_rock_classic` | The Rock (Classic) |
| `0x15` | `bubba_ray` | Bubba Ray Dudley | `0x64` | `a_train` | A-Train |
| `0x16` | `dvon` | D-Von Dudley | `0x65` | `tazz` | Tazz |
| `0x18` | `rikishi` | Rikishi | `0x66` | `kevin_nash` | Kevin Nash |
| `0x19` | `scott_steiner` | Scott Steiner | `0x67` | `steven_richards` | Steven Richards |
| `0x20` | `shane_mcmahon` | Shane McMahon | `0x68` | `roddy_piper` | Roddy Piper |
| `0x21` | `vince_mcmahon` | Vince McMahon | `0x69` | `ted_dibiase` | Ted DiBiase |
| `0x22` | `eric_bischoff` | Eric Bischoff | `0x70` | `jimmy_snuka` | Jimmy Snuka |
| `0x23` | `rey_mysterio` | Rey Mysterio | `0x71` | `sho_funaki` | Funaki |
| `0x25` | `brock_lesnar` | Brock Lesnar | `0x72` | `undertaker_classic` | Undertaker (Classic) |
| `0x26` | `big_show` | Big Show | `0x73` | `shelton_benjamin` | Shelton Benjamin |
| `0x27` | `trish_stratus` | Trish Stratus | `0x74` | `charlie_haas` | Charlie Haas |
| `0x28` | `tajiri` | Tajiri | `0x75` | `animal` | Animal |
| `0x29` | `randy_orton` | Randy Orton | `0x76` | `hawk` | Hawk |
| `0x30` | `lance_storm` | Lance Storm | `0x79` | `iron_sheik` | Iron Sheik |
| `0x31` | `stacy_keibler` | Stacy Keibler | `0x80` | `nikolai_volkoff` | Nikolai Volkoff |
| `0x34` | `rico` | Rico | `0x81` | `george_steele` | George Steele |
| `0x37` | `chavo_guerrero` | Chavo Guerrero | `0x82` | `hillbilly_jim` | Hillbilly Jim |
| `0x38` | `victoria` | Victoria | `0x83` | `rhyno` | Rhyno |
| `0x39` | `john_cena` | John Cena | `0x84` | `jazz` | Jazz |
| `0x40` | `hurricane` | The Hurricane | `0x85` | `ultimo_dragon` | Ultimo Dragon |
| `0x42` | `torrie_wilson` | Torrie Wilson | | | |
| `0x44` | `eddie_guerrero` | Eddie Guerrero | | | |
| `0x45` | `shawn_michaels` | Shawn Michaels | | | |
