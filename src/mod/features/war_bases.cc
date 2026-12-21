// The NGO War Edition's base list for Discord: the war mode tab's button "Basenliste für Discord kopieren" draws the
// systems with stations of the enemy alliances (war_systems.h, kept 7 days) as an image and puts it on the clipboard,
// to paste into Discord with Ctrl+V. A row per system, the most stations first, at most 25: the system, its number
// of enemy stations and the alliances ("12 MAD · 3 KLG"); a row older than 24 hours is faded and says how old.
// Drawn with GDI like the battle summary's image; nothing is saved and nothing is sent to the server. Windows only.

#include "config.h"
#include "features/features.h"
#include "features/war_mode.h"
#include "features/war_systems.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#if _WIN32
#include <cstring>

#include <Windows.h>

namespace {

std::wstring WarBasesWide(std::string_view text)
{
  if (text.empty())
    return {};
  const int    size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring wide(static_cast<size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
  return wide;
}

int WarBasesTextWidth(HDC dc, const std::wstring& text)
{
  SIZE extent{};
  GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &extent);
  return extent.cx;
}

void WarBasesText(HDC dc, int x, int y, std::string_view text, COLORREF color, bool right = false)
{
  const auto wide = WarBasesWide(text);
  SetTextColor(dc, color);
  TextOutW(dc, right ? x - WarBasesTextWidth(dc, wide) : x, y, wide.c_str(), static_cast<int>(wide.size()));
}

// The target reticle of the galaxy banners, drawn with lines: a ring, four ticks and two crossed swords.
void WarBasesReticle(HDC dc, int cx, int cy, int radius, COLORREF color)
{
  HPEN  pen       = CreatePen(PS_SOLID, 3, color);
  auto* old_pen   = SelectObject(dc, pen);
  auto* old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
  Ellipse(dc, cx - radius, cy - radius, cx + radius, cy + radius);
  const int tick = radius / 3;
  for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
    MoveToEx(dc, cx + dx * (radius - tick), cy + dy * (radius - tick), nullptr);
    LineTo(dc, cx + dx * (radius + tick), cy + dy * (radius + tick));
  }
  const int blade = radius * 6 / 10;
  MoveToEx(dc, cx - blade, cy - blade, nullptr);
  LineTo(dc, cx + blade, cy + blade);
  MoveToEx(dc, cx + blade, cy - blade, nullptr);
  LineTo(dc, cx - blade, cy + blade);
  const int guard = radius / 4;
  for (const int side : {-1, 1}) {
    const int gx = cx + side * blade * 4 / 10;
    const int gy = cy + blade * 4 / 10;
    MoveToEx(dc, gx - guard, gy - side * guard, nullptr);
    LineTo(dc, gx + guard, gy + side * guard);
  }
  SelectObject(dc, old_brush);
  SelectObject(dc, old_pen);
  DeleteObject(pen);
}

// "21.12. 08:20"
std::string WarBasesStamp(int64_t now)
{
  const auto time = static_cast<std::time_t>(now);
  std::tm    local{};
  localtime_s(&local, &time);
  return std::format("{:02}.{:02}. {:02}:{:02}", local.tm_mday, local.tm_mon + 1, local.tm_hour, local.tm_min);
}

