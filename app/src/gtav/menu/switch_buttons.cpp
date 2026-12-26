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
#if REX_PLATFORM_SWITCH
#include <rex/input/switch/switch_input_driver.h>
#endif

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
  std::optional<std::vector<uint8_t>> restyled = SwitchButtonsMovie(*original, ButtonsByPosition());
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

bool ButtonsByPosition() {
#if REX_PLATFORM_SWITCH
  return rex::input::nx::FaceButtonsByPosition();
#else
  return false;
#endif
}

bool SwapMenuAcceptCancel() {
  static const bool swap = ButtonsByPosition() && REXCVAR_GET(gtav_switch_accept_cancel);
  return swap;
}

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

bool SwapButtonIcons() {
  return SwapMenuAcceptCancel() && REXCVAR_GET(gtav_switch_buttons);
}

template <typename Fn>
void PatchWarningButton(uint8_t* base, uint32_t button, uint32_t movie, Fn&& call) {
  using gtav::guest::Get;
  using gtav::guest::Mark;
  using gtav::guest::Put;

  constexpr uint32_t kPopupWarningMovie = 0x838D8840u;
  if (movie != kPopupWarningMovie) {
    call();
    return;
  }
  uint8_t* b = WritableGuestRange(button, 12);
  if (!b) {
    call();
    return;
  }
  const uint32_t icon = Get(b + 8);
  if (icon != 30 && icon != 31) {
    call();
    return;
  }
  Put(b + 8, icon == 30 ? 31u : 30u);
  Mark(base, button + 8, 4);
  call();
  if (uint8_t* restore = WritableGuestRange(button, 12)) {
    Put(restore + 8, icon);
    Mark(base, button + 8, 4);
  }
}

