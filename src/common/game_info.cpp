#include "app/app.h"
#include "app/keys.h"
#include "app/menu.h"
#include "common/hctp_menu.h"
#include "game/cheats.h"
#include "game/mod_packs.h"

#if defined(__ANDROID__)
#include "android/touch.h"
#include "core/input.h"

#include <iterator>
#endif

namespace {

constexpr const char* kActionLabels[app::keys::kCount] = {
    "UP",
    "DOWN",
    "LEFT",
    "RIGHT",
    "STRIKE",
    "GRAPPLE",
    "IRISH WHIP",
    "RUN",
    "SMACKDOWN",
    "TAUNT",
    "COUNTER STRIKE",
    "COUNTER GRAPPLE",
    "PAUSE",
    "CHANGE TARGET",
};

void Init() {
    app::keys::SetActionLabels(kActionLabels);
#if defined(__ANDROID__)
    touch::AddControl({
        .key = "btn_l2_r2",
        .label = "L2+R2",
        .ds2_mask = input::ds2::kL2 | input::ds2::kR2,
        .x = 0.7953f,
        .y = 0.5313f,
        .size = 0.1267f,
    });
    touch::AddControl({
        .key = "btn_l1_l2",
        .label = "L1+L2",
        .ds2_mask = input::ds2::kL1 | input::ds2::kL2,
        .x = 0.7953f,
        .y = 0.3785f,
        .size = 0.1267f,
    });
    constexpr touch::DefaultOverride kTouchDefaults[] = {
        {.key = "rstick", .x = 0.735f, .y = 0.785f},
    };
    touch::SetDefaultOverrides(kTouchDefaults, std::size(kTouchDefaults));
#endif
}

void LoadExtra(const void* toml_table) {
    app::keys::Load(toml_table);
    hctp::LoadGameOptions(toml_table);
    hctp::LoadCheats(toml_table);
    hctp::LoadModSettings(toml_table);
}

void SaveExtra(void* toml_table) {
    app::keys::Save(toml_table);
    hctp::SaveGameOptions(toml_table);
    hctp::SaveCheats(toml_table);
    hctp::SaveModSettings(toml_table);
}

void ResetExtra() {
    hctp::ResetGameOptions();
    hctp::ResetCheats();
}

constexpr app::CompilerColours kHctpCompilerColours = {
    .bg        = 0x090B0F,
    .panel     = 0x121A29,
    .border    = 0x2E85EB,
    .text      = 0xEBEEF2,
    .dim       = 0x99A3B3,
    .accent    = 0x2E85EB,
    .accent_hi = 0x6BC2FF,
};

}  // namespace

const app::GameInfo app::kGame = {
    .title = L"WWE SmackDown! Here Comes the Pain",
    .short_title = L"HCTP",
    .name = L"HCTP",
    .log = "hctp",
    .settings = "settings.toml",
    .splash = L"splash",
    .missing = L"Put WWE SmackDown! Here Comes the Pain (.iso, .chd or SLUS_207.87) in the assets folder.",
    .images = {{"SLUS_207.87", "HCTP"}},
    .options = {},
    .load = LoadExtra,
    .save = SaveExtra,
    .init = Init,
    .loaded = nullptr,
    .window = nullptr,
    .message = app::menu::HandleMessage,
    .ui = app::menu::Draw,
    .pad = app::menu::ApplyPad,
    .rumble = nullptr,
    .compiler_colours = &kHctpCompilerColours,
    .widescreen_2d = true,
    .storage_folder = "HCTP",
    .menu_extra_rows = &hctp::DrawHctpMenuRows,
    .reset_extra = &ResetExtra,
    .on_textures_reloaded = &hctp::RescanModPacks,
};
