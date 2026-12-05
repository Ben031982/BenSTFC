// Temporary read test for tabs on the officer presets screen (Offizier-Voreinstellungen), log only. Every 3 s while
// the screen is open it logs:
//   - once per opening, the view context's and the smart scroller's fields with their types, to see which collection
//     holds the rows and how the scroller shows them;
//   - the rows when they change: slot id, order id, name, occupied and presentation of each.
// Nothing is moved, sent or changed. Remove once the officer preset tabs are decided.

#include "features/features.h"

#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using OfficerPresetProbeClock = std::chrono::steady_clock;

struct OfficerPresetProbeView : unity::Component {
  using Class = il2cpp::Class<"Assembly-CSharp", "Digit.Prime.OfficerPresets", "OfficerPresetsViewController">;
};

OfficerPresetProbeClock::time_point officer_preset_probe_last{};
il2cpp::Object*                     officer_preset_probe_context = nullptr;
std::string                         officer_preset_probe_rows;
bool                                officer_preset_probe_missing = false;

std::string OfficerPresetProbeTypeName(const Il2CppType* type)
{
  char*       name = type ? il2cpp_type_get_name(type) : nullptr;
  std::string text = name ? name : "?";
  if (name)
    il2cpp_free(name);
  return text;
}

// A number, flag, enum or string at `data` as text; empty for every other type.
std::string OfficerPresetProbeSimple(const Il2CppType* type, const void* data)
{
  if (!type || type->byref)
    return {};
  auto*      klass = il2cpp_class_from_type(type);
  const auto kind  = type->type;
  if (kind == IL2CPP_TYPE_STRING) {
    Il2CppString* text = nullptr;
    std::memcpy(&text, data, sizeof(text));
    return text ? "\"" + il2cpp::ToUtf8(text) + "\"" : "null";
  }
  if (kind == IL2CPP_TYPE_BOOLEAN)
    return *static_cast<const bool*>(data) ? "yes" : "no";
  if (kind == IL2CPP_TYPE_R4)
    return std::format("{:g}", *static_cast<const float*>(data));
  if (kind == IL2CPP_TYPE_R8)
    return std::format("{:g}", *static_cast<const double*>(data));
  const bool number = (kind >= IL2CPP_TYPE_I1 && kind <= IL2CPP_TYPE_U8)
                      || (kind == IL2CPP_TYPE_VALUETYPE && klass && il2cpp_class_is_enum(klass));
  if (!number)
    return {};
  uint32_t   alignment = 0;
  const auto size      = klass ? il2cpp_class_value_size(klass, &alignment) : 0;
  if (size <= 0 || size > 8)
    return "?";
  int64_t value = 0;
  std::memcpy(&value, data, static_cast<size_t>(size));
  if (size < 8 && (value >> (size * 8 - 1)) & 1)
    value |= ~((int64_t{1} << (size * 8)) - 1);
  return std::to_string(value);
}

FieldInfo* OfficerPresetProbeField(il2cpp::Object* object, const char* name)
{
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass))
    if (auto* field = il2cpp_class_get_field_from_name(klass, name))
      return field;
  return nullptr;
}

