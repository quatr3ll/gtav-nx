#include "game_menu.h"

#include "../gtav_data_check.h"
#include "../gtav_hud_scale.h"
#include "../gtav_settings.h"
#include "menu_xml.h"
#include "rpf.h"
#include "switch_buttons.h"

#include <rex/cvar.h>
#include <rex/filesystem/vfs.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ppc.h>
#include <rex/system/flags.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xam/user_profile.h>
#include <rex/system/xmemory.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstring>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

REXCVAR_DEFINE_BOOL(gtav_game_menu, true, "GTAV",
                    "Pause menu: the language row, the port's Graphics screen and gyro rows, no online tabs (read "
                    "when the game starts)");
#if REX_PLATFORM_SWITCH
constexpr bool kSwitchAcceptCancelDefault = true;
#else
constexpr bool kSwitchAcceptCancelDefault = false;
#endif
REXCVAR_DEFINE_BOOL(gtav_switch_accept_cancel, kSwitchAcceptCancelDefault, "GTAV",
                    "When input_xbox_layout is true, swap frontend accept/cancel via standard_accept_cancel.meta so "
                    "the right button (Switch A) confirms and the bottom button (Switch B) goes back (read when the "
                    "game starts)");
REXCVAR_DECLARE(int32_t, gtav_resolution);
REXCVAR_DECLARE(int32_t, gtav_resolution_docked);
REXCVAR_DECLARE(int32_t, gtav_density);
REXCVAR_DECLARE(int32_t, banjo_renut_upscale_filter);
REXCVAR_DECLARE(double, gtav_lod_scale);
REXCVAR_DECLARE(bool, gtav_full_details);
REXCVAR_DECLARE(bool, gtav_60_fps);
REXCVAR_DECLARE(double, gtav_shadow_cascade_scale);
REXCVAR_DECLARE(std::string, renut_aa_handheld);
REXCVAR_DECLARE(std::string, renut_aa_docked);
REXCVAR_DECLARE(double, gtav_radar_scale);
REXCVAR_DECLARE(double, gtav_subtitle_scale);
REXCVAR_DECLARE(int32_t, gtav_frame_generation);
#if REX_PLATFORM_SWITCH
REXCVAR_DECLARE(bool, input_xbox_layout);
REXCVAR_DECLARE(int32_t, input_gyro);
REXCVAR_DECLARE(double, input_gyro_sensitivity);
REXCVAR_DECLARE(int32_t, input_rumble_strength);
#endif

namespace banjo::renut_gpu {
bool ConsoleModeDocked();
}

