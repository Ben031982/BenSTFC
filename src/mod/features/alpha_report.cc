// [ngo] alpha report (-Dalpha only): what helps to find the errors the alpha's testers meet. The log says more: the
// game screens opened, the mod's buttons clicked, and features that hold up a frame. The error report packs what the
// tester wrote (alpha_report_window.cc), the logs, the settings without [sync], the last opened battle report and the
// versions into a ZIP file beside the game; alpha_report.h says what stays out. Nothing is sent.

#include "features/alpha_report.h"

#include "features/alpha_intro.h"
#include "features/features.h"
#include "file.h"
#include "mod.h"

#include "game/app.h"
#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/input.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if _WIN32
#include <Windows.h>
#include <shellapi.h>
#endif

namespace
{
constexpr std::string_view kAlphaReportFolder = "community_patch_fehlerberichte";
// The end of each log; packed, six of them stay well below what Discord takes.
constexpr size_t kAlphaLogLimit = 6 * 1024 * 1024;
constexpr auto   kAlphaSlow     = std::chrono::milliseconds(50);
constexpr auto   kAlphaSlowGap  = std::chrono::seconds(10);

std::optional<SectionID> alpha_section;
// The mouse button at the end of the last frame, and what was clicked in this one.
bool  alpha_mouse   = false;
auto& alpha_clicked = *new std::string;
// The report opened last, as the game exports it.
int64_t alpha_battle      = 0;
auto&   alpha_battle_text = *new std::string;
auto&   alpha_slow        = *new std::map<std::string_view, std::chrono::steady_clock::time_point>;

std::string AlphaRead(const std::filesystem::path& path)
{
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::string AlphaHome()
{
#if _WIN32
  wchar_t    home[MAX_PATH]{};
  const auto length = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
  if (length == 0 || length >= MAX_PATH)
    return {};
  const auto text = std::filesystem::path(home).u8string();
  return {text.begin(), text.end()};
#else
  const char* home = std::getenv("HOME");
  return home ? home : "";
#endif
}

std::string AlphaSystem()
{
#if _WIN32
  // Windows tells old programs an old version; its registry does not.
  wchar_t build[64]{};
  DWORD   size = sizeof(build);
  RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber",
               RRF_RT_REG_SZ, nullptr, build, &size);
  std::string number;
  for (const wchar_t* c = build; *c; ++c)
    number += static_cast<char>(*c);
  RECT window{};
  GetClientRect(GetActiveWindow(), &window);
  return std::format("Windows, Build {}\nSpielfenster: {} x {}\nSkalierung: {:.0f} %\n", number,
                     window.right - window.left, window.bottom - window.top, WindowDpiScale() * 100);
#else
  return "macOS\n";
#endif
}

void AlphaReportFrame()
{
  if (const auto section = Hub::CurrentSection(); alpha_section != section) {
    alpha_section = section;
    spdlog::info("[Alpha] screen {}", static_cast<int32_t>(section));
  }
  alpha_mouse = unity::Input::GetMouseButton(0);
  alpha_clicked.clear();
}

void ResetAlphaReport()
{ alpha_section.reset(); }
} // namespace

const Feature kAlphaReport{"AlphaReport", nullptr, nullptr, AlphaReportFrame, ResetAlphaReport};

void AlphaMouseHit(unity::RectTransform* rect)
{
  // Only the frame the button goes down in, which is when the mod's panels act; the rest is the mouse passing by.
  if (alpha_mouse || !unity::Input::GetMouseButton(0))
    return;
  auto* object = rect->gameObject();
  auto* text   = object ? object->GetComponentInChildren<unity::TextMeshProUGUI>() : nullptr;
  auto  label  = text ? alpha_report::Label(text->text()) : std::string("(ohne Text)");
  if (label == alpha_clicked)
    return;
  spdlog::info("[Alpha] click: {}", label);
  alpha_clicked = std::move(label);
}

