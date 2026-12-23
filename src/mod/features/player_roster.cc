// The player's officers, ships, research and bonuses for the battle advisor ([ngo] battle_summary): the officers'
// ranks, abilities and shards, what the next ranks cost and what the player has of it, the ships' parts on every tier,
// how far the research can go on and what that costs, the bonuses that raise the ships' values in battle, and the
// Forbidden and Chaos Tech with the ships it is on. What belongs to whoever plays is dropped when the game restarts,
// perhaps for another account. It reads only what the server sends the game anyway and asks for nothing.

#include "features/player_roster.h"

#include "features/battle_research.h"
#include "features/features.h"

#include "game/battle.h"
#include "game/fleet.h"
#include "game/server.h"

#include <Digit.PrimeServer.Models.pb.h>
#include <stfc.sync.pb.h>
#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
namespace models = Digit::PrimeServer::Models;

// How many texts are looked up per frame.
constexpr size_t           kPlayerRosterLookupsPerFrame = 50;
constexpr std::string_view kPlayerRosterAbilityTexts    = "officer_buffs";

constexpr std::array<EntityGroup::Kind, 25> kPlayerRosterKinds{
    EntityGroup::Kind::OfficerSpecs,       EntityGroup::Kind::OfficerAbilityBuffSpecs,
    EntityGroup::Kind::Officers,           EntityGroup::Kind::Resources,
    EntityGroup::Kind::ResourcesDelta,     EntityGroup::Kind::Ships,
    EntityGroup::Kind::HullSpecs,          EntityGroup::Kind::ComponentSpecs,
    EntityGroup::Kind::ResearchSpecs,      EntityGroup::Kind::StarbaseBuffs,
    EntityGroup::Kind::ConsumableBuffs,    EntityGroup::Kind::ForbiddenTechBuffs,
    EntityGroup::Kind::ShipBonusBuffSpecs, EntityGroup::Kind::GlobalActiveBuffs,
    EntityGroup::Kind::MyDeployedFleets,   EntityGroup::Kind::ShipLevelUpBonusBuffsSpecs,
    EntityGroup::Kind::ResearchTreesState, EntityGroup::Kind::StarbaseModules,
    EntityGroup::Kind::ForbiddenTechSpecs, EntityGroup::Kind::ForbiddenTechs,
    EntityGroup::Kind::EntitySlots,        EntityGroup::Kind::EntitySlotsData,
    EntityGroup::Kind::CommanderSkillSpecs, EntityGroup::Kind::OfficerCoreStatSpecs,
    EntityGroup::Kind::OfficerCoreStatThresholdsSpecs};
// The large ones, decoded only once the advisor is asked for, one per frame.
constexpr std::array<EntityGroup::Kind, 12> kPlayerRosterLater{
    EntityGroup::Kind::HullSpecs,          EntityGroup::Kind::ComponentSpecs,  EntityGroup::Kind::ResearchSpecs,
    EntityGroup::Kind::StarbaseBuffs,      EntityGroup::Kind::ConsumableBuffs, EntityGroup::Kind::ForbiddenTechBuffs,
    EntityGroup::Kind::ShipBonusBuffSpecs, EntityGroup::Kind::ShipLevelUpBonusBuffsSpecs,
    EntityGroup::Kind::ForbiddenTechSpecs, EntityGroup::Kind::CommanderSkillSpecs,
    EntityGroup::Kind::OfficerCoreStatSpecs, EntityGroup::Kind::OfficerCoreStatThresholdsSpecs};
// The player's own; the others are the same for everyone.
constexpr std::array<EntityGroup::Kind, 11> kPlayerRosterOwn{
    EntityGroup::Kind::Officers, EntityGroup::Kind::Resources, EntityGroup::Kind::ResourcesDelta,
    EntityGroup::Kind::Ships, EntityGroup::Kind::GlobalActiveBuffs, EntityGroup::Kind::MyDeployedFleets,
    EntityGroup::Kind::ResearchTreesState, EntityGroup::Kind::StarbaseModules, EntityGroup::Kind::ForbiddenTechs,
    EntityGroup::Kind::EntitySlots, EntityGroup::Kind::EntitySlotsData};
// The bonuses the advisor weighs an officer's or a research's against: weapon damage, piercing, critical damage,
// defenses, shield, hull, isolytic damage, Apex Shredder and Apex Barrier.
constexpr std::array<int32_t, 15> kPlayerRosterBonuses{2,  6,  7,  8,  10,  11,    12,   13,
                                                       60, 61, 73, 74, 707, 67001, 76001};
// What raises the officers' own attack, defense and health, and all three of them.
constexpr std::array<int32_t, 3> kPlayerRosterCoreBoosts{56, 57, 58};
constexpr int32_t                kPlayerRosterCoreBoostAll = 59;
// The research building, whose level most research needs.
constexpr int64_t kPlayerRosterResearchBuilding = 25;
// The stats of a ship's hull health with all bonuses, and of its shield health.
constexpr int32_t kPlayerRosterHullStat = 61, kPlayerRosterShieldStat = 60;
// More upgrades than any part has; ends a chain that leads back to itself.
constexpr size_t kPlayerRosterMostUpgrades = 40;

// Groups the response hook copied out, for the frame to decode. The hook may run off the game thread.
struct PlayerRosterBlob {
  EntityGroup::Kind    kind;
  std::vector<uint8_t> bytes;
};
std::mutex                     player_roster_mutex;
std::vector<PlayerRosterBlob> player_roster_pending;

// What the advisor needs of a ship's weapon or a part that protects, on one tier.
struct PlayerRosterComponent {
  bool                       is_weapon = false;
  int32_t                    kind      = 0;
  int32_t                    warm_up   = 0;
  int32_t                    cool_down = 0;
  int32_t                    shots     = 1;
  battle_crew::Weapon::Step  weapon;
  battle_crew::Defense::Step defense;
  int64_t                    next = 0;
};

// A ship's hull, the hostiles' included.
struct PlayerRosterHullSpec {
  int64_t loca    = 0; // its name's localization id
  int32_t type    = -1;
  int64_t faction = 0;
  int32_t grade   = 0;
  std::array<battle_crew::CoreBonus, 3> core{};
};

// What each level of a ship adds to its hull and shield.
struct PlayerRosterLevels {
  std::vector<double> hull;
  std::vector<double> shield;
};

