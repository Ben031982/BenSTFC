#pragma once

// The battle advisor's look at the ship of a battle: how much stronger it would have been with all its parts on a
// higher tier. A weapon's damage in the battle goes by its base damage and by how often it fires in the rounds fought:
// in the reports checked, weapons of twice the base damage hit about twice as hard. Hull, shield, defenses and piercing
// grow with their base values as well, as the player's bonuses multiply those. Works from the ship's data alone,
// without touching the game, so it can be tested.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace battle_crew
{
struct Weapon {
  struct Step {
    int32_t tier   = 0;
    // What the weapon does each time it fires, all its shots together.
    double  damage = 0;
    // Against armor, shield deflection and dodge.
    double  armor_piercing  = 0;
    double  shield_piercing = 0;
    double  accuracy        = 0;
  };
  // The round it fires in first, and every how many rounds from then on.
  int32_t           warm_up   = 1;
  int32_t           cool_down = 1;
  int32_t           shots     = 1;
  // The game's kinds of weapons: 1 energy, 2 kinetic; 0 while not known.
  int32_t           kind      = 0;
  // As fitted, then every further upgrade in order.
  std::vector<Step> steps;
};

// A part that protects: armor, shield, deflector or impulse engine.
struct Defense {
  struct Step {
    int32_t tier       = 0;
    double  hull       = 0;
    double  shield     = 0;
    double  armor      = 0;
    double  deflection = 0;
    double  dodge      = 0;
  };
  // As fitted, then every further upgrade in order.
  std::vector<Step> steps;
};

// From how many times the total of a step on (CoreStep) the officers' attack, defense or health reaches the step's bonus
// on this hull, and how many times that bonus counts there.
struct CoreBonus {
  double threshold = 0;
  double bonus     = 0;
};

struct Ship {
  std::string         name;
  // The game's id of this very ship; 0 while not known.
  int64_t             id    = 0;
  int32_t             level = 0;
  int32_t             tier  = 0;
  // Its type as the game's condition for the player's own ship: 0 explorer, 1 interceptor, 2 battleship, 3 survey
  // ship; -1 for another.
  int32_t             hull  = -1;
  // The game's id of its faction and its grade (the number before the arrows); 0 while not known.
  int64_t             faction = 0;
  int32_t             grade   = 0;
  // Its hull health with nothing missing and all bonuses, as the server last had it; 0 while that is not known.
  double              full_hull = 0;
  // What its level adds to the hull and shield of its parts, whatever the tier.
  double              level_hull   = 0;
  double              level_shield = 0;
  std::vector<Weapon> weapons;
  std::vector<Defense> parts;
  // The kinds of slots for tech it has, as Tech::slot.
  std::vector<int64_t> slots;
  // For attack, defense and health.
  std::array<CoreBonus, 3> core{};
};
using Ships = std::vector<Ship>;

namespace detail
{
  // How often a weapon fires in a battle of `rounds` rounds.
  inline int32_t Fires(const Weapon& weapon, int32_t rounds)
  {
    const auto first = std::max(1, weapon.warm_up);
    return rounds < first ? 0 : (rounds - first) / std::max(1, weapon.cool_down) + 1;
  }

  // Armor, shield deflection and dodge, or the piercing against each of them.
  using Ratios = std::array<double, 3>;

  // The ship with all its parts on `tier`, and how many times today's values it has then.
  struct Upgrade {
    int32_t tier     = 0;
    double  damage   = 1;
    double  hull     = 1;
    double  shield   = 1;
    Ratios  defenses = {1, 1, 1};
    Ratios  piercing = {1, 1, 1};
  };

  // The step a weapon or part is on once the ship is taken to `tier`; there must be one.
  template <typename Fitted> const auto& StepOn(const Fitted& fitted, int32_t tier)
  {
    size_t step = 0;
    while (step + 1 < fitted.steps.size() && fitted.steps[step + 1].tier <= tier)
      ++step;
    return fitted.steps[step];
  }

  // The tiers the ship's parts can be taken to together, the next one first. None for a ship without weapons.
  inline std::vector<Upgrade> Upgrades(const Ship& ship, int32_t rounds)
  {
    struct Values {
      double damage = 0, hull = 0, shield = 0;
      Ratios defenses{}, piercing{};
    };
    const auto at = [&](int32_t tier) {
      Values values{.hull = ship.level_hull, .shield = ship.level_shield};
      for (const auto& weapon : ship.weapons) {
        if (weapon.steps.empty())
          continue;
        const auto& step  = StepOn(weapon, tier);
        const auto  fires = Fires(weapon, rounds);
        values.damage    += step.damage * fires;
        // A weapon's piercing matters as much as what it does today.
        const auto weight = weapon.steps[0].damage * fires;
        values.piercing[0] += step.armor_piercing * weight;
        values.piercing[1] += step.shield_piercing * weight;
        values.piercing[2] += step.accuracy * weight;
      }
      for (const auto& part : ship.parts) {
        if (part.steps.empty())
          continue;
        const auto& step    = StepOn(part, tier);
        values.hull        += step.hull;
        values.shield      += step.shield;
        values.defenses[0] += step.armor;
        values.defenses[1] += step.deflection;
        values.defenses[2] += step.dodge;
      }
      return values;
    };
    int32_t    lowest = std::numeric_limits<int32_t>::max(), highest = 0;
    const auto reach  = [&](const auto& fitted) {
      for (const auto& one : fitted) {
        if (one.steps.size() > 1)
          lowest = std::min(lowest, one.steps[1].tier);
        if (!one.steps.empty())
          highest = std::max(highest, one.steps.back().tier);
      }
    };
    reach(ship.weapons);
    reach(ship.parts);
    // Below every upgrade is the ship as it is.
    const auto           today = at(std::numeric_limits<int32_t>::min());
    std::vector<Upgrade> upgrades;
    const auto           times = [](double then, double now) { return now > 0 && then > 0 ? then / now : 1; };
    for (auto tier = lowest; today.damage > 0 && tier <= highest; ++tier) {
      const auto then = at(tier);
      Upgrade    upgrade{.tier   = tier,
                         .damage = times(then.damage, today.damage),
                         .hull   = times(then.hull, today.hull),
                         .shield = times(then.shield, today.shield)};
      for (size_t i = 0; i < upgrade.defenses.size(); ++i) {
        upgrade.defenses[i] = times(then.defenses[i], today.defenses[i]);
        upgrade.piercing[i] = times(then.piercing[i], today.piercing[i]);
      }
      upgrades.push_back(upgrade);
    }
    return upgrades;
  }

  // The share of a hit that armor, shield deflection and dodge take off, given how many times the piercing against
  // them they are. The ship's type weights them.
  inline constexpr std::array<Ratios, 4> kWeights{
      {{0.2, 0.55, 0.2}, {0.2, 0.2, 0.55}, {0.55, 0.2, 0.2}, {0.3, 0.3, 0.3}}};
  inline double Mitigation(const Ratios& ratios, const Ratios& weights)
  {
    double through = 1;
    for (size_t i = 0; i < ratios.size(); ++i)
      through *= 1 - weights[i] / (1 + std::pow(4, 1.1 - ratios[i]));
    return 1 - through;
  }

  // How many times as much of a hit gets through once each of the defenses is `times` as strong. `ratios` are the
  // report's, before the battle's bonuses: they are scaled to the share the defenses took off in the battle. Of the
  // ship types that can have done that, the one with the largest change. 1 when the defenses are beyond where it
  // matters.
  inline double Through(const Ratios& ratios, double mitigated, const Ratios& times, int32_t hull)
  {
    double change = 1;
    for (size_t type = 0; type < kWeights.size(); ++type) {
      if (hull >= 0 && static_cast<size_t>(std::min(hull, 3)) != type)
        continue;
      const auto& weights = kWeights[type];
      const auto  scaled  = [&](double scale, bool changed) {
        Ratios now = ratios;
        for (size_t i = 0; i < now.size(); ++i)
          now[i] *= scale * (changed ? times[i] : 1);
        return Mitigation(now, weights);
      };
      double low = -20, high = 20;
      if (scaled(std::exp(low), false) >= mitigated || scaled(std::exp(high), false) <= mitigated + 1e-4)
        continue;
      for (int32_t i = 0; i < 60; ++i)
        (scaled(std::exp((low + high) / 2), false) < mitigated ? low : high) = (low + high) / 2;
      const auto now = (1 - scaled(std::exp(low), true)) / (1 - mitigated);
      if (std::abs(std::log(now)) > std::abs(std::log(change)))
        change = now;
    }
    return change;
  }

  // Hits of which `share` reach what matters, once those are `times` as many.
  inline double Part(double share, double times)
  { return 1 + std::clamp(share, 0.0, 1.0) * (times - 1); }

  // The player's ship of that name: of several, the one of the battle's level, and of those the furthest upgraded.
  inline const Ship* FindShip(const Ships& ships, std::string_view name, int32_t level)
  {
    const Ship* found = nullptr;
    const auto  fit   = [&](const Ship& ship) { return std::pair(ship.level == level, ship.tier); };
    for (const auto& ship : ships)
      if (!name.empty() && ship.name == name && (!found || fit(ship) > fit(*found)))
        found = &ship;
    return found;
  }
} // namespace detail
} // namespace battle_crew