namespace gtav::menu {

namespace {

constexpr uint32_t kMenuPath = 0x820096E4;
constexpr uint32_t kMenuPathPage = 0x82009000;
constexpr std::string_view kOriginalPath = "common:/data/ui/pausemenu.xml";
constexpr std::string_view kPatchedPath = "game:/gtav_nx/pausemenu.xml";
constexpr uint32_t kAcceptCancelPath = 0x82036734;
constexpr uint32_t kAcceptCancelPage = 0x82036000;
constexpr std::string_view kOriginalAcceptCancel = "common:/data/control/standard_accept_cancel.meta";
constexpr std::string_view kPatchedAcceptCancel = "game:/gtav_nx/standard_accept_cancel.meta";
constexpr uint32_t kRpfKey = 0x83D2FEF8;
constexpr uint32_t kPreferences = 0x839F6138;
constexpr uint32_t kPreferenceCount = 59;
constexpr uint32_t kPreferenceNames = 0x838D5B88;
constexpr uint32_t kPreferenceNameCount = 64;
#if REX_PLATFORM_SWITCH
constexpr int kPrefVibration = 1;
#endif
constexpr int kPrefLanguage = 28;
constexpr int kLanguageRussian = 7;
constexpr uint32_t kPauseFlags[] = {0x839F64F1, 0x839F64DB};

constexpr uint32_t Joaat(std::string_view text, bool fold_case) {
  uint32_t h = 0;
  for (char c : text) {
    h += uint8_t(fold_case && c >= 'A' && c <= 'Z' ? c + 32 : c);
    h += h << 10;
    h ^= h >> 6;
  }
  h += h << 3;
  h ^= h >> 11;
  h += h << 15;
  return h;
}

constexpr uint32_t kRestoreControlsScreen = 24;
constexpr uint32_t kGraphicsScreen = 132;
#if REX_PLATFORM_SWITCH
constexpr bool kGyroRows = true;
#else
constexpr bool kGyroRows = false;
#endif

struct Label {
  uint32_t hash;
  const char* english;
  const char* russian;
};

constexpr Label MakeLabel(std::string_view name, const char* english, const char* russian) {
  return {Joaat(name, true), english, russian};
}

constexpr std::array<Label, 41> kLabels = {{
    MakeLabel("GTAVNX_PANE_GFX", "Graphics", "Графика"),
    MakeLabel("GTAVNX_RES", "Resolution (after restart)", "Разрешение (после перезапуска)"),
    MakeLabel("GTAVNX_RES_0", "768x432", "768x432"),
    MakeLabel("GTAVNX_RES_1", "896x504", "896x504"),
    MakeLabel("GTAVNX_RES_2", "1024x576", "1024x576"),
    MakeLabel("GTAVNX_RES_3", "1152x648", "1152x648"),
    MakeLabel("GTAVNX_RES_4", "1280x720", "1280x720"),
    MakeLabel("GTAVNX_DENSITY", "Density", "Плотность"),
    MakeLabel("GTAVNX_DENSITY_0", "50%", "50%"),
    MakeLabel("GTAVNX_DENSITY_1", "80%", "80%"),
    MakeLabel("GTAVNX_DENSITY_2", "100%", "100%"),
    MakeLabel("GTAVNX_GYRO", "Gyro aiming", "Прицеливание гироскопом"),
    MakeLabel("GTAVNX_GYRO_SENS", "Gyro sensitivity", "Чувствительность гироскопа"),
    MakeLabel("GTAVNX_FSR", "Upscaling", "Масштабирование"),
    MakeLabel("GTAVNX_FSR_0", "Off", "Выкл."),
    MakeLabel("GTAVNX_FSR_1", "FSR Lite", "FSR Lite"),
    MakeLabel("GTAVNX_FSR_2", "FSR Full", "FSR Full"),
    MakeLabel("GTAVNX_FSR_3", "MAKO", "MAKO"),
    MakeLabel("GTAVNX_AA", "Anti-aliasing", "Сглаживание"),
    MakeLabel("GTAVNX_AA_0", "Off", "Выкл."),
    MakeLabel("GTAVNX_AA_1", "FXAA", "FXAA"),
    MakeLabel("GTAVNX_AA_2", "SMAA", "SMAA"),
    MakeLabel("GTAVNX_DIST", "Full draw distance", "Полная дальность прорисовки"),
    MakeLabel("GTAVNX_DETAILS", "World details", "Детали мира"),
    MakeLabel("GTAVNX_FPS", "Frame rate", "Частота кадров"),
    MakeLabel("GTAVNX_FPS_0", "30", "30"),
    MakeLabel("GTAVNX_FPS_1", "60", "60"),
    MakeLabel("GTAVNX_LSFG", "Frame generation (LSFG)", "Генерация кадров (LSFG)"),
    MakeLabel("GTAVNX_LSFG_0", "Off", "Выкл."),
    MakeLabel("GTAVNX_LSFG_1", "Performance", "Performance"),
    MakeLabel("GTAVNX_LSFG_2", "Quality", "Quality"),
    MakeLabel("GTAVNX_RUMBLE_STR", "Rumble strength", "Сила вибрации"),
    MakeLabel("GTAVNX_RADAR", "Radar size", "Размер радара"),
    MakeLabel("GTAVNX_RADAR_0", "Normal", "Обычный"),
    MakeLabel("GTAVNX_RADAR_1", "Large", "Крупный"),
    MakeLabel("GTAVNX_RADAR_2", "Extra Large", "Очень крупный"),
    MakeLabel("GTAVNX_SUBSIZE", "Subtitle size", "Размер субтитров"),
    MakeLabel("GTAVNX_BUTTONS", "Button layout (after restart)", "Раскладка кнопок (после перезапуска)"),
    MakeLabel("GTAVNX_BUTTONS_0", "Nintendo", "Nintendo"),
    MakeLabel("GTAVNX_BUTTONS_1", "Xbox (Switch menus)", "Xbox (меню Switch)"),
    MakeLabel("GTAVNX_BUTTONS_2", "Xbox", "Xbox"),
}};

constexpr size_t LabelIndex(std::string_view name) {
  for (size_t i = 0; i < kLabels.size(); ++i)
    if (kLabels[i].hash == Joaat(name, true)) return i;
  return kLabels.size();
}

constexpr size_t kFirstResolutionLabel = LabelIndex("GTAVNX_RES_0");
constexpr std::array<const char*, kDockedResolutions.size()> kDockedResolutionLabels = {
    "896x504", "1152x648", "1280x720", "1600x900", "1920x1080"};
static_assert(LabelIndex("GTAVNX_RES_4") == kFirstResolutionLabel + kDockedResolutionLabels.size() - 1);

std::filesystem::path g_game_root;
std::filesystem::path g_update_root;
std::filesystem::path g_user_root;
std::atomic<bool> g_installed{false};
std::mutex g_sync_mutex;
RowValues g_shown{};
bool g_shown_docked = false;
std::array<uint32_t, kMenuRows.size()> g_pref_index{};
uint32_t g_sentinel_index = 0;
bool g_shown_valid = false;
constexpr uint32_t kSentinelValue = 0x5A5A;
std::mutex g_labels_mutex;
std::array<std::array<uint32_t, 2>, kLabels.size()> g_label_guest{};
std::array<uint32_t, kDockedResolutionLabels.size()> g_docked_label_guest{};

uint32_t Be32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

void StoreBe32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24), p[1] = uint8_t(v >> 16), p[2] = uint8_t(v >> 8), p[3] = uint8_t(v);
}

