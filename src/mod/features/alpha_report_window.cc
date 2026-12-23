// [ngo] alpha report window (-Dalpha only): "Fehlerbericht erstellen" in the NGO settings opens it. The tester writes
// what happened, then alpha_report.cc packs it into the ZIP file with the logs; the window then names the file and says
// where to post it. What was typed stays until a report is made, also when the view changes or the window is closed.

#include "features/alpha_report.h"
#include "features/alpha_window.h"
#include "features/features.h"
#include "features/overlay_host.h"

#include "game/ui.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/input.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using namespace alpha_window;

using AlphaReportClock = std::chrono::steady_clock;

enum class AlphaReportAction : uint8_t {
  kClose,
  kCreate,
  kFolder,
};

struct AlphaReportControl {
  il2cpp::GcHandle  rect;
  AlphaReportAction action;
};

// What the window says above its buttons.
enum class AlphaReportNote : uint8_t {
  kNone,
  // Nothing written yet; the next click makes the report all the same.
  kEmpty,
  kFailed,
};

constexpr float   kReportWidth = 1000;
constexpr float   kReportEdge  = 36;
constexpr float   kReportInner = kReportWidth - 2 * kReportEdge;
constexpr int32_t kReportLimit = 3000;

constexpr std::string_view kReportCreate = "ZIP erstellen";

// After the window changed, so a double click does not press what came up under the mouse.
constexpr auto kReportPause = std::chrono::milliseconds(500);

bool                         alpha_report_open  = false;
bool                         alpha_report_mouse = false;
bool                         alpha_report_focus = false;
AlphaReportNote              alpha_report_note  = AlphaReportNote::kNone;
AlphaReportClock::time_point alpha_report_since{};
// Never destroyed: freeing a GC handle in a static destructor can run after the runtime has shut down.
auto& alpha_report_draft = *new std::string;
// The report just made; empty while the tester writes.
auto& alpha_report_file     = *new std::string;
auto& alpha_report_panel    = *new il2cpp::GcHandle;
auto& alpha_report_field    = *new il2cpp::GcHandle;
// The hint that nothing is written yet and the label of the button under it.
auto& alpha_report_hint     = *new il2cpp::GcHandle;
auto& alpha_report_create   = *new il2cpp::GcHandle;
auto& alpha_report_controls = *new std::vector<AlphaReportControl>;

unity::TMP_Text* AlphaReportButton(AlphaPainter& b, float x, float y, float w, float h, std::string_view text,
                                   unity::Color color, AlphaReportAction action)
{
  auto* rect = b.Box(x, y, w, h, color, true);
  if (!rect)
    return nullptr;
  alpha_report_controls.push_back({il2cpp::GcHandle::Strong(rect), action});
  return b.Text(0, 0, w, h, text, kAlphaText, kAlphaWhite, AlphaAlign::Center, false, rect);
}

void AlphaReportRemove()
{
  Remove(alpha_report_panel);
  alpha_report_field  = il2cpp::GcHandle();
  alpha_report_hint   = il2cpp::GcHandle();
  alpha_report_create = il2cpp::GcHandle();
  alpha_report_controls.clear();
}

// The page to write on; returns where its buttons go.
float AlphaReportWrite(AlphaPainter& b)
{
  b.Text(kReportEdge, 22, kReportInner - 60, 42, "<b>Fehlerbericht</b>", 30, kAlphaWhite);
  b.Text(kReportEdge, 64, kReportInner, 28, "Beschreib kurz, was los war. Dein Text kommt mit in die ZIP-Datei.", 18,
         kAlphaGrey);
  b.Text(kReportEdge, 108, kReportInner, 30, "Was ist passiert, und was hättest du erwartet?", 21, kAlphaAmber);
  b.Box(kReportEdge - 1, 145, kReportInner + 2, 242, kAlphaDotOn);
  auto* field        = b.Input(kReportEdge, 146, kReportInner, 240, alpha_report_draft, kReportLimit);
  alpha_report_field = field ? il2cpp::GcHandle::Strong(field) : il2cpp::GcHandle();
  b.Text(kReportEdge, 398, kReportInner, 52,
         "Mit dabei: Protokolle, Schalter, Mod-Version, zuletzt geöffneter Kampfbericht mit Spielernamen.\n"
         "Nie dabei: Token und Chat.",
         17, kAlphaGrey, AlphaAlign::TopLeft, true);
  if (alpha_report_note != AlphaReportNote::kNone) {
    const bool empty = alpha_report_note == AlphaReportNote::kEmpty;
    auto*      hint  = b.Text(
        kReportEdge, 452, kReportInner, 30,
        empty ? "Du hast noch nichts geschrieben. Ein, zwei Sätze helfen uns sehr."
              : "Der Fehlerbericht ließ sich nicht speichern. Dein Text ist noch da, versuch es noch einmal.",
        19, empty ? kAlphaAmber : kAlphaRed);
    alpha_report_hint = hint ? il2cpp::GcHandle::Strong(hint) : il2cpp::GcHandle();
  }
  return 494;
}

