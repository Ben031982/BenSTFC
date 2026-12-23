#pragma once

// The battle advisor's diagnosis of a battle against a hostile and its window, from the battle's summary and crew alone
// and without touching the game so it can be tested: what decided the battle, which damage reaches the enemy, and what
// would have changed the outcome. Every statement says how sure it is. German text.

#include "features/battle_crew.h"
#include "features/battle_holodeck.h"
#include "features/battle_summary.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace battle_advisor
{
using battle_summary::AtLeast;
using battle_summary::DamageRow;
using battle_summary::DamageTable;
using battle_summary::Summary;

using battle_crew::Certainty;
using battle_crew::Crew;

struct Finding {
  std::string title;
  Certainty   certainty = Certainty::kCalculated;
  std::string detail;
};

struct Diagnosis {
  bool                 won = false;
  std::string          headline;
  std::vector<Finding> findings;
  // What was left of the enemy's hull after each round, in percent; empty when the report does not tell.
  std::vector<double>  hull_after;
  // The round the decay began in; 0 without one.
  int32_t              decay_round = 0;
};

namespace detail
{
  struct Type {
    const char*      name;
    const DamageRow* row;
  };

  inline std::vector<Type> Types(const DamageTable& table)
  {
    std::vector<Type> types;
    for (const auto& type : {Type{"Standardschaden", &table.standard}, Type{"isolytischer Schaden", &table.isolytic},
                             Type{"Polaronschaden", &table.polaron}, Type{"Infusion", &table.infusion},
                             Type{"unbekannter Schaden", &table.other}})
      if (type.row->raw > 0)
        types.push_back(type);
    return types;
  }

  inline double HullOf(const DamageTable& table)
  {
    double hull = 0;
    for (const auto& type : Types(table))
      hull += type.row->hull;
    return hull;
  }

  inline double ThroughOf(const DamageTable& table)
  {
    double through = 0;
    for (const auto& type : Types(table))
      through += type.row->Through();
    return through;
  }

  inline std::string Blocked(const DamageRow& row)
  { return battle_summary::Percent(std::max(0.0, row.raw - row.Through()), row.raw); }

  // A sentence's first letter; the names above are plain ASCII there.
  inline std::string Sentence(std::string text)
  {
    if (!text.empty() && text.front() >= 'a' && text.front() <= 'z')
      text.front() = static_cast<char>(text.front() - 'a' + 'A');
    return text;
  }

  // Which of the player's damage reaches the enemy's hull, and what happens to the rest.
  inline Finding Reach(const Summary& summary)
  {
    const auto& table = summary.table_dealt;
    const auto  types = Types(table);
    const auto  hull  = HullOf(table);
    const auto  fate  = [&](const DamageRow* but) {
      std::string text;
      for (const auto& type : types) {
        if (type.row == but || type.row == &table.other)
          continue;
        text += (text.empty() ? "" : ", ") + std::string(type.name) + " wird zu " + Blocked(*type.row) + " abgewehrt";
        if (type.row->Through() > 0 && type.row->shield >= type.row->Through() * 0.995)
          text += " und trifft nur den Schild";
      }
      return text.empty() ? text : Sentence(text) + ".";
    };
    if (hull <= 0)
      return {"Keiner deiner Treffer hat die Hülle erreicht.", Certainty::kCalculated, fate(nullptr)};
    const auto top = *std::max_element(types.begin(), types.end(),
                                       [](const Type& a, const Type& b) { return a.row->hull < b.row->hull; });
    Finding    finding;
    const bool only = top.row->hull >= hull * 0.95;
    finding.title   = only ? (top.row->hull >= hull * 0.995 ? "Nur " : "Fast nur ") + std::string(top.name)
                               + " trifft hier die Hülle."
                           : "Die Hülle trifft vor allem " + std::string(top.name) + " ("
                               + battle_summary::Percent(top.row->hull, hull) + ").";
    finding.detail  = fate(only && top.row == &table.infusion ? top.row : nullptr);
    if (const auto beyond = battle_summary::BeyondHits(summary); beyond > 0)
      finding.detail += (finding.detail.empty() ? "" : " ") + std::string("Brennen u. a. nahm ihm weitere ")
                        + battle_summary::PercentLeft(beyond, summary.sides[1].hull) + " der Hülle.";
    return finding;
  }

  // The damage that hurt the player most.
  inline void Hurt(const Summary& summary, std::vector<Finding>& findings)
  {
    const auto types   = Types(summary.table_taken);
    const auto through = ThroughOf(summary.table_taken);
    if (through <= 0)
      return;
    const auto top = *std::max_element(types.begin(), types.end(), [](const Type& a, const Type& b) {
      return a.row->Through() < b.row->Through();
    });
    findings.push_back({"Am meisten schadet dir " + std::string(top.name) + " ("
                            + battle_summary::Percent(top.row->Through(), through) + ").",
                        Certainty::kCalculated, "Davon wehrst du " + Blocked(*top.row) + " ab."});
  }
} // namespace detail

// The diagnosis of a battle of two sides, the player's first. With the crew, it names the change that helps.
inline Diagnosis Diagnose(const Summary& summary, const Crew* crew = nullptr)
{
  using namespace detail;
  using battle_summary::Percent;
  using battle_summary::PercentLeft;
  const auto& player    = summary.sides[0];
  const auto& enemy     = summary.sides[1];
  const auto& taken     = summary.table_taken;
  const bool  destroyed = player.hull > 0 && player.hull_left <= 0;
  const auto  round     = std::to_string(summary.rounds);
  // How much more of the player's hits the enemy's hull would have taken. Burning goes by the enemy's hull and would
  // not have grown with them.
  const auto  missing   = summary.hull_out > 0 ? enemy.hull_left / summary.hull_out : 0;
  // The hull the hits took from the player, repaired or not.
  const auto  worn      = player.hull > 0 ? HullOf(taken) / player.hull : 0;

  Diagnosis diagnosis;
  auto&     findings    = diagnosis.findings;
  // The first tier of the ship that would have won.
  const auto upgrade    = [&] {
    if (!crew)
      return;
    const auto tier = std::ranges::find_if(
        crew->tiers, [](const auto& of) { return of.outcome >= battle_crew::Outcome::kMostly; });
    if (tier != crew->tiers.end())
      findings.push_back({"Ein höherer Ausbau hilft:", Certainty::kEstimated,
                          "Alle Teile auf Stufe " + std::to_string(tier->tier) + ": " + tier->verdict
                              + ". Mehr im Reiter „Crew & Ausbau“."});
  };
  diagnosis.won         = enemy.hull > 0 && enemy.hull_left <= 0 && !destroyed;
  diagnosis.decay_round = taken.decay_round;

  if (diagnosis.won) {
    diagnosis.headline = "Gewonnen in Runde " + round + ".";
    findings.push_back(Reach(summary));
    if (player.hull > 0) {
      auto left = "Dir blieben " + PercentLeft(player.hull_left, battle_summary::FullHull(player)) + " Hülle"
                  + battle_summary::LostInBattle(player, " (", ")");
      if (player.shield > 0)
        left += " und " + PercentLeft(player.shield_left, player.shield) + " Schild";
      findings.push_back({player.hull_left < battle_summary::FullHull(player) * 0.3 ? "Es war knapp."
                          : worn < 0.25                        ? "Dein Schiff war nicht in Gefahr."
                                                               : "Dein Schiff hatte noch Reserven.",
                          Certainty::kCalculated, left + "."});
    }
    Hurt(summary, findings);
  } else if (destroyed && taken.decays > 0) {
    diagnosis.headline = missing <= 0  ? "Das Rundenlimit hat den Kampf entschieden."
                         : missing < 1 ? "Es fehlten " + PercentLeft(missing, 1) + " Schaden."
                                       : "Nötig wäre das " + AtLeast(1 + missing) + "-Fache an Schaden.";
    const auto first = std::to_string(taken.decay_round);
    auto       text  = "Zerfall " + std::string(taken.decays > 1 ? "ab" : "in") + " Runde " + first + ".";
    if (taken.decays == 1 && taken.decay_round > 1)
      text += " Nur " + std::to_string(taken.decay_round - 1) + " Runden zählen, bis dahin hattest du "
              + (worn < 0.5 ? "erst " : "") + PercentLeft(worn, 1) + " Hüllenschaden.";
    findings.push_back({"Das Rundenlimit hat dich zerstört.", Certainty::kCalculated, text});
    findings.push_back(Reach(summary));
    const auto& infusion = summary.table_dealt.infusion;
    const auto& standard = summary.table_dealt.standard;
    const auto  spare    = worn < 0.5 ? " Mehr Schutz oder Reparatur hilft hier nicht." : "";
    if (missing > 0 && infusion.hull >= HullOf(summary.table_dealt) * 0.95 && standard.raw > 0) {
      // Infusion is a share of the standard damage made, blocked or not.
      const auto share = infusion.raw / standard.raw * 100;
      findings.push_back({"Dein Hebel ist mehr Infusion.", Certainty::kCalculated,
                          "Deine Infusion beträgt " + AtLeast(std::round(share * 10) / 10)
                              + " % deines Standardschadens, nötig sind " + AtLeast(share * (1 + missing)) + " %."
                              + spare});
      if (crew && crew->known && crew->infusion >= crew->needed * battle_crew::detail::kReserve)
        findings.push_back({"Mit deinen heutigen Rängen reicht es schon.", Certainty::kCalculated,
                            "Seit diesem Kampf hast du befördert. Mehr im Reiter „Crew & Ausbau“."});
      else if (const auto* plan = crew ? battle_crew::Best(*crew) : nullptr)
        findings.push_back({"So schaffst du es am ehesten:", plan->certainty,
                            plan->change + " ergibt " + AtLeast(std::round(plan->infusion * 10) / 10) + " %, "
                                + plan->verdict + ". Mehr im Reiter „Crew & Ausbau“."});
      else if (crew && crew->known)
        findings.push_back({"Mit dieser Crew allein reicht es nicht.", Certainty::kCalculated,
                            "Auch auf dem höchsten Rang nicht. Mehr im Reiter „Crew & Ausbau“."});
    } else if (missing > 0) {
      findings.push_back({"Dein Hebel ist mehr Schaden an der Hülle.", Certainty::kEstimated,
                          "Nötig wäre in denselben Runden etwa das " + AtLeast(1 + missing) + "-Fache." + spare});
      upgrade();
    }
  } else if (destroyed) {
    diagnosis.headline = "Dein Schiff hielt nicht lange genug durch.";
    findings.push_back({"Du wurdest in Runde " + round + " zerstört, ohne Rundenlimit.", Certainty::kCalculated,
                        enemy.hull > 0 ? "Dem Gegner blieben "
                                             + PercentLeft(enemy.hull_left, battle_summary::FullHull(enemy)) + " Hülle."
                                       : std::string()});
    Hurt(summary, findings);
    findings.push_back(Reach(summary));
    const auto per_round = summary.rounds > 0 ? (enemy.hull - enemy.hull_left) / summary.rounds : 0;
    if (per_round > 0 && missing > 0) {
      const auto more = static_cast<int64_t>(std::ceil(enemy.hull_left / per_round));
      findings.push_back({more > 50   ? "Dieser Gegner ist weit zu stark."
                          : more == 1 ? "Zum Sieg fehlte etwa eine Runde."
                                      : "Zum Sieg fehlten etwa " + std::to_string(more) + " Runden.",
                          Certainty::kEstimated,
                          "Entweder so lange durchhalten oder in denselben Runden das " + AtLeast(1 + missing)
                              + "-Fache an Schaden machen."});
      upgrade();
    }
  } else {
    diagnosis.headline = "Kein Schiff wurde zerstört.";
    findings.push_back(Reach(summary));
    Hurt(summary, findings);
    findings.push_back({"Warum der Kampf endete, ist nicht zu erkennen.", Certainty::kUnknown,
                        "Der Bericht nennt nach Runde " + round + " weder einen Zerfall noch ein zerstörtes Schiff."});
  }
  for (const auto* table : {&summary.table_dealt, &taken})
    if (table->other.raw > ThroughOf(*table) * 0.05) {
      findings.push_back({"Hier wirkt eine unbekannte Schadensart.", Certainty::kUnknown,
                          "Ein Teil des Schadens passt zu keiner bekannten Art. Die Mod braucht dafür ein Update."});
      break;
    }

  // The enemy's hull round by round. What it lost beyond the hits is spread evenly, as the report has only the sum.
  const auto fought = std::max<int64_t>(0, taken.decays > 0 ? taken.decay_round - 1 : summary.rounds);
  if (enemy.hull > 0 && summary.hull_out > 0 && fought > 0) {
    const auto beyond = battle_summary::BeyondHits(summary);
    auto       left   = enemy.hull;
    for (int64_t i = 0; i < fought; ++i) {
      if (static_cast<size_t>(i) < summary.hull_by_round.size())
        left -= summary.hull_by_round[static_cast<size_t>(i)];
      left -= beyond / static_cast<double>(fought);
      const auto now = diagnosis.won && i + 1 == fought ? 0 : std::clamp(left, 0.0, enemy.hull);
      diagnosis.hull_after.push_back(now * 100 / enemy.hull);
    }
  }
  return diagnosis;
}

inline constexpr float kWindowWidth = 1650;

enum class Tab : int32_t { kDiagnosis = 0, kCrew, kHolodeck };
inline constexpr std::array<const char*, 3> kTabs{"Diagnose", "Crew & Ausbau", "Holodeck"};
// The action of the button that opens and closes all there is below the crew, beside the holodeck's.
inline constexpr int32_t kAnalysis = 1000;

namespace detail
{
  inline constexpr float kPadding = 34;
  inline constexpr float kRow     = 28;
  // The lines of a text over several, as the game sets them, and how far below a row's top the first one begins so that
  // it stands level with the row's other texts.
  inline constexpr float kLeading = 23.5f;
  inline constexpr float kSink    = 4;

  // About how wide the game's font draws a text at the window's size, a little more to be safe: fitted to lines
  // measured in the game, which it meets within 2 %.
  inline float Width(std::string_view text)
  {
    float width = 0;
    for (const char c : text) {
      // The later bytes of a character.
      if ((static_cast<unsigned char>(c) & 0xC0) == 0x80)
        continue;
      width += std::string_view("iljtrfI1.,:;'!()|-/ ").contains(c) ? 5.6f
               : std::string_view("mwMW%&").contains(c)             ? 16.5f
               : c >= 'A' && c <= 'Z'                               ? 12.8f
                                                                    : 10.8f;
    }
    return width * 1.03f;
  }

  // How many lines a text takes when it wraps at words.
  inline int32_t Lines(std::string_view text, float width)
  {
    int32_t lines = 1;
    float   used  = 0;
    while (!text.empty()) {
      const auto end  = text.find(' ');
      const auto word = Width(text.substr(0, end));
      if (used > 0 && used + Width(" ") + word > width) {
        ++lines;
        used = word;
      } else {
        used += word + (used > 0 ? Width(" ") : 0);
      }
      text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    }
    return lines;
  }

  // Puts texts and boxes on the window's view.
  struct Page {
    battle_summary::View view{.width = kWindowWidth};

    int32_t Line(float x, float y, float width, float height, std::vector<battle_summary::Run> runs)
    {
      view.texts.push_back({.x = x, .y = y, .width = width, .height = height, .runs = std::move(runs)});
      return static_cast<int32_t>(view.texts.size()) - 1;
    }
    // A text over as many lines as it needs; returns their height.
    float Wrapped(float x, float y, float width, const std::string& text, const char* color)
    {
      if (text.empty())
        return 0;
      const auto height = kLeading * static_cast<float>(Lines(text, width));
      // Some room below, so that the last line is never cut off.
      Line(x, y + kSink, width, height + 8, {{text, color}});
      view.texts.back().wrap = true;
      return height + kRow - kLeading;
    }
    // How sure the statement in the text number `after` is, right behind it.
    void Tag(int32_t after, float y, Certainty certainty)
    {
      const auto* name  = certainty == Certainty::kCalculated  ? "berechnet"
                          : certainty == Certainty::kEstimated ? "geschätzt"
                                                               : "noch nicht berechenbar";
      const auto* color = certainty == Certainty::kCalculated  ? "#7BEC95"
                          : certainty == Certainty::kEstimated ? "#FFD97A"
                                                               : "#C3D0DE";
      const auto* fill  = certainty == Certainty::kCalculated  ? "#1D4A2E"
                          : certainty == Certainty::kEstimated ? "#574313"
                                                               : "#33404F";
      const auto  index = Line(0, y, 240, 30, {{name, color, false, false, true}});
      view.texts.back().after = after;
      view.boxes.push_back({.y = y + 4, .height = 22, .color = fill, .behind = index});
    }
    // A box that does something when clicked, with its label; greyed and without use when `on` is false.
    void Button(float x, float y, float width, float height, const char* label, int32_t action, bool on = true)
    {
      view.boxes.push_back({.x = x, .y = y, .width = width, .height = height, .color = on ? "#1F406B" : "#14233A",
                            .action = on ? action : 0});
      Line(x, y, width, height, {{label, on ? "" : "#4D6078"}});
      view.texts.back().centre = true;
    }
    void Rule(float y, const char* color)
    { view.boxes.push_back({kPadding, y, kWindowWidth - 2 * kPadding, 2, color}); }
  };

  // The findings on the left and the enemy's hull round by round on the right. Returns where they end.
  inline float DrawDiagnosis(Page& page, const Diagnosis& diagnosis, float top)
  {
    using battle_summary::PercentLeft;
    using namespace battle_summary;
    constexpr float kChart = kPadding + 800 + 56;
    constexpr float kBars  = 190;
    // More bars than this leave no room for their numbers.
    constexpr size_t kMostBars = 12;

    // One round has nothing to compare: the findings take the whole width.
    const auto& hull  = diagnosis.hull_after;
    const bool  chart = hull.size() > 1;
    const float left  = chart ? 800 : kWindowWidth - 2 * kPadding;
    auto        y     = top;
    page.Line(kPadding, y, left, 34, {{diagnosis.headline, diagnosis.won ? kGreen : kAmber}});
    y += 34 + 10;
    for (size_t i = 0; i < diagnosis.findings.size(); ++i) {
      const auto& finding = diagnosis.findings[i];
      const auto  title   = std::to_string(i + 1) + ". " + finding.title;
      page.Tag(page.Line(kPadding, y, left, 30, {{title}}), y, finding.certainty);
      y += 30;
      y += page.Wrapped(kPadding, y, left, finding.detail, kGrey) + 14;
    }
    if (!chart)
      return y;

    const auto width = kWindowWidth - kPadding - kChart;
    page.Tag(page.Line(kChart, top, width, 30, {{"Hülle des Gegners nach jeder Runde", kGrey}}), top,
             Certainty::kEstimated);
    // A long battle shows some of its rounds, evenly apart, the last among them.
    std::vector<size_t> rounds;
    const auto          bars = std::min(hull.size(), kMostBars);
    for (size_t i = 0; i < bars; ++i)
      rounds.push_back((i + 1) * hull.size() / bars - 1);
    const auto slot  = std::min(110.0f, width / static_cast<float>(bars + (diagnosis.decay_round > 0 ? 1 : 0)));
    const auto floor = top + 30 + 14 + kRow + kBars;
    const auto label = [&](float x, float at, std::string number, const char* color) {
      page.Line(x, at, slot - 10, kRow, {{std::move(number), color}});
      page.view.texts.back().centre = true;
    };
    for (size_t i = 0; i < rounds.size(); ++i) {
      const auto x      = kChart + slot * static_cast<float>(i);
      const auto rest   = hull[rounds[i]];
      const auto height = std::max(3.0f, kBars * static_cast<float>(rest) / 100);
      page.view.boxes.push_back({x, floor - height, slot - 10, height, kRed});
      label(x, floor - height - kRow, PercentLeft(rest, 100), "");
      label(x, floor + 2, std::to_string(rounds[i] + 1), kGrey);
    }
    if (diagnosis.decay_round > 0) {
      const auto x = kChart + slot * static_cast<float>(rounds.size());
      const auto w = slot - 10;
      page.view.boxes.push_back({x, floor - kBars, w, 2, kAmber});
      page.view.boxes.push_back({x, floor - 2, w, 2, kAmber});
      page.view.boxes.push_back({x, floor - kBars, 2, kBars, kAmber});
      page.view.boxes.push_back({x + w - 2, floor - kBars, 2, kBars, kAmber});
      label(x, floor - kBars - kRow, "Zerfall", kAmber);
      label(x, floor + 2, std::to_string(diagnosis.decay_round), kAmber);
    }
    return std::max(y, floor + 2 + kRow);
  }

  // The tech on the ship and the player's commanders, each with what else could be done. Returns where they end.
  inline float DrawFittings(Page& page, const battle_crew::Fittings& fittings, float y)
  {
    using namespace battle_summary;
    constexpr float kLine  = kWindowWidth - 2 * kPadding;
    constexpr float kWorth = kPadding + 1070, kWorthWidth = kPadding + kLine - kWorth;
    constexpr float kNow = kPadding + 160, kOther = kPadding + 580, kAction = kPadding + 420;
    constexpr auto  kEdge  = "#26384F";
    if (!fittings.verdict.empty())
      y += page.Wrapped(kPadding, y, kLine, fittings.verdict, kRed) + 4;
    // Two cells with a small line below each, and what it is worth.
    struct Cell {
      float       x, width;
      std::string text;
      std::string small;
    };
    const auto row = [&](std::initializer_list<Cell> cells, const std::string& verdict, const char* color,
                         const std::string& reason) {
      page.Rule(y - 2, kEdge);
      auto below = y;
      for (const auto& cell : cells) {
        const auto height = page.Wrapped(cell.x, y, cell.width, cell.text, "");
        below = std::max(below, y + height + page.Wrapped(cell.x, y + height, cell.width, cell.small, kGrey));
      }
      const auto height = page.Wrapped(kWorth, y, kWorthWidth, verdict, color);
      y = std::max(below, y + height + page.Wrapped(kWorth, y + height, kWorthWidth, reason, kGrey)) + 5;
    };
    const std::string none;
    if (!fittings.tech.empty()) {
      page.Tag(page.Line(kPadding, y, 900, 34, {{"Technologie deines Schiffs", kAmber}}), y + 2,
               Certainty::kEstimated);
      y += 34 + 4;
      page.Line(kPadding, y, 150, kRow, {{"Platz", kGrey}});
      page.Line(kNow, y, 400, kRow, {{"Jetzt", kGrey}});
      page.Line(kOther, y, 470, kRow, {{"Beste Alternative, die du hast", kGrey}});
      page.Line(kWorth, y, kWorthWidth, kRow, {{"Nutzen in diesem Kampf", kGrey}});
      y += kRow + 3;
      for (const auto& swap : fittings.tech)
        row({{kPadding, 150, swap.place, none}, {kNow, 400, swap.now, swap.now_level},
             {kOther, 470, swap.other, swap.where}},
            swap.verdict, swap.change ? kAmber : kGreen, swap.reason);
      y += 8;
    }
    if (fittings.known) {
      page.Tag(page.Line(kPadding, y, 900, 34, {{"Deine Kommandanten", kAmber}}), y + 2, Certainty::kEstimated);
      y += 34 + 4;
      if (fittings.commanders.empty()) {
        page.Line(kPadding, y, kLine, kRow,
                  {{"Hier kann keiner mehr, als er schon tut: weder ein Tausch noch eine andere Fähigkeit bringt über "
                    "0,1 %.", kGrey}});
        y += kRow + 4;
      } else {
        page.Line(kPadding, y, 400, kRow, {{"Kommandant", kGrey}});
        page.Line(kAction, y, 630, kRow, {{"Was du tun kannst", kGrey}});
        page.Line(kWorth, y, kWorthWidth, kRow, {{"Nutzen in diesem Kampf", kGrey}});
        y += kRow + 3;
      }
      for (const auto& advice : fittings.commanders)
        row({{kPadding, 400, advice.name, advice.deployed ? "eingesetzt" : "nicht eingesetzt"},
             {kAction, 630, advice.action, advice.detail}},
            advice.verdict, !advice.good ? kGrey : advice.small ? "" : kGreen, advice.reason);
    }
    y += 6;
    std::string note = "Eingerechnet ist, was mit dem Ersetzten wegfällt.";
    if (fittings.known)
      note = "Verglichen werden alle Kommandanten, die du besitzt, auch die ohne Platz. " + note
             + " Was sie außerhalb dieses Kampfs bringen, etwa in Armadas oder an der Station, zählt hier nicht. Kosten "
               "fürs Steigern sind nicht dabei.";
    return y + page.Wrapped(kPadding, y, kLine, note, kGrey);
  }

  // The research that would do most against this enemy. Returns where it ends.
  inline float DrawStudies(Page& page, const battle_crew::Studies& studies, float y)
  {
    using namespace battle_summary;
    constexpr float kLine = kWindowWidth - 2 * kPadding;
    constexpr float kNext = kPadding + 480, kMost = kPadding + 760, kCost = kPadding + 1070;
    constexpr auto  kEdge = "#26384F", kBlue = "#4DA3FF";
    page.Tag(page.Line(kPadding, y, 900, 34, {{"Forschung: Top 3 gegen diesen Gegner", kAmber}}), y + 2,
             Certainty::kEstimated);
    y += 34 + 4;
    if (!studies.verdict.empty())
      y += page.Wrapped(kPadding, y, kLine, studies.verdict, kRed) + 4;
    if (studies.top.empty()) {
      page.Line(kPadding, y, kLine, kRow,
                {{"Keine Forschung, die du jetzt starten kannst, bringt hier mehr als 0,1 %.", kGrey}});
      y += kRow + 4;
    } else {
      page.Line(kPadding, y, 460, kRow, {{"Forschung und Zweig", kGrey}});
      page.Line(kNext, y, 270, kRow, {{"Nächste Stufe", kGrey}});
      page.Line(kMost, y, 300, kRow, {{"Jetzt möglich", kGrey}});
      page.Line(kCost, y, kPadding + kLine - kCost, kRow, {{"Material", kGrey}});
      y += kRow + 3;
    }
    for (const auto& study : studies.top) {
      page.Rule(y - 2, kEdge);
      const auto       name = page.Wrapped(kPadding, y, 460, study.name, "");
      std::vector<Run> where;
      if (!study.tree.empty())
        where.push_back({"Zweig " + study.tree, kBlue, true});
      if (study.building > 0)
        where.push_back({(where.empty() ? "ab Level " : " · ab Level ") + std::to_string(study.building), kGrey, true});
      page.Line(kPadding, y + name, 460, kRow, std::move(where));
      const auto next = std::to_string(study.level + 1);
      const auto last = std::to_string(study.possible);
      page.Line(kNext, y, 270, kRow, {{"Stufe " + next + " von " + std::to_string(study.highest)}});
      const auto small = page.Wrapped(kNext, y + kRow, 270, study.next, kGrey);
      page.Line(kMost, y, 300, kRow, {{"bis Stufe " + last}});
      const auto great = page.Wrapped(kMost, y + kRow, 300, study.most, kGreen);

      constexpr float kCosts = kPadding + kLine - kCost;
      auto            below  = y;
      if (study.affordable > study.level)
        below += page.Wrapped(kCost, below, kCosts, "Reicht bis Stufe " + std::to_string(study.affordable), kGreen);
      else
        below += page.Wrapped(kCost, below, kCosts, "Für Stufe " + next + " fehlen " + study.missing_next, kAmber);
      if (study.affordable < study.possible && study.possible > study.level + 1) {
        const bool also = study.affordable == study.level;
        const auto text = study.missing_most.empty()
                              ? "Bis Stufe " + last + " fehlt entsprechend mehr"
                              : (study.affordable + 1 == study.possible ? "Für Stufe " : "Bis Stufe ") + last
                                    + (also ? " fehlen auch " : " fehlen ") + study.missing_most;
        below += page.Wrapped(kCost, below, kCosts, text, kGrey);
      }
      y = std::max({y + name + kRow, y + kRow + small, y + kRow + great, below}) + 5;
    }
    y += 6;
    std::string note;
    if (!studies.top.empty())
      note = "„Jetzt möglich“: so weit kommst du, bevor eine andere Forschung oder ein höheres Forschungsgebäude nötig "
             "ist. Material ist je Zeile einzeln gerechnet, Grundkosten ohne deine Rabatte.";
    if (studies.open > 0)
      note += (note.empty() ? "" : " ")
              + (studies.open == 1 ? std::string("Eine weitere Kampfforschung lässt")
                                   : std::to_string(studies.open) + " weitere Kampfforschungen lassen")
              + " sich für diesen Kampf nicht beziffern.";
    return y + page.Wrapped(kPadding, y, kLine, note, kGrey);
  }

  // What a battle that was won cost, and what would have done better. Returns where it ends.
  inline float DrawWin(Page& page, const battle_crew::Win& win, float y)
  {
    using namespace battle_summary;
    using battle_holodeck::detail::FightsText;
    constexpr float kLine = kWindowWidth - 2 * kPadding;
    constexpr auto  kEdge = "#26384F";
    page.Line(kPadding, y, kLine, 34, {{"Was dich der Sieg gekostet hat", kAmber}});
    y += 34 + 4;
    constexpr float kGap = 14, kTile = (kLine - 2 * kGap) / 3, kHeight = 104;
    const auto      tile = [&](int32_t place, const char* label, const std::string& value, const std::string& more) {
      const auto x = kPadding + static_cast<float>(place) * (kTile + kGap);
      page.view.boxes.push_back({x, y, kTile, kHeight, "#0F1C30"});
      page.Line(x + 18, y + 8, kTile - 36, kRow, {{label, kGrey}});
      page.Line(x + 18, y + 36, kTile - 36, 34, {{value, "", false, true}});
      page.Line(x + 18, y + 71, kTile - 36, 26, {{more, kGrey, true}});
    };
    const auto repair = std::llround(win.repair * 100);
    tile(0, "Hüllenverlust in diesem Kampf", win.loss > 0 ? Short(win.loss) : "keiner",
         win.loss <= 0 ? "deine Hülle blieb heil"
                       : PercentLeft(win.loss, win.hull)
                             + (win.full ? " deiner vollen Hülle" : " deiner Hülle zu Beginn"));
    tile(1, "Kämpfe je Hülle", FightsText(win.fights),
         win.full ? "so oft reicht eine volle Hülle" : "mit der Hülle zu Beginn dieses Kampfes");
    tile(2, "Dauer", std::to_string(win.rounds) + (win.rounds == 1 ? " Runde" : " Runden"),
         repair > 0 ? "Reparatur: rund " + std::to_string(repair) + " % der Vorrunde"
                    : "bis zum Sieg");
    y += kHeight + 14;

    page.Tag(page.Line(kPadding, y, 900, 34, {{"Geht es noch besser?", kAmber}}), y + 2, Certainty::kEstimated);
    y += 34 + 4;
    if (win.better.empty()) {
      page.Line(kPadding, y, kLine, kRow,
                {{"Mit deinen Offizieren und Rängen findet sich keine einzelne Änderung, die mehr bringt.", kGreen}});
      y += kRow + 4;
    } else {
      constexpr float kEffect = kPadding + 440, kLoss = kPadding + 990, kRounds = kPadding + 1180,
                      kFights = kPadding + 1300;
      page.Line(kPadding, y, 430, kRow, {{"Änderung", kGrey}});
      page.Line(kEffect, y, 540, kRow, {{"Wirkung", kGrey}});
      page.Line(kLoss, y, 180, kRow, {{"Hüllenverlust", kGrey}});
      page.Line(kRounds, y, 110, kRow, {{"Runden", kGrey}});
      page.Line(kFights, y, kPadding + kLine - kFights, kRow, {{"Kämpfe je Hülle", kGrey}});
      y += kRow + 3;
      for (const auto& row : win.better) {
        page.Rule(y - 2, kEdge);
        const auto change = page.Wrapped(kPadding, y, 430, row.change, "");
        const auto effect = page.Wrapped(kEffect, y, 540, row.effect, kGrey);
        const bool more   = FightsText(row.fights) != FightsText(win.fights);
        const auto better = row.sure ? kGreen : kAmber;
        page.Line(kLoss, y, 180, kRow, {{row.loss > 0 ? "ab " + Short(row.loss) : "keiner"}});
        page.Line(kRounds, y, 110, kRow, {{(row.rounds < win.rounds ? "ab " : "") + std::to_string(row.rounds),
                                              row.rounds < win.rounds ? better : ""}});
        std::vector<Run> fights{{(more ? "bis zu " : "") + FightsText(row.fights), more ? better : ""}};
        const auto gained = std::floor(std::min(row.fights, 1000.0)) - std::floor(win.fights);
        if (more && row.fights < 1000 && gained >= 1)
          fights.push_back({" (+" + std::to_string(static_cast<int64_t>(gained)) + ")", kGrey});
        page.Line(kFights, y, kPadding + kLine - kFights, kRow, std::move(fights));
        y += std::max({kRow, change, effect}) + 5;
      }
      y += 8;
    }
    y += page.Wrapped(kPadding, y, kLine,
                      std::string("Jede Zeile ist eine einzelne Änderung an deiner Brücke oder am Schiff. ")
                          + (win.values ? "Andere"
                                        : "Was die Offiziere mit Angriff, Abwehr und Gesundheit beitragen, ist nicht "
                                          "eingerechnet, andere")
                          + " Offiziere unter Deck sind nicht dabei. Mehrere Änderungen zusammen probierst du im "
                            "Holodeck.",
                      kGrey);
    return y;
  }

  // What each officer did, what would have won, and the ship's next tiers. Returns where it ends.
  inline float DrawCrew(Page& page, const Crew* crew, bool won, bool analysis, float y)
  {
    using namespace battle_summary;
    constexpr float kLine  = kWindowWidth - 2 * kPadding;
    constexpr auto  kEdge  = "#26384F";
    if (!crew) {
      page.Line(kPadding, y, kLine, kRow, {{"Deine Offiziersdaten sind noch nicht geladen.", kGrey}});
      return y + kRow;
    }
    y += page.Wrapped(kPadding, y, kLine,
                      "Beta: Die Zahlen sind Schätzungen aus dem Kampfbericht und werden noch nachgeschärft."
                          + (crew->tech.empty() ? "" : " " + crew->tech),
                      kGrey) + 10;
    const auto heading = [&](const char* text) {
      page.Line(kPadding, y, kLine, 34, {{text, kAmber}});
      y += 34 + 4;
    };
    // A table's row: its cells, the last text of which may carry a tag.
    const auto members = [&](const std::vector<battle_crew::Member>& rows, const char* last, bool helpers = false) {
      constexpr float kEffect = kPadding + 370, kVerdict = kPadding + 910;
      page.Line(kPadding, y, 360, kRow, {{"Offizier", kGrey}});
      page.Line(kEffect, y, 520, kRow, {{"Wirkung hier", kGrey}});
      page.Line(kVerdict, y, 400, kRow, {{last, kGrey}});
      y += kRow + 3;
      for (const auto& row : rows) {
        page.Rule(y - 2, kEdge);
        const auto name    = page.Wrapped(kPadding, y, 360, row.name, "");
        const auto effect  = page.Wrapped(kEffect, y, 520, row.effect, kGrey);
        // What a helper without a number does stands there in its place, and may take more than a line.
        auto       verdict = kRow;
        if (helpers && row.certainty == Certainty::kUnknown)
          verdict = page.Wrapped(kVerdict, y, kPadding + kLine - kVerdict, row.verdict, "");
        else
          page.Tag(page.Line(kVerdict, y, 570, kRow, {{row.verdict}}), y - 1, row.certainty);
        y += std::max({kRow, name, effect, verdict}) + 5;
      }
      y += 12;
    };
    heading("Deine Crew in diesem Kampf");
    if (crew->members.empty()) {
      page.Line(kPadding, y, kLine, kRow, {{"Der Bericht nennt keine Offiziere.", kGrey}});
      y += kRow + 12;
    } else {
      members(crew->members, "Urteil");
    }
    page.Button(kPadding, y, 300, 40, analysis ? "–  Erweiterte Analyse" : "+  Erweiterte Analyse", kAnalysis);
    if (!analysis) {
      page.Line(kPadding + 320, y, kLine - 320, 40,
                {{won ? "Was der Sieg gekostet hat und was noch besser geht: Schiff, Forschung, Technologie, Kommandanten"
                      : "Was geholfen hätte: Schiff, Forschung, Technologie, Kommandanten und andere Offiziere", kGrey}});
      return y + 40 + 4;
    }
    y += 40 + 16;
    if (won && crew->win) {
      y = DrawWin(page, *crew->win, y);
      if (crew->studies)
        y = DrawStudies(page, *crew->studies, y + 12);
      return crew->fittings ? DrawFittings(page, *crew->fittings, y + 12) : y;
    }
    if (won) {
      page.Line(kPadding, y, kLine, kRow, {{"Gewonnen: Für den Sieg musst du nichts ändern.", kGreen}});
      return y + kRow;
    }
    const auto percent = [](double value) { return AtLeast(std::round(value * 10) / 10) + " %"; };
    const auto color   = [](battle_crew::Outcome outcome) {
      return outcome == battle_crew::Outcome::kNotEnough ? kRed
             : outcome == battle_crew::Outcome::kClose   ? kAmber
                                                         : kGreen;
    };
    if (crew->needed > 0 && !crew->damage) {
      heading(crew->plans.empty() ? "Was nötig wäre" : "Was hilft: oben, was reicht und wofür dir am wenigsten fehlt");
      page.Line(kPadding, y, kLine, kRow,
                {{"Infusion heute " + percent(crew->infusion) + ", nötig " + AtLeast(crew->needed) + " %", kGrey}});
      y += kRow + 4;
      constexpr float kInfusion = kPadding + 490, kResult = kPadding + 595, kCost = kPadding + 1060;
      if (!crew->plans.empty()) {
        page.Line(kPadding, y, 480, kRow, {{"Änderung", kGrey}});
        page.Line(kInfusion, y, 100, kRow, {{"Infusion", kGrey}});
        page.Line(kResult, y, 400, kRow, {{"Ergebnis", kGrey}});
        page.Line(kCost, y, 480, kRow, {{"Kosten und was fehlt", kGrey}});
        y += kRow + 3;
      }
      for (const auto& plan : crew->plans) {
        page.Rule(y - 2, kEdge);
        const auto change = page.Wrapped(kPadding, y, 480, plan.change, "");
        page.Line(kInfusion, y, 100, kRow, {{percent(plan.infusion)}});
        page.Tag(page.Line(kResult, y, 360, kRow, {{plan.verdict, color(plan.outcome)}}), y - 1, plan.certainty);
        const auto cost = page.Wrapped(kCost, y, kPadding + kLine - kCost, plan.cost, kGrey);
        y += std::max({kRow, change, cost}) + 5;
      }
      y += 8;
    }
    if (!crew->tiers.empty()) {
      constexpr float kMore = kPadding + 220, kSafer = kPadding + 350, kResult = kPadding + 480, kSure = kPadding + 940;
      page.Tag(page.Line(kPadding, y, 900, 34, {{"Dein Schiff: " + crew->ship, kAmber}}), y + 2,
               Certainty::kEstimated);
      y += 34 + 4;
      const bool sure = std::ranges::any_of(crew->tiers, [](const auto& tier) { return !tier.sure.empty(); });
      page.Line(kPadding, y, 240, kRow, {{"Alle Teile auf", kGrey}});
      page.Line(kMore, y, 120, kRow, {{"Schaden", kGrey}});
      page.Line(kSafer, y, 120, kRow, {{"Schutz", kGrey}});
      page.Line(kResult, y, 450, kRow, {{"Mit heutiger Crew", kGrey}});
      if (sure)
        page.Line(kSure, y, 480, kRow, {{"Sicher mit", kGrey}});
      y += kRow + 3;
      for (const auto& tier : crew->tiers) {
        page.Rule(y - 2, kEdge);
        page.Line(kPadding, y, 240, kRow, {{"Stufe " + std::to_string(tier.tier)}});
        page.Line(kMore, y, 120, kRow, {{"+" + percent(tier.more)}});
        page.Line(kSafer, y, 120, kRow, {{"+" + percent(tier.safer)}});
        page.Line(kResult, y, 450, kRow, {{tier.verdict, color(tier.outcome)}});
        const auto ranks = page.Wrapped(kSure, y, kPadding + kLine - kSure, sure && tier.sure.empty() ? "–" : tier.sure,
                                        "");
        y += std::max(kRow, ranks) + 5;
      }
      y += 12;
    }
    if (crew->studies)
      y = DrawStudies(page, *crew->studies, y) + 12;
    if (crew->fittings)
      y = DrawFittings(page, *crew->fittings, y) + 12;
    if (!crew->candidates.empty()) {
      heading("Eigene Offiziere, die hier helfen können");
      members(crew->candidates, "Nutzen in diesem Kampf", true);
      y += page.Wrapped(kPadding, y - 4, kLine,
                        std::string("Je Wirkung steht hier nur dein bester Offizier. Auf der Brücke ist eingerechnet, "
                                    "was mit dem ersetzten Offizier wegfällt, unter Deck nicht. ")
                            + (crew->values ? ""
                                            : "Was die Offiziere mit Angriff, Abwehr und Gesundheit beitragen, ist "
                                              "nicht dabei. ")
                            + "Wechsel auf der Brücke probierst du im Holodeck.",
                        kGrey) + 4;
    }
    if ((crew->needed <= 0 || crew->damage) && crew->candidates.empty()) {
      page.Line(kPadding, y, kLine, kRow, {{"Kein passender Offizier gefunden.", kGrey}});
      y += kRow + 4;
    }
    for (const auto& note : crew->notes)
      y += page.Wrapped(kPadding, y, kLine, note, kGrey) + 4;
    return y;
  }

  // The bridge and ship to try things on, the officers for the chosen seat, and what comes of it. Returns where it
  // ends.
  inline float DrawHolodeck(Page& page, const battle_holodeck::Stage* stage, float top)
  {
    using namespace battle_summary;
    using namespace battle_holodeck;
    constexpr float kLine  = kWindowWidth - 2 * kPadding;
    constexpr float kCards = 690, kRight = kPadding + kCards + 34, kTable = kLine - kCards - 34;
    constexpr float kStep = 34, kCard = 76;
    constexpr auto  kCardColor = "#0F1C30", kChosen = "#14294A", kEdge = "#26384F", kBlue = "#4DA3FF";
    auto            y = top;
    if (!stage || !stage->closed.empty()) {
      page.Line(kPadding, y, kLine, kRow,
                {{stage ? stage->closed : "Deine Offiziersdaten sind noch nicht geladen.", kGrey}});
      return y + kRow;
    }
    const auto color = [](const Result& result) {
      return result.outcome == Outcome::kNotEnough ? kRed
             : result.outcome == Outcome::kClose   ? kAmber
                                                   : kGreen;
    };
    y += page.Wrapped(kPadding, y, kLine,
                      std::string(stage->result.won ? "Geht es noch besser?"
                                                    : "Hätte dieser Kampf mit einer anderen Crew gereicht?")
                          + " Platz anklicken, dann rechts einen Offizier wählen oder suchen. Deine echte Crew bleibt, "
                            "wie sie ist.",
                      kGrey) + 8;

    // --- The bridge and the ship ---
    const auto head = y;
    page.Line(kPadding, y, kCards, 34, {{"Deine Brücke auf dem Holodeck", kAmber}});
    y += 34 + 4;
    const auto card = [&](const Card& of, bool chosen, int32_t choose, int32_t down, int32_t up) {
      if (chosen)
        page.view.boxes.push_back({kPadding - 2, y - 2, kCards + 4, kCard + 4, kBlue});
      page.view.boxes.push_back({.x = kPadding, .y = y, .width = kCards, .height = kCard,
                                 .color = chosen ? kChosen : kCardColor, .action = choose});
      page.Line(kPadding + 16, y, 90, kCard, {{of.place, kGrey}});
      const auto width = of.step.empty() ? kCards - 132 : kCards - 132 - 190;
      page.Line(kPadding + 116, y + 8, width, 30, {{of.name, "", true}});
      std::vector<Run> runs;
      // The change first, as a long effect is cut off.
      if (!of.change.empty())
        runs.push_back({of.change + (of.effect.empty() ? "" : " · "), kAmber, true});
      runs.push_back({of.effect, kGrey, true});
      page.Line(kPadding + 116, y + 38, width, 30, std::move(runs));
      if (!of.step.empty()) {
        const auto left = kPadding + kCards - 16 - 2 * kStep - 96;
        page.Button(left, y + 21, kStep, kStep, "–", down, of.lower);
        page.Line(left + kStep, y + 21, 96, kStep, {{of.step, of.raised ? kAmber : ""}});
        page.view.texts.back().centre = true;
        page.Button(left + kStep + 96, y + 21, kStep, kStep, "+", up, of.higher);
      }
      y += kCard + 8;
    };
    const auto chosen = std::clamp(stage->program.chosen, 0, 2);
    for (int32_t i = 0; i < 3; ++i)
      card(stage->seats[static_cast<size_t>(i)], i == chosen, kSeat + i, kRankDown + i, kRankUp + i);
    card(stage->ship, false, kNone, kTierDown, kTierUp);
    const auto below_cards = y;

    // --- The officers for the chosen seat ---
    y = head;
    page.Line(kRight, y, kTable, 34, {{"Offiziere für " + (chosen == 0 ? std::string("den Captain-Platz")
                                                  : stage->seats[static_cast<size_t>(chosen)].place),
                kAmber}});
    y += 34 + 4;
    page.view.boxes.push_back({.x = kRight, .y = y, .width = kTable - 48, .height = 38, .color = kCardColor,
                               .action = kSearchBox});
    page.Button(kRight + kTable - 38, y, 38, 38, "x", kClear, !stage->program.search.empty());
    y += 38 + 6;
    constexpr float kRank = kRight + 268, kEffect = kRight + 330, kDamage = kRight + 640;
    page.Line(kRight + 6, y, 250, kRow, {{"Offizier", kGrey}});
    page.Line(kRank, y, 60, kRow, {{"Rang", kGrey}});
    page.Line(kEffect, y, 300, kRow, {{"Wirkung", kGrey}});
    page.Line(kDamage, y, kRight + kTable - kDamage, kRow, {{"Bringt hier", kGrey}});
    y += kRow + 3;
    const auto& offers = stage->offers.officers;
    for (size_t i = 0; i < offers.size(); ++i) {
      const auto& offer = offers[i];
      const bool  here  = offer.aboard && offer.name == stage->program.seats[static_cast<size_t>(chosen)].officer;
      const auto* text  = offer.dim ? kGrey : "";
      page.view.boxes.push_back({kRight, y - 2, kTable, 2, kEdge});
      page.view.boxes.push_back({.x = kRight, .y = y, .width = kTable, .height = kRow + 5,
                                 .color = here ? kChosen : "#0A121F",
                                 .action = offer.aboard ? kNone : kTake + static_cast<int32_t>(i)});
      page.Line(kRight + 6, y + 2, 256, kRow, {{offer.name, text, true}});
      page.Line(kRank, y + 2, 60, kRow, {{offer.locked ? "fehlt" : std::to_string(offer.rank + 1), text}});
      page.Line(kEffect, y + 2, 302, kRow, {{offer.effect, kGrey, true}});
      page.Line(kDamage, y + 2, kRight + kTable - kDamage, kRow,
                {{offer.damage, !offer.calculated                       ? kGrey
                                : offer.outcome == Outcome::kNotEnough ? ""
                                : offer.outcome == Outcome::kClose     ? kAmber
                                                                       : kGreen}});
      y += kRow + 7;
    }
    y += 4;
    const auto note = !stage->program.search.empty()
                          ? offers.empty()          ? "Kein Offizier heißt so."
                            : stage->offers.more > 0 ? std::to_string(stage->offers.more)
                                                           + (stage->offers.more == 1 ? " weiterer" : " weitere")
                                                           + " Treffer: Namen genauer eingeben."
                                                     : std::string()
                      : offers.size() < 2 ? "Kein weiterer Vorschlag. Über die Suche findest du alle Offiziere."
                                          : "Vorschläge für diesen Kampf. Über die Suche findest du alle Offiziere.";
    page.Line(kRight, y, kTable, kRow, {{note, kGrey}});
    y = std::max(y + kRow, below_cards) + 14;

    // --- What comes of it ---
    const auto& result = stage->result;
    const auto  start  = y;
    const auto  back   = page.view.boxes.size();
    page.view.boxes.push_back({});
    page.view.boxes.push_back({});
    constexpr float kInner = kPadding + 24, kInnerWidth = kLine - 48;
    y += 14;
    auto verdict = result.verdict;
    if (!verdict.empty() && verdict.front() >= 'a' && verdict.front() <= 'z')
      verdict = Sentence(verdict);
    page.Tag(page.Line(kInner, y, 1100, 36, {{verdict, color(result), false, true}}), y + 3, result.certainty);
    page.Button(kPadding + kLine - 20 - 220, y, 220, 36, "Programm beenden", kReset);
    y += 36 + 12;
    constexpr float kBar = kInner + 170, kNumbers = 520, kBarWidth = kInnerWidth - 170 - kNumbers - 16;
    // The battle's share dark, what it gains in colour, what it loses in dark red, and a mark at what is needed.
    const auto      bar  = [&](const char* label, double now, double needed, bool at_most, const char* colored) {
      const auto most  = std::max({1.0, needed, now}) * 1.15;
      const auto width = [&](double of) { return kBarWidth * static_cast<float>(std::max(of, 0.0) / most); };
      page.Line(kInner, y, 160, kRow, {{label, kGrey}});
      page.view.boxes.push_back({kBar, y + 3, kBarWidth, 22, "#1A2636"});
      if (now > 1)
        page.view.boxes.push_back({kBar, y + 3, width(now), 22, colored});
      if (now < 1)
        page.view.boxes.push_back({kBar, y + 3, width(1), 22, "#7A4A4A"});
      page.view.boxes.push_back({kBar, y + 3, width(std::min(1.0, now)), 22, "#4A6484"});
      page.view.boxes.push_back({kBar + width(needed) - 1, y - 2, 3, 32, "#FFFFFF"});
      page.Line(kBar + kBarWidth + 16, y, kNumbers, kRow,
                {{result.won ? "im Kampf 100 % · "
                             : "im Kampf 100 % · nötig " + battle_holodeck::detail::Percent(needed, true) + " · "},
                 {(at_most ? "höchstens " : "jetzt ") + battle_holodeck::detail::Percent(now), colored}});
      y += kRow + 10;
    };
    if (result.won) {
      const auto grade = [](double now) { return now > 1.0005 ? kGreen : now < 0.9995 ? kRed : ""; };
      bar("Dein Schaden", result.damage, 1, result.damage_at_most, grade(result.damage));
      bar("Dein Schutz", result.protection, 1, result.protection_at_most, grade(result.protection));
      if (result.loss_before > 0) {
        // Less is better here: what is saved green, what is lost on top dark red.
        const auto most  = std::max(result.loss_before, result.loss) * 1.15;
        const auto width = [&](double of) { return kBarWidth * static_cast<float>(of / most); };
        const bool less  = result.loss < result.loss_before * 0.9995;
        const bool more  = result.loss > result.loss_before * 1.0005;
        page.Line(kInner, y, 160, kRow, {{"Hüllenverlust", kGrey}});
        page.view.boxes.push_back({kBar, y + 3, kBarWidth, 22, "#1A2636"});
        if (more)
          page.view.boxes.push_back({kBar, y + 3, width(result.loss), 22, "#7A4A4A"});
        if (less)
          page.view.boxes.push_back({kBar, y + 3, width(result.loss_before), 22, "#2E6B45"});
        page.view.boxes.push_back({kBar, y + 3, width(std::min(result.loss, result.loss_before)), 22, "#4A6484"});
        page.view.boxes.push_back({kBar + width(result.loss_before) - 1, y - 2, 3, 32, "#FFFFFF"});
        page.Line(kBar + kBarWidth + 16, y, kNumbers, kRow,
                  {{"im Kampf " + Short(result.loss_before) + " · "},
                   {(less ? "ab " : "jetzt ") + Short(result.loss), less ? kGreen : more ? kRed : ""}});
        y += kRow + 10;
      }
    } else {
      bar("Dein Schaden", result.damage, result.needed, result.damage_at_most, color(result));
      bar("Dein Schutz", result.protection, result.protection_needed, result.protection_at_most,
          result.protection >= result.protection_needed ? kGreen : kRed);
    }
    for (const auto& [label, text] : {std::pair("Dafür brauchst du: ", &result.price),
                                      std::pair("Das gibst du auf: ", &result.given_up),
                                      std::pair("Eingerechnet: ", &result.counted),
                                      std::pair("Bringt hier nichts: ", &result.useless),
                                      std::pair("Wirkt, aber ohne Zahl: ", &result.left_out),
                                      std::pair("", &result.note)})
      if (!text->empty())
        y += page.Wrapped(kInner, y, kInnerWidth, label + *text, kGrey);
    y += 12;
    page.view.boxes[back]     = {kPadding, start, kLine, y - start, "#0D1829"};
    page.view.boxes[back + 1] = {kPadding, start, 5, y - start, color(result)};
    return y;
  }
} // namespace detail

// The advisor's window: who fought whom, the tabs, and the open tab's page. Its first boxes are the tabs, in order.
// `crew` and `stage` are null while the player's officers are not known.
inline battle_summary::View Window(const Summary& summary, const Diagnosis& diagnosis, const Crew* crew = nullptr,
                                   Tab tab = Tab::kDiagnosis, const battle_holodeck::Stage* stage = nullptr,
                                   bool analysis = false)
{
  using namespace battle_summary;
  using namespace detail;
  const auto& player = summary.sides[0];
  const auto& enemy  = summary.sides[1];

  Page  page;
  float y = 18;
  page.Line(kPadding, y, 1200, 40, {{"Kampfberater", "", false, true}});
  y += 40;
  const auto result = player.result == "SIEG" ? "Sieg" : player.result == "NIEDERLAGE" ? "Niederlage" : player.result;
  page.Line(kPadding, y, kWindowWidth - 2 * kPadding, kRow,
            {{enemy.name, kGrey, true},
             {" (" + enemy.level + ") · ", kGrey},
             {player.ship, kGrey, true},
             {" · " + result + " vom " + summary.time.substr(0, summary.time.find(' ')), kGrey}});
  y += kRow + 12;
  for (size_t i = 0; i < kTabs.size(); ++i) {
    const bool open = i == static_cast<size_t>(tab);
    page.view.boxes.push_back({kPadding + 206 * static_cast<float>(i), y, 200, 42, open ? "#21457A" : "#14233A"});
    page.Line(kPadding + 206 * static_cast<float>(i), y, 200, 42, {{kTabs[i], open ? "" : kGrey}});
    if (static_cast<Tab>(i) == Tab::kCrew)
      page.view.texts.back().runs.push_back({.text = "  BETA", .color = kAmber, .small = true});
    page.view.texts.back().centre = true;
  }
  y += 42;
  page.view.boxes.push_back({kPadding, y, kWindowWidth - 2 * kPadding, 2, "#21457A"});
  y += 20;
  y = tab == Tab::kCrew       ? DrawCrew(page, crew, diagnosis.won, analysis, y)
      : tab == Tab::kHolodeck ? DrawHolodeck(page, stage, y)
                              : DrawDiagnosis(page, diagnosis, y);
  page.view.height = y + 14;
  return page.view;
}

// One line each for the log.
inline std::string Describe(const Crew& crew)
{
  std::string text = "infusion " + std::to_string(crew.infusion) + ", needed " + std::to_string(crew.needed);
  // Whether the officers' own attack, defense and health explain the bonuses of the report.
  text += crew.values || (crew.win && crew.win->values) ? ", own values counted" : ", own values open";
  for (const auto& member : crew.members)
    text += " | " + member.name + ": " + member.effect + ": " + member.verdict;
  for (const auto& tier : crew.tiers)
    text += " | ship tier " + std::to_string(tier.tier) + ": +" + std::to_string(tier.more) + " % damage, +"
            + std::to_string(tier.safer) + " % protection, " + tier.verdict
            + ", sure with: " + tier.sure;
  for (const auto& plan : crew.plans)
    text += " | " + plan.change + ": " + std::to_string(plan.infusion) + ", " + plan.verdict + ", " + plan.cost;
  for (const auto& candidate : crew.candidates)
    text += " | helps: " + candidate.name + ": " + candidate.effect + ": " + candidate.verdict;
  for (const auto& note : crew.notes)
    text += " | " + note;
  if (!crew.tech.empty())
    text += " | " + crew.tech;
  // Without the materials, which change all the time.
  if (crew.studies) {
    text += " | research, " + std::to_string(crew.studies->open) + " more without a number: " + crew.studies->verdict;
    for (const auto& study : crew.studies->top)
      text += " | research: " + study.name + " (" + study.tree + "), stage " + std::to_string(study.level + 1) + " of "
              + std::to_string(study.highest) + ": " + study.next + ", up to stage " + std::to_string(study.possible)
              + ": " + study.most;
  }
  if (crew.fittings) {
    text += " | fittings: " + crew.fittings->verdict;
    for (const auto& swap : crew.fittings->tech)
      text += " | tech: " + swap.place + ", " + swap.now + " -> " + swap.other + " (" + swap.where
              + "): " + swap.verdict + "; " + swap.reason;
    for (const auto& advice : crew.fittings->commanders)
      text += " | commander: " + advice.name + (advice.deployed ? "" : " (not deployed)") + ": " + advice.action + " ("
              + advice.detail + "): " + advice.verdict + "; " + advice.reason;
  }
  if (crew.win) {
    text += " | won: lost " + std::to_string(crew.win->loss) + " in " + std::to_string(crew.win->rounds) + " rounds, "
            + std::to_string(crew.win->fights) + " battles a hull of " + std::to_string(crew.win->hull)
            + (crew.win->full ? "" : " (not the full one)") + ", repairs " + std::to_string(crew.win->repair);
    for (const auto& row : crew.win->better)
      text += " | better: " + row.change + ": lost " + std::to_string(row.loss) + ", " + std::to_string(row.rounds)
              + " rounds, " + std::to_string(row.fights) + (row.sure ? " battles, surely" : " battles");
  }
  return text;
}

inline std::string Describe(const Diagnosis& diagnosis)
{
  std::string text = diagnosis.headline;
  for (const auto& finding : diagnosis.findings)
    text += " | " + finding.title + " " + finding.detail;
  text += " | hull after each round:";
  for (const auto left : diagnosis.hull_after)
    text += " " + battle_summary::PercentLeft(left, 100);
  return text;
}
} // namespace battle_advisor