namespace {

struct ScriptButtonSite {
  uint32_t hash;
  uint32_t code_len;
  uint32_t pc;
  std::array<uint8_t, 6> sig;
};

constexpr std::array<ScriptButtonSite, 68> kScriptButtonSites = {{
    {0x6A172273u, 0x506E4u, 0x22CD8u, {0x25, 0x1E, 0x43, 0x68, 0xB4, 0x63}},
    {0x6A172273u, 0x506E4u, 0x22CE3u, {0x25, 0x1F, 0x43, 0x68, 0xBE, 0x63}},
    {0x6A172273u, 0x506E4u, 0x251B2u, {0x25, 0x1E, 0x43, 0x6C, 0x2C, 0x63}},
    {0x6A172273u, 0x506E4u, 0x251BDu, {0x25, 0x1F, 0x43, 0x6C, 0x33, 0x63}},
    {0x6A172273u, 0x506E4u, 0x25276u, {0x25, 0x1E, 0x43, 0x68, 0xB4, 0x63}},
    {0x6A172273u, 0x506E4u, 0x25281u, {0x25, 0x1F, 0x43, 0x68, 0xBE, 0x63}},
    {0x6A172273u, 0x506E4u, 0x25B08u, {0x25, 0x1E, 0x43, 0x68, 0xB4, 0x63}},
    {0x6A172273u, 0x506E4u, 0x25B13u, {0x25, 0x1F, 0x43, 0x68, 0xBE, 0x63}},
    {0x6A172273u, 0x506E4u, 0x50577u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x1C}},
    {0x6A172273u, 0x506E4u, 0x505A0u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x1C}},
    {0x6A172273u, 0x506E4u, 0x50606u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x1C}},
    {0x6A172273u, 0x506E4u, 0x50630u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x1C}},
    {0xEAAFB2F8u, 0x192D8u, 0x03F84u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x6D}},
    {0xEAAFB2F8u, 0x192D8u, 0x03FABu, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x6D}},
    {0x901204F0u, 0x18850u, 0x0759Bu, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0xC6}},
    {0x901204F0u, 0x18850u, 0x075C2u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0xC6}},
    {0x60B6718Bu, 0x171FDu, 0x04010u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x6F}},
    {0x60B6718Bu, 0x171FDu, 0x04037u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x6F}},
    {0x4D2E3772u, 0x17469u, 0x058ADu, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x84}},
    {0x4D2E3772u, 0x17469u, 0x058D4u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x84}},
    {0x948D46E6u, 0x193D7u, 0x0A9BCu, {0x25, 0x1F, 0x2C, 0x04, 0x01, 0x20}},
    {0x948D46E6u, 0x193D7u, 0x0A9E3u, {0x25, 0x1E, 0x2C, 0x04, 0x01, 0x20}},
    {0x1AB4168Du, 0x0456Bu, 0x02F0Du, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x44}},
    {0x1AB4168Du, 0x0456Bu, 0x02F72u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x44}},
    {0x94173995u, 0x1F698u, 0x0D1C3u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x97}},
    {0x94173995u, 0x1F698u, 0x0D1EAu, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x97}},
    {0x8E8E6AF8u, 0x1F7F8u, 0x02963u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x6A}},
    {0x8E8E6AF8u, 0x1F7F8u, 0x0298Au, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x6A}},
    {0xCB480FE5u, 0xBF658u, 0x102D2u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x9C}},
    {0xCB480FE5u, 0xBF658u, 0x1032Bu, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x9C}},
    {0xA57E7489u, 0xFB3A7u, 0x82D6Bu, {0x25, 0x1F, 0x2C, 0x04, 0x02, 0xCC}},
    {0xA57E7489u, 0xFB3A7u, 0x82DC4u, {0x25, 0x1E, 0x2C, 0x04, 0x02, 0xCC}},
    {0x0DA70157u, 0xBEC74u, 0x11FD8u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0xEC}},
    {0x0DA70157u, 0xBEC74u, 0x12031u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0xEC}},
    {0xC875557Du, 0x1856E2u, 0x12B1FEu, {0x25, 0x1F, 0x2C, 0x04, 0x01, 0x99}},
    {0xC875557Du, 0x1856E2u, 0x12B259u, {0x25, 0x1E, 0x2C, 0x04, 0x01, 0x99}},
    {0xDEF57FA3u, 0x3C838u, 0x2CBB2u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0xA8}},
    {0xDEF57FA3u, 0x3C838u, 0x2CBD9u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0xA8}},
    {0xAA3A7536u, 0x26DE2u, 0x0D490u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0xE7}},
    {0xAA3A7536u, 0x26DE2u, 0x0D4B7u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0xE7}},
    {0xF827D5ABu, 0x0E144u, 0x02FE0u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x59}},
    {0xF827D5ABu, 0x0E144u, 0x03007u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x59}},
    {0x56CF423Fu, 0x44841u, 0x36111u, {0x25, 0x1F, 0x2C, 0x04, 0x01, 0x02}},
    {0x56CF423Fu, 0x44841u, 0x36138u, {0x25, 0x1E, 0x2C, 0x04, 0x01, 0x02}},
    {0x3936DCD0u, 0x3AF7Au, 0x08532u, {0x25, 0x1F, 0x2C, 0x04, 0x01, 0x21}},
    {0x3936DCD0u, 0x3AF7Au, 0x08559u, {0x25, 0x1E, 0x2C, 0x04, 0x01, 0x21}},
    {0xE6CFB803u, 0x3AF7Au, 0x08532u, {0x25, 0x1F, 0x2C, 0x04, 0x01, 0x21}},
    {0xE6CFB803u, 0x3AF7Au, 0x08559u, {0x25, 0x1E, 0x2C, 0x04, 0x01, 0x21}},
    {0xFEB6E7D1u, 0x3AF7Au, 0x08532u, {0x25, 0x1F, 0x2C, 0x04, 0x01, 0x21}},
    {0xFEB6E7D1u, 0x3AF7Au, 0x08559u, {0x25, 0x1E, 0x2C, 0x04, 0x01, 0x21}},
    {0xEC7D435Eu, 0x3AF7Au, 0x08532u, {0x25, 0x1F, 0x2C, 0x04, 0x01, 0x21}},
    {0xEC7D435Eu, 0x3AF7Au, 0x08559u, {0x25, 0x1E, 0x2C, 0x04, 0x01, 0x21}},
    {0xF4FAD425u, 0x3AF7Au, 0x08532u, {0x25, 0x1F, 0x2C, 0x04, 0x01, 0x21}},
    {0xF4FAD425u, 0x3AF7Au, 0x08559u, {0x25, 0x1E, 0x2C, 0x04, 0x01, 0x21}},
    {0x44A14F4Bu, 0x39226u, 0x36309u, {0x25, 0x1E, 0x39, 0x03, 0x61, 0x00}},
    {0x44A14F4Bu, 0x39226u, 0x36317u, {0x25, 0x1E, 0x39, 0x03, 0x61, 0x00}},
    {0x44A14F4Bu, 0x39226u, 0x36325u, {0x25, 0x1F, 0x39, 0x03, 0x61, 0x00}},
    {0x44A14F4Bu, 0x39226u, 0x36333u, {0x25, 0x1F, 0x39, 0x03, 0x61, 0x00}},
    {0x852D5B92u, 0x00637u, 0x000D1u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0x09}},
    {0x852D5B92u, 0x00637u, 0x000F1u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0x09}},
    {0xE3940B1Cu, 0x798F5u, 0x5257Du, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0xD3}},
    {0xE3940B1Cu, 0x798F5u, 0x525A4u, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0xD3}},
    {0x739BF8F4u, 0x1AA88u, 0x06605u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0xB6}},
    {0x739BF8F4u, 0x1AA88u, 0x0662Cu, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0xB6}},
    {0x80429D8Au, 0x19EE1u, 0x06BA6u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0xB6}},
    {0x80429D8Au, 0x19EE1u, 0x06BCDu, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0xB6}},
    {0x0F987364u, 0x50059u, 0x33BE7u, {0x25, 0x1F, 0x2C, 0x04, 0x00, 0xEF}},
    {0x0F987364u, 0x50059u, 0x33C0Eu, {0x25, 0x1E, 0x2C, 0x04, 0x00, 0xEF}},
}};

