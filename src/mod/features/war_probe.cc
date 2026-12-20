// Temporary read test for the NGO War Edition (2.5). Log only, nothing is sent to the server: it reads what the game
// receives or shows anyway. Built only with NGO_READ_TESTS (spielwiese), never in a release. Logged with the prefix
// [WarProbe]:
//   - server data of the kinds that may carry war data: alliance diplomacy (the game's own enemy markings), stations
//     and systems as they load (owner, alliance, level, position), player and alliance profiles, territory owners
//     and takeovers, battle headers and reports (station raids, mining attacks, stolen territory resources). Each
//     kind's first few arrivals are written as raw protobuf fields ("field:value", nested messages in braces, like
//     protoc --decode_raw); the field names come from the .proto files afterwards. Every 10 minutes how many of
//     each kind arrived;
//   - every kind of server data the first time it arrives, so an attack on a station or territory shows up by kind;
//   - the toast banners the game queues (incoming attack, station battle, diplomacy, takeover), with their state,
//     data type and text parameters;
//   - in the galaxy and system views, a few snapshots of the visible texts: text, object path, world and screen
//     position, to find where the system names sit and how they move with the zoom.

#include "features/features.h"
#include "game/app.h"
#include "game/server.h"
#include "game/ui.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/core.h>
#include <unity/ui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>