float AlphaReportSaved(AlphaPainter& b)
{
  b.Text(kReportEdge, 22, kReportInner - 60, 42, "<b>Fehlerbericht gespeichert</b>", 30, kAlphaGreen);
  b.Text(kReportEdge, 64, kReportInner, 28, alpha_report_file, 18, kAlphaGrey);
  b.Text(kReportEdge, 112, kReportInner, 32,
         "Bitte die ZIP-Datei auf Discord in Gametalk, <color=#FFC75A>#ngo-mod</color>, posten.", 21, kAlphaWhite);
  return 170;
}

// Builds the window. False while the HUD's font is not up yet.
bool AlphaReportBuild(const overlay_host::Host& host)
{
  auto* font = overlay_host::Font(host);
  auto* area = host.parent->As<unity::RectTransform>();
  if (!font || !area)
    return false;
  constexpr float kButton = 46;
  const bool      saved   = !alpha_report_file.empty();
  const float     height  = (saved ? 170 : 494) + kButton + 28;
  const auto      space   = area->rect();
  const float     scale   = std::min({1.2f, space.width * 0.94f / kReportWidth, space.height * 0.92f / height});
  if (scale <= 0)
    return false;
  AlphaReportRemove();
  il2cpp::GcHandle root;
  auto*            panel = unity::CreateUiObject("CommunityMod_AlphaReport", host.parent, root);
  auto*            image = panel ? panel->gameObject()->AddComponent<unity::Image>() : nullptr;
  if (!image)
    return false;
  image->SetColor(kAlphaBorder);
  // Takes the clicks, so the view under the window does not.
  image->SetRaycastTarget(true);
  alpha_report_panel = il2cpp::GcHandle::Strong(panel);

  AlphaPainter b{panel, font, scale};
  b.Box(2, 2, kReportWidth - 4, height - 4, kAlphaBack);
  const float y     = saved ? AlphaReportSaved(b) : AlphaReportWrite(b);
  const float right = kReportWidth - kReportEdge;
  AlphaReportButton(b, right - 36, 22, 36, 36, "X", kAlphaPress, AlphaReportAction::kClose);
  if (saved) {
    AlphaReportButton(b, kReportEdge, y, 190, kButton, "Ordner öffnen", kAlphaPress, AlphaReportAction::kFolder);
    AlphaReportButton(b, right - 172, y, 172, kButton, "Fertig", kAlphaDone, AlphaReportAction::kClose);
  } else {
    const bool empty = alpha_report_note == AlphaReportNote::kEmpty;
    AlphaReportButton(b, kReportEdge, y, 172, kButton, "Abbrechen", kAlphaPress, AlphaReportAction::kClose);
    auto* create = AlphaReportButton(b, right - 240, y, 240, kButton,
                                     empty ? "Ohne Text erstellen" : kReportCreate, kAlphaDone,
                                     AlphaReportAction::kCreate);
    alpha_report_create = create ? il2cpp::GcHandle::Strong(create) : il2cpp::GcHandle();
  }
  panel->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {kReportWidth * scale, height * scale}, {0, 0});
  panel->gameObject()->SetActive(true);
  panel->SetAsLastSibling();
  alpha_report_focus = !saved;
  alpha_report_since = AlphaReportClock::now();
  return true;
}

