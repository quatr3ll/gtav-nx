#include "switch_buttons.h"

#include "../gtav_guest.h"
#include "gfx_movie.h"
#include "read_patches.h"
#include "rpf.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>
#include <rex/filesystem/read_filter.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ppc.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#if REX_PLATFORM_SWITCH
constexpr bool kSwitchButtonsDefault = true;
#else
constexpr bool kSwitchButtonsDefault = false;
#endif

REXCVAR_DEFINE_BOOL(gtav_switch_buttons, kSwitchButtonsDefault, "GTAV",
                    "Switch button glyphs in the game's prompts and texts (read when the game starts)");
REXCVAR_DECLARE(bool, input_xbox_layout);
REXCVAR_DECLARE(bool, gtav_switch_accept_cancel);

namespace gtav::menu {

namespace {

constexpr uint32_t kRpfKey = 0x83D2FEF8;
constexpr std::string_view kArchive = "xbox360a.rpf";
constexpr std::string_view kFontArchive = "data/cdimages/scaleform_platform_360.rpf";
constexpr std::string_view kFontMovie = "data/cdimages/scaleform_platform_360.rpf/font_lib_efigs_360.gfx";

enum class State { kPending, kReady, kOff };

std::mutex g_mutex;
State g_state = State::kPending;
std::vector<ReadPatch> g_patches;

bool IsArchive(const rex::filesystem::Entry& entry) {
  const std::string& name = entry.name();
  return std::equal(name.begin(), name.end(), kArchive.begin(), kArchive.end(),
                    [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
}

std::optional<std::vector<ReadPatch>> BuildPatches(rex::filesystem::Entry& entry, std::span<const uint8_t, 32> key) {
  rex::filesystem::File* file = nullptr;
  if (XFAILED(entry.Open(rex::filesystem::FileAccess::kGenericRead, &file))) {
    REXLOG_WARN("[buttons] cannot open {}: the game's buttons are left as they are", entry.path());
    return {};
  }
  const RpfReader read = [file](uint64_t offset, std::span<uint8_t> out) {
    size_t done = 0;
    return XSUCCEEDED(file->ReadSync(out, size_t(offset), &done)) && done == out.size();
  };
  std::optional<std::vector<ReadPatch>> patches;
  const std::optional<RpfEntry> archive = FindRpfEntry(read, 0, kFontArchive, key);
  const std::optional<RpfEntry> movie = FindRpfEntry(read, 0, kFontMovie, key);
  const std::optional<std::vector<uint8_t>> original = movie ? ReadRpfEntry(read, *movie, key) : std::nullopt;
  file->Destroy();
  if (!archive || !original) {
    REXLOG_WARN("[buttons] font_lib_efigs_360.gfx not read from {}: the game's buttons are left as they are",
                entry.path());
    return {};
  }
  std::optional<std::vector<uint8_t>> restyled = SwitchButtonsMovie(*original, REXCVAR_GET(input_xbox_layout));
  if (!restyled) {
    REXLOG_WARN("[buttons] font_lib_efigs_360.gfx is not the expected one: the game's buttons are left as they are");
    return {};
  }
  const size_t size = restyled->size();
  patches = RelocateRpfEntry(*archive, *movie, std::move(*restyled), entry.size(), key);
  if (patches->empty()) {
    REXLOG_WARN("[buttons] no room after {}: the game's buttons are left as they are", entry.path());
    return {};
  }
  REXLOG_INFO("[buttons] font_lib_efigs_360.gfx restyled for Switch ({} bytes, placed after {})", size, entry.name());
  return patches;
}

bool Ready(rex::filesystem::Entry& entry) {
  if (g_state == State::kPending) {
    std::array<uint8_t, 32> key;
    std::memcpy(key.data(), REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(kRpfKey), key.size());
    if (std::all_of(key.begin(), key.end(), [](uint8_t b) { return b == 0; })) {
      REXLOG_WARN("[buttons] the archive key is not ready at the first read of {}: the game's buttons are left as they are",
                  entry.name());
      g_state = State::kOff;
    } else if (std::optional<std::vector<ReadPatch>> patches = BuildPatches(entry, key)) {
      g_patches = std::move(*patches);
      g_state = State::kReady;
    } else {
      g_state = State::kOff;
    }
  }
  return g_state == State::kReady;
}

void Filter(rex::filesystem::Entry& entry, uint64_t offset, std::span<uint8_t> data) {
  if (!IsArchive(entry)) return;
  std::lock_guard lock(g_mutex);
  if (Ready(entry)) ApplyPatches(g_patches, offset, data);
}

size_t Extend(rex::filesystem::Entry& entry, uint64_t offset, std::span<uint8_t> buffer, size_t bytes_read) {
  if (!IsArchive(entry)) return 0;
  std::lock_guard lock(g_mutex);
  return Ready(entry) ? ExtendRead(g_patches, offset, buffer, bytes_read) : 0;
}

uint64_t ExtraSize(rex::filesystem::Entry& entry) {
  if (!IsArchive(entry)) return 0;
  std::lock_guard lock(g_mutex);
  return Ready(entry) ? PatchedSize(g_patches, entry.size()) - entry.size() : 0;
}

}  // namespace

void InstallSwitchButtons() {
  if (!REXCVAR_GET(gtav_switch_buttons)) return;
  rex::filesystem::SetReadFilter(Filter);
  rex::filesystem::SetReadExtension(Extend);
  rex::filesystem::SetSizeExtension(ExtraSize);
}

namespace {

uint8_t* WritableGuestRange(uint32_t address, uint32_t size) {
  if (!address || !size || address > UINT32_MAX - (size - 1)) return nullptr;
  auto* memory = REX_KERNEL_MEMORY();
  auto* heap = memory->LookupHeap(address);
  const uint32_t last = address + size - 1;
  if (!heap || memory->LookupHeap(last) != heap) return nullptr;
  if (heap->QueryRangeAccess(address, last) != rex::memory::PageAccess::kReadWrite) return nullptr;
  return memory->TranslateVirtual<uint8_t*>(address);
}

}  // namespace

void PatchInstructionalAction(uint8_t* base, uint32_t action, uint32_t loader) {
  using gtav::guest::Get;

  // In TU27 Scaleform, instructional_buttons.gfx (50273 bytes), pause_menu_instructional_buttons.gfx (47453),
  // and store_instructional_buttons.gfx (51641) share the same 0x2DDE-byte DoInitAction AVM1 block.
  // Checking the movie size from the loader header (loader + 0x278) ensures only instructional_buttons.gfx
  // is patched, enabling Rockstar's built-in 30 <-> 31 swap while keeping OVERRIDE_BUTTON_SWAP intact.
  constexpr uint32_t kActionVtable = 0x820D6C94;
  constexpr uint32_t kDataVtable = 0x820D74E0;
  constexpr uint32_t kMovieSize = 50273;
  constexpr uint32_t kActionSize = 0x2DDE;
  constexpr uint32_t kPatternAt = 0x1E3D;
  constexpr uint32_t kPatchAt = 0x1E42;
  constexpr std::array<uint8_t, 17> kPattern = {
      0x4E, 0x12, 0x9D, 0x02, 0x00, 0x41, 0x00, 0x96, 0x07, 0x00, 0x04, 0x02, 0x07, 0x1E, 0x00, 0x00, 0x00,
  };

  const auto* a = WritableGuestRange(action, 8);
  if (!a || Get(a) != kActionVtable) return;

  const auto* l = WritableGuestRange(loader, 0x29C);
  if (!l || Get(l + 0x278) != kMovieSize) return;

  // GFX version 8, uncompressed GFX signature.
  if (Get(l + 0x27C) != 8 || (Get(l + 0x298) & 0x11) != 0x10) return;

  const auto* d = WritableGuestRange(Get(a + 4), 16);
  if (!d || Get(d) != kDataVtable || Get(d + 12) != kActionSize) return;

  const uint32_t address = Get(d + 8);
  auto* bytes = WritableGuestRange(address, kActionSize);
  if (!bytes || bytes[kPatchAt] == 0x00) return;

  const auto* end = bytes + kActionSize;
  const auto* first = std::search(static_cast<const uint8_t*>(bytes), end, kPattern.begin(), kPattern.end());
  if (first != bytes + kPatternAt) return;
  if (std::search(first + 1, end, kPattern.begin(), kPattern.end()) != end) return;

  bytes[kPatchAt] = 0x00;
  gtav::guest::Mark(base, address + kPatchAt, 1);
  REXLOG_INFO("[buttons] instructional_buttons.gfx AVM1 accept/cancel patched");
}

}  // namespace gtav::menu

REX_EXTERN(__imp__sub_83668510);
REX_HOOK_RAW(sub_83668510) {
  const uint32_t action = ctx.r3.u32;
  const uint32_t loader = ctx.r4.u32;
  __imp__sub_83668510(ctx, base);
  if (REXCVAR_GET(gtav_switch_buttons) && REXCVAR_GET(input_xbox_layout) && REXCVAR_GET(gtav_switch_accept_cancel))
    gtav::menu::PatchInstructionalAction(base, action, loader);
}