void AlphaFrameTook(const char* name, std::chrono::steady_clock::duration took)
{
  if (took < kAlphaSlow)
    return;
  const auto now  = std::chrono::steady_clock::now();
  auto&      last = alpha_slow[name];
  if (last != std::chrono::steady_clock::time_point{} && now - last < kAlphaSlowGap)
    return;
  last = now;
  spdlog::warn("[Alpha] {} held up a frame for {} ms", name,
               std::chrono::duration_cast<std::chrono::milliseconds>(took).count());
}

void AlphaKeepBattle(int64_t id, const std::string& text)
{
  alpha_battle      = id;
  alpha_battle_text = text;
}

std::string AlphaCreateReport(const std::string& description)
{
  try {
    spdlog::info("[Alpha] making an error report");
    spdlog::default_logger()->flush();
    const auto now  = std::time(nullptr);
    std::tm    time = {};
#if _WIN32
    localtime_s(&time, &now);
#else
    localtime_r(&now, &time);
#endif
    const auto stamp = std::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}", time.tm_year + 1900, time.tm_mon + 1,
                                   time.tm_mday, time.tm_hour, time.tm_min, time.tm_sec);

    const auto settings = AlphaRead(File::Path(File::Config()));
    const auto clean    = alpha_report::CleanSettings(settings);
    const auto secrets  = alpha_report::Secrets(settings);
    const auto home     = AlphaHome();

    std::vector<alpha_report::Entry> entries;
    auto text = alpha_report::Description(description);
    text      = text.empty() ? std::string("(ohne Beschreibung)\n") : alpha_report::Redact(text + "\n", secrets, home);
    entries.push_back({"beschreibung.txt", std::move(text)});
    auto info = std::format("NGO Community Mod, {}\nErstellt: {}\nMod: {}\n{}Ansicht: {}\nEinstellungen: {}\n"
                            "Kampfbericht: {}\n",
                            alpha_intro::kName, stamp, ModVersion(), AlphaSystem(),
                            static_cast<int32_t>(Hub::CurrentSection()),
                            clean ? "dabei, ohne [sync]" : "nicht lesbar, deshalb weggelassen",
                            alpha_battle_text.empty() ? std::string("keiner geöffnet") : std::to_string(alpha_battle));
    entries.push_back({"info.txt", std::move(info)});
    if (clean)
      entries.push_back({"einstellungen.toml", *clean});
    if (!alpha_battle_text.empty())
      entries.push_back({"kampfbericht.txt", alpha_battle_text});
    for (int32_t index = 0; index <= 5; ++index) {
      const auto name = index == 0 ? File::Log() : std::format("{}.{}", File::Log(), index);
      const auto log  = AlphaRead(File::Path(name));
      if (log.empty())
        continue;
      entries.push_back({index == 0 ? std::string("protokoll.log") : std::format("protokoll_{}.log", index),
                         alpha_report::CleanLog(alpha_report::Tail(log, kAlphaLogLimit), secrets, home)});
    }

    const auto folder = std::filesystem::absolute(File::Path(kAlphaReportFolder));
    std::filesystem::create_directories(folder);
    const auto name = "NGO_Fehlerbericht_" + stamp + ".zip";
    const auto path = folder / name;
    const auto data = alpha_report::Zip(entries, time);
    {
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file.write(data.data(), static_cast<std::streamsize>(data.size()));
      file.close();
      if (!file) {
        spdlog::warn("[Alpha] could not write the error report");
        return {};
      }
    }
    spdlog::info("[Alpha] error report {}: {} files, {} bytes", name, entries.size(), data.size());
    return name;
  } catch (const std::exception& error) {
    spdlog::warn("[Alpha] no error report: {}", error.what());
    return {};
  }
}

void AlphaShowReport(const std::string& name)
{
#if _WIN32
  const auto path   = std::filesystem::absolute(File::Path(kAlphaReportFolder)) / name;
  const auto select = L"/select,\"" + path.wstring() + L"\"";
  ShellExecuteW(nullptr, L"open", L"explorer.exe", select.c_str(), nullptr, SW_SHOWNORMAL);
#else
  (void)name;
#endif
}
