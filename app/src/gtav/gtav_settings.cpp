#include "gtav_settings.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/platform.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

REXCVAR_DEFINE_BOOL(gtav_settings_file, true, "GTAV",
                    "The pause menu's port settings are read from gtav_settings.ini next to the executable when the "
                    "game starts and saved there when the player changes one. false: the config's values only");
REXCVAR_DEFINE_INT32(gtav_resolution, 504, "GTAV",
                     "Height of the 3D picture in handheld mode, in lines: 432 (768x432), 504 (896x504), 576 "
                     "(1024x576), 648 (1152x648) or 720 (1280x720). Applied when the game starts: it sets "
                     "banjo_renut_render_height_handheld")
    .range(432, 720);
REXCVAR_DEFINE_INT32(gtav_resolution_docked, 720, "GTAV",
                     "Height of the 3D picture in docked mode, in lines: 504 (896x504), 648 (1152x648), 720 "
                     "(1280x720), 900 (1600x900) or 1080 (1920x1080). Applied when the game starts: it sets "
                     "banjo_renut_render_height_docked once the pause menu or gtav_settings.ini has set it, the "
                     "config's banjo_renut_render_height_docked is kept until then")
    .range(360, 1080);
REXCVAR_DEFINE_INT32(gtav_frame_generation, 0, "GTAV",
                     "Frame generation (LSFG), one generated frame after every real one: 0 off, 1 Performance (the light "
                     "network, the motion at a quarter of the size), 2 Quality (the full network, the motion at half the "
                     "size). Sets renut_lsfg_mode, renut_lsfg_performance and renut_lsfg_flow. Applied at once")
    .range(0, 2);
REXCVAR_DEFINE_BOOL(gtav_60_fps, false, "GTAV",
                    "The pause menu's frame rate: false 30, true up to 60, or frame_cap's own value when it is above 30. "
                    "Until the pause menu or gtav_settings.ini has set it, frame_cap decides. Frame generation holds the "
                    "game at 30 either way. Applied at once");
REXCVAR_DECLARE(int32_t, gtav_density);
REXCVAR_DECLARE(int32_t, banjo_renut_render_height_handheld);
REXCVAR_DECLARE(int32_t, banjo_renut_render_height_docked);
#if REX_PLATFORM_SWITCH
REXCVAR_DECLARE(int32_t, renut_lsfg_mode);
REXCVAR_DECLARE(bool, renut_lsfg_performance);
REXCVAR_DECLARE(int32_t, renut_lsfg_flow);
#endif

int BlurFrameCapAsked();
void BlurSetFrameCapLive(int fps);

namespace gtav::settings {

namespace {

constexpr int kGameCap = -2, kHighFps = 60;

constexpr std::string_view kSettings[] = {
    "gtav_resolution",
    "gtav_resolution_docked",
    "gtav_density",
    "banjo_renut_upscale_filter",
    "renut_aa_handheld",
    "renut_aa_docked",
    "gtav_lod_scale",
    "gtav_shadow_cascade_scale",
    "gtav_full_details",
    "gtav_radar_scale",
    "gtav_subtitle_scale",
    "gtav_frame_generation",
    "gtav_60_fps",
#if REX_PLATFORM_SWITCH
    "input_gyro",
    "input_gyro_sensitivity",
    "input_rumble_strength",
    "input_xbox_layout",
    "gtav_switch_accept_cancel",
#endif
};

std::filesystem::path Path() { return rex::filesystem::GetExecutableFolder() / "gtav_settings.ini"; }

void Read() {
  std::ifstream in(Path());
  std::string line;
  while (std::getline(in, line)) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos || eq + 1 == line.size()) continue;
    const std::string name = line.substr(0, eq), value = line.substr(eq + 1);
    if (std::find(std::begin(kSettings), std::end(kSettings), name) == std::end(kSettings)) continue;
    if (rex::cvar::SetFlagByName(name, value)) REXLOG_INFO("[settings] {} = {} (gtav_settings.ini)", name, value);
  }
}

}  // namespace

void Save() {
  if (!REXCVAR_GET(gtav_settings_file)) return;
  std::ofstream out(Path());
  for (std::string_view name : kSettings) out << name << '=' << rex::cvar::GetFlagByName(name) << '\n';
}

void ApplyFrameGeneration() {
#if REX_PLATFORM_SWITCH
  const int mode = REXCVAR_GET(gtav_frame_generation);
  REXCVAR_SET(renut_lsfg_performance, mode != 2);
  REXCVAR_SET(renut_lsfg_flow, mode == 2 ? 2 : 4);
  REXCVAR_SET(renut_lsfg_mode, mode > 0 ? 1 : 0);
#endif
}

bool CapWithin30() {
  const int cap = BlurFrameCapAsked();
  return cap < 0 || (cap > 0 && cap <= 30);
}

void ApplyFrameLimit() {
  const bool high = REXCVAR_GET(gtav_60_fps);
  if (high == CapWithin30()) BlurSetFrameCapLive(high ? kHighFps : kGameCap);
}

void Load() {
  if (REXCVAR_GET(gtav_settings_file)) Read();
  REXCVAR_SET(banjo_renut_render_height_handheld, REXCVAR_GET(gtav_resolution));
  if (rex::cvar::GetFlagSource("gtav_resolution_docked") == rex::cvar::Source::kDefault)
    REXCVAR_SET(gtav_resolution_docked, REXCVAR_GET(banjo_renut_render_height_docked));
  else
    REXCVAR_SET(banjo_renut_render_height_docked, REXCVAR_GET(gtav_resolution_docked));
  ApplyFrameGeneration();
  if (rex::cvar::GetFlagSource("gtav_60_fps") == rex::cvar::Source::kDefault)
    REXCVAR_SET(gtav_60_fps, !CapWithin30());
  else
    ApplyFrameLimit();
  REXLOG_INFO("[settings] 3D picture {} lines in handheld mode, {} docked, population density {} %",
              REXCVAR_GET(gtav_resolution), REXCVAR_GET(banjo_renut_render_height_docked), REXCVAR_GET(gtav_density));
}

}  // namespace gtav::settings
