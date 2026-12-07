// The Windows entry point: the game loads this as version.dll from its folder.

#include <Windows.h>

#include <memory>
#include <string>
#include <string_view>

#include "mod.h"

// Before the mod's log exists, failures go to the debugger output (DebugView shows it without a debugger): the
// game has no console, so its stderr goes nowhere.
void ReportStartupFailure(const char* message)
{ OutputDebugStringA((std::string("stfc-community-mod: ") + message + "\n").c_str()); }

namespace
{
DWORD WINAPI WrongFolderHintThread(LPVOID data)
{
  const std::unique_ptr<std::wstring> text(static_cast<std::wstring*>(data));
  MessageBoxW(nullptr, text->c_str(), L"STFC Community Mod (NGO)", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
  return 0;
}

// The official launcher loads version.dll from its own folder too, where the mod does nothing: tell the player where
// it belongs, with the game folder below `folder` when there is one. Shown from its own thread, as DllMain must not
// wait for a window.
void ShowWrongFolderHint(std::wstring_view folder)
{
  auto text = std::make_unique<std::wstring>(
      L"Die version.dll liegt im Ordner des Launchers \u2013 dort wirkt die Mod nicht.\n"
      L"Bitte verschiebe sie in den Unterordner \u201edefault\\game\u201c des Spiels, dorthin, wo die prime.exe "
      L"liegt.");
  const auto game = std::wstring(folder) + L"\\default\\game";
  if (GetFileAttributesW((game + L"\\prime.exe").c_str()) != INVALID_FILE_ATTRIBUTES)
    *text += L"\n\nBei dir ist das:\n" + game;
  if (auto* thread = CreateThread(nullptr, 0, WrongFolderHintThread, text.get(), 0, nullptr)) {
    text.release();
    CloseHandle(thread);
  }
}

bool IsExe(std::wstring_view name, std::wstring_view expected)
{
  return CompareStringOrdinal(name.data(), static_cast<int>(name.size()), expected.data(),
                              static_cast<int>(expected.size()), TRUE)
         == CSTR_EQUAL;
}
} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
  if (reason != DLL_PROCESS_ATTACH)
    return TRUE;
  DisableThreadLibraryCalls(instance);

  // Other processes that load version.dll from the game folder only get the forwards in version.cc; the launcher
  // (not its web helper, which starts many times) also tells the player to move the DLL.
  wchar_t    path[MAX_PATH];
  const auto length = GetModuleFileNameW(nullptr, path, MAX_PATH);
  const auto exe    = std::wstring_view(path, length);
  const auto slash  = exe.find_last_of(L"\\/");
  const auto name   = exe.substr(slash + 1);
  if (name.starts_with(L"prime"))
    StartMod();
  else if (IsExe(name, L"launcher.exe") && slash != std::wstring_view::npos)
    ShowWrongFolderHint(exe.substr(0, slash));
  return TRUE;
}