// A slot of a ship with the tech in it.
struct PlayerRosterSlot {
  int64_t tech = 0;
  int64_t ship = 0;
  int64_t spec = 0; // what kind of tech it takes

  bool operator==(const PlayerRosterSlot&) const = default;
};

// What a text to look up names.
enum class PlayerRosterText : int32_t { kOfficer, kAbility, kResearch, kTree, kTech, kSkill };

// What the server sent. Game thread only; never freed, so nothing is torn down while the game exits.
struct PlayerRosterState {
  std::map<int64_t, models::OfficerSpec>                   specs;
  std::map<int64_t, models::BuffSpec>                      abilities;
  std::map<int64_t, models::Officer>                       owned;
  std::map<int64_t, int64_t>                               stock;     // resource id -> the player's amount
  std::map<int64_t, std::string>                           resources; // what ranks cost: resource id -> name
  std::map<int64_t, std::string>                           names;     // officer id -> name
  std::map<int64_t, std::pair<std::string, std::string>>   texts;     // ability id -> name and line
  std::map<int64_t, models::PlayerShipData>                ships;
  std::map<int64_t, float>                                 full_hulls; // ship id -> its hull health, undamaged
  std::map<int32_t, models::OfficerCoreStatSpec>           core_stats; // officer level -> its factor by rarity
  std::array<std::vector<battle_crew::CoreStep>, 3>        core_steps;
  std::map<int64_t, PlayerRosterHullSpec>                  hulls;      // by hull id
  std::map<int64_t, std::string>                           ship_names; // hull id -> name
  std::map<int64_t, PlayerRosterComponent>                 components; // component id -> weapon or protection
  std::map<int64_t, PlayerRosterLevels>                    levels;     // hull id -> what its levels add
  std::map<int64_t, models::BuffSpec>                      buffs;      // the specs of kPlayerRosterBonuses
  std::map<int64_t, int32_t>                               active;     // buff id -> its level for the player
  std::map<int64_t, int32_t>                               passing;    // the same for those that run out
  // The research that works in battle, with the names of all and of where the game lists them.
  std::map<int64_t, models::ResearchProjectSpec>           projects;
  std::map<int64_t, models::BuffSpec>                      effects;
  std::map<int64_t, std::string>                           research_names;
  std::map<int64_t, std::pair<int64_t, std::string>>       trees;      // tree id -> localization id and name
  std::map<int64_t, int32_t>                               research;   // research id -> the player's level
  std::map<int64_t, int64_t>                               buildings;  // building id -> the player's level
  std::map<int64_t, models::ForbiddenTechSpec>             tech_specs;
  std::map<int64_t, models::BuffSpec>                      tech_effects; // buff id -> what it does
  std::map<int64_t, std::string>                           tech_names;
  std::map<int64_t, models::ForbiddenTech>                 tech;         // tech id -> the player's
  std::map<int64_t, PlayerRosterSlot>                      slots;        // slot id -> what is in it
  // The fleet commanders' skills are research in trees of their own, one for each commander.
  std::map<int64_t, models::ResearchProjectSpec>           skills;
  std::map<int64_t, std::string>                           skill_names;
  std::map<int64_t, int64_t>                               skill_trees;     // tree id -> officer id
  std::map<int64_t, std::pair<int32_t, int64_t>>           skill_specs;     // research id -> its kind and row
  std::map<int64_t, int64_t>                               commander_slots; // slot id -> officer id, 0 for none
  std::deque<PlayerRosterBlob>                             later;
  // Texts still to look up.
  std::deque<std::pair<PlayerRosterText, int64_t>> queue;
  // Asked for: until then no text is looked up.
  bool                wanted     = false;
  // The server has sent the active buffs.
  bool                has_active = false;
  bool                dirty      = false;
  int32_t             version    = 0;
  battle_crew::Player player;
};
auto& player_roster = *new PlayerRosterState;

template <typename Response> bool PlayerRosterParse(Response& response, const PlayerRosterBlob& blob)
{
  if (response.ParseFromArray(blob.bytes.data(), static_cast<int>(blob.bytes.size())))
    return true;
  spdlog::warn("[PlayerRoster] server data of kind {} does not parse ({} bytes)", static_cast<int32_t>(blob.kind),
               blob.bytes.size());
  return false;
}

// Only a change in what ranks or research cost changes what the advisor says.
void PlayerRosterStock(int64_t id, int64_t amount)
{
  auto& stored = player_roster.stock[id];
  if (std::exchange(stored, amount) != amount && player_roster.resources.contains(id))
    player_roster.dirty = true;
}

bool PlayerRosterBoosts(int32_t modifier)
{
  return modifier == kPlayerRosterCoreBoostAll
         || std::ranges::find(kPlayerRosterCoreBoosts, modifier) != kPlayerRosterCoreBoosts.end();
}

// Keeps the specs of the buffs whose values the advisor needs.
template <typename Specs> void PlayerRosterBuffs(const Specs& specs)
{
  for (const auto& [id, spec] : specs)
    if (const auto modifier = static_cast<int32_t>(spec.modifiercode());
        PlayerRosterBoosts(modifier) || std::ranges::find(kPlayerRosterBonuses, modifier) != kPlayerRosterBonuses.end())
      player_roster.buffs.insert_or_assign(id, spec);
}

// The game's condition for a ship of this type of the player's own; -1 for a type without one.
int32_t PlayerRosterHull(models::HullType type)
{
  return type == models::HULLTYPE_EXPLORER     ? 0
         : type == models::HULLTYPE_DESTROYER  ? 1
         : type == models::HULLTYPE_BATTLESHIP ? 2
         : type == models::HULLTYPE_SURVEY     ? 3
                                               : -1;
}

// Whether a bonus is one that works in battle.
bool PlayerRosterFights(const models::BuffSpec& spec)
{
  return battle_research::detail::InBattle({.modifier = static_cast<int32_t>(spec.modifiercode()),
                                            .target   = static_cast<int32_t>(spec.targetcode()),
                                            .values   = {1}});
}