int AaIndex(std::string_view value) {
  const auto same = [](char a, char b) { return std::tolower(uint8_t(a)) == std::tolower(uint8_t(b)); };
  for (size_t i = 0; i < kAaModes.size(); ++i)
    if (std::ranges::equal(value, std::string_view(kAaModes[i]), same)) return int(i);
  return 0;
}

Cvars ReadCvars() {
  Cvars c;
  c.resolution = REXCVAR_GET(gtav_resolution);
  c.resolution_docked = REXCVAR_GET(gtav_resolution_docked);
  c.docked = banjo::renut_gpu::ConsoleModeDocked();
  c.density = REXCVAR_GET(gtav_density);
  c.upscale_filter = REXCVAR_GET(banjo_renut_upscale_filter);
  c.aa_mode = AaIndex(REXCVAR_GET(renut_aa_handheld));
  c.draw_distance = REXCVAR_GET(gtav_lod_scale);
  c.full_details = REXCVAR_GET(gtav_full_details);
  c.radar_scale = REXCVAR_GET(gtav_radar_scale);
  c.subtitle_scale = REXCVAR_GET(gtav_subtitle_scale);
  c.frame_generation = REXCVAR_GET(gtav_frame_generation);
  c.sixty_fps = REXCVAR_GET(gtav_60_fps);
#if REX_PLATFORM_SWITCH
  c.gyro_mode = REXCVAR_GET(input_gyro);
  c.gyro_sensitivity = REXCVAR_GET(input_gyro_sensitivity);
  c.rumble_strength = REXCVAR_GET(input_rumble_strength);
  c.xbox_buttons = REXCVAR_GET(input_xbox_layout);
  c.switch_accept_cancel = REXCVAR_GET(gtav_switch_accept_cancel);
#else
  c.gyro_mode = 0;
  c.gyro_sensitivity = 1.0;
  c.rumble_strength = 100;
  c.xbox_buttons = false;
  c.switch_accept_cancel = false;
#endif
  return c;
}

void WriteCvars(const Cvars& c) {
  REXCVAR_SET(gtav_resolution, c.resolution);
  REXCVAR_SET(gtav_resolution_docked, c.resolution_docked);
  REXCVAR_SET(gtav_density, c.density);
  REXCVAR_SET(banjo_renut_upscale_filter, c.upscale_filter);
  if (c.aa_mode != AaIndex(REXCVAR_GET(renut_aa_handheld))) {
    REXCVAR_SET(renut_aa_handheld, std::string(kAaModes[size_t(c.aa_mode)]));
    REXCVAR_SET(renut_aa_docked, std::string(kAaModes[size_t(c.aa_mode)]));
  }
  REXCVAR_SET(gtav_lod_scale, c.draw_distance);
  REXCVAR_SET(gtav_shadow_cascade_scale, c.draw_distance);
  REXCVAR_SET(gtav_full_details, c.full_details != 0);
  REXCVAR_SET(gtav_radar_scale, c.radar_scale);
  REXCVAR_SET(gtav_subtitle_scale, c.subtitle_scale);
  REXCVAR_SET(gtav_frame_generation, c.frame_generation);
  settings::ApplyFrameGeneration();
  REXCVAR_SET(gtav_60_fps, c.sixty_fps);
  settings::ApplyFrameLimit();
#if REX_PLATFORM_SWITCH
  REXCVAR_SET(input_gyro, c.gyro_mode);
  REXCVAR_SET(input_gyro_sensitivity, c.gyro_sensitivity);
  REXCVAR_SET(input_rumble_strength, c.rumble_strength);
  REXCVAR_SET(input_xbox_layout, c.xbox_buttons);
  REXCVAR_SET(gtav_switch_accept_cancel, c.switch_accept_cancel);
#endif
}

