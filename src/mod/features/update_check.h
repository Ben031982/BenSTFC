#pragma once

// [ngo] update_check: what the mod makes of GitHub's answers about the NGO fork's releases. update_check.cc asks.

#include <algorithm>
#include <string>
#include <string_view>

namespace update_check
{
// A newer NGO release.
struct Release {
  // Its tag, such as "v1.1.12.0-ngo.1".
  std::string tag;
  // Its page on GitHub.
  std::string url;
};

// The fork whose releases are checked.
constexpr std::string_view kRepository  = "Ben031982/BenSTFC";
constexpr std::string_view kReleasesUrl = "https://github.com/Ben031982/BenSTFC/releases";

// GitHub's comparison from this build's commit to the release: "ahead" means the release has commits this build
// lacks. "identical" and "behind" are this release or a newer test build; "diverged" is a test build off to the side,
// which gets no hint either.
inline bool ReleaseIsNewer(std::string_view status)
{ return status == "ahead"; }

// The commit CI stamps into a build, abbreviated. Local builds carry none and never check.
inline bool StampedCommit(std::string_view hash)
{
  return hash.size() >= 7 && hash.size() <= 40
         && std::ranges::all_of(hash, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// A release tag that may go into a request path and on screen.
inline bool PlainTag(std::string_view tag)
{
  return !tag.empty() && tag.size() <= 64 && std::ranges::all_of(tag, [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-'
           || c == '_';
  });
}

// The release page to open: GitHub's own link when it is one, else the release list.
inline std::string ReleasePage(std::string_view url)
{
  constexpr std::string_view kPrefix = "https://github.com/Ben031982/BenSTFC/releases/";
  const bool plain = url.starts_with(kPrefix) && std::ranges::none_of(url, [](char c) {
    return c <= ' ' || c == '"' || c == '\'' || c == '<' || c == '>' || c == '\\' || c == 127;
  });
  return std::string(plain ? url : kReleasesUrl);
}

// The loading screen tip, with rich text or without. German text.
inline std::string TipText(const Release& release, bool rich)
{
  if (!rich)
    return "NGO-Mod: Neue Version " + release.tag + " verfügbar. Download über ALT-E oder auf GitHub.";
  return "<color=#FFC857><b>NGO-Mod: Neue Version " + release.tag
         + " verfügbar.</b></color> Download über ALT-E oder auf GitHub.";
}
} // namespace update_check