// Keeps the research that works in battle. Left out are the trees where nothing takes time: artifacts, skins and the
// commanders' skills, which are no research to the player.
void PlayerRosterProjects(const models::StaticSyncResearchTreeSpecsResponse& response)
{
  auto&             state = player_roster;
  std::set<int64_t> timed;
  for (const auto& tree : response.researchtrees())
    if (tree.entitytype() == models::ENTITYTYPE_OFFICERS && tree.entityid() != 0)
      state.skill_trees[tree.id()] = tree.entityid();
  for (const auto& [id, project] : response.researchprojects())
    if (std::ranges::any_of(project.levels(), [](const auto& level) { return level.researchtimeinseconds() > 0; }))
      timed.insert(project.researchtreeid());
  for (const auto& [id, project] : response.researchprojects()) {
    bool fights = false;
    for (const auto buff : project.buffeffectsids())
      if (const auto effect = response.researcheffects().find(buff);
          effect != response.researcheffects().end() && PlayerRosterFights(effect->second)) {
        state.effects.insert_or_assign(buff, effect->second);
        fights = true;
      }
    if (fights && state.skill_trees.contains(project.researchtreeid())) {
      if (state.skills.insert_or_assign(id, project).second)
        state.queue.emplace_back(PlayerRosterText::kSkill, id);
      continue;
    }
    if (!fights || !timed.contains(project.researchtreeid()))
      continue;
    if (state.projects.insert_or_assign(id, project).second)
      state.queue.emplace_back(PlayerRosterText::kResearch, id);
  }
  for (const auto& tree : response.researchtrees())
    if (timed.contains(tree.id()) && state.trees.try_emplace(tree.id(), tree.idrefs().locaid(), "").second)
      state.queue.emplace_back(PlayerRosterText::kTree, tree.id());
}

// Keeps the slots of tech and of the fleet commanders. Slots are sent with every change of a crew, too: only these are
// worth building everything again.
template <typename Slots> void PlayerRosterSlots(const Slots& slots)
{
  for (const auto& slot : slots) {
    if (slot.slottype() == models::SLOTTYPE_FLEETCOMMANDER) {
      const auto officer        = slot.has_slotitemid() ? slot.slotitemid().value() : 0;
      const auto [known, added] = player_roster.commander_slots.try_emplace(slot.id(), officer);
      player_roster.dirty |= std::exchange(known->second, officer) != officer || added;
      continue;
    }
    if (slot.slottype() != models::SLOTTYPE_FORBIDDENTECH)
      continue;
    const PlayerRosterSlot now{.tech = slot.has_slotitemid() ? slot.slotitemid().value() : 0,
                               .ship = slot.forbiddentechslotparams().ownerid(),
                               .spec = slot.slotspecid()};
    if (std::exchange(player_roster.slots[slot.id()], now) != now)
      player_roster.dirty = true;
  }
}