uint32_t GuestText(uint32_t& at, const char* text) {
  if (!at) {
    const size_t size = std::strlen(text) + 1;
    auto* memory = REX_KERNEL_MEMORY();
    at = memory->SystemHeapAlloc(uint32_t(size));
    std::memcpy(memory->TranslateVirtual<uint8_t*>(at), text, size);
  }
  return at;
}

uint32_t GuestLabel(uint8_t* base, size_t index) {
  const int language = Be32(base + kPreferences + 4 * kPrefLanguage) == kLanguageRussian ? 1 : 0;
  std::lock_guard lock(g_labels_mutex);
  const size_t docked = index - kFirstResolutionLabel;
  if (docked < kDockedResolutionLabels.size() && banjo::renut_gpu::ConsoleModeDocked())
    return GuestText(g_docked_label_guest[docked], kDockedResolutionLabels[docked]);
  return GuestText(g_label_guest[index][size_t(language)], language ? kLabels[index].russian : kLabels[index].english);
}

std::array<uint8_t, 32> ArchiveKey() {
  std::array<uint8_t, 32> key;
  std::memcpy(key.data(), REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(kRpfKey), key.size());
  return key;
}

std::optional<uint32_t> PreferenceIndex(const uint8_t* names, std::string_view name) {
  const uint32_t hash = Joaat(name, false);
  for (uint32_t i = 0; i < kPreferenceNameCount; ++i) {
    const uint8_t* pair = names + 8 * i;
    if (Be32(pair) == hash && Be32(pair + 4) < kPreferenceCount) return Be32(pair + 4);
  }
  return std::nullopt;
}

bool FindPreferences() {
  const uint8_t* names = REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(kPreferenceNames);
  for (size_t row = 0; row < kMenuRows.size(); ++row) {
    const std::optional<uint32_t> index = PreferenceIndex(names, kMenuRows[row].pref);
    if (!index) {
      REXLOG_WARN("[menu] the game does not know {}: the game's pause menu is left as it is", kMenuRows[row].pref);
      return false;
    }
    g_pref_index[row] = *index;
  }
  const std::optional<uint32_t> sentinel = PreferenceIndex(names, "PREF_SIXAXIS_AFTERTOUCH");
  if (!sentinel) {
    REXLOG_WARN("[menu] the game does not know PREF_SIXAXIS_AFTERTOUCH: the game's pause menu is left as it is");
    return false;
  }
  g_sentinel_index = *sentinel;
  return true;
}

bool SwapAcceptCancel() { return SwapMenuAcceptCancel(); }