namespace
{
using WarProbeClock = std::chrono::steady_clock;

constexpr auto   kWarProbeCountPeriod = std::chrono::minutes(10);
constexpr auto   kWarProbeTextPeriod  = std::chrono::seconds(20);
constexpr int    kWarProbeTextShots   = 8;
constexpr size_t kWarProbeTextsPerShot = 60;
constexpr int    kWarProbeToasts       = 60;
constexpr int    kWarProbeDepth        = 8;

// The kinds worth a raw dump: number, how many arrivals to write, and the longest dump in characters.
struct WarProbeKind {
  int32_t     kind;
  int         dumps;
  size_t      limit;
  const char* name;
};
constexpr WarProbeKind kWarProbeKinds[] = {
    {0, 10, 3000, "UserProfiles"},
    {57, 5, 6000, "StarbaseDetailedScan"},
    {63, 5, 6000, "AllianceMembersStarbasesLocations"},
    {71, 10, 3000, "AllianceProfiles"},
    {89, 6, 2000, "SetAllianceDiplomacy"},
    {96, 1, 20000, "TerritoryStaticData"},
    {97, 4, 12000, "TerritoryAllOwners"},
    {98, 6, 3000, "TerritoryOwner"},
    {99, 4, 12000, "TerritoryAllTakeovers"},
    {100, 6, 3000, "TerritoryTakeover"},
    {204, 4, 6000, "VisitedSystems"},
    {219, 6, 6000, "BattleResultHeaders"},
    {221, 12, 8000, "BattleReport"},
    {225, 6, 4000, "AllianceDetails"},
    {228, 6, 4000, "AllianceDiplomacy"},
    {241, 20, 6000, "Starbase"},
    {242, 20, 14000, "NodeSystem"},
    {244, 20, 14000, "PlayerContainer"},
    {246, 20, 8000, "AllianceContainer"},
    {248, 12, 8000, "DeployedFleets"},
};

WarProbeClock::time_point war_probe_counted{};
WarProbeClock::time_point war_probe_texts_at{};
int                       war_probe_toasts = 0;
SectionID                 war_probe_section{};
auto& war_probe_kinds_seen = *new std::set<int32_t>;
auto& war_probe_counts     = *new std::map<int32_t, int32_t>;
auto& war_probe_dumped     = *new std::map<int32_t, int>;
auto& war_probe_shots      = *new std::map<int32_t, int>;

// --- Raw protobuf ---

bool WarProbeVarint(std::span<const uint8_t> data, size_t& at, uint64_t& value)
{
  value = 0;
  for (int shift = 0; shift < 64 && at < data.size(); shift += 7) {
    const auto byte = data[at++];
    value |= static_cast<uint64_t>(byte & 0x7F) << shift;
    if ((byte & 0x80) == 0)
      return true;
  }
  return false;
}

// Printable UTF-8 text, which is read as a string rather than as a nested message.
bool WarProbeIsText(std::span<const uint8_t> data)
{
  if (data.empty())
    return false;
  for (size_t i = 0; i < data.size();) {
    const auto byte = data[i];
    if (byte < 0x80) {
      if (byte < 0x20 && byte != '\t' && byte != '\n' && byte != '\r')
        return false;
      ++i;
      continue;
    }
    const int more = (byte & 0xE0) == 0xC0 ? 1 : (byte & 0xF0) == 0xE0 ? 2 : (byte & 0xF8) == 0xF0 ? 3 : -1;
    if (more < 0 || i + static_cast<size_t>(more) >= data.size())
      return false;
    for (int k = 1; k <= more; ++k)
      if ((data[i + k] & 0xC0) != 0x80)
        return false;
    i += static_cast<size_t>(more) + 1;
  }
  return true;
}

// Writes the fields of one message; false when the bytes are no message, and then `out` is left as it was.
bool WarProbeRaw(std::span<const uint8_t> data, int depth, std::string& out, size_t limit)
{
  const auto start = out.size();
  size_t     at    = 0;
  bool       first = true;
  while (at < data.size()) {
    uint64_t tag = 0;
    if (!WarProbeVarint(data, at, tag) || tag >> 3 == 0 || tag >> 3 > 536870911) {
      out.resize(start);
      return false;
    }
    if (out.size() > limit) {
      out += " …";
      return true;
    }
    if (!first)
      out += ' ';
    first             = false;
    const auto number = tag >> 3;
    switch (tag & 7) {
    case 0: {
      uint64_t value = 0;
      if (!WarProbeVarint(data, at, value)) {
        out.resize(start);
        return false;
      }
      out += std::format("{}:{}", number, static_cast<int64_t>(value));
      break;
    }
    case 1: {
      if (at + 8 > data.size()) {
        out.resize(start);
        return false;
      }
      int64_t value = 0;
      std::memcpy(&value, data.data() + at, 8);
      at += 8;
      out += std::format("{}:i64 {}", number, value);
      break;
    }
    case 5: {
      if (at + 4 > data.size()) {
        out.resize(start);
        return false;
      }
      int32_t value = 0;
      float   real  = 0;
      std::memcpy(&value, data.data() + at, 4);
      std::memcpy(&real, data.data() + at, 4);
      at += 4;
      out += std::format("{}:i32 {} f {:g}", number, value, real);
      break;
    }
    case 2: {
      uint64_t size = 0;
      if (!WarProbeVarint(data, at, size) || size > data.size() - at) {
        out.resize(start);
        return false;
      }
      const auto part = data.subspan(at, static_cast<size_t>(size));
      at += static_cast<size_t>(size);
      if (WarProbeIsText(part)) {
        std::string text(reinterpret_cast<const char*>(part.data()), std::min<size_t>(part.size(), 80));
        for (auto& c : text)
          if (c == '\n' || c == '\r' || c == '"')
            c = ' ';
        out += std::format("{}:\"{}{}\"", number, text, part.size() > 80 ? "…" : "");
        break;
      }
      out += std::format("{}{{", number);
      if (depth >= kWarProbeDepth || !WarProbeRaw(part, depth + 1, out, limit))
        out += std::format("<{} bytes>", part.size());
      out += '}';
      break;
    }
    default:
      out.resize(start);
      return false;
    }
  }
  return true;
}

// --- Server data ---

const WarProbeKind* WarProbeFind(int32_t kind)
{
  for (const auto& entry : kWarProbeKinds)
    if (entry.kind == kind)
      return &entry;
  return nullptr;
}

void WarProbeGroup(EntityGroup* entity_group)
{
  auto* bytes = entity_group ? entity_group->Group() : nullptr;
  if (!bytes)
    return;
  const auto number = static_cast<int32_t>(entity_group->Type());
  const auto span   = bytes->Span();
  ++war_probe_counts[number];
  if (war_probe_kinds_seen.insert(number).second)
    spdlog::info("[WarProbe] first server data of kind {} ({} bytes, section {})", number, span.size(),
                 static_cast<int32_t>(Hub::CurrentSection()));
  const auto* kind = WarProbeFind(number);
  if (!kind || war_probe_dumped[number] >= kind->dumps)
    return;
  const auto  count = ++war_probe_dumped[number];
  std::string text;
  if (!WarProbeRaw(span, 0, text, kind->limit))
    text = "<no message>";
  spdlog::info("[WarProbe] {} ({}) #{}, {} bytes, section {}: {}", kind->name, number, count, span.size(),
               static_cast<int32_t>(Hub::CurrentSection()), text);
}

void WarProbe_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                         ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups()))
      WarProbeGroup(group);
  return original(_this, parsing_context, service_response, method);
}

// --- Toasts ---