void PlayerRosterDecode(const PlayerRosterBlob& blob)
{
  auto& state = player_roster;
  switch (blob.kind) {
    case EntityGroup::Kind::OfficerSpecs: {
      models::StaticSyncOfficerSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& [id, spec] : response.officerspecs()) {
        if (!state.specs.contains(id))
          state.queue.emplace_back(PlayerRosterText::kOfficer, id);
        state.specs.insert_or_assign(id, spec);
      }
      break;
    }
    case EntityGroup::Kind::OfficerAbilityBuffSpecs: {
      models::StaticSyncOfficerAbilitySpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& [id, spec] : response.officerabilityspecs()) {
        if (!state.abilities.contains(id))
          state.queue.emplace_back(PlayerRosterText::kAbility, id);
        state.abilities.insert_or_assign(id, spec);
      }
      break;
    }
    case EntityGroup::Kind::Officers: {
      models::OfficersResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      // A later response may hold only the officers that changed.
      for (const auto& officer : response.officers())
        state.owned.insert_or_assign(officer.id(), officer);
      break;
    }
    case EntityGroup::Kind::Ships: {
      models::PlayerShipsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      // A later response may hold only the ships that changed.
      for (const auto& [id, ship] : response.ships())
        state.ships.insert_or_assign(id, ship);
      break;
    }
    case EntityGroup::Kind::MyDeployedFleets: {
      models::MyDeployedFleetsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      // The fleets in space come in all the time: only another hull is worth building everything again.
      for (const auto& [id, fleet] : response.fleets())
        for (const auto& [ship, stats] : fleet.shipstats())
          if (const auto hull = stats.shipattributes_().find(kPlayerRosterHullStat);
              hull != stats.shipattributes_().end() && hull->second > 0
              && std::exchange(state.full_hulls[ship], hull->second) != hull->second)
            state.dirty = true;
      return;
    }
    case EntityGroup::Kind::HullSpecs: {
      models::StaticSyncHullSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& [id, spec] : response.hullspecs()) {
        auto& hull = state.hulls[id] = {.loca    = spec.idrefs().locaid(),
                                        .type    = PlayerRosterHull(spec.type()),
                                        .faction = std::max<int64_t>(0, spec.factionid()),
                                        .grade   = spec.grade()};
        for (const auto& core : spec.corestatmodifiers())
          if (const auto stat = static_cast<int32_t>(core.type()); stat >= 1 && stat <= 3)
            hull.core[static_cast<size_t>(stat) - 1] = {.threshold = core.threshold(), .bonus = core.bonus()};
      }
      break;
    }
    case EntityGroup::Kind::OfficerCoreStatSpecs: {
      models::StaticSyncOfficerCoreStatSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& [level, spec] : response.officercorestatspecs())
        state.core_stats.insert_or_assign(level, spec);
      break;
    }
    case EntityGroup::Kind::OfficerCoreStatThresholdsSpecs: {
      models::StaticSyncOfficerCoreStatThresholdsSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& [stat, spec] : response.officercorestatthresholds()) {
        if (stat < 1 || stat > 3)
          continue;
        auto& steps = state.core_steps[static_cast<size_t>(stat) - 1];
        steps.clear();
        for (const auto& step : spec.thresholds())
          steps.push_back({static_cast<double>(step.stattotal()), std::stod(std::format("{}", step.statbonus()))});
      }
      break;
    }
    case EntityGroup::Kind::ComponentSpecs: {
      models::ComponentSpecResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& [id, spec] : response.componentspecs()) {
        PlayerRosterComponent component{.next = spec.upgradeids().empty() ? 0 : spec.upgradeids().Get(0)};
        const auto            tier = static_cast<int32_t>(spec.tier());
        if (spec.has_weaponspec()) {
          const auto& attack  = spec.weaponspec().attack();
          const auto  lowest  = static_cast<double>(attack.minimumdamage());
          const auto  highest = static_cast<double>(attack.maximumdamage());
          component.is_weapon = true;
          component.kind      = static_cast<int32_t>(spec.subtype());
          component.warm_up   = static_cast<int32_t>(attack.warmup());
          component.cool_down = static_cast<int32_t>(attack.cooldown());
          component.shots     = static_cast<int32_t>(attack.shots());
          component.weapon    = {.tier            = tier,
                                 .damage          = static_cast<double>(attack.shots()) * (lowest + highest) / 2,
                                 .armor_piercing  = static_cast<double>(attack.penetration()),
                                 .shield_piercing = static_cast<double>(attack.modulation()),
                                 .accuracy        = static_cast<double>(attack.accuracy())};
        } else if (spec.has_armorspec() || spec.has_shieldspec() || spec.has_deflectorspec()
                   || spec.has_impulsespec()) {
          component.defense = {.tier       = tier,
                               .hull       = spec.armorspec().hp(),
                               .shield     = spec.shieldspec().hp(),
                               .armor      = spec.armorspec().plating(),
                               .deflection = static_cast<double>(spec.shieldspec().absorption())
                                             + spec.deflectorspec().deflection(),
                               .dodge      = spec.impulsespec().dodge()};
        } else {
          continue;
        }
        state.components[id] = std::move(component);
      }
      break;
    }
    case EntityGroup::Kind::ResearchSpecs: {
      models::StaticSyncResearchTreeSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      PlayerRosterBuffs(response.researcheffects());
      PlayerRosterProjects(response);
      break;
    }
    case EntityGroup::Kind::ResearchTreesState: {
      models::ResearchTreesState response;
      if (!PlayerRosterParse(response, blob))
        return;
      // A later response may hold only the research that changed.
      for (const auto& [id, level] : response.researchprojectlevels())
        state.research[id] = level;
      break;
    }
    case EntityGroup::Kind::StarbaseModules: {
      models::StarbaseModulesResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      bool changed = false;
      for (const auto& module : response.modulestates())
        changed |= std::exchange(state.buildings[module.id()], module.level()) != module.level();
      if (!changed)
        return;
      break;
    }
    case EntityGroup::Kind::StarbaseBuffs: {
      models::StaticSyncStarbaseBuffsSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      PlayerRosterBuffs(response.starbasebuffsspecs());
      break;
    }
    case EntityGroup::Kind::ConsumableBuffs: {
      models::StaticSyncConsumableBuffsSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      PlayerRosterBuffs(response.consumablebuffsspecs());
      break;
    }
    case EntityGroup::Kind::ForbiddenTechBuffs: {
      models::StaticSyncForbiddenTechBuffsSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      // These work only on the ship the tech is on, so they are no bonuses of the player's.
      for (const auto& [id, spec] : response.forbiddentechbuffsspecs())
        state.tech_effects.insert_or_assign(id, spec);
      break;
    }
    case EntityGroup::Kind::ForbiddenTechSpecs: {
      models::StaticSyncForbiddenTechSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& spec : response.forbiddentechspecs())
        if (state.tech_specs.insert_or_assign(spec.id(), spec).second)
          state.queue.emplace_back(PlayerRosterText::kTech, spec.id());
      break;
    }
    case EntityGroup::Kind::CommanderSkillSpecs: {
      models::StaticSyncCommanderSkillSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& [id, skill] : response.spec())
        state.skill_specs[skill.researchid()] = {static_cast<int32_t>(skill.skilltype()), skill.groupid()};
      break;
    }
    case EntityGroup::Kind::ForbiddenTechs: {
      models::ForbiddenTechsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      // A later response may hold only the tech that changed.
      for (const auto& tech : response.forbiddentechs())
        state.tech.insert_or_assign(tech.id(), tech);
      break;
    }
    case EntityGroup::Kind::EntitySlots: {
      models::EntitySlots response;
      if (PlayerRosterParse(response, blob))
        PlayerRosterSlots(response.entityslots_());
      return;
    }
    case EntityGroup::Kind::EntitySlotsData: {
      models::EntitySlotsData response;
      if (PlayerRosterParse(response, blob))
        for (const auto& entity : response.entityslots())
          PlayerRosterSlots(entity.slots());
      return;
    }
    case EntityGroup::Kind::ShipBonusBuffSpecs: {
      models::StaticSyncShipBonusSpecsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      PlayerRosterBuffs(response.shipbonusspecs());
      break;
    }
    case EntityGroup::Kind::GlobalActiveBuffs: {
      models::GlobalActiveBuffsResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      // Every response holds them all. Those that run out may not have been active in the battle.
      state.active.clear();
      state.passing.clear();
      for (const auto& buff : response.globalactivebuffs())
        (buff.activebuff().has_expirytime() ? state.passing : state.active)[buff.buffid()] = buff.level();
      state.has_active = true;
      break;
    }
    case EntityGroup::Kind::Resources: {
      models::ResourcesResponse response;
      if (PlayerRosterParse(response, blob))
        for (const auto& resource : response.resources())
          PlayerRosterStock(resource.id(), resource.currentamount());
      return;
    }
    case EntityGroup::Kind::ShipLevelUpBonusBuffsSpecs: {
      models::StaticSyncShipLevelUpBonusBuffSpecResponse response;
      if (!PlayerRosterParse(response, blob))
        return;
      for (const auto& [hull, spec] : response.shiplevelupbonusbuffspecs()) {
        auto& levels = state.levels[hull] = {};
        for (const auto& buff : spec.shiplevelupbonusbuffspecs()) {
          const auto code = buff.modifiercode();
          if (code != kPlayerRosterHullStat && code != kPlayerRosterShieldStat)
            continue;
          auto& values = code == kPlayerRosterHullStat ? levels.hull : levels.shield;
          if (buff.rankedbuffvalues_size() > 0)
            values.assign(buff.rankedbuffvalues().begin(), buff.rankedbuffvalues().end());
          else
            values.assign(buff.rankedvalues().begin(), buff.rankedvalues().end());
        }
      }
      break;
    }
    case EntityGroup::Kind::ResourcesDelta: {
      models::ResourcesDeltaResponse response;
      if (PlayerRosterParse(response, blob))
        for (const auto& resource : response.resources())
          PlayerRosterStock(resource.id(), resource.amount());
      return;
    }
    default:
      return;
  }
  state.dirty = true;
}