bool InstallAcceptCancel(const std::filesystem::path& game_root, const std::filesystem::path& update_root) {
  if (!SwapAcceptCancel()) return false;

  auto* memory = REX_KERNEL_MEMORY();
  char* path = memory->TranslateVirtual<char*>(kAcceptCancelPath);
  if (std::string_view(path, kOriginalAcceptCancel.size() + 1) !=
      std::string_view(kOriginalAcceptCancel.data(), kOriginalAcceptCancel.size() + 1)) {
    REXLOG_WARN("[menu] standard_accept_cancel.meta path mismatch: left as it is");
    return false;
  }

  const std::array<uint8_t, 32> key = ArchiveKey();
  const auto update = update_root / "update.rpf";
  std::error_code error;
  std::optional<std::string> meta;
  std::string source;
  if (std::filesystem::exists(update, error)) {
    meta = ReadRpfFile(update, "standard_accept_cancel.meta", key);
    source = update.filename().string();
  }
  if (!meta) {
    const auto common = game_root / "common.rpf";
    meta = ReadRpfFile(common, "standard_accept_cancel.meta", key);
    source = common.filename().string();
  }
  if (!meta) {
    REXLOG_WARN("[menu] standard_accept_cancel.meta not found in update.rpf or common.rpf: left as it is");
    return false;
  }

  constexpr std::string_view kDown = "<Item>RDOWN</Item>";
  constexpr std::string_view kRight = "<Item>RRIGHT</Item>";
  const std::string_view input = *meta;
  std::string patched;
  patched.reserve(input.size());
  size_t down_count = 0;
  size_t right_count = 0;
  size_t pos = 0;
  size_t copied = 0;
  while ((pos = input.find("<Item>", pos)) != std::string_view::npos) {
    const auto tail = input.substr(pos);
    if (tail.starts_with(kDown)) {
      patched.append(input.substr(copied, pos - copied));
      patched.append(kRight);
      pos += kDown.size();
      copied = pos;
      ++down_count;
    } else if (tail.starts_with(kRight)) {
      patched.append(input.substr(copied, pos - copied));
      patched.append(kDown);
      pos += kRight.size();
      copied = pos;
      ++right_count;
    } else {
      pos += std::string_view("<Item>").size();
    }
  }
  if (!down_count || !right_count) {
    REXLOG_WARN("[menu] standard_accept_cancel.meta from {} missing RDOWN or RRIGHT entries: left as it is", source);
    return false;
  }
  patched.append(input.substr(copied));

  const auto file = game_root / "gtav_nx" / "standard_accept_cancel.meta";
  std::filesystem::create_directories(file.parent_path(), error);
  std::ofstream out(file, std::ios::binary);
  out.write(patched.data(), std::streamsize(patched.size()));
  out.close();
  if (!out) {
    REXLOG_WARN("[menu] cannot write {}: left as it is", file.string());
    return false;
  }
  if (!REX_KERNEL_FS()->RefreshPath("game:\\gtav_nx\\standard_accept_cancel.meta")) {
    REXLOG_WARN("[menu] the game does not see {}: left as it is", file.string());
    return false;
  }

  auto* heap = memory->LookupHeap(kAcceptCancelPath);
  uint32_t old = 0;
  heap->Protect(kAcceptCancelPage, 0x1000, rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite, &old);
  std::memset(path, 0, kOriginalAcceptCancel.size() + 1);
  std::memcpy(path, kPatchedAcceptCancel.data(), kPatchedAcceptCancel.size());
  heap->Protect(kAcceptCancelPage, 0x1000, old);
  REXLOG_INFO("[menu] standard_accept_cancel.meta from {} ({} bytes, {} swaps) redirected to Switch A=accept/B=cancel",
              source, patched.size(), down_count + right_count);
  return true;
}

void Install(const std::filesystem::path& game_root, const std::filesystem::path& update_root) {
  auto* memory = REX_KERNEL_MEMORY();
  char* path = memory->TranslateVirtual<char*>(kMenuPath);
  if (std::string_view(path, kOriginalPath.size() + 1) != std::string_view(kOriginalPath.data(), kOriginalPath.size() + 1)) {
    REXLOG_WARN("[menu] not the TU27 image: the game's pause menu is left as it is");
    return;
  }
  if (!FindPreferences()) return;
  const std::array<uint8_t, 32> key = ArchiveKey();
  const auto archive = PauseMenuArchive(game_root, update_root);
  const std::string source = archive.filename().string();
  const std::optional<std::string> xml = ReadRpfFile(archive, "pausemenu.xml", key);
  if (!xml) {
    REXLOG_WARN("[menu] pausemenu.xml not read from {}: the game's pause menu is left as it is", source);
    return;
  }
  const std::optional<std::string> patched = PatchPauseMenu(*xml, kGyroRows, SwapAcceptCancel());
  if (!patched) {
    REXLOG_WARN("[menu] pausemenu.xml from {} is not the expected one: the game's pause menu is left as it is", source);
    return;
  }
  const auto file = game_root / "gtav_nx" / "pausemenu.xml";
  std::error_code error;
  std::filesystem::create_directories(file.parent_path(), error);
  std::ofstream out(file, std::ios::binary);
  if (!out.write(patched->data(), std::streamsize(patched->size()))) {
    REXLOG_WARN("[menu] cannot write {}: the game's pause menu is left as it is", file.string());
    return;
  }
  out.close();
  if (!REX_KERNEL_FS()->RefreshPath("game:\\gtav_nx\\pausemenu.xml")) {
    REXLOG_WARN("[menu] the game does not see {}: the game's pause menu is left as it is", file.string());
    return;
  }
  auto* heap = memory->LookupHeap(kMenuPath);
  uint32_t old = 0;
  heap->Protect(kMenuPathPage, 0x1000, rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite, &old);
  std::memset(path, 0, kOriginalPath.size() + 1);
  std::memcpy(path, kPatchedPath.data(), kPatchedPath.size());
  heap->Protect(kMenuPathPage, 0x1000, old);
  g_installed = true;
  REXLOG_INFO("[menu] pausemenu.xml from {} ({} bytes) with the language row and the Graphics screen; settings in "
              "slots {} {} {} {}",
              source, patched->size(), g_pref_index[0], g_pref_index[1], g_pref_index[2], g_pref_index[3]);
}

