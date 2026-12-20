// The NGO War Edition's war mode, [ngo] war_mode: what it knows from the server data the game receives anyway, read
// as it arrives and never asked for. The alliance's diplomacy (the game's own markings of other alliances), the
// alliance profiles for their tags and names, and the player profiles for a player's alliance. The settings panel's
// "Kriegsmodus" tab shows and edits the lists; war_mode.h holds the lists' logic.

#include "features/features.h"
#include "features/war_mode.h"
#include "game/server.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace
{
namespace war_mode_pb = Digit::PrimeServer::Models;

struct WarModeAlliance {
  std::string tag;
  std::string name;
};

// The answers may come on another thread than the panel's frame.
auto& war_mode_mutex     = *new std::mutex;
auto& war_mode_diplomacy = *new std::map<int64_t, int32_t>;
bool  war_mode_loaded    = false;
auto& war_mode_alliances = *new std::unordered_map<int64_t, WarModeAlliance>;
// Player names in ASCII lower case, to their alliance.
auto& war_mode_players = *new std::unordered_map<std::string, int64_t>;

std::string WarModeLower(std::string_view text)
{
  std::string lower(text);
  for (auto& c : lower)
    c = war_mode::WarLower(c);
  return lower;
}

template <typename Message> bool WarModeParse(std::span<const uint8_t> span, Message& message)
{ return message.ParseFromArray(span.data(), static_cast<int>(span.size())); }

void WarModeDiplomacy(std::span<const uint8_t> span)
{
  war_mode_pb::AllianceDiplomacyRelationshipsResponse message;
  if (!WarModeParse(span, message))
    return;
  std::scoped_lock lock(war_mode_mutex);
  if (!war_mode_loaded)
    spdlog::info("[WarMode] alliance diplomacy read: {} alliances marked", message.relationships_size());
  war_mode_loaded = true;
  war_mode_diplomacy.clear();
  for (const auto& [alliance, status] : message.relationships())
    war_mode_diplomacy[alliance] = status;
}

void WarModeAlliances(std::span<const uint8_t> span)
{
  war_mode_pb::GetAllianceProfilesResponse message;
  if (!WarModeParse(span, message))
    return;
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& alliance : message.allianceprofiles())
    if (!alliance.tag().empty())
      war_mode_alliances[alliance.id()] = {alliance.tag(), alliance.name()};
}

void WarModePlayers(std::span<const uint8_t> span)
{
  war_mode_pb::UserProfilesResponse message;
  if (!WarModeParse(span, message))
    return;
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& profile : message.userprofiles())
    if (!profile.name().empty())
      war_mode_players[WarModeLower(profile.name())] = profile.allianceid();
}

void WarMode_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                        ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      auto* bytes = group ? group->Group() : nullptr;
      if (!bytes)
        continue;
      switch (group->Type()) {
      case EntityGroup::Kind::AllianceDiplomacy:
        WarModeDiplomacy(bytes->Span());
        break;
      case EntityGroup::Kind::AllianceProfiles:
        WarModeAlliances(bytes->Span());
        break;
      case EntityGroup::Kind::UserProfiles:
        WarModePlayers(bytes->Span());
        break;
      default:
        break;
      }
    }
  return original(_this, parsing_context, service_response, method);
}

bool InstallWarMode()
{
  il2cpp::HookSet hooks("WarMode");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"), WarMode_ProcessResultInternal_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kWarMode{"WarMode", nullptr, InstallWarMode};

bool WarDiplomacyLoaded()
{
  std::scoped_lock lock(war_mode_mutex);
  return war_mode_loaded;
}

std::vector<WarAlliance> WarDiplomacy()
{
  std::scoped_lock         lock(war_mode_mutex);
  std::vector<WarAlliance> marked;
  for (const auto& [id, status] : war_mode_diplomacy) {
    const auto found = war_mode_alliances.find(id);
    marked.push_back({id, found != war_mode_alliances.end() ? found->second.tag : std::string(),
                      found != war_mode_alliances.end() ? found->second.name : std::string(), status});
  }
  return marked;
}

std::string WarAllianceName(std::string_view tag)
{
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& [id, alliance] : war_mode_alliances)
    if (war_mode::SameEntry(alliance.tag, tag))
      return alliance.name;
  return {};
}

std::optional<int32_t> WarDiplomacyStatus(std::string_view tag)
{
  std::scoped_lock lock(war_mode_mutex);
  for (const auto& [id, alliance] : war_mode_alliances)
    if (war_mode::SameEntry(alliance.tag, tag)) {
      const auto status = war_mode_diplomacy.find(id);
      if (status != war_mode_diplomacy.end())
        return status->second;
    }
  return std::nullopt;
}

std::string WarPlayerAlliance(std::string_view name)
{
  std::scoped_lock lock(war_mode_mutex);
  const auto       player = war_mode_players.find(WarModeLower(name));
  if (player == war_mode_players.end() || player->second == 0)
    return {};
  const auto alliance = war_mode_alliances.find(player->second);
  return alliance != war_mode_alliances.end() ? alliance->second.tag : std::string();
}