// The game's text for `identifier`; empty when it has none, as an unknown identifier localizes to itself.
std::string PlayerRosterTextOf(const std::string& identifier, std::string_view category)
{
  auto* context = LocaleTextContext::New(identifier, category);
  auto  text    = context ? il2cpp::ToUtf8(Localizer::Localise(context)) : std::string();
  return text == identifier ? std::string() : text;
}

// "KAMPF" as "Kampf": the game shouts the names of the trees. Only what German names need.
std::string PlayerRosterCalm(std::string_view text)
{
  std::string calm;
  bool        first = true;
  for (size_t i = 0; i < text.size(); ++i) {
    auto       c      = text[i];
    const auto letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    if (c >= 'A' && c <= 'Z' && !first)
      c = static_cast<char>(c - 'A' + 'a');
    calm += c;
    // Ä, Ö and Ü are 32 before ä, ö and ü in their second byte.
    if (c == '\xC3' && i + 1 < text.size()) {
      const auto second = static_cast<unsigned char>(text[++i]);
      const bool large  = second == 0x84 || second == 0x96 || second == 0x9C;
      calm += static_cast<char>(large && !first ? second + 0x20 : second);
      first = false;
      continue;
    }
    first = !letter && (c == ' ' || c == '-' || c == '/' || first);
  }
  return calm;
}

void PlayerRosterLookUpTexts()
{
  auto& state = player_roster;
  for (size_t budget = kPlayerRosterLookupsPerFrame; budget > 0 && !state.queue.empty(); --budget) {
    const auto [kind, id] = state.queue.front();
    state.queue.pop_front();
    if (kind == PlayerRosterText::kOfficer) {
      const auto loca = std::to_string(state.specs[id].idrefs().locaid());
      state.names[id] = PlayerRosterTextOf("officer_name_" + loca, "officer_names");
      continue;
    }
    if (kind == PlayerRosterText::kResearch) {
      const auto loca          = std::to_string(state.projects[id].idrefs().locaid());
      state.research_names[id] = PlayerRosterTextOf("research_project_name_" + loca, "research");
      continue;
    }
    if (kind == PlayerRosterText::kSkill) {
      const auto loca       = std::to_string(state.skills[id].idrefs().locaid());
      state.skill_names[id] = PlayerRosterTextOf("research_project_name_" + loca, "research");
      continue;
    }
    if (kind == PlayerRosterText::kTech) {
      const auto loca      = std::to_string(state.tech_specs[id].idrefs().locaid());
      state.tech_names[id] = PlayerRosterTextOf("forbidden_tech_name_" + loca, "forbidden_tech");
      continue;
    }
    if (kind == PlayerRosterText::kTree) {
      auto& [loca, name] = state.trees[id];
      name = PlayerRosterCalm(PlayerRosterTextOf("research_tree_name_" + std::to_string(loca), "research"));
      continue;
    }
    const auto loca = std::to_string(state.abilities[id].idrefs().locaid());
    state.texts[id] = {PlayerRosterTextOf("officer_ability_name_" + loca, kPlayerRosterAbilityTexts),
                       PlayerRosterTextOf("officer_ability_short_desc_" + loca, kPlayerRosterAbilityTexts)};
  }
}

// Names what the ranks and the research cost, with the game's SpecService from a battle report's header: the advisor
// opens over one.
void PlayerRosterNameResources()
{
  auto&        state   = player_roster;
  auto*        manager = BattleResultsManager::Instance();
  auto*        service = manager ? manager->service() : nullptr;
  auto*        list    = service ? service->Headers() : nullptr;
  SpecService* specs   = nullptr;
  for (auto* header : il2cpp::Items(reinterpret_cast<il2cpp::List<BattleResultHeader*>*>(list)))
    if (specs = header ? header->specService() : nullptr; specs)
      break;
  if (!specs)
    return;
  const auto look_up = [&](const auto& costs) {
    for (const auto& cost : costs) {
      const auto id = cost.resourceid();
      if (id <= 0 || state.resources.contains(id))
        continue;
      // The types are named: in a template, `auto` would make the calls depend on it.
      const int64_t   key      = id;
      il2cpp::Object* resource = specs->Call<"GetResourceSpec", il2cpp::Object*>(key);
      IdRefs*         refs     = resource ? resource->Field<"idRefs_", IdRefs*>() : nullptr;
      const auto      loca     = refs ? refs->locaId() : 0;
      auto            name     = loca > 0 ? PlayerRosterTextOf("resource_name_" + std::to_string(loca), "materials")
                                          : std::string();
      state.resources[id] = name.empty() ? "Material" : std::move(name);
    }
  };
  for (const auto& [id, spec] : state.specs)
    for (const auto& rank : spec.ranks())
      look_up(rank.costs());
  for (const auto& [id, project] : state.projects)
    for (const auto& level : project.levels())
      look_up(level.costs());
}

// A float as the shortest number that reads back as it: 0.1, not 0.10000000149.
template <typename Values> std::vector<double> PlayerRosterNumbers(const Values& values)
{
  std::vector<double> numbers;
  for (const auto value : values)
    numbers.push_back(std::stod(std::format("{}", value)));
  return numbers;
}

// What a bonus does, without its texts.
battle_crew::Ability PlayerRosterEffect(const models::BuffSpec& spec)
{
  battle_crew::Ability ability{.modifier  = static_cast<int32_t>(spec.modifiercode()),
                               .operation = static_cast<int32_t>(spec.op()),
                               .target    = static_cast<int32_t>(spec.targetcode()),
                               .trigger   = static_cast<int32_t>(spec.triggercode()),
                               .stat      = static_cast<int32_t>(spec.attributes().officerstat()),
                               .state     = static_cast<int32_t>(spec.attributes().state()),
                               .faction   = spec.attributes().factionid(),
                               .chances   = PlayerRosterNumbers(spec.rankedchances())};
  for (const auto code : spec.conditioncodes())
    ability.conditions.insert(static_cast<int32_t>(code));
  ability.values = spec.rankedbuffvalues_size() > 0 ? PlayerRosterNumbers(spec.rankedbuffvalues())
                                                    : PlayerRosterNumbers(spec.rankedvalues());
  return ability;
}