void ShowRows(uint8_t* prefs, const Cvars& cvars) {
  for (size_t row = 0; row < kMenuRows.size(); ++row) {
    g_shown[row] = ToPref(int(row), cvars);
    StoreBe32(prefs + 4 * g_pref_index[row], uint32_t(g_shown[row]));
  }
  g_shown_docked = cvars.docked;
#if REX_PLATFORM_SWITCH
  StoreBe32(prefs + 4 * kPrefVibration, cvars.rumble_strength > 0 ? 1u : 0u);
#endif
  StoreBe32(prefs + 4 * g_sentinel_index, kSentinelValue);
  g_shown_valid = true;
}

void RestoreControlDefaults(uint8_t* base) {
  std::lock_guard lock(g_sync_mutex);
  rex::cvar::ResetToDefault("input_gyro");
  rex::cvar::ResetToDefault("input_gyro_sensitivity");
  rex::cvar::ResetToDefault("input_rumble_strength");
  rex::cvar::ResetToDefault("input_xbox_layout");
  rex::cvar::ResetToDefault("gtav_switch_accept_cancel");
  ShowRows(base + kPreferences, ReadCvars());
  settings::Save();
  REXLOG_INFO("[menu] gyro, rumble and button layout restored to the defaults");
}

}  // namespace

bool PauseMenuOpen(const uint8_t* base) { return base[kPauseFlags[0]] || base[kPauseFlags[1]]; }

void SyncPreferences(uint8_t* base) {
  if (!g_installed.load(std::memory_order_acquire)) return;
  std::lock_guard lock(g_sync_mutex);
  uint8_t* prefs = base + kPreferences;
  Cvars cvars = ReadCvars();
  if (g_shown_valid && PauseMenuOpen(base) && cvars.docked == g_shown_docked) {
    if (Be32(prefs + 4 * g_sentinel_index) != kSentinelValue) {
      REXLOG_INFO("[menu] the game reloaded profile preferences: the port settings are kept");
    } else {
      RowValues now;
      for (size_t row = 0; row < now.size(); ++row) now[row] = int(Be32(prefs + 4 * g_pref_index[row]));
      const int changed = ChangedRow(g_shown, now);
      if (changed < 0 && now == g_shown) return;
      if (changed < 0) {
        REXLOG_INFO("[menu] the game rewrote several port rows at once: the port settings are kept");
      } else {
        FromPref(changed, now[size_t(changed)], cvars);
        WriteCvars(cvars);
        settings::Save();
        REXLOG_INFO("[menu] {} = {}", kMenuRows[size_t(changed)].label, now[size_t(changed)]);
      }
    }
  }
  ShowRows(prefs, cvars);
  hud::ApplyRadarScale(base);
}

void Configure(const std::filesystem::path& game_root, const std::filesystem::path& update_root,
               const std::filesystem::path& user_root) {
  g_game_root = game_root;
  g_update_root = update_root;
  g_user_root = user_root;
}

void ApplySavedLanguage() {
  if (!REXCVAR_GET(gtav_game_menu) || REXCVAR_GET(language) != "System") return;
  constexpr uint32_t kTitleSettings = 0x63E83FFF;
  using rex::system::xam::UserProfile;
  const auto* settings = static_cast<UserProfile::BinarySetting*>(
      REX_KERNEL_STATE()->user_profile()->GetSetting(kTitleSettings));
  const std::optional<uint32_t> language = ProfileLanguage(settings->value);
  if (!language) {
    REXLOG_INFO("[menu] no language in the saved profile: the game starts in the console's language");
    return;
  }
  rex::system::OverrideLanguage(*language);
  REXLOG_INFO("[menu] the game starts in the language of the saved profile ({})", *language);
}

}  // namespace gtav::menu

