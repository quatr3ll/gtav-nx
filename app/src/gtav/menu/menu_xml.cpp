#include "menu_xml.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>

namespace gtav::menu {

namespace {

size_t FindOnce(std::string_view text, std::string_view what, size_t from = 0) {
  const size_t at = text.find(what, from);
  if (at == std::string_view::npos || text.find(what, at + 1) != std::string_view::npos) return std::string_view::npos;
  return at;
}

bool ReplaceBetween(std::string& text, size_t from, std::string_view open, std::string_view close,
                    const std::string& body) {
  const size_t start = text.find(open, from);
  if (start == std::string::npos) return false;
  const size_t inner = start + open.size();
  const size_t end = text.find(close, inner);
  if (end == std::string::npos) return false;
  text.replace(inner, end - inner, body);
  return true;
}

bool RemoveOnlineTabs(std::string& text) {
  constexpr std::string_view kHeader = "<MenuScreen>MENU_UNIQUE_ID_HEADER</MenuScreen>";
  constexpr std::string_view kTabs[] = {"<MenuUniqueId>MENU_UNIQUE_ID_MISSION_CREATOR</MenuUniqueId>",
                                        "<MenuUniqueId>MENU_UNIQUE_ID_FRIENDS</MenuUniqueId>",
                                        "<MenuUniqueId>MENU_UNIQUE_ID_GALLERY</MenuUniqueId>",
                                        "<MenuUniqueId>MENU_UNIQUE_ID_STORE</MenuUniqueId>"};
  constexpr std::string_view kItemEnd = "</Item>";
  const size_t header = FindOnce(text, kHeader);
  if (header == std::string::npos) return false;
  for (std::string_view tab : kTabs) {
    const size_t items_end = text.find("</MenuItems>", header);
    const size_t at = text.find(tab, header);
    if (items_end == std::string::npos || at == std::string::npos || at > items_end) return false;
    const size_t start = text.rfind("<Item>", at);
    const size_t end = text.find(kItemEnd, at) + kItemEnd.size();
    text.erase(start, end - start);
  }
  return true;
}

bool RemoveVoiceChatRow(std::string& text) {
  constexpr std::string_view kItemEnd = "</Item>";
  const size_t pref = FindOnce(text, "<MenuPref>PREF_VOICE_OUTPUT</MenuPref>");
  if (pref == std::string::npos) return false;
  const size_t start = text.rfind("<Item>", pref);
  const size_t end = text.find(kItemEnd, pref);
  if (start == std::string::npos || end == std::string::npos) return false;
  text.erase(start, end + kItemEnd.size() - start);
  return true;
}

std::string RowItem(const MenuRow& row) {
  return fmt::format(
      "<Item> <cTextId>{}</cTextId> <MenuAction>MENU_OPTION_ACTION_PREF_CHANGE</MenuAction> "
      "<MenuPref>{}</MenuPref> <MenuOption>{}</MenuOption> <MenuUniqueId>MENU_UNIQUE_ID_SETTINGS_LIST</MenuUniqueId> "
      "</Item>",
      row.label, row.pref, row.option);
}

std::string GraphicsItems() {
  std::string items = "\n";
  for (const MenuRow& row : kMenuRows)
    if (row.screen == Screen::kGraphics) items += "\t\t\t\t" + RowItem(row) + "\n";
  return items + "\t\t\t";
}

std::string ControlItems() {
  std::string items;
  for (size_t i = 0; i < kMenuRows.size(); ++i)
    if (kMenuRows[i].screen == Screen::kControls && i != kRumbleRow)
      items += RowItem(kMenuRows[i]) + "\n\t\t\t\t";
  return items;
}

std::string ListValues(std::string_view label, size_t count) {
  std::string items = "\n";
  for (size_t i = 0; i < count; ++i) items += fmt::format("\t\t\t\t<Item> <cTextId>{}_{}</cTextId> </Item>\n", label, i);
  return items + "\t\t\t";
}

bool ReplaceList(std::string& text, const MenuRow& row, size_t count) {
  constexpr std::string_view kValues = "<DisplayValues>";
  const size_t values = FindOnce(text, kValues);
  if (values == std::string::npos) return false;
  const size_t values_end = text.find("</DisplayValues>", values);
  const size_t list = text.find(fmt::format("<MenuOption>{}</MenuOption>", row.option), values);
  if (values_end == std::string::npos || list == std::string::npos || list > values_end) return false;
  return ReplaceBetween(text, list, "<MenuDisplayOptions>", "</MenuDisplayOptions>", ListValues(row.label, count));
}

bool FreeInvertLookList(std::string& text) {
  constexpr std::string_view kPref = "<MenuPref>PREF_INVERT_LOOK</MenuPref>";
  constexpr std::string_view kList = "<MenuOption>MENU_OPTION_DISPLAY_INVERT_LOOK</MenuOption>";
  constexpr std::string_view kSameList = "<MenuOption>MENU_OPTION_DISPLAY_ON_OFF</MenuOption>";
  const size_t pref = FindOnce(text, kPref);
  if (pref == std::string::npos) return false;
  const size_t item_end = text.find("</Item>", pref);
  const size_t list = text.find(kList, pref);
  if (item_end == std::string::npos || list == std::string::npos || list > item_end) return false;
  text.replace(list, kList.size(), kSameList);
  return true;
}

constexpr int kSliderTop = 10;
constexpr double kFullDistance = 0.999;
constexpr double kShortDistance = 0.75;

double GyroSensitivity(int value) { return std::pow(2.0, 0.4 * (value - 5)); }

template <typename F>
int NearestStep(int count, double target, F step) {
  int best = 0;
  for (int i = 1; i < count; ++i)
    if (std::abs(step(i) - target) < std::abs(step(best) - target)) best = i;
  return best;
}

}  // namespace

std::optional<std::string> PatchPauseMenu(std::string_view xml, bool gyro_rows, bool swap_accept_cancel) {
  constexpr std::string_view kLanguagePref = "<MenuPref>PREF_CURRENT_LANGUAGE</MenuPref>";
  constexpr std::string_view kFinal = " <Contexts>*NONE*,Final</Contexts>";
  constexpr std::string_view kFacebookPane = "<cTextId>PM_PANE_FB</cTextId>";
  constexpr std::string_view kFacebookScreenId = "MENU_UNIQUE_ID_SETTINGS_FACEBOOK";
  constexpr std::string_view kGraphicsScreenId = "MENU_UNIQUE_ID_SETTINGS_SIXAXIS";
  constexpr std::string_view kGraphicsScreen = "<MenuScreen>MENU_UNIQUE_ID_SETTINGS_SIXAXIS</MenuScreen>";
  constexpr std::string_view kControlsScreen = "<MenuScreen>MENU_UNIQUE_ID_SETTINGS_CONTROLS</MenuScreen>";
  constexpr std::string_view kControlsRestore = "<MenuUniqueIdHash>RESTORE_DEFAULTS_CONTROLS</MenuUniqueIdHash>";

  std::string text(xml);
  const size_t language = FindOnce(text, kLanguagePref);
  if (language == std::string::npos) return {};
  const size_t line_end = text.find('\n', language);
  const size_t final_at = text.find(kFinal, language);
  if (final_at == std::string::npos || final_at > line_end) return {};
  text.erase(final_at, kFinal.size());

  const size_t pane = FindOnce(text, kFacebookPane);
  if (pane == std::string::npos) return {};
  const size_t pane_end = text.find("</Item>", pane);
  const size_t link = text.find(kFacebookScreenId, pane);
  if (pane_end == std::string::npos || link == std::string::npos || link > pane_end) return {};
  text.replace(link, kFacebookScreenId.size(), kGraphicsScreenId);
  text.replace(pane, kFacebookPane.size(), "<cTextId>GTAVNX_PANE_GFX</cTextId>");

  if (!ReplaceList(text, kMenuRows[0], kResolutions.size()) || !ReplaceList(text, kMenuRows[1], kDensities.size()) ||
      !ReplaceList(text, kMenuRows[4], kUpscaleFilters.size()) || !ReplaceList(text, kMenuRows[5], kAaModes.size()) ||
      !RemoveVoiceChatRow(text) || !ReplaceList(text, kMenuRows[8], kFrameGenerationModes) ||
      !ReplaceList(text, kMenuRows[10], kRadarScales.size()))
    return {};

  const size_t screen = FindOnce(text, kGraphicsScreen);
  if (screen == std::string::npos || !ReplaceBetween(text, screen, "<MenuItems>", "</MenuItems>", GraphicsItems()))
    return {};

  constexpr std::string_view kDisplayScreen = "<MenuScreen>MENU_UNIQUE_ID_SETTINGS_DISPLAY</MenuScreen>";
  const size_t display = FindOnce(text, kDisplayScreen);
  if (display == std::string::npos) return {};
  const auto insert_after_pref = [&](std::string_view pref_tag, const MenuRow& row) {
    const size_t items_end = text.find("</MenuItems>", display);
    const size_t pref = text.find(pref_tag, display);
    if (items_end == std::string::npos || pref == std::string::npos || pref > items_end) return false;
    const size_t item_end = text.find("</Item>", pref);
    if (item_end == std::string::npos || item_end > items_end) return false;
    text.insert(item_end + std::string_view("</Item>").size(), "\n\t\t\t\t" + RowItem(row));
    return true;
  };
  if (!insert_after_pref("<MenuPref>PREF_RADAR_MODE</MenuPref>", kMenuRows[10]) ||
      !insert_after_pref("<MenuPref>PREF_SUBTITLES</MenuPref>", kMenuRows[11]))
    return {};

  if (gyro_rows) {
    if (!FreeInvertLookList(text) || !ReplaceList(text, kMenuRows[kButtonsRow], kButtonLayoutModes)) return {};
    const size_t controls = FindOnce(text, kControlsScreen);
    if (controls == std::string::npos) return {};
    const size_t items_end = text.find("</MenuItems>", controls);
    const size_t restore = text.find(kControlsRestore, controls);
    if (items_end == std::string::npos || restore == std::string::npos || restore > items_end) return {};
    constexpr std::string_view kVibPref = "<MenuPref>PREF_VIBRATION</MenuPref>";
    constexpr std::string_view kItemEnd = "</Item>";
    const size_t restore_start = text.rfind("<Item>", restore);
    if (restore_start == std::string::npos || restore_start < controls) return {};

    const size_t vib_end_limit = items_end;
    const size_t vib = text.find(kVibPref, controls);
    if (vib == std::string::npos || vib >= vib_end_limit) return {};

    const size_t item_start = text.rfind("<Item>", vib);
    const size_t item_end = text.find(kItemEnd, vib);
    if (item_start == std::string::npos || item_start < controls || item_end == std::string::npos ||
        item_end >= vib_end_limit || text.find(kItemEnd, item_start) != item_end || text.find("<Item>", vib) < item_end)
      return {};

    if (restore_start > item_end) {
      text.insert(restore_start, ControlItems());
      text.replace(item_start, item_end + kItemEnd.size() - item_start, RowItem(kMenuRows[kRumbleRow]));
    } else if (restore_start < item_start) {
      text.replace(item_start, item_end + kItemEnd.size() - item_start, RowItem(kMenuRows[kRumbleRow]));
      text.insert(restore_start, ControlItems());
    } else {
      return {};
    }
  }
  if (!RemoveOnlineTabs(text)) return {};
  if (swap_accept_cancel) {
    constexpr std::string_view kPrefix = "<ButtonInput>BUTTON_";
    constexpr std::string_view kBtnA = "<ButtonInput>BUTTON_A</ButtonInput>";
    constexpr std::string_view kBtnB = "<ButtonInput>BUTTON_B</ButtonInput>";
    static_assert(kBtnA.size() == kBtnB.size());

    size_t count_a = 0;
    size_t count_b = 0;
    size_t pos = 0;
    while ((pos = text.find(kPrefix, pos)) != std::string::npos) {
      const auto tag = std::string_view(text).substr(pos, kBtnA.size());
      if (tag == kBtnA) {
        text[pos + kPrefix.size()] = 'B';
        ++count_a;
      } else if (tag == kBtnB) {
        text[pos + kPrefix.size()] = 'A';
        ++count_b;
      } else {
        pos += kPrefix.size();
        continue;
      }
      pos += kBtnA.size();
    }
    if (!count_a || !count_b) return {};
  }
  return text;
}

int ToPref(int row, const Cvars& c) {
  switch (row) {
    case 0: {
      const auto& heights = c.docked ? kDockedResolutions : kResolutions;
      return NearestStep(int(heights.size()), c.docked ? c.resolution_docked : c.resolution,
                         [&](int i) { return double(heights[size_t(i)]); });
    }
    case 1: return NearestStep(int(kDensities.size()), c.density, [](int i) { return double(kDensities[size_t(i)]); });
    case 2: return c.gyro_mode > 0;
    case 3: return NearestStep(kSliderTop + 1, c.gyro_sensitivity, GyroSensitivity);
    case 4: return int(std::find(kUpscaleFilters.begin(), kUpscaleFilters.end(), c.upscale_filter) - kUpscaleFilters.begin()) % int(kUpscaleFilters.size());
    case 5: return std::clamp(c.aa_mode, 0, int(kAaModes.size()) - 1);
    case 6: return c.draw_distance >= kFullDistance;
    case 7: return c.full_details != 0;
    case 8: return std::clamp(c.frame_generation, 0, kFrameGenerationModes - 1);
    case kRumbleRow: return std::clamp((c.rumble_strength + 5) / 10, 0, kSliderTop);
    case 10: return NearestStep(int(kRadarScales.size()), c.radar_scale, [](int i) { return kRadarScales[size_t(i)]; });
    case 11:
      return NearestStep(int(kSubtitleScales.size()), c.subtitle_scale, [](int i) { return kSubtitleScales[size_t(i)]; });
    case kButtonsRow: return !c.xbox_buttons ? 0 : (c.switch_accept_cancel ? 1 : 2);
    case kFrameRateRow: return c.sixty_fps && c.frame_generation == 0;
  }
  return 0;
}

void FromPref(int row, int value, Cvars& c) {
  switch (row) {
    case 0: {
      const size_t step = size_t(std::clamp(value, 0, int(kResolutions.size()) - 1));
      (c.docked ? c.resolution_docked : c.resolution) = (c.docked ? kDockedResolutions : kResolutions)[step];
      break;
    }
    case 1: c.density = kDensities[size_t(std::clamp(value, 0, int(kDensities.size()) - 1))]; break;
    case 2: c.gyro_mode = value ? std::max(c.gyro_mode, 1) : 0; break;
    case 3: c.gyro_sensitivity = GyroSensitivity(std::clamp(value, 0, kSliderTop)); break;
    case 4: c.upscale_filter = kUpscaleFilters[size_t(std::clamp(value, 0, int(kUpscaleFilters.size()) - 1))]; break;
    case 5: c.aa_mode = std::clamp(value, 0, int(kAaModes.size()) - 1); break;
    case 6: c.draw_distance = value ? 1.0 : kShortDistance; break;
    case 7: c.full_details = value != 0; break;
    case 8: c.frame_generation = std::clamp(value, 0, kFrameGenerationModes - 1); break;
    case kRumbleRow: c.rumble_strength = std::clamp(value, 0, kSliderTop) * 10; break;
    case 10: c.radar_scale = kRadarScales[size_t(std::clamp(value, 0, int(kRadarScales.size()) - 1))]; break;
    case 11: c.subtitle_scale = kSubtitleScales[size_t(std::clamp(value, 0, int(kSubtitleScales.size()) - 1))]; break;
    case kButtonsRow:
      c.xbox_buttons = value != 0;
      c.switch_accept_cancel = value != 2;
      break;
    case kFrameRateRow: c.sixty_fps = value != 0; break;
  }
}

int ChangedRow(const RowValues& shown, const RowValues& now) {
  int changed = -1;
  for (size_t row = 0; row < shown.size(); ++row) {
    if (shown[row] == now[row]) continue;
    if (changed >= 0) return -1;
    changed = int(row);
  }
  return changed;
}

std::optional<uint32_t> ProfileLanguage(std::span<const uint8_t> profile) {
  constexpr uint32_t kLanguageSetting = 206;
  constexpr std::array<uint32_t, 12> kXLanguages = {1, 4, 3, 6, 5, 9, 11, 12, 7, 8, 0, 5};
  const auto word = [&](size_t at) {
    return uint32_t(profile[at]) << 24 | uint32_t(profile[at + 1]) << 16 | uint32_t(profile[at + 2]) << 8 |
           uint32_t(profile[at + 3]);
  };
  for (size_t at = 0; at + 8 <= profile.size(); at += 8) {
    if (word(at) != kLanguageSetting) continue;
    const uint32_t language = word(at + 4);
    if (language >= kXLanguages.size() || !kXLanguages[language]) return std::nullopt;
    return kXLanguages[language];
  }
  return std::nullopt;
}

}  // namespace gtav::menu
