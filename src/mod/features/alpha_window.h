#pragma once

// What the alpha's two windows share, the tour (alpha_intro.cc) and the error report's (alpha_report_window.cc): their
// colors and building blocks. Built with -Dalpha only.

#include <il2cpp/il2cpp.h>
#include <unity/ui.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace alpha_window
{
inline constexpr float kAlphaText = 20;

inline constexpr unity::Color kAlphaBack{0.04f, 0.07f, 0.12f, 0.985f};
inline constexpr unity::Color kAlphaBorder{0.15f, 0.26f, 0.42f, 1};
inline constexpr unity::Color kAlphaWhite{0.89f, 0.93f, 0.96f, 1};
inline constexpr unity::Color kAlphaGrey{0.56f, 0.64f, 0.72f, 1};
inline constexpr unity::Color kAlphaAmber{1, 0.78f, 0.34f, 1};
inline constexpr unity::Color kAlphaGreen{0.37f, 0.88f, 0.48f, 1};
inline constexpr unity::Color kAlphaLine{0.15f, 0.22f, 0.31f, 1};
inline constexpr unity::Color kAlphaPress{0.12f, 0.25f, 0.42f, 1};
inline constexpr unity::Color kAlphaDone{0.11f, 0.35f, 0.21f, 1};
inline constexpr unity::Color kAlphaDot{0.15f, 0.22f, 0.31f, 1};
inline constexpr unity::Color kAlphaDotOn{0.30f, 0.64f, 1, 1};
inline constexpr unity::Color kAlphaRed{1, 0.42f, 0.42f, 1};
inline constexpr unity::Color kAlphaField{0.07f, 0.11f, 0.17f, 1};
inline constexpr unity::Color kAlphaBeta{0.34f, 0.26f, 0.07f, 1};

using AlphaAlign = unity::TMP_Text::Alignment;

// Places what a window is made of from the top left of `parent`, at the window's scale.
struct AlphaPainter {
  unity::Transform* parent;
  il2cpp::Object*   font;
  float             scale;

  unity::RectTransform* Rect(const char* name, float x, float y, float w, float h, unity::Transform* in = nullptr)
  {
    il2cpp::GcHandle handle;
    auto*            rect = unity::CreateUiObject(name, in ? in : parent, handle);
    if (rect) {
      rect->Place({0, 1}, {0, 1}, {0, 1}, {w * scale, h * scale}, {x * scale, -y * scale});
      rect->gameObject()->SetActive(true);
    }
    return rect;
  }

  unity::RectTransform* Box(float x, float y, float w, float h, unity::Color color, bool raycast = false)
  {
    auto* rect = Rect("NgoAlphaBox", x, y, w, h);
    if (auto* image = rect ? rect->gameObject()->AddComponent<unity::Image>() : nullptr) {
      image->SetColor(color);
      image->SetRaycastTarget(raycast);
    }
    return rect;
  }

  unity::TMP_Text* Text(float x, float y, float w, float h, std::string_view text, float size,
                        unity::Color color, AlphaAlign align = AlphaAlign::Left, bool wrap = false,
                        unity::Transform* in = nullptr)
  {
    auto* rect  = Rect("NgoAlphaText", x, y, w, h, in);
    auto* label = rect ? rect->gameObject()->AddComponent<unity::TextMeshProUGUI>() : nullptr;
    if (!label)
      return nullptr;
    label->SetFont(font);
    label->SetFontSize(size * scale);
    label->SetColor(color);
    label->SetAlignment(align);
    label->SetRaycastTarget(false);
    label->SetEnableWordWrapping(wrap);
    label->SetRichText(true);
    label->SetText(text);
    return label;
  }

  void Picture(float x, float y, float w, float h, unity::Sprite* sprite)
  {
    if (!sprite)
      return;
    auto* rect  = Rect("NgoAlphaPicture", x, y, w, h);
    auto* image = rect ? rect->gameObject()->AddComponent<unity::Image>() : nullptr;
    if (!image)
      return;
    image->SetSprite(sprite);
    image->SetPreserveAspect(true);
    image->SetRaycastTarget(false);
  }

  // A text field of several lines the game's UI types into; Enter starts a new line.
  unity::TMP_InputField* Input(float x, float y, float w, float h, std::string_view text, int32_t limit)
  {
    // TMP_InputField.LineType.
    enum class LineType : int32_t {
      kMultiLineNewline = 2,
    };
    auto* rect   = Box(x, y, w, h, kAlphaField, true);
    auto* object = rect ? rect->gameObject() : nullptr;
    auto* image  = object ? object->GetComponent<unity::Image>() : nullptr;
    if (!image)
      return nullptr;
    il2cpp::GcHandle area_root;
    auto*            area = unity::CreateUiObject("Text Area", rect, area_root);
    if (!area)
      return nullptr;
    area->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {-28 * scale, -20 * scale}, {0, 0});
    area->gameObject()->AddComponent<unity::RectMask2D>();
    auto* label = Text(0, 0, 0, 0, "", kAlphaText, kAlphaWhite, AlphaAlign::TopLeft, true, area);
    if (!label)
      return nullptr;
    if (auto* label_rect = label->gameObject()->GetComponent<unity::RectTransform>())
      label_rect->Place({0, 0}, {1, 1}, {0.5f, 0.5f}, {0, 0}, {0, 0});
    label->SetRichText(false);
    area->gameObject()->SetActive(true);

    auto* field = object->AddComponent<unity::TMP_InputField>();
    if (!field)
      return nullptr;
    field->SetTextViewport(area);
    field->SetTextComponent(label);
    field->SetTargetGraphic(image);
    field->Set<"lineType">(LineType::kMultiLineNewline);
    field->SetRichText(false);
    field->Set<"characterLimit">(limit);
    // Escape leaves the field and keeps what was typed; coming back does not select it all.
    field->Set<"restoreOriginalTextOnEscape">(false);
    field->Set<"onFocusSelectAll">(false);
    field->SetCaretColor(kAlphaWhite);
    field->Set<"caretWidth">(2);
    field->Set<"selectionColor">(unity::Color{0.36f, 0.56f, 0.84f, 0.5f});
    field->SetText(text);
    return field;
  }
};

// Takes the window off the screen.
inline void Remove(il2cpp::GcHandle& window)
{
  if (auto* panel = window.Get<unity::RectTransform>(); unity::Alive(panel))
    if (auto* object = panel->gameObject()) {
      object->SetActive(false);
      unity::Destroy(object);
    }
  window = il2cpp::GcHandle();
}
} // namespace alpha_window