battle_crew::LevelEffect PlayerRosterLevelEffect(const models::BuffSpec& spec)
{
  const auto& attributes = spec.attributes();
  return {.ability      = PlayerRosterEffect(spec),
          .battle_types = {attributes.battletypes().begin(), attributes.battletypes().end()},
          .rounds       = attributes.numrounds()};
}

battle_crew::Ability PlayerRosterAbility(int64_t id)
{
  const auto& state = player_roster;
  const auto  found = state.abilities.find(id);
  if (id <= 0 || found == state.abilities.end())
    return {};
  auto ability   = PlayerRosterEffect(found->second);
  ability.rounds = found->second.attributes().numrounds();
  if (const auto text = state.texts.find(id); text != state.texts.end())
    std::tie(ability.name, ability.text) = text->second;
  return ability;
}

// What one stage or rank costs, with what the player has of it.
template <typename Costs> std::vector<battle_crew::Cost> PlayerRosterCosts(const Costs& costs)
{
  const auto&                    state = player_roster;
  std::vector<battle_crew::Cost> list;
  for (const auto& cost : costs) {
    const auto name = state.resources.find(cost.resourceid());
    const auto have = state.stock.find(cost.resourceid());
    list.push_back({.name   = name != state.resources.end() ? name->second : "Material",
                    .amount = cost.value(),
                    .have   = have != state.stock.end() ? have->second : 0});
  }
  return list;
}

// The buff's value at that level; nothing for a level it does not have.
std::optional<double> PlayerRosterValue(const models::BuffSpec& spec, int32_t level)
{
  const auto values = spec.rankedbuffvalues_size() > 0 ? PlayerRosterNumbers(spec.rankedbuffvalues())
                                                       : PlayerRosterNumbers(spec.rankedvalues());
  return level < 1 || static_cast<size_t>(level) > values.size()
             ? std::nullopt
             : std::optional(values[static_cast<size_t>(level) - 1]);
}

// What the player's boosts add to the officers' own attack, defense and health on every ship, and the steps of the
// bonus those reach.
void PlayerRosterBuildBoosts()
{
  // On the player's ships, or on their officers.
  constexpr std::array<int32_t, 2> kOwn{5, 11};
  constexpr int32_t                kShare = 3, kAtLaunch = 24;

  auto& state             = player_roster;
  state.player.core_steps = state.core_steps;
  state.player.core_least = {};
  state.player.core_most  = {};
  for (const auto* buffs : {&state.active, &state.passing})
    for (const auto& [id, level] : *buffs) {
      const auto found = state.buffs.find(id);
      if (found == state.buffs.end())
        continue;
      const auto& spec     = found->second;
      const auto  modifier = static_cast<int32_t>(spec.modifiercode());
      const auto  value    = PlayerRosterBoosts(modifier) ? PlayerRosterValue(spec, level) : std::nullopt;
      if (!value || static_cast<int32_t>(spec.op()) != kShare || static_cast<int32_t>(spec.triggercode()) != kAtLaunch
          || std::ranges::find(kOwn, static_cast<int32_t>(spec.targetcode())) == kOwn.end()
          || !spec.conditioncodes().empty() || !spec.attributes().battletypes().empty())
        continue;
      for (size_t stat = 0; stat < kPlayerRosterCoreBoosts.size(); ++stat)
        if (modifier == kPlayerRosterCoreBoostAll || modifier == kPlayerRosterCoreBoosts[stat]) {
          state.player.core_most[stat] += *value;
          if (buffs == &state.active)
            state.player.core_least[stat] += *value;
        }
    }
}

// The bonuses that last a whole battle, at the player's levels.
void PlayerRosterBuildBonuses()
{
  auto& state                = player_roster;
  state.player.bonuses_known = state.has_active;
  state.player.bonuses.clear();
  for (const auto& [id, level] : state.active) {
    const auto found = state.buffs.find(id);
    if (found == state.buffs.end() || found->second.attributes().numrounds() > 0
        || PlayerRosterBoosts(static_cast<int32_t>(found->second.modifiercode())))
      continue;
    const auto& spec  = found->second;
    const auto  value = PlayerRosterValue(spec, level);
    if (!value)
      continue;
    battle_crew::Bonus bonus{.modifier  = static_cast<int32_t>(spec.modifiercode()),
                             .operation = static_cast<int32_t>(spec.op()),
                             .target    = static_cast<int32_t>(spec.targetcode()),
                             .trigger   = static_cast<int32_t>(spec.triggercode()),
                             .faction   = spec.attributes().factionid(),
                             .value     = *value};
    for (const auto code : spec.conditioncodes())
      bonus.conditions.insert(static_cast<int32_t>(code));
    bonus.battle_types = {spec.attributes().battletypes().begin(), spec.attributes().battletypes().end()};
    state.player.bonuses.push_back(std::move(bonus));
  }
}

void PlayerRosterBuildShips()
{
  auto& state = player_roster;
  state.player.ships.clear();
  for (const auto& [ship_id, data] : state.ships) {
    const auto hull = state.hulls.find(data.hullid());
    if (hull == state.hulls.end())
      continue;
    auto [name, unnamed] = state.ship_names.try_emplace(hull->first);
    if (unnamed)
      name->second = LocalizedShipName(hull->second.loca);
    battle_crew::Ship ship{.name  = name->second,
                           .id    = ship_id,
                           .level = static_cast<int32_t>(data.level()),
                           .tier  = static_cast<int32_t>(data.tier()),
                           .hull  = hull->second.type,
                           .faction = hull->second.faction,
                           .grade   = hull->second.grade,
                           .core    = hull->second.core};
    if (const auto full = state.full_hulls.find(ship_id); full != state.full_hulls.end())
      ship.full_hull = full->second;
    if (const auto levels = state.levels.find(data.hullid()); levels != state.levels.end()) {
      const auto at = [&](const std::vector<double>& values) {
        return values.empty() || data.level() <= 0
                   ? 0
                   : values[std::min(static_cast<size_t>(data.level()), values.size()) - 1];
      };
      ship.level_hull   = at(levels->second.hull);
      ship.level_shield = at(levels->second.shield);
    }
    for (const auto id : data.components()) {
      battle_crew::Weapon  weapon;
      battle_crew::Defense defense;
      size_t               steps = 0;
      for (auto found = state.components.find(id); found != state.components.end() && steps < kPlayerRosterMostUpgrades;
           found      = state.components.find(found->second.next), ++steps) {
        const auto& spec = found->second;
        if (!spec.is_weapon) {
          defense.steps.push_back(spec.defense);
          continue;
        }
        if (weapon.steps.empty()) {
          weapon.kind      = spec.kind;
          weapon.warm_up   = spec.warm_up;
          weapon.cool_down = spec.cool_down;
          weapon.shots     = std::max(1, spec.shots);
        }
        weapon.steps.push_back(spec.weapon);
      }
      if (!weapon.steps.empty())
        ship.weapons.push_back(std::move(weapon));
      if (!defense.steps.empty())
        ship.parts.push_back(std::move(defense));
    }
    for (const auto& [slot, fitted] : state.slots)
      if (fitted.ship == ship.id && fitted.spec != 0)
        ship.slots.push_back(fitted.spec);
    state.player.ships.push_back(std::move(ship));
  }
}

