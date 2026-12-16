#include "app/app.h"
#include "app/keys.h"
#include "app/menu.h"
#include "game/camera.h"
#include "game/crowd.h"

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

}

const app::GameInfo app::kGame = {
    .title = L"WWE SmackDown! Here Comes the Pain",
    .short_title = L"HCTP",
    .name = L"HCTP",
    .log = "hctp",
    .settings = "settings.toml",
    .splash = L"splash",
    .missing = L"Put WWE SmackDown! Here Comes the Pain (.iso or SLUS_207.87) in the assets folder.",
    .images = {{"SLUS_207.87", "HCTP"}},
    .options = {},
    .load = app::keys::Load,
    .save = app::keys::Save,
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
    .sliders = {
        {"camera_fov", "Camera FOV", "CAMERA", &hctp::g_cam_fov, 1.0f, 0.75f, 1.40f, 0.05f, true},
    },
    .toggles = {
        {"crowd", "Crowd", "GAME", &hctp::g_show_crowd, true},
    },
};