bool WarBasesCopy(const war_systems::BaseList& list, int64_t now)
{
  constexpr int kWidth   = 900;
  constexpr int kPadding = 28;
  constexpr int kHead    = 96;
  constexpr int kColumns = 34;
  constexpr int kRow     = 36;
  constexpr int kFooter  = 44;
  const bool    more     = list.systems > list.rows.size();
  const int     rows     = static_cast<int>(list.rows.size()) + (more ? 1 : 0);
  const int     height   = 2 * kPadding + kHead + kColumns + rows * kRow + kFooter;

  BITMAPINFO info{};
  info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth       = kWidth;
  info.bmiHeader.biHeight      = height;
  info.bmiHeader.biPlanes      = 1;
  info.bmiHeader.biBitCount    = 24;
  info.bmiHeader.biCompression = BI_RGB;
  void*   bits                 = nullptr;
  HDC     dc                   = CreateCompatibleDC(nullptr);
  HBITMAP bitmap               = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
  if (!bitmap || !bits) {
    if (bitmap)
      DeleteObject(bitmap);
    if (dc)
      DeleteDC(dc);
    return false;
  }
  const auto font_of = [](int size, int weight) {
    return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
  };
  HFONT title_font  = font_of(30, FW_BOLD);
  HFONT text_font   = font_of(21, FW_NORMAL);
  HFONT bold_font   = font_of(21, FW_BOLD);
  HFONT small_font  = font_of(15, FW_NORMAL);
  auto* old_bitmap  = SelectObject(dc, bitmap);
  auto* old_font    = SelectObject(dc, text_font);

  constexpr COLORREF kRed   = RGB(0xFF, 0x3B, 0x30);
  constexpr COLORREF kWhite = RGB(0xFF, 0xFF, 0xFF);
  constexpr COLORREF kGrey  = RGB(0xB8, 0xC1, 0xCC);
  constexpr COLORREF kDim   = RGB(0x7D, 0x85, 0x90);
  constexpr COLORREF kLabel = RGB(0x8A, 0x94, 0xA0);
  constexpr COLORREF kRule  = RGB(0x26, 0x28, 0x30);

  RECT   all{0, 0, kWidth, height};
  HBRUSH back = CreateSolidBrush(RGB(0x15, 0x16, 0x1B));
  FillRect(dc, &all, back);
  DeleteObject(back);
  HBRUSH edge = CreateSolidBrush(kRed);
  for (const RECT side : {RECT{0, 0, kWidth, 3}, RECT{0, height - 3, kWidth, height}, RECT{0, 0, 3, height},
                          RECT{kWidth - 3, 0, kWidth, height}})
    FillRect(dc, &side, edge);
  DeleteObject(edge);
  HBRUSH rule = CreateSolidBrush(kRule);
  const auto line = [&](int y) {
    RECT stripe{kPadding, y, kWidth - kPadding, y + 1};
    FillRect(dc, &stripe, rule);
  };
  SetBkMode(dc, TRANSPARENT);

  int y = kPadding;
  WarBasesReticle(dc, kPadding + 32, y + 34, 26, kRed);
  SelectObject(dc, title_font);
  WarBasesText(dc, kPadding + 82, y + 2, "NGO WAR EDITION · GEGNER-BASEN", kRed);
  SelectObject(dc, small_font);
  WarBasesText(dc, kPadding + 84, y + 44,
               std::format("Stand {} · {} {} · {} Stationen", WarBasesStamp(now), list.systems,
                           list.systems == 1 ? "System" : "Systeme", list.stations),
               kGrey);
  y += kHead - 12;
  line(y);
  y += 12;

  const int count_right = kPadding + 470;
  const int tags_right  = kWidth - kPadding;
  SelectObject(dc, small_font);
  WarBasesText(dc, kPadding, y + 6, "SYSTEM", kLabel);
  WarBasesText(dc, count_right, y + 6, "STATIONEN", kLabel, true);
  WarBasesText(dc, tags_right, y + 6, "ALLIANZEN", kLabel, true);
  y += kColumns;

  for (const auto& row : list.rows) {
    line(y);
    const bool old = !row.age.empty();
    SelectObject(dc, text_font);
    WarBasesText(dc, kPadding, y + 6, row.system, old ? kDim : kWhite);
    if (old) {
      const int after = kPadding + WarBasesTextWidth(dc, WarBasesWide(row.system)) + 10;
      SelectObject(dc, small_font);
      WarBasesText(dc, after, y + 11, "(" + row.age + ")", kDim);
    }
    SelectObject(dc, bold_font);
    WarBasesText(dc, count_right, y + 6, std::to_string(row.total), old ? kDim : kRed, true);
    SelectObject(dc, text_font);
    WarBasesText(dc, tags_right, y + 6, row.tags, old ? kDim : kWhite, true);
    y += kRow;
  }
  if (more) {
    line(y);
    SelectObject(dc, small_font);
    const auto rest = list.systems - list.rows.size();
    WarBasesText(dc, kPadding, y + 10, std::format("+ {} weitere {}", rest, rest == 1 ? "System" : "Systeme"), kDim);
    y += kRow;
  }
  line(y);
  DeleteObject(rule);
  SelectObject(dc, small_font);
  WarBasesText(dc, kWidth - kPadding, height - kPadding - 18,
               "Stationen der Gegner-Allianzen, gesehen in den letzten 7 Tagen · NGO Community Mod",
               RGB(0x6B, 0x74, 0x80), true);
  GdiFlush();

  // CF_DIB: the header, then the rows bottom-up, each padded to four bytes, as the DIB section holds them.
  const size_t stride = (static_cast<size_t>(kWidth) * 3 + 3) & ~static_cast<size_t>(3);
  const size_t bytes  = stride * static_cast<size_t>(height);
  bool         copied = false;
  if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + bytes)) {
    if (auto* target = static_cast<unsigned char*>(GlobalLock(memory))) {
      auto header        = info.bmiHeader;
      header.biSizeImage = static_cast<DWORD>(bytes);
      std::memcpy(target, &header, sizeof header);
      std::memcpy(target + sizeof header, bits, bytes);
      GlobalUnlock(memory);
      HWND owner = GetActiveWindow();
      if (!owner)
        owner = GetForegroundWindow();
      if (OpenClipboard(owner)) {
        EmptyClipboard();
        copied = SetClipboardData(CF_DIB, memory) != nullptr;
        CloseClipboard();
      }
    }
    if (!copied)
      GlobalFree(memory);
  }

  SelectObject(dc, old_font);
  SelectObject(dc, old_bitmap);
  DeleteObject(title_font);
  DeleteObject(text_font);
  DeleteObject(bold_font);
  DeleteObject(small_font);
  DeleteObject(bitmap);
  DeleteDC(dc);
  return copied;
}

} // namespace
#endif

std::string WarCopyBaseList()
{
  const auto now     = static_cast<int64_t>(std::time(nullptr));
  const auto enemies = war_mode::ParseList(Config::Get().ui.war_alliances, true);
  const auto enemy   = [&](const std::string& tag) {
    return std::ranges::any_of(enemies, [&](const std::string& name) { return war_mode::SameEntry(name, tag); });
  };
  const auto list = war_systems::Bases(WarSystems(), enemy, now);
  if (list.rows.empty())
    return "Noch keine Stationen der Gegner-Allianzen gesehen";
#if _WIN32
  const bool copied = WarBasesCopy(list, now);
  spdlog::info("[WarBases] {} ({} systems, {} stations)",
               copied ? "copied the base list to the clipboard as an image" : "could not copy the base list",
               list.systems, list.stations);
  return copied ? "Basenliste kopiert: in Discord mit Strg+V einfügen" : "Kopieren hat nicht geklappt";
#else
  return "Kopieren als Bild gibt es nur unter Windows";
#endif
}