void WarProbe_EnqueueToast_Hook(auto original, ToastObserver* _this, Toast* toast)
{
  if (toast && war_probe_toasts < kWarProbeToasts) {
    ++war_probe_toasts;
    auto*       data = toast->Data();
    std::string line = std::format("[WarProbe] toast state {}, data {}", static_cast<int32_t>(toast->State()),
                                   data ? il2cpp::ClassName(data->klass) : std::string("none"));
    if (auto* parameters = toast->TextParameters())
      for (auto* parameter : il2cpp::Items(parameters)) {
        if (!parameter)
          continue;
        const auto type = il2cpp::ClassName(parameter->klass);
        line += type.ends_with("String") ? " \"" + il2cpp::ToUtf8(reinterpret_cast<Il2CppString*>(parameter)) + "\""
                                         : " <" + type + ">";
      }
    spdlog::info("{}", line);
  }
  return original(_this, toast);
}

// --- Texts in the galaxy and system views ---

struct WarProbeTransform : unity::Transform {
  unity::Vector3 Position()
  { return Get<"position", unity::Vector3>(); }
};

struct WarProbeCamera : unity::Camera {
  static WarProbeCamera* Main()
  { return Class::Get<"main", WarProbeCamera*>(); }
  unity::Vector3 ToScreen(unity::Vector3 position)
  { return Call<"WorldToScreenPoint", unity::Vector3(unity::Vector3)>(position); }
};

std::string WarProbePath(unity::Transform* transform)
{
  std::string path;
  for (int i = 0; transform && i < 4; ++i, transform = transform->parent()) {
    auto* object = transform->gameObject();
    path         = (object ? object->Name() : std::string("?")) + (path.empty() ? "" : "/" + path);
  }
  return path;
}

void WarProbeTexts(SectionID section)
{
  auto* texts = unity::FindObjectsOfType<unity::TMP_Text>();
  if (!texts)
    return;
  auto*  camera = WarProbeCamera::Main();
  size_t logged = 0;
  spdlog::info("[WarProbe] texts in section {}, snapshot {}, {} text objects, camera {}",
               static_cast<int32_t>(section), war_probe_shots[static_cast<int32_t>(section)],
               il2cpp::Items(texts).size(), camera ? "main" : "none");
  for (auto* text : il2cpp::Items(texts)) {
    if (!text || logged >= kWarProbeTextsPerShot)
      continue;
    auto* object = text->gameObject();
    if (!object || !object->activeInHierarchy())
      continue;
    auto value = text->text();
    if (value.empty())
      continue;
    if (value.size() > 50)
      value = value.substr(0, 50) + "…";
    auto*      transform = static_cast<WarProbeTransform*>(text->transform());
    const auto world     = transform ? transform->Position() : unity::Vector3{};
    const auto screen    = camera ? camera->ToScreen(world) : unity::Vector3{};
    ++logged;
    spdlog::info("[WarProbe]   \"{}\" {} {} world {:.1f} {:.1f} {:.1f} screen {:.0f} {:.0f} {:.1f}", value,
                 il2cpp::ClassName(text->klass), WarProbePath(transform), world.x, world.y, world.z, screen.x,
                 screen.y, screen.z);
  }
}

void WarProbeFrame()
{
  const auto now = WarProbeClock::now();
  if (now - war_probe_counted >= kWarProbeCountPeriod) {
    if (war_probe_counted != WarProbeClock::time_point{} && !war_probe_counts.empty()) {
      std::string line;
      for (const auto& [kind, count] : war_probe_counts)
        line += std::format(" {}:{}", kind, count);
      spdlog::info("[WarProbe] server data in the last 10 minutes by kind:{}", line);
      war_probe_counts.clear();
    }
    war_probe_counted = now;
  }
  const auto section = Hub::CurrentSection();
  if (section != SectionID::Navigation_Galaxy && section != SectionID::Navigation_System)
    return;
  auto& shots = war_probe_shots[static_cast<int32_t>(section)];
  if (shots >= kWarProbeTextShots)
    return;
  // A new view gets its snapshot at once, the same view one every 20 s.
  if (section == war_probe_section && now - war_probe_texts_at < kWarProbeTextPeriod)
    return;
  war_probe_section  = section;
  war_probe_texts_at = now;
  ++shots;
  WarProbeTexts(section);
}

bool InstallWarProbe()
{
  il2cpp::HookSet hooks("WarProbe");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), WarProbe_ProcessResultInternal_Hook);
  IL2CPP_STAGE(hooks, ToastObserver::Class::Method("EnqueueToast"), WarProbe_EnqueueToast_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kWarProbe{"WarProbe", nullptr, InstallWarProbe, WarProbeFrame};