uint32_t ScriptByteAddr(uint32_t pages_addr, uint32_t pc) {
  using gtav::guest::Get;
  const uint32_t page_entry_addr = pages_addr + ((pc >> 14) << 2);
  const uint8_t* page_entry = WritableGuestRange(page_entry_addr, 4);
  if (!page_entry) return 0;
  const uint32_t page_addr = Get(page_entry);
  if (!page_addr) return 0;
  return page_addr + (pc & 0x3FFFu);
}

}  // namespace

void PatchScriptButtons(uint8_t* base, uint32_t program) {
  using gtav::guest::Get;
  using gtav::guest::Mark;

  const uint8_t* p = WritableGuestRange(program, 0x40);
  if (!p) return;
  const uint32_t pages_addr = Get(p + 8);
  const uint32_t code_len = Get(p + 16);
  const uint32_t hash = Get(p + 56);
  if (!pages_addr || !code_len) return;

  bool matched = false;
  for (const auto& site : kScriptButtonSites) {
    if (site.hash != hash || site.code_len != code_len) continue;
    matched = true;
    if (site.pc + site.sig.size() > code_len) return;
    for (size_t i = 0; i < site.sig.size(); ++i) {
      const uint32_t addr = ScriptByteAddr(pages_addr, site.pc + uint32_t(i));
      const uint8_t* b = WritableGuestRange(addr, 1);
      if (!b || *b != site.sig[i]) return;
    }
  }
  if (!matched) return;

  size_t patched = 0;
  for (const auto& site : kScriptButtonSites) {
    if (site.hash != hash || site.code_len != code_len) continue;
    const uint32_t addr = ScriptByteAddr(pages_addr, site.pc + 1);
    uint8_t* b = WritableGuestRange(addr, 1);
    if (!b) continue;
    *b ^= 0x01u;
    Mark(base, addr, 1);
    ++patched;
  }
  REXLOG_INFO("[buttons] script 0x{:08X} ({} raw button icon sites) patched for Switch", hash, patched);
}

}  // namespace gtav::menu

REX_EXTERN(__imp__sub_822AA510);
REX_HOOK_RAW(sub_822AA510) {
  if (gtav::menu::SwapButtonIcons()) {
    const uint32_t button = ctx.r3.u32;
    const uint32_t movie = ctx.r5.u32;
    gtav::menu::PatchWarningButton(base, button, movie, [&]() { __imp__sub_822AA510(ctx, base); });
    return;
  }
  __imp__sub_822AA510(ctx, base);
}

REX_EXTERN(__imp__sub_83525190);
REX_HOOK_RAW(sub_83525190) {
  const uint32_t program = ctx.r3.u32;
  __imp__sub_83525190(ctx, base);
  if (ctx.r3.u32 && gtav::menu::SwapButtonIcons()) {
    gtav::menu::PatchScriptButtons(base, program);
  }
}