// The player's level of what a stage needs, or nothing when the server does not tell it here.
std::optional<int64_t> PlayerRosterHave(const battle_research::Need& need)
{
  const auto& state = player_roster;
  const auto  level = [&](const auto& levels) -> int64_t {
    const auto found = levels.find(need.target);
    return found != levels.end() ? found->second : 0;
  };
  if (need.kind == models::REQUIREMENTTYPE_NONE)
    return need.level;
  if (need.kind == models::REQUIREMENTTYPE_MODULELEVEL)
    return level(state.buildings);
  if (need.kind == models::REQUIREMENTTYPE_RESEARCHLEVEL)
    return level(state.research);
  if (need.kind == models::REQUIREMENTTYPE_SHIPTIER) {
    int64_t tier = 0;
    for (const auto& [id, ship] : state.ships)
      if (ship.hullid() == need.target)
        tier = std::max<int64_t>(tier, ship.tier());
    return tier;
  }
  return std::nullopt;
}

// The player's tech with what its tier has unlocked: each tier names only what is new.
void PlayerRosterBuildTech()
{
  auto& state = player_roster;
  state.player.tech.clear();
  std::map<int64_t, int64_t> ships;
  for (const auto& [id, slot] : state.slots)
    if (slot.tech != 0)
      ships[slot.tech] = slot.ship;
  for (const auto& [id, own] : state.tech) {
    const auto spec = state.tech_specs.find(id);
    if (spec == state.tech_specs.end() || own.level() < 1)
      continue;
    const auto        ship = ships.find(id);
    battle_crew::Tech tech{.name  = state.tech_names[id],
                           .tier  = static_cast<int32_t>(own.tier()),
                           .level = static_cast<int32_t>(own.level()),
                           .slot  = spec->second.requiredslotspecid(),
                           .ship  = ship != ships.end() ? ship->second : 0};
    for (const auto& tier : spec->second.tiers())
      if (tier.tier() <= own.tier())
        for (const auto buff : tier.buffeffectsids())
          if (const auto effect = state.tech_effects.find(buff); effect != state.tech_effects.end())
            tech.effects.push_back(PlayerRosterLevelEffect(effect->second));
    if (!tech.name.empty())
      state.player.tech.push_back(std::move(tech));
  }
}

// The player's fleet commanders with the skills that work in battle.
void PlayerRosterBuildCommanders()
{
  auto& state = player_roster;
  state.player.commanders.clear();
  std::map<int64_t, battle_crew::Commander> commanders;
  std::set<int64_t>                         own;
  for (const auto& [id, project] : state.skills) {
    const auto spec    = state.skill_specs.find(id);
    const auto officer = state.skill_trees.find(project.researchtreeid());
    if (spec == state.skill_specs.end() || officer == state.skill_trees.end() || state.skill_names[id].empty())
      continue;
    const auto         level = state.research.find(id);
    battle_crew::Skill skill{.name    = state.skill_names[id],
                             .kind    = spec->second.first,
                             .row     = spec->second.second,
                             .level   = level != state.research.end() ? level->second : 0,
                             .highest = project.levels_size()};
    for (const auto buff : project.buffeffectsids()) {
      skill.active |= state.active.contains(buff);
      if (const auto effect = state.effects.find(buff); effect != state.effects.end())
        skill.effects.push_back(PlayerRosterLevelEffect(effect->second));
    }
    if (skill.level > 0)
      own.insert(officer->second);
    commanders[officer->second].skills.push_back(std::move(skill));
  }
  state.player.free_commander_slot = false;
  for (const auto& [slot, officer] : state.commander_slots) {
    state.player.free_commander_slot |= officer == 0;
    if (const auto found = commanders.find(officer); found != commanders.end()) {
      found->second.deployed = true;
      own.insert(officer);
    }
  }
  // A commander without a skill is not the player's, or of no use yet.
  for (const auto id : own)
    if (auto& commander = commanders[id]; !(commander.name = state.names[id]).empty())
      state.player.commanders.push_back(std::move(commander));
}

// The research that works in battle and is not at its last level.
void PlayerRosterBuildResearch()
{
  auto& state                 = player_roster;
  state.player.research_known = !state.projects.empty() && !state.research.empty() && !state.buildings.empty();
  state.player.research.clear();
  if (!state.player.research_known)
    return;
  for (const auto& [id, project] : state.projects) {
    const auto known = state.research.find(id);
    const auto level = known != state.research.end() ? std::max(0, known->second) : 0;
    if (level >= project.levels_size())
      continue;
    std::vector<std::vector<battle_research::Need>> stages;
    for (auto i = level; i < project.levels_size(); ++i) {
      auto& needs = stages.emplace_back();
      for (const auto& need : project.levels(i).requirements())
        needs.push_back({static_cast<int32_t>(need.type()), need.targetid(), need.level()});
    }
    const auto reach = battle_research::ReachOf(level, stages, PlayerRosterHave);
    if (reach.possible == level && !reach.unknown)
      continue;
    battle_crew::Research research{.name     = state.research_names[id],
                                   .level    = level,
                                   .highest  = project.levels_size(),
                                   .possible = reach.possible,
                                   .unknown  = reach.unknown};
    if (const auto tree = state.trees.find(project.researchtreeid()); tree != state.trees.end())
      research.tree = tree->second.second;
    for (const auto& need : project.levels(0).requirements())
      if (need.type() == models::REQUIREMENTTYPE_MODULELEVEL && need.targetid() == kPlayerRosterResearchBuilding)
        research.building = static_cast<int32_t>(need.level());
    for (auto i = level; i < reach.possible; ++i)
      research.costs.push_back(PlayerRosterCosts(project.levels(i).costs()));
    for (const auto buff : project.buffeffectsids())
      if (const auto effect = state.effects.find(buff); effect != state.effects.end())
        research.effects.push_back(PlayerRosterLevelEffect(effect->second));
    if (!research.name.empty())
      state.player.research.push_back(std::move(research));
  }
}