// Keeps what is typed, and puts the cursor into a new field once the button that opened it is up again.
void AlphaReportTyping()
{
  auto* field = alpha_report_field.Get<unity::TMP_InputField>();
  if (!unity::Alive(field))
    return;
  if (alpha_report_focus && !unity::Input::GetMouseButton(0)) {
    alpha_report_focus = false;
    field->ActivateInputField();
  }
  alpha_report_draft = field->text();
  // Something is written now. Only the texts change: building the window anew would take the cursor away.
  if (alpha_report_note == AlphaReportNote::kEmpty && !alpha_report::Description(alpha_report_draft).empty()) {
    alpha_report_note = AlphaReportNote::kNone;
    if (auto* hint = alpha_report_hint.Get<unity::TMP_Text>(); unity::Alive(hint))
      hint->SetText("");
    if (auto* create = alpha_report_create.Get<unity::TMP_Text>(); unity::Alive(create))
      create->SetText(kReportCreate);
  }
}

void AlphaReportRun(AlphaReportAction action, const overlay_host::Host& host)
{
  switch (action) {
  case AlphaReportAction::kClose:
    alpha_report_open = false;
    AlphaReportRemove();
    return;
  case AlphaReportAction::kFolder:
    AlphaShowReport(alpha_report_file);
    return;
  case AlphaReportAction::kCreate:
    break;
  }
  if (alpha_report::Description(alpha_report_draft).empty() && alpha_report_note != AlphaReportNote::kEmpty) {
    alpha_report_note = AlphaReportNote::kEmpty;
  } else if (alpha_report_file = AlphaCreateReport(alpha_report_draft); alpha_report_file.empty()) {
    alpha_report_note = AlphaReportNote::kFailed;
  } else {
    alpha_report_note = AlphaReportNote::kNone;
    alpha_report_draft.clear();
  }
  AlphaReportBuild(host);
}

void AlphaReportClicks(const overlay_host::Host& host)
{
  const bool down    = unity::Input::GetMouseButton(0);
  const bool click   = down && !alpha_report_mouse;
  alpha_report_mouse = down;
  if (!click || AlphaReportClock::now() - alpha_report_since < kReportPause)
    return;
  for (const auto& control : alpha_report_controls) {
    auto* rect = control.rect.Get<unity::RectTransform>();
    if (!unity::Alive(rect) || !MouseOver(rect))
      continue;
    // Building the window anew drops the controls, so nothing of this one is used after it.
    const auto action = control.action;
    AlphaReportRun(action, host);
    return;
  }
}

void AlphaReportWindowFrame()
{
  if (!alpha_report_open)
    return;
  // The NGO settings lie over the window and take the clicks.
  auto*      panel   = alpha_report_panel.Get<unity::RectTransform>();
  auto*      object  = unity::Alive(panel) ? panel->gameObject() : nullptr;
  const bool covered = SettingsPanelOpen();
  if (object && object->activeSelf() == covered)
    object->SetActive(!covered);
  const auto host = covered ? overlay_host::Host{} : overlay_host::Find();
  if (!host.parent) {
    alpha_report_mouse = unity::Input::GetMouseButton(0);
    return;
  }
  // The view changed and took the window with it.
  if (!object || panel->parent() != host.parent) {
    AlphaReportBuild(host);
    return;
  }
  AlphaReportTyping();
  AlphaReportClicks(host);
}

// The game reloads: an open window comes back with its text once the view is up again.
void ResetAlphaReportWindow()
{ AlphaReportRemove(); }
} // namespace

const Feature kAlphaReportWindow{"AlphaReportWindow", nullptr, nullptr, AlphaReportWindowFrame,
                                 ResetAlphaReportWindow};

void AlphaOpenReport()
{
  AlphaReportRemove();
  alpha_report_open  = true;
  alpha_report_mouse = true;
  alpha_report_note  = AlphaReportNote::kNone;
  alpha_report_file.clear();
  spdlog::info("[Alpha] error report window opened");
}

bool AlphaReportOpen()
{ return alpha_report_open; }
