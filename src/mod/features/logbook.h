#pragma once

// The statistics' tab "Logbuch": a game day or a week of the day book told in a few sentences. The logic without the
// game, so it can be tested; session_stats.cc draws it. German text; *stars* mark what stands out.

#include "features/battle_stats.h"
#include "features/lifetime_stats.h"
#include "features/session_stats.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace logbook
{
using session_stats::Day;
using session_stats::Group;

// What came in most, by one name, and where more than half of it came from.
struct Loot {
  std::string                          text;
  int64_t                              amount = 0;
  std::optional<session_stats::Source> source;
};

struct Tile {
  std::string label;
  std::string value;
};

struct Entry {
  std::string              title;
  std::string              sub;
  // A week's numbers.
  std::vector<Tile>        tiles;
  std::vector<std::string> lines;
  std::string              closing;
};

// --- Words ---

inline std::string Times(int64_t count)
{
  constexpr std::array<std::string_view, 13> kWords{"keinmal",  "einmal",   "zweimal",  "dreimal", "viermal",
                                                    "fünfmal",  "sechsmal", "siebenmal", "achtmal", "neunmal",
                                                    "zehnmal",  "elfmal",   "zwölfmal"};
  return count >= 0 && count < static_cast<int64_t>(kWords.size()) ? std::string(kWords[static_cast<size_t>(count)])
                                                                   : battle_stats::Number(count) + "-mal";
}

inline std::string_view WeekdayName(int64_t day)
{
  constexpr std::array<std::string_view, 7> kNames{"Montag",  "Dienstag", "Mittwoch", "Donnerstag",
                                                   "Freitag", "Samstag",  "Sonntag"};
  return kNames[static_cast<size_t>(((day + 3) % 7 + 7) % 7)];
}

inline std::string_view MonthName(int32_t month)
{
  constexpr std::array<std::string_view, 12> kNames{"Januar", "Februar", "März",      "April",   "Mai",      "Juni",
                                                    "Juli",   "August",  "September", "Oktober", "November",
                                                    "Dezember"};
  return kNames[static_cast<size_t>(std::clamp(month, 1, 12) - 1)];
}

// "2026.356": the year and the day in it.
inline std::string Stardate(int64_t day)
{
  const auto year = battle_stats::CivilFromDays(day).year;
  return std::format("{}.{:03}", year, day - battle_stats::DaysFromCivil(year, 1, 1) + 1);
}

// "14. bis 20. Dezember 2026", with the month and the year twice where they differ.
inline std::string Dates(int64_t first, int64_t last)
{
  const auto from = battle_stats::CivilFromDays(first), to = battle_stats::CivilFromDays(last);
  auto       text = std::format("{}.", from.day);
  if (from.month != to.month)
    text += std::format(" {}", MonthName(from.month));
  if (from.year != to.year)
    text += std::format(" {}", from.year);
  return text + std::format(" bis {}. {} {}", to.day, MonthName(to.month), to.year);
}

// " · 3 Std. 10 Min. im Dienst", nothing for less than a minute.
inline std::string OnDuty(int64_t seconds)
{
  const auto hours = seconds / 3600, minutes = seconds % 3600 / 60;
  if (hours == 0 && minutes == 0)
    return {};
  std::string text;
  if (hours > 0)
    text += std::format(" {} Std.", hours);
  if (minutes > 0)
    text += std::format(" {} Min.", minutes);
  return " ·" + text + " im Dienst";
}

// One of `variants`, always the same one for a day and a place in the text, so a past day keeps its words.
inline std::string_view Pick(int64_t day, uint32_t place, std::initializer_list<std::string_view> variants)
{
  auto mixed = static_cast<uint64_t>(day) * 0x9E3779B97F4A7C15ull + (uint64_t{place} + 1) * 0xBF58476D1CE4E5B9ull;
  mixed      = (mixed ^ (mixed >> 31)) * 0x94D049BB133111EBull;
  mixed ^= mixed >> 29;
  return variants.begin()[mixed % variants.size()];
}

// A variant with its {0}, {1} filled in.
template <typename... Args> std::string Fill(std::string_view text, const Args&... args)
{ return std::vformat(text, std::make_format_args(args...)); }

inline void Say(std::string& paragraph, std::string_view sentence)
{
  if (sentence.empty())
    return;
  if (!paragraph.empty())
    paragraph += ' ';
  paragraph += sentence;
}

inline void Add(std::vector<std::string>& lines, std::string line)
{
  if (!line.empty())
    lines.push_back(std::move(line));
}

// --- What stands out ---

// The enemies of a group, as in "wir trafen auf ..." and as the first word; empty for raids, armadas and stations.
inline std::string_view Foes(Group group)
{
  switch (group) {
  case Group::kMirror:
    return "Schiffe aus dem Spiegeluniversum";
  case Group::kPolaron:
    return "Polaron-Prototypen";
  case Group::kFaction:
    return "Gruppierungsfeinde";
  case Group::kAugment:
    return "Augmente";
  case Group::kBorg:
    return "Borg-Schiffe";
  case Group::kSwarm:
    return "Schwarmschiffe";
  case Group::kHostile:
    return "gewöhnliche Feinde";
  case Group::kPlayer:
    return "andere Spieler";
  default:
    return "";
  }
}

// The group fought most of those with a name; nothing when there was none.
inline std::optional<Group> TopFoes(const session_stats::Counts& counts)
{
  std::optional<Group> top;
  for (size_t i = 0; i < session_stats::kGroups; ++i) {
    const auto group = static_cast<Group>(i);
    if (!Foes(group).empty() && counts[group].battles > (top ? counts[*top].battles : 0))
      top = group;
  }
  return top;
}

inline std::string_view From(session_stats::Source source)
{
  using enum session_stats::Source;
  switch (source) {
  case kRaid:
    return "aus Raids";
  case kPvp:
    return "aus Kämpfen gegen Spieler";
  case kPve:
    return "aus Kämpfen gegen Feinde";
  case kEvent:
    return "aus Events";
  case kRefinery:
    return "aus der Raffinerie";
  case kChest:
    return "aus Kisten";
  default:
    return "";
  }
}

// The resource that came in most. Only ones with a German name of the mod's: the others would show an internal id.
inline Loot BestLoot(const Day& day, const std::function<session_stats::Label(int64_t)>& label_of)
{
  std::map<int64_t, std::string> keys;
  std::map<std::string, Loot>    sums;
  for (const auto& [id, amount] : day.gained) {
    const auto label = label_of(id);
    if (label.reputation || !label.known || amount <= 0)
      continue;
    keys[id]  = label.key;
    auto& sum = sums[label.key];
    sum.text  = label.text;
    sum.amount += amount;
  }
  Loot        best;
  std::string key;
  for (const auto& [name, sum] : sums)
    if (sum.amount > best.amount) {
      best = sum;
      key  = name;
    }
  for (size_t i = 0; i < session_stats::kSources; ++i) {
    int64_t part = 0;
    for (const auto& [id, amount] : day.sources[i])
      if (const auto found = keys.find(id); found != keys.end() && found->second == key)
        part += amount;
    if (part > best.amount / 2)
      best.source = static_cast<session_stats::Source>(i);
  }
  return best;
}

// The own ships destroyed, most often first. Ones whose name the game no longer told come last, without a name.
inline std::vector<std::pair<std::string, int32_t>> LostShips(const Day& day)
{
  std::vector<std::pair<std::string, int32_t>> ships;
  int32_t                                      unnamed = 0;
  for (const auto& [name, count] : day.lost)
    if (name == "Unbekanntes Schiff")
      unnamed += count;
    else
      ships.emplace_back(name, count);
  std::ranges::stable_sort(ships, [](const auto& a, const auto& b) { return a.second > b.second; });
  if (unnamed > 0)
    ships.emplace_back("", unnamed);
  return ships;
}

inline std::string LostText(const Day& day)
{
  const auto ships = LostShips(day);
  if (ships.empty())
    return {};
  const auto& [name, count] = ships.front();
  if (name.empty())
    return count == 1 ? "Ein eigenes Schiff wurde zerstört."
                      : std::format("{} eigene Schiffe wurden zerstört.", battle_stats::Number(count));
  if (ships.size() == 1)
    return std::format("*{}* wurde {} zerstört.", name, Times(count));
  // Up to three by name.
  std::vector<std::string> parts;
  int32_t                  rest = 0;
  for (const auto& [ship, times] : ships)
    if (parts.size() < 3 && !ship.empty())
      parts.push_back(times == 1 ? std::format("*{}*", ship) : std::format("*{}* ({})", ship, Times(times)));
    else
      rest += times;
  if (rest > 0)
    parts.push_back(rest == 1 ? "ein weiteres Schiff" : std::format("{} weitere", battle_stats::Number(rest)));
  std::string text = "Zerstört wurden ";
  for (size_t i = 0; i < parts.size(); ++i)
    text += (i == 0 ? "" : i + 1 == parts.size() ? " und " : ", ") + parts[i];
  return text + ".";
}

inline std::string StationText(const Day& day)
{
  const auto& tally = day.counts[battle_stats::Kind::kStation];
  return tally.battles > 0 ? std::format("Unsere Station wurde {} angegriffen.", Times(tally.battles)) : std::string();
}

inline std::string ReputationText(int64_t net)
{
  if (net == 0)
    return {};
  return std::format("{} Rufpunkte {}", session_stats::Short(net < 0 ? -net : net),
                     net > 0 ? "dazugewonnen" : "verloren");
}

// Whether there is anything to tell of a day.
inline bool Told(const Day& day)
{ return day.counts.total.battles > 0 || day.Detailed(); }

// --- A day ---

// `running` for today. `reset` is the hour the game day starts at.
inline Entry DayEntry(int64_t index, const Day& day, const Loot& loot, int32_t reset, bool running)
{
  using battle_stats::Number;
  const auto date    = battle_stats::CivilFromDays(index);
  const auto battles = day.counts.total.battles, wins = day.counts.total.wins;
  const auto pick    = [&](uint32_t place, std::initializer_list<std::string_view> variants) {
    return Pick(index, place, variants);
  };
  Entry entry;
  entry.title = "Computerlogbuch des Captains";
  entry.sub   = std::format("Sternzeit {} · {}, {}. {}{}", Stardate(index), WeekdayName(index), date.day,
                            MonthName(date.month), OnDuty(day.seconds));
  if (!Told(day)) {
    entry.lines.push_back(running ? "Noch gibt es nichts zu berichten." : "Keine Einträge an diesem Tag.");
    return entry;
  }

  std::string text;
  if (battles == 0)
    text = pick(0, {"Die Waffen blieben kalt.", "Keine Feindberührung.", "Ein Tag ohne Gefechte."});
  else if (battles < 20)
    text = pick(0, {"Ein ruhiger Tag.", "Wenig los im Quadranten.", "Ruhige Fahrt."});
  else if (battles < 200)
    text = pick(0, {"Ein Tag im Dienst der Flotte.", "Die Mannschaft war im Einsatz.",
                    "Kurs gehalten, Feinde gefunden."});
  else if (battles < 1000)
    text = pick(0, {"Ein kampfreicher Tag.", "Roter Alarm war Alltag.", "Die Phaserbänke kamen kaum zur Ruhe."});
  else
    text = pick(0, {"Ein Tag für die Geschichtsbücher.", "Dauerfeuer aus allen Phaserbänken.",
                    "So viel Gefechtsalarm gibt es selten."});
  const auto fights = Number(battles), won = Number(wins);
  if (battles == 1)
    Say(text, wins == 1 ? "Wir haben *ein Gefecht* geführt und gewonnen."
                        : "Wir haben *ein Gefecht* geführt und verloren.");
  else if (battles > 1 && wins == battles)
    Say(text, Fill(pick(1, {"Wir haben *{0} Gefechte* geführt und *alle gewonnen*.",
                            "*{0} Gefechte*, keine einzige Niederlage.",
                            "Aus *{0} Gefechten* gingen wir jedes Mal als Sieger hervor."}),
                   fights));
  else if (battles > 1 && wins < 2)
    Say(text, std::format("Wir haben *{} Gefechte* geführt und {} davon gewonnen.", fights,
                          wins == 0 ? "keines" : "eines"));
  else if (battles > 1)
    Say(text, Fill(pick(1, {"Wir haben *{0} Gefechte* geführt und *{1} davon gewonnen*.",
                            "*{0} Gefechte* stehen im Protokoll, *{1} davon* endeten mit einem Sieg.",
                            "Von *{0} Gefechten* haben wir *{1} gewonnen*."}),
                   fights, won));
  if (const auto foes = TopFoes(day.counts); foes && day.counts[*foes].battles > 1) {
    const auto name  = Foes(*foes);
    const auto times = Times(day.counts[*foes].battles);
    Say(text, Fill(pick(2, {"Am häufigsten trafen wir auf {0}, {1}.", "Meist ging es gegen {0}, {1}."}), name, times));
  }
  Add(entry.lines, std::move(text));

  text.clear();
  const auto   busiest = std::ranges::max_element(day.hours);
  const auto   in_hour = *busiest;
  if (in_hour >= 10 && in_hour < battles) {
    const auto from   = (reset + static_cast<int32_t>(busiest - day.hours.begin())) % 24, to = from + 1;
    const auto number = Number(in_hour);
    text = Fill(pick(3, {"Zwischen {0} und {1} Uhr war am meisten los: {2} Gefechte in einer Stunde.",
                         "Die stärkste Stunde lag zwischen {0} und {1} Uhr, mit {2} Gefechten."}),
                from, to, number);
  }
  if (const auto raids = day.counts[battle_stats::Kind::kRaid].battles; raids == 1)
    Say(text, "Ein *Raid* ging auf unser Konto.");
  else if (raids > 1)
    Say(text, Fill(pick(4, {"*{0} Raids* gingen auf unser Konto.", "Wir haben *{0} Raids* geführt."}), Number(raids)));
  Add(entry.lines, std::move(text));

  text = LostText(day);
  Say(text, StationText(day));
  Add(entry.lines, std::move(text));

  text.clear();
  if (loot.amount > 0) {
    const auto amount = session_stats::Short(loot.amount);
    text = Fill(pick(5, {"In die Lager kamen *{0} {1}*", "Größte Beute: *{0} {1}*"}), amount, loot.text);
    if (loot.source && !From(*loot.source).empty())
      text += std::format(", das meiste davon {}", From(*loot.source));
    text += '.';
  }
  if (day.chests == 1)
    Say(text, "Wir haben eine Kiste geöffnet.");
  else if (day.chests > 1)
    Say(text, std::format("Wir haben {} Kisten geöffnet.", Number(day.chests)));
  if (const auto reputation = ReputationText(day.Reputation()); !reputation.empty())
    Say(text, std::format("Bei den Fraktionen haben wir {}.", reputation));
  Add(entry.lines, std::move(text));

  if (!day.Detailed())
    entry.lines.push_back("Die Mod lief an diesem Tag nicht mit, deshalb sind nur die Kämpfe bekannt.");
  entry.closing = running ? "Der Tag ist noch nicht zu Ende. Logbuch wird fortgesetzt."
                          : std::string(pick(6, {"Die Mannschaft hat sich die Ruhe verdient. Logbuch Ende.",
                                                 "Alle Systeme bereit für morgen. Logbuch Ende.",
                                                 "Schicht beendet, Schiff gesichert. Logbuch Ende."}));
  return entry;
}

// --- A week ---

// The change against the week before in words; empty when that week is not known (`before` 0).
inline std::string Change(int64_t battles, int64_t before)
{
  if (before <= 0 || battles <= 0)
    return {};
  const auto percent = std::llround(static_cast<double>(battles - before) * 100 / static_cast<double>(before));
  if (percent == 0)
    return "Das sind etwa so viele wie in der Woche davor.";
  return std::format("Das sind *{} % {} Gefechte* als in der Woche davor.", battle_stats::Number(std::abs(percent)),
                     percent > 0 ? "mehr" : "weniger");
}

// The battles of the week that starts at `first`, from the day book and, for days it dropped, from the lifetime file
// (null when that cannot be read). 0 when the mod does not know the week from its first day on.
inline int64_t WeekBattles(const session_stats::Book& book, const lifetime_stats::Archive* archive, int64_t first)
{
  const auto known = [&](int64_t day) {
    return (!book.Days().empty() && book.Days().begin()->first <= day)
           || (archive && !archive->Lines().empty() && archive->Lines().begin()->first <= day);
  };
  if (!known(first))
    return 0;
  int64_t battles = 0;
  for (int64_t day = first; day < first + 7; ++day)
    if (const auto found = book.Days().find(day); found != book.Days().end())
      battles += found->second.counts.total.battles;
    else if (archive)
      if (const auto line = archive->Lines().find(day); line != archive->Lines().end())
        battles += line->second.counts.total.battles;
  return battles;
}

// The week that starts at `first` with its seven days. `before` are the battles of the week before, 0 when not known;
// `running` for this week.
inline Entry WeekEntry(int64_t first, const std::vector<Day>& days, const Loot& loot, int64_t before, bool running)
{
  using battle_stats::Number;
  const auto last = first + 6;
  Day        sum;
  int64_t    told = 0, best = 0;
  size_t     strongest = 0, fought = 0;
  for (size_t i = 0; i < days.size(); ++i) {
    sum += days[i];
    told += Told(days[i]);
    const auto battles = days[i].counts.total.battles;
    fought += battles > 0;
    if (battles > best) {
      best      = battles;
      strongest = i;
    }
  }
  const auto& total = sum.counts.total;
  Entry       entry;
  entry.title = running ? "Logbuch: Diese Woche" : "Logbuch: Letzte Woche";
  entry.sub   = std::format("{} · Sternzeit {} bis {}{}", Dates(first, last), Stardate(first), Stardate(last),
                            OnDuty(sum.seconds));
  if (told == 0) {
    entry.lines.push_back(running ? "Noch gibt es nichts zu berichten." : "Keine Einträge in dieser Woche.");
    return entry;
  }
  // Rounded down, so 100 % means every one.
  entry.tiles = {{"GEFECHTE", Number(total.battles)},
                 {"SIEGE", total.battles > 0 ? std::format("{} %", int64_t{total.wins} * 100 / total.battles) : "-"},
                 {"RAIDS", Number(sum.counts[battle_stats::Kind::kRaid].battles)},
                 {"VERLUSTE", Number(sum.Lost())}};

  auto text = told == 1 ? std::string("Ein Tag im Einsatz") : told == 7 ? std::string("Sieben Tage im Einsatz")
                                                                        : std::format("{} Tage im Einsatz", told);
  if (total.battles == 0)
    text += ", kein Gefecht.";
  else
    text += std::format(", *{}*, {}.", total.battles == 1 ? "ein Gefecht" : Number(total.battles) + " Gefechte",
                        total.wins == total.battles ? "alle gewonnen"
                        : total.wins == 1           ? "ein Sieg"
                        : total.wins == 0           ? "kein Sieg"
                                                    : Number(total.wins) + " Siege");
  if (!running)
    Say(text, Change(total.battles, before));
  Add(entry.lines, std::move(text));
  if (fought > 1)
    entry.lines.push_back(std::format("*Stärkster Tag:* {} mit {} Gefechten.",
                                      WeekdayName(first + static_cast<int64_t>(strongest)), Number(best)));
  if (const auto foes = TopFoes(sum.counts); foes && sum.counts[*foes].battles > 1)
    entry.lines.push_back(
        std::format("*Lieblingsgegner:* {}, {} getroffen.", Foes(*foes), Times(sum.counts[*foes].battles)));
  if (const auto lost = LostText(sum); !lost.empty())
    entry.lines.push_back("*Sorgenkind:* " + lost);
  if (const auto station = sum.counts[battle_stats::Kind::kStation].battles; station > 0)
    entry.lines.push_back(std::format("*Station:* {} angegriffen.", Times(station)));
  if (loot.amount > 0) {
    text = std::format("*Größte Beute:* {} {}", session_stats::Short(loot.amount), loot.text);
    if (loot.source && !From(*loot.source).empty())
      text += std::format(", das meiste davon {}", From(*loot.source));
    entry.lines.push_back(text + ".");
  }
  if (sum.chests > 0)
    entry.lines.push_back(std::format("*Kisten:* {} geöffnet.", Number(sum.chests)));
  if (const auto reputation = ReputationText(sum.Reputation()); !reputation.empty())
    entry.lines.push_back(std::format("*Ruf:* {}.", reputation));
  entry.closing = running ? "Die Woche läuft noch. Logbuch wird fortgesetzt."
                          : std::string(Pick(first, 7, {"Kurs auf die nächste Woche. Energie.",
                                                        "Neue Woche, neuer Kurs. Logbuch Ende.",
                                                        "Der Quadrant wartet nicht. Logbuch Ende."}));
  return entry;
}

// --- The list ---

struct Item {
  // What a click opens: a game day, or one of the weeks.
  int64_t     key = 0;
  std::string label;
  std::string side;
};
// No game day; the day's numbers are large.
inline constexpr int64_t kToday = 0, kThisWeek = -1, kLastWeek = -2;

inline std::string DaysText(int64_t count)
{ return count == 1 ? "1 Tag" : std::format("{} Tage", count); }

// Today, always, then the days before it with something to tell, the latest first.
inline std::vector<Item> DayItems(const session_stats::Book& book, int64_t today)
{
  std::vector<Item> items{{kToday, "Heute", session_stats::DayLabel(today)}};
  for (int64_t day = today - 1; day > today - session_stats::Book::kKeptDays; --day)
    if (Told(book.Of(day)))
      items.push_back({day, day == today - 1 ? std::string("Gestern") : std::string(WeekdayName(day)),
                       session_stats::DayLabel(day)});
  return items;
}

inline std::vector<Item> WeekItems(const session_stats::Book& book, int64_t today)
{
  const auto monday = battle_stats::WeekStart(today);
  const auto told   = [&](int64_t first) {
    int64_t count = 0;
    for (int64_t day = first; day < first + 7; ++day)
      count += Told(book.Of(day));
    return DaysText(count);
  };
  return {{kThisWeek, "Diese Woche", told(monday)}, {kLastWeek, "Letzte Woche", told(monday - 7)}};
}

// "*bold* text" in pieces, for a drawing without rich text.
inline std::vector<std::pair<std::string, bool>> Pieces(std::string_view text)
{
  std::vector<std::pair<std::string, bool>> pieces;
  bool                                      bold = false;
  while (true) {
    const auto at = text.find('*');
    if (at != 0 && !text.empty())
      pieces.emplace_back(text.substr(0, at), bold);
    if (at == std::string_view::npos)
      return pieces;
    text.remove_prefix(at + 1);
    bold = !bold;
  }
}

// The same as rich text for the game's labels.
inline std::string Rich(std::string_view text)
{
  std::string rich;
  for (const auto& [piece, bold] : Pieces(text))
    rich += bold ? "<b><color=#FFFFFF>" + piece + "</color></b>" : piece;
  return rich;
}
} // namespace logbook