REX_EXTERN(__imp__sub_827D1778);
REX_HOOK_RAW(sub_827D1778) {
  if (ctx.r4.u32 == gtav::menu::kAcceptCancelPath && gtav::menu::SwapAcceptCancel()) {
    static std::atomic<bool> installed{false};
    static std::mutex install_mutex;

    if (!installed.load(std::memory_order_acquire)) {
      std::lock_guard lock(install_mutex);
      if (!installed.load(std::memory_order_relaxed) &&
          gtav::menu::InstallAcceptCancel(gtav::menu::g_game_root, gtav::menu::g_update_root))
        installed.store(true, std::memory_order_release);
    }
  }
  __imp__sub_827D1778(ctx, base);
}

REX_EXTERN(__imp__sub_822C29A0);
REX_HOOK_RAW(sub_822C29A0) {
  static std::once_flag once;
  std::call_once(once, [] {
    gtav::StopOnCutArchive(gtav::menu::g_game_root, gtav::menu::g_user_root, gtav::menu::ArchiveKey());
    if (REXCVAR_GET(gtav_game_menu)) gtav::menu::Install(gtav::menu::g_game_root, gtav::menu::g_update_root);
  });
  __imp__sub_822C29A0(ctx, base);
}

REX_EXTERN(__imp__sub_822D0210);
REX_HOOK_RAW(sub_822D0210) {
  const uint32_t screen = ctx.r3.u32;
  if (gtav::menu::g_installed.load(std::memory_order_acquire) && gtav::menu::kGyroRows &&
      screen == gtav::menu::kRestoreControlsScreen)
    gtav::menu::RestoreControlDefaults(base);
  __imp__sub_822D0210(ctx, base);
}

namespace {
thread_local uint32_t t_row_preference = UINT32_MAX;
}  // namespace

REX_EXTERN(sub_822CFB18);
REX_EXTERN(__imp__sub_822ADC48);
REX_HOOK_RAW(sub_822ADC48) {
  const uint32_t preference = ctx.r3.u32;
  __imp__sub_822ADC48(ctx, base);
  const auto& rows = gtav::menu::g_pref_index;
  if (!gtav::menu::g_installed.load(std::memory_order_acquire) ||
      (preference != rows[gtav::menu::kFrameGenerationRow] && preference != rows[gtav::menu::kFrameRateRow]))
    return;
  gtav::menu::SyncPreferences(base);
  const PPCContext saved = ctx;
  ctx.r3.u64 = gtav::menu::kGraphicsScreen;
  ctx.r4.u64 = 1;
  sub_822CFB18(ctx, base);
  ctx = saved;
}

REX_EXTERN(__imp__sub_822B07F0);
REX_HOOK_RAW(sub_822B07F0) {
  t_row_preference = ctx.r6.u32;
  __imp__sub_822B07F0(ctx, base);
}

REX_EXTERN(__imp__sub_822A0AB8);
REX_HOOK_RAW(sub_822A0AB8) {
  using gtav::menu::Joaat;
  if (gtav::menu::g_installed.load(std::memory_order_acquire) &&
      t_row_preference == gtav::menu::g_pref_index[gtav::menu::kFrameRateRow]) {
    if (ctx.r3.u32 == Joaat("MO_OFF", true)) ctx.r3.u64 = Joaat("GTAVNX_FPS_0", true);
    else if (ctx.r3.u32 == Joaat("MO_ON", true)) ctx.r3.u64 = Joaat("GTAVNX_FPS_1", true);
  }
  __imp__sub_822A0AB8(ctx, base);
}

REX_EXTERN(__imp__sub_82EE1CA8);
REX_HOOK_RAW(sub_82EE1CA8) {
  const uint32_t hash = ctx.r4.u32;
  for (size_t i = 0; i < gtav::menu::kLabels.size(); ++i) {
    if (gtav::menu::kLabels[i].hash != hash) continue;
    ctx.r3.u64 = gtav::menu::GuestLabel(base, i);
    return;
  }
  __imp__sub_82EE1CA8(ctx, base);
}
