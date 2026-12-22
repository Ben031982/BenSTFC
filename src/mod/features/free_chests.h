#pragma once

// [ngo] free_chests: which of the shop's chests cost nothing, when they can be collected again, and when that is worth
// a notification. The logic without the game, so it can be tested; free_chests.cc reads the offers the game receives.

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace free_chests
{
// Chests locked for no longer than this, such as the ten minute ones, are never reported.
inline constexpr std::time_t kShortLock = 30 * 60;
// At most one notification in this time; what comes free in between is collected.
inline constexpr std::time_t kPause = 30 * 60;
// Chests claimed together come free within seconds of each other, so the newest is given this long before a
// notification counts them.
inline constexpr std::time_t kSettle = 60;

// A free chest as the shop lists it.
struct Chest {
  int64_t id = 0;
  // How often it can be collected now; 0 while it is locked or used up, negative without a limit.
  int32_t uses = 0;
  // When its lock ends and when the offer ends; 0 for none.
  std::time_t from  = 0;
  std::time_t until = 0;
};

// Whether `chest` can be collected at `now`. A lock that has run out counts, as the shop is not sent again by then.
inline bool Free(const Chest& chest, std::time_t now)
{ return chest.from <= now && (chest.until == 0 || now < chest.until) && (chest.uses != 0 || chest.from != 0); }

// "2 kostenlose Truhen liegen im Shop bereit." German text.
inline std::string Body(size_t count)
{
  return count == 1 ? std::string("Eine kostenlose Truhe liegt im Shop bereit.")
                    : std::to_string(count) + " kostenlose Truhen liegen im Shop bereit.";
}

class Watch
{
public:
  // The chests seen locked for longer than kShortLock at least once. The shop does not say how long a chest's lock
  // is, only when it ends, so this is what tells a daily chest from a ten minute one. Kept in a file.
  std::set<int64_t> long_locked;

  // Takes in the free chests of one answer. True when `long_locked` grew. An answer after a purchase may list only
  // some chests, so one with at least half as many as known is taken as the whole list and drops the others.
  bool Take(const std::vector<Chest>& chests, std::time_t now)
  {
    if (chests.size() * 2 >= chests_.size())
      chests_.clear();
    bool learned = false;
    for (const auto& chest : chests) {
      chests_[chest.id] = chest;
      if (chest.from <= now)
        continue;
      // Collected: it is news again once this lock ends.
      told_.erase(chest.id);
      if (chest.from - now > kShortLock)
        learned |= long_locked.insert(chest.id).second;
    }
    return learned;
  }

  // The long-locked chests that can be collected at `now`.
  std::vector<Chest> Ready(std::time_t now) const
  {
    std::vector<Chest> ready;
    for (const auto& [id, chest] : chests_)
      if (long_locked.contains(id) && Free(chest, now))
        ready.push_back(chest);
    return ready;
  }

  // Whether `ready` holds a chest not told of yet, the last notification is long enough ago, and no further chest is
  // about to come free.
  bool Due(const std::vector<Chest>& ready, std::time_t now) const
  {
    if (now - sent_ < kPause
        || std::ranges::all_of(ready, [&](const Chest& chest) { return told_.contains(chest.id); }))
      return false;
    return std::ranges::none_of(chests_, [&](const auto& entry) {
      const auto& chest = entry.second;
      return long_locked.contains(chest.id) && chest.from > now - kSettle && chest.from <= now + kSettle;
    });
  }

  // `ready` was sent at `now`.
  void Told(const std::vector<Chest>& ready, std::time_t now)
  {
    sent_ = now;
    for (const auto& chest : ready)
      told_.insert(chest.id);
  }

  size_t Known() const
  { return chests_.size(); }

private:
  std::map<int64_t, Chest> chests_;
  std::set<int64_t>        told_;
  std::time_t              sent_ = 0;
};
} // namespace free_chests
