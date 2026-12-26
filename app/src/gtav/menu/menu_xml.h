#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace gtav::menu {

enum class Screen { kGraphics, kControls, kDisplay };

struct MenuRow {
  const char* label;
  const char* pref;
  const char* option;
  Screen screen;
};

inline constexpr size_t kFrameGenerationRow = 8;
inline constexpr size_t kRumbleRow = 9;
inline constexpr size_t kButtonsRow = 12;
inline constexpr size_t kFrameRateRow = 13;
inline constexpr std::array<MenuRow, 14> kMenuRows = {{
    {"GTAVNX_RES", "PREF_MP_CAMERA_ZOOM_ON_FOOT", "MENU_OPTION_DISPLAY_GPS_SPEECH", Screen::kGraphics},
    {"GTAVNX_DENSITY", "PREF_MP_CAMERA_ZOOM_IN_VEHICLE", "MENU_OPTION_DISPLAY_SWHEADSET", Screen::kGraphics},
    {"GTAVNX_GYRO", "PREF_SIXAXIS_CALIBRATION", "MENU_OPTION_DISPLAY_ON_OFF", Screen::kControls},
    {"GTAVNX_GYRO_SENS", "PREF_SIXAXIS_ACTIVITY", "MENU_OPTION_SLIDER", Screen::kControls},
    {"GTAVNX_FSR", "PREF_MP_CAMERA_ZOOM_ON_BIKE", "MENU_OPTION_CONTROLLER_SENSITIVITY", Screen::kGraphics},
    {"GTAVNX_AA", "PREF_SIXAXIS_HELI", "MENU_OPTION_CAMERA_ZOOM_NO_FP", Screen::kGraphics},
    {"GTAVNX_DIST", "PREF_MP_CAMERA_ZOOM_IN_HELI", "MENU_OPTION_DISPLAY_ON_OFF", Screen::kGraphics},
    {"GTAVNX_DETAILS", "PREF_MP_CAMERA_ZOOM_IN_BOAT", "MENU_OPTION_DISPLAY_ON_OFF", Screen::kGraphics},
    {"GTAVNX_LSFG", "PREF_MP_CAMERA_ZOOM_IN_AIRCRAFT", "MENU_OPTION_DISPLAY_VOICE_OUTPUT", Screen::kGraphics},
    {"GTAVNX_RUMBLE_STR", "PREF_SIXAXIS_RELOAD", "MENU_OPTION_SLIDER", Screen::kControls},
    {"GTAVNX_RADAR", "PREF_SIXAXIS_BOAT", "MENU_OPTION_CAMERA_ZOOM", Screen::kDisplay},
    {"GTAVNX_SUBSIZE", "PREF_SIXAXIS_BIKE", "MENU_OPTION_CAMERA_ZOOM", Screen::kDisplay},
    {"GTAVNX_BUTTONS", "PREF_VOICE_SPEAKERS", "MENU_OPTION_DISPLAY_INVERT_LOOK", Screen::kControls},
    {"GTAVNX_FPS", "PREF_HDR", "MENU_OPTION_DISPLAY_ON_OFF", Screen::kGraphics},
}};

inline constexpr std::array<int, 5> kResolutions = {432, 504, 576, 648, 720};
inline constexpr std::array<int, kResolutions.size()> kDockedResolutions = {504, 648, 720, 900, 1080};
inline constexpr std::array<int, 3> kDensities = {50, 80, 100};
inline constexpr std::array<int, 4> kUpscaleFilters = {0, 5, 2, 6};
inline constexpr std::array<const char*, 3> kAaModes = {"Off", "FXAA", "SMAA"};
inline constexpr int kFrameGenerationModes = 3;
inline constexpr int kButtonLayoutModes = 3;
inline constexpr std::array<double, 3> kRadarScales = {1.0, 1.25, 1.5};
inline constexpr std::array<double, 3> kSubtitleScales = {1.0, 1.3, 1.6};

struct Cvars {
  int resolution, resolution_docked, density, gyro_mode, upscale_filter, aa_mode, full_details, frame_generation,
      rumble_strength;
  bool docked, xbox_buttons, switch_accept_cancel, sixty_fps;
  double gyro_sensitivity, draw_distance, radar_scale, subtitle_scale;
};

using RowValues = std::array<int, kMenuRows.size()>;

int ToPref(int row, const Cvars& c);
void FromPref(int row, int value, Cvars& c);
int ChangedRow(const RowValues& shown, const RowValues& now);
std::optional<uint32_t> ProfileLanguage(std::span<const uint8_t> profile);

std::optional<std::string> PatchPauseMenu(std::string_view xml, bool gyro_rows, bool swap_accept_cancel = false);

}  // namespace gtav::menu