il2cpp::Object* OfficerPresetProbeRef(il2cpp::Object* object, const char* name)
{
  auto* field = OfficerPresetProbeField(object, name);
  if (!field || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
    return nullptr;
  il2cpp::Object* value = nullptr;
  std::memcpy(&value, reinterpret_cast<const char*>(object) + field->offset, sizeof(value));
  return value;
}

// The items of an array or List<T>; empty for any other collection.
std::vector<il2cpp::Object*> OfficerPresetProbeItems(il2cpp::Object* collection)
{
  std::vector<il2cpp::Object*> items;
  if (!collection)
    return items;
  if (collection->klass->rank > 0) {
    for (auto* item : il2cpp::Items(reinterpret_cast<il2cpp::Array<il2cpp::Object*>*>(collection)))
      items.push_back(item);
  } else if (il2cpp::ClassName(collection->klass).starts_with("System.Collections.Generic.List`1")) {
    for (auto* item : il2cpp::Items(reinterpret_cast<il2cpp::List<il2cpp::Object*>*>(collection)))
      items.push_back(item);
  }
  return items;
}

// A reference's class, with the count for an array or List<T>.
std::string OfficerPresetProbeClassOf(il2cpp::Object* object)
{
  if (!object)
    return "null";
  auto       text  = il2cpp::ClassName(object->klass);
  const bool count = object->klass->rank > 0 || text.starts_with("System.Collections.Generic.List`1");
  return count ? std::format("{} ({} items)", text, OfficerPresetProbeItems(object).size()) : text;
}

// The instance fields of `object` and its game base classes, one per line: name, type and the value or class.
std::string OfficerPresetProbeFields(il2cpp::Object* object)
{
  std::string text;
  for (auto* klass = object ? object->klass : nullptr; klass; klass = il2cpp_class_get_parent(klass)) {
    const auto name = il2cpp::ClassName(klass);
    if (name.starts_with("UnityEngine.") || name == "System.Object")
      break;
    void* iter = nullptr;
    while (auto* field = il2cpp_class_get_fields(klass, &iter)) {
      if (!field->type || (field->type->attrs & FIELD_ATTRIBUTE_STATIC))
        continue;
      const auto* data  = reinterpret_cast<const char*>(object) + field->offset;
      auto        value = OfficerPresetProbeSimple(field->type, data);
      if (value.empty()) {
        auto* type_class = il2cpp_class_from_type(field->type);
        if (type_class && !il2cpp_class_is_valuetype(type_class)) {
          il2cpp::Object* reference = nullptr;
          std::memcpy(&reference, data, sizeof(reference));
          value = OfficerPresetProbeClassOf(reference);
        } else {
          value = "(struct)";
        }
      }
      text += std::format("\n  {}: {} = {}", field->name, OfficerPresetProbeTypeName(field->type), value);
    }
  }
  return text.empty() ? " none" : text;
}

// A simple field or parameterless property of `object` as text; "-" when it has neither.
std::string OfficerPresetProbeValue(il2cpp::Object* object, const char* name)
{
  if (auto* field = OfficerPresetProbeField(object, name); field && !(field->type->attrs & FIELD_ATTRIBUTE_STATIC)) {
    auto value = OfficerPresetProbeSimple(field->type, reinterpret_cast<const char*>(object) + field->offset);
    return value.empty() ? OfficerPresetProbeTypeName(field->type) : value;
  }
  const auto getter_name = std::string("get_") + name;
  for (auto* klass = object->klass; klass; klass = il2cpp_class_get_parent(klass)) {
    const auto* getter = il2cpp_class_get_method_from_name(klass, getter_name.c_str(), 0);
    if (!getter || !getter->methodPointer || !getter->return_type)
      continue;
    auto* result = il2cpp::detail::InvokeBoxed(getter, object, nullptr);
    if (!result)
      return "null";
    const bool  reference = getter->return_type->type == IL2CPP_TYPE_STRING;
    const void* data      = reference ? static_cast<const void*>(&result) : il2cpp_object_unbox(result);
    auto        value     = OfficerPresetProbeSimple(getter->return_type, data);
    return value.empty() ? OfficerPresetProbeTypeName(getter->return_type) : value;
  }
  return "-";
}

void OfficerPresetProbeFrame()
{
  const auto now = OfficerPresetProbeClock::now();
  if (now - officer_preset_probe_last < std::chrono::seconds(3))
    return;
  officer_preset_probe_last = now;
  if (!OfficerPresetProbeView::Class::Raw()) {
    if (!officer_preset_probe_missing)
      spdlog::info("[OfficerPresetProbe] the game has no class OfficerPresetsViewController");
    officer_preset_probe_missing = true;
    return;
  }
  il2cpp::Object* view = nullptr;
  for (auto* found : il2cpp::Items(unity::FindObjectsOfType<OfficerPresetProbeView>()))
    if (unity::Alive(found) && unity::ActiveAndEnabled(found)) {
      view = found;
      break;
    }
  if (!view) {
    officer_preset_probe_context = nullptr;
    officer_preset_probe_rows.clear();
    return;
  }
  auto* context = OfficerPresetProbeRef(view, "m_context");
  if (context != officer_preset_probe_context) {
    officer_preset_probe_context = context;
    spdlog::info("[OfficerPresetProbe] screen open, view context {}:{}", OfficerPresetProbeClassOf(context),
                 OfficerPresetProbeFields(context));
    auto* scroller = OfficerPresetProbeRef(view, "_smartScroller");
    spdlog::info("[OfficerPresetProbe] smart scroller {}:{}", OfficerPresetProbeClassOf(scroller),
                 OfficerPresetProbeFields(scroller));
  }
  auto*       list = context ? OfficerPresetProbeRef(context, "PresetsItemsContext") : nullptr;
  std::string rows;
  int32_t     index = 0;
  for (auto* item : OfficerPresetProbeItems(list)) {
    rows += item ? std::format("\n  row {}: slot {}, order {}, name {}, occupied {}, presentation {}", index,
                               OfficerPresetProbeValue(item, "SlotId"), OfficerPresetProbeValue(item, "OrderId"),
                               OfficerPresetProbeValue(item, "PresetName"), OfficerPresetProbeValue(item, "IsOccupied"),
                               OfficerPresetProbeValue(item, "Presentation"))
                 : std::format("\n  row {}: null", index);
    ++index;
  }
  if (rows.empty())
    rows = " none";
  if (rows != officer_preset_probe_rows) {
    officer_preset_probe_rows = rows;
    spdlog::info("[OfficerPresetProbe] rows in {}:{}", OfficerPresetProbeClassOf(list), rows);
  }
}

void OfficerPresetProbeReset()
{
  officer_preset_probe_context = nullptr;
  officer_preset_probe_rows.clear();
}
} // namespace

const Feature kOfficerPresetProbe{"OfficerPresetProbe", nullptr, nullptr, OfficerPresetProbeFrame,
                                  OfficerPresetProbeReset};