void PlayerRosterBuild()
{
  auto& state = player_roster;
  state.player.officers.clear();
  for (const auto& [id, spec] : state.specs) {
    battle_crew::Officer officer{.name     = state.names[id],
                                 .group    = spec.synergyid(),
                                 .kind     = static_cast<int32_t>(spec.officerclasstype()),
                                 .maneuver = PlayerRosterAbility(spec.captainmaneuverid()),
                                 .bridge   = PlayerRosterAbility(spec.officerabilityid()),
                                 .below    = PlayerRosterAbility(spec.belowdecksabilityid()),
                                 .id       = id};
    const auto           owned = state.owned.find(id);
    for (const auto& rank : spec.ranks()) {
      if (owned != state.owned.end() && rank.rank() == owned->second.rankindex())
        officer.rank = static_cast<int32_t>(officer.ranks.size());
      battle_crew::Rank entry{.shards = rank.shardsrequired(), .max_level = rank.maxlevel()};
      entry.costs = PlayerRosterCosts(rank.costs());
      officer.ranks.push_back(std::move(entry));
    }
    if (owned != state.owned.end()) {
      officer.level  = owned->second.level();
      officer.shards = owned->second.shardcount();
    }
    if (const auto stats = state.core_stats.find(std::max(1, officer.level)); stats != state.core_stats.end())
      if (const auto factor = stats->second.stats().find(static_cast<int32_t>(spec.rarity()));
          factor != stats->second.stats().end())
        officer.values = {spec.attack() * std::stod(std::format("{}", factor->second)),
                          spec.defense() * std::stod(std::format("{}", factor->second)),
                          spec.health() * std::stod(std::format("{}", factor->second))};
    state.player.officers.push_back(std::move(officer));
  }
  PlayerRosterBuildShips();
  PlayerRosterBuildBonuses();
  PlayerRosterBuildBoosts();
  PlayerRosterBuildResearch();
  PlayerRosterBuildTech();
  PlayerRosterBuildCommanders();
  if (state.player.hulls.size() != state.hulls.size())
    for (const auto& [id, hull] : state.hulls)
      state.player.hulls[id] = {.faction = hull.faction, .type = hull.type};
  ++state.version;
}

void PlayerRoster_ProcessResultInternal_Hook(auto original, void* _this, void* parsing_context,
                                              ServiceResponse* service_response, MethodInfo* method)
{
  if (service_response && service_response->Is<ServiceResponse>())
    for (auto* group : il2cpp::Items(service_response->EntityGroups())) {
      if (!group || std::ranges::find(kPlayerRosterKinds, group->Type()) == kPlayerRosterKinds.end())
        continue;
      auto* bytes = group->Group();
      if (!bytes)
        continue;
      const auto       span = bytes->Span();
      std::scoped_lock lock(player_roster_mutex);
      player_roster_pending.push_back({group->Type(), {span.begin(), span.end()}});
    }
  return original(_this, parsing_context, service_response, method);
}

void PlayerRosterFrame()
{
  std::vector<PlayerRosterBlob> pending;
  {
    std::scoped_lock lock(player_roster_mutex);
    pending.swap(player_roster_pending);
  }
  auto& state = player_roster;
  for (auto& blob : pending)
    if (std::ranges::find(kPlayerRosterLater, blob.kind) != kPlayerRosterLater.end())
      state.later.push_back(std::move(blob));
    else
      PlayerRosterDecode(blob);
  if (!state.wanted)
    return;
  if (!state.later.empty()) {
    PlayerRosterDecode(state.later.front());
    state.later.pop_front();
  } else if (!state.queue.empty()) {
    PlayerRosterLookUpTexts();
  }
}

// The game restarts, perhaps for another account: nothing of the one before may stay.
void ResetPlayerRoster()
{
  {
    std::scoped_lock lock(player_roster_mutex);
    std::erase_if(player_roster_pending, [](const PlayerRosterBlob& blob) {
      return std::ranges::find(kPlayerRosterOwn, blob.kind) != kPlayerRosterOwn.end();
    });
  }
  auto& state = player_roster;
  state.owned.clear();
  state.stock.clear();
  state.ships.clear();
  state.full_hulls.clear();
  state.active.clear();
  state.passing.clear();
  state.research.clear();
  state.buildings.clear();
  state.tech.clear();
  state.slots.clear();
  state.commander_slots.clear();
  state.has_active = false;
  state.player     = {};
  state.dirty      = true;
}

bool InstallPlayerRoster()
{
  il2cpp::HookSet hooks("PlayerRoster");
  IL2CPP_STAGE(hooks, GameServerModelRegistry::Method("ProcessResultInternal"),
               PlayerRoster_ProcessResultInternal_Hook);
  return hooks.Commit();
}
} // namespace

const battle_crew::Player* PlayerRoster(int32_t& version)
{
  auto& state  = player_roster;
  state.wanted = true;
  if (state.specs.empty() || state.abilities.empty() || state.owned.empty() || !state.later.empty()
      || !state.queue.empty())
    return nullptr;
  if (std::exchange(state.dirty, false)) {
    PlayerRosterNameResources();
    PlayerRosterBuild();
    // What ranks cost changes often: only the first time is worth a line.
    if (state.version == 1)
      spdlog::info("[PlayerRoster] {} officers, {} of them the player's, {} abilities, {} ships, {} resources named, "
                   "{} bonuses of {} active ones, {} research to go on with, {} tech, {} of it on ships",
                   state.player.officers.size(), state.owned.size(), state.abilities.size(), state.player.ships.size(),
                   state.resources.size(), state.player.bonuses.size(), state.active.size(),
                   state.player.research.size(), state.player.tech.size(),
                   std::ranges::count_if(state.player.tech, [](const auto& tech) { return tech.ship != 0; }));
  }
  version = state.version;
  return &state.player;
}

const Feature kPlayerRoster{"PlayerRoster", nullptr, InstallPlayerRoster, PlayerRosterFrame, ResetPlayerRoster};
