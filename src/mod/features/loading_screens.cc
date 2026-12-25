// The mod's loading screens, from [graphics] loader_*: the login background and logos, the transition screen between
// sections, and the loading tips. They share the embedded images and reset together when the game reloads. Also
// [graphics] transition_time, which shortens the blur around a change of section.

#include "config.h"
#include "features/features.h"
#include "features/defense_schedule.h"
#include "features/game_language.h"
#include "file.h"
#include "version.h"

#include "game/loading.h"
#include "game/ui.h"

#include <il2cpp/hook.h>
#include <il2cpp/il2cpp.h>
#include <spdlog/spdlog.h>
#include <unity/ui.h>

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Generated into the Zig build cache from assets/ (or -Dbg_image).
#include "embedded_cc_logo_image.h"
#include "embedded_loading_image.h"
#ifdef NGO_WAR
#include "embedded_war_image.h"
#endif
#include "embedded_logo_image.h"

namespace
{
void ShowSprite(unity::Image* image, unity::Sprite* sprite, bool preserve_aspect)
{
  image->SetSprite(sprite);
  image->SetColor({1.0f, 1.0f, 1.0f, 1.0f});
  image->SetType(unity::Image::Type::Simple);
  image->SetPreserveAspect(preserve_aspect);
  image->SetRaycastTarget(false);
}

void HideImage(unity::Image* image)
{
  if (image)
    image->SetColor({0.0f, 0.0f, 0.0f, 0.0f});
}

// Decodes `data` into `asset` unless it is still loaded; warns on every failed decode.
unity::ImageAsset* LoadScreenImage(unity::ImageAsset& asset, const uint8_t* data, size_t size, const char* name)
{
  if (asset.Load(data, size))
    return &asset;
  spdlog::warn("[LoadingScreens] could not load the {} image", name);
  return nullptr;
}

struct ScreenImages {
  unity::ImageAsset background, logo, community_logo;

  // The configured loader_image, or the embedded one when it is unset or unreadable: the NGO War Edition's while
  // [ngo] war_mode is on (read once, so a change shows from the next start). Called from hooks, so it never throws.
  unity::ImageAsset* Background()
  {
    if (background.Texture())
      return &background;
    // loader_image is UTF-8; File::FromUtf8 keeps Windows from reading it in the ANSI code page.
    const auto      path = File::FromUtf8(Config::Get().graphics.loader_image);
    std::error_code error;
    if (!path.empty() && std::filesystem::exists(path, error)) {
      std::ifstream        file(path, std::ios::binary);
      std::vector<uint8_t> data(std::istreambuf_iterator<char>(file), {});
      if (!data.empty() && LoadScreenImage(background, data.data(), data.size(), "custom loading background"))
        return &background;
    }
#ifdef NGO_WAR
    if (Config::Get().ui.war_mode
        && LoadScreenImage(background, g_embeddedWarImage, g_embeddedWarImage_SIZE, "war mode loading background"))
      return &background;
#endif
    return LoadScreenImage(background, g_embeddedLoadingImage, g_embeddedLoadingImage_SIZE,
                           "embedded loading background");
  }

  unity::ImageAsset* Logo()
  { return LoadScreenImage(logo, g_embeddedLogoImage, g_embeddedLogoImage_SIZE, "mod logo"); }

  unity::ImageAsset* CommunityLogo()
  { return LoadScreenImage(community_logo, g_embeddedCCLogoImage, g_embeddedCCLogoImage_SIZE, "community logo"); }
};
// Leaked on purpose: its GC handles must not be released by static destructors after the runtime is gone.
ScreenImages& screen_images = *new ScreenImages;

unity::GameObject* CreateOverlay(const char* name, unity::ImageAsset& asset, unity::Transform* parent,
                                 unity::Vector2 anchor_min, unity::Vector2 anchor_max, bool preserve_aspect,
                                 bool behind_siblings)
{
  auto* sprite    = parent ? asset.Sprite() : nullptr;
  auto* object    = sprite ? unity::GameObject::Create(name) : nullptr;
  auto* transform = object ? object->GetComponent<unity::Transform>() : nullptr;
  if (!transform)
    return nullptr;
  // Attached to the canvas root, so the overlay covers the whole screen.
  transform->SetParent(unity::CanvasRoot(parent), false);
  if (behind_siblings)
    transform->SetAsFirstSibling();

  // Adding a Graphic turns the plain Transform into a RectTransform.
  auto* image = object->AddComponent<unity::Image>();
  auto* rect  = image ? object->GetComponent<unity::RectTransform>() : nullptr;
  if (!rect)
    return nullptr;
  rect->Place(anchor_min, anchor_max, {0.5f, 0.5f}, {0.0f, 0.0f}, {0.0f, 0.0f});
  ShowSprite(image, sprite, preserve_aspect);
  return object;
}

enum class LogoCorner { kBottomLeft, kBottomRight };

// A logo in a bottom corner, laid out in pixels for a 1920-wide screen, then scaled to the real width and by
// loader_logo_scale. The overlay is placed purely by anchors, so the pixel box becomes fractions of the screen.
bool CreateLogo(const char* name, unity::ImageAsset* asset, unity::Transform* parent, LogoCorner corner)
{
  if (!asset || !parent)
    return false;

  // Screen can report 0 early in startup; fall back to a phone-sized screen.
  const auto  screen_width = unity::Screen::width(), screen_height = unity::Screen::height();
  const float width  = screen_width > 0 ? static_cast<float>(screen_width) : 1334.0f;
  const float height = screen_height > 0 ? static_cast<float>(screen_height) : 750.0f;

  const float scale       = width / 1920.0f * Config::Get().graphics.loader_logo_scale;
  const float logo_width  = 150.0f * scale;
  const float logo_height = logo_width * asset->AspectRatio();
  const float pad_x       = 30.0f * scale;
  const float pad_y       = 185.0f * scale;
  const float left        = corner == LogoCorner::kBottomLeft ? pad_x : width - pad_x - logo_width;

  return CreateOverlay(name, *asset, parent, {left / width, pad_y / height},
                       {(left + logo_width) / width, (pad_y + logo_height) / height}, true, false);
}

// The mod logo on the right, the community logo on the left.
struct ScreenLogos {
  bool logo           = false;
  bool community_logo = false;

  // Creates whichever is still missing.
  void Create(unity::Transform* parent)
  {
    logo = logo || CreateLogo("STFCModLogo", screen_images.Logo(), parent, LogoCorner::kBottomRight);
    community_logo =
        community_logo || CreateLogo("STFCCCLogo", screen_images.CommunityLogo(), parent, LogoCorner::kBottomLeft);
  }
};

// --- Login sequence ---

// The login screen's background image: the first child Image with a known background name, or else the first
// Image found at all, searching four levels deep.
unity::Image* FindLoginBackground(unity::Transform* transform, int depth, unity::Image*& first)
{
  static constexpr std::string_view kNames[] = {"Background", "BG",       "bg_image", "LoadingBackground",
                                                "LoginBG",    "SplashBG", "Image"};
  if (!transform || depth > 4)
    return nullptr;
  for (auto* child : transform->Children()) {
    auto* object = child ? child->gameObject() : nullptr;
    if (!object)
      continue;
    if (auto* image = object->GetComponent<unity::Image>()) {
      if (!first)
        first = image;
      if (std::ranges::contains(kNames, object->Name()))
        return image;
    }
    if (auto* found = FindLoginBackground(child, depth + 1, first))
      return found;
  }
  return nullptr;
}

void LoginSequence_Awake_Hook(auto original, LoginSequence* _this)
{
  original(_this);
  if (!Config::Get().graphics.loader_enabled)
    return;

  auto* background = screen_images.Background();
  auto* canvas     = background ? _this->mainCanvas() : nullptr;
  auto* root       = canvas ? canvas->transform() : nullptr;
  if (!root)
    return;

  unity::Image* first = nullptr;
  auto*         found = FindLoginBackground(root, 0, first);
  auto*         image = found ? found : first;
  if (!image)
    return;

#ifndef _USE_ORIGINAL_BG
  if (auto* sprite = background->Sprite()) {
    image->SetOverrideSprite(sprite);
    ShowSprite(image, sprite, false);
    image->SetVerticesDirty();
  }
#endif
  ScreenLogos{}.Create(image->transform());
}

// --- Loading tips ---

struct LoadingTip {
  const char* text;
  int32_t     weight;
};

constexpr LoadingTip kTipTexts[] = {
    {"Did you know? You can customize zoom presets, hotkeys, and UI scale in the community mod settings file to suit "
     "your playstyle.",
     15},
    {"The community mod supports custom loading screens and transition backgrounds for a better experience.", 10},
#if _WIN32
    {"Press F11 to switch between borderless full screen and windowed mode.", 15},
#endif
    {"Visit https://stfc.pro to track player rankings and stats across over 236,000 players and 114 servers in Star "
     "Trek Fleet Command.",
     50},
    {"Join the community Discord server to report bugs, request new features, and stay up to date with the latest mod "
     "releases and updates.",
     10},
};

// Each of [graphics] loader_tips, the defense tip and the announcement, weighed against the built-in tips above.
constexpr int32_t kOwnTipWeight          = 10;
constexpr int32_t kDefenseTipWeight      = 30;
constexpr int32_t kAnnouncementTipWeight = 40;
constexpr int32_t kUpdateTipWeight       = 40;

// The first loading screen of a session gets the leadership's announcement ([ui] announcements), else a newer NGO
// release ([ngo] update_check), else the next territory defense from [graphics] loader_defenses, else the welcome
// line. After that, loader_tips_game_share of the
// screens keep the game's own tip and the rest get one of ours by weight, never the same one twice in a row unless
// it is the only one.
struct TipPicker {
  struct Candidate {
    std::string key;
    std::string text;
    int32_t     weight;
  };

  bool         first_screen = true;
  std::string  last;
  std::mt19937 random{std::random_device{}()};

  // `rich` says whether the label shows rich text.
  std::optional<std::string> Next(bool rich)
  {
    const auto& graphics     = Config::Get().graphics;
    auto        defense      = defense_schedule::DefenseTip(ActiveDefenses(), std::time(nullptr));
    auto        announcement = AnnouncementTip(rich);
    auto        update       = UpdateTip(rich);
    if (std::exchange(first_screen, false)) {
      if (announcement)
        return std::move(*announcement);
      if (update)
        return std::move(*update);
      if (defense)
        return std::move(*defense);
      return Translate("Welcome to Star Trek Fleet Command, Supported by the Community Mod v{{version}}! Please check "
                       "our discord for the latest information!",
                       {{"version", VER_FILE_VERSION_STR VERSION_PATCH_STR}});
    }
    if (std::bernoulli_distribution(graphics.loader_tips_game_share)(random))
      return std::nullopt;

    std::vector<Candidate> candidates;
    if (!graphics.loader_tips_replace)
      for (size_t i = 0; i < std::size(kTipTexts); ++i)
        candidates.push_back({"mod" + std::to_string(i), std::string(Translate(kTipTexts[i].text)), kTipTexts[i].weight});
    for (size_t i = 0; i < graphics.loader_tips.size(); ++i)
      candidates.push_back({"own" + std::to_string(i), graphics.loader_tips[i], kOwnTipWeight});
    if (defense)
      candidates.push_back({"defense", std::move(*defense), kDefenseTipWeight});
    if (announcement)
      candidates.push_back({"announcement", std::move(*announcement), kAnnouncementTipWeight});
    if (update)
      candidates.push_back({"update", std::move(*update), kUpdateTipWeight});
    if (candidates.empty())
      return std::nullopt;

    std::vector<int32_t> weights;
    for (const auto& candidate : candidates)
      weights.push_back(candidate.key == last && candidates.size() > 1 ? 0 : candidate.weight);
    auto& picked = candidates[std::discrete_distribution<size_t>(weights.begin(), weights.end())(random)];
    last         = picked.key;
    return std::move(picked.text);
  }

  void Reset()
  {
    first_screen = true;
    last.clear();
  }
} tip_picker;

void LoadingTipViewController_SetRandomTipLocalisedText_Hook(auto original, LoadingTipViewController* _this)
{
  original(_this);
  if (!Config::Get().graphics.loader_tip_enabled)
    return;
  FollowGameLanguage();
  auto* label = _this->textMeshPro();
  if (!label)
    return;
  if (auto tip = tip_picker.Next(label->richText()))
    label->SetText(*tip);
}

// --- Transition screen ---

// What has been done to the current TransitionViewController. Its Unity objects are looked up again on each
// attempt rather than kept, since nothing roots them between hooks. A new controller or a reload starts over.
struct TransitionState {
  bool        customized = false;
  bool        overlay    = false;
  ScreenLogos logos;
} transition_screen;

// The transition background: _staticOverride, or the Image on BGContainer's first child (whose transform is
// returned in `box` so it can be stretched).
unity::Image* FindTransitionBackground(TransitionViewController* controller, unity::Transform*& box)
{
  if (auto* image = controller->staticOverride())
    return image;
  auto* root = controller->transform();
  if (!root)
    return nullptr;
  for (auto* child : root->Children()) {
    auto* object = child ? child->gameObject() : nullptr;
    if (!object || object->Name() != "BGContainer")
      continue;
    box          = child->childCount() > 0 ? child->GetChild(0) : nullptr;
    auto* inside = box ? box->gameObject() : nullptr;
    return inside ? inside->GetComponent<unity::Image>() : nullptr;
  }
  return nullptr;
}

// Moves the game logo to the top-right corner and the tip text below centre, out of the way of the background.
void ArrangeTransitionLayout(TransitionViewController* controller)
{
  auto* root = controller->transform();
  if (!root)
    return;
  for (auto* child : root->Children()) {
    auto* object = child ? child->gameObject() : nullptr;
    if (!object)
      continue;
    const auto name = object->Name();
    auto*      rect = object->GetComponent<unity::RectTransform>();
    if (rect && name == "LogoContainer")
      rect->Place({1.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 1.0f}, {586.0f, 248.0f}, {-20.0f, -20.0f});
    else if (rect && name == "LoadingTipsContainer")
      rect->Place({0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {1024.0f, 100.0f}, {0.0f, -320.0f});
  }
}

// Runs from Awake and again from AboutToShow until it succeeds.
void CustomizeTransition(TransitionViewController* controller)
{
  unity::Transform* box        = nullptr;
  auto*             background = FindTransitionBackground(controller, box);
  if (!background)
    return;
  auto* parent = box ? box : background->transform();

  // The canvas animation would fade our overlay; AboutToHide switches it back on for the hide animation.
  if (auto* animator = controller->animator())
    animator->SetEnabled(false);

  if (!Config::Get().graphics.loader_transition_black) {
#ifndef _USE_ORIGINAL_BG
    if (parent && !transition_screen.overlay)
      if (auto* image = screen_images.Background())
        transition_screen.overlay =
            CreateOverlay("STFCModBG", *image, parent, {0.0f, 0.0f}, {1.0f, 1.0f}, false, true) != nullptr;
    // Keep the game's background unless the replacement is fully attached, so a failure is visible but harmless.
    if (!transition_screen.overlay) {
      spdlog::warn("[TransitionScreen] the custom background is unavailable; keeping the game's");
      return;
    }
    HideImage(background);
    if (box) {
      box->As<unity::RectTransform>()->Place({0.0f, 0.0f}, {1.0f, 1.0f}, {0.5f, 0.5f}, {0.0f, 0.0f}, {0.0f, 0.0f});
      box->SetLocalEulerAngles({0, 0, 0});
      box->SetLocalScale({1, 1, 1});
    }
#endif
  }

  if (parent)
    transition_screen.logos.Create(parent);
  if (!Config::Get().graphics.loader_transition_black)
    ArrangeTransitionLayout(controller);
  transition_screen.customized = true;
}

void TransitionViewController_Awake_Hook(auto original, TransitionViewController* _this)
{
  original(_this);
  if (!Config::Get().graphics.loader_transition)
    return;
  transition_screen = {};
  CustomizeTransition(_this);
}

void TransitionViewController_AboutToShow_Hook(auto original, TransitionViewController* _this)
{
  original(_this);
  if (Config::Get().graphics.loader_transition && !transition_screen.customized)
    CustomizeTransition(_this);
}

void TransitionViewController_AboutToHide_Hook(auto original, TransitionViewController* _this)
{
  if (auto* animator = _this->animator(); animator && Config::Get().graphics.loader_transition)
    animator->SetEnabled(true);
  original(_this);
}

void SlideShowViewController_ShowCurrentSlide_Hook(auto original, SlideShowViewController* _this)
{
  original(_this);
  const auto& config = Config::Get();
  if (config.graphics.loader_transition && !config.graphics.loader_transition_black)
    HideImage(_this->image());
}

// The hierarchy holding our overlays is destroyed during a reload; forget it so Awake does not touch dead objects.
void ResetLoadingScreens()
{
  transition_screen = {};
  tip_picker.Reset();
}

bool InstallLoginScreen()
{
  il2cpp::HookSet hooks("LoginScreen");
  IL2CPP_STAGE(hooks, LoginSequence::Class::Method("Awake"), LoginSequence_Awake_Hook);
  return hooks.Commit();
}

bool InstallTransitionScreen()
{
  il2cpp::HookSet hooks("TransitionScreen");
  IL2CPP_STAGE(hooks, TransitionViewController::Class::Method("Awake"), TransitionViewController_Awake_Hook);
  IL2CPP_STAGE(hooks, TransitionViewController::Class::Method("AboutToShow"),
               TransitionViewController_AboutToShow_Hook);
  IL2CPP_STAGE(hooks, TransitionViewController::Class::Method("AboutToHide"),
               TransitionViewController_AboutToHide_Hook);
  IL2CPP_STAGE(hooks, SlideShowViewController::Class::Method("ShowCurrentSlide"),
               SlideShowViewController_ShowCurrentSlide_Hook);
  return hooks.Commit();
}

// --- Transition time ---

// [graphics] transition_time: the blur that fades the view out and in around a change of section takes at most that
// many seconds, within these limits; 0 keeps the game's. It is set on every tick of a fade, since each fade may
// start again from the game's own duration. A shorter fade of the game's own is left alone.
constexpr float kShortestTransition = 0.02f;
constexpr float kLongestTransition  = 1.0f;

void BlurController_TickBlurTransition_Hook(auto original, BlurController* _this)
{
  const float configured = Config::Get().graphics.transition_time;
  if (configured > 0.0f) {
    const float limit = std::clamp(configured, kShortestTransition, kLongestTransition);
    if (const float game = _this->blurTime(); game > limit) {
      static bool logged = false;
      if (!std::exchange(logged, true))
        spdlog::info("[TransitionTime] the game's {} s fade now takes {} s", game, limit);
      _this->SetBlurTime(limit);
    }
  }
  original(_this);
}

bool InstallTransitionTime()
{
  // With the full signature, so a client whose method changed leaves the hook out instead of calling it wrongly.
  il2cpp::HookSet hooks("TransitionTime");
  IL2CPP_STAGE(hooks, BlurController::Class::Method<void()>("TickBlurTransition"),
               BlurController_TickBlurTransition_Hook);
  return hooks.Commit();
}

bool InstallLoadingTips()
{
  il2cpp::HookSet hooks("LoadingTips");
  IL2CPP_STAGE(hooks, LoadingTipViewController::Class::Method("SetRandomTipLocalisedText"),
               LoadingTipViewController_SetRandomTipLocalisedText_Hook);
  return hooks.Commit();
}
} // namespace

const Feature kLoginScreen{"LoginScreen", &Config::Patches::loadingscreenhooks, InstallLoginScreen, nullptr,
                           ResetLoadingScreens};
const Feature kTransitionScreen{"TransitionScreen", &Config::Patches::transitionscreenhooks, InstallTransitionScreen,
                                nullptr, ResetLoadingScreens};
const Feature kLoadingTips{"LoadingTips", &Config::Patches::loadingtiphooks, InstallLoadingTips, nullptr,
                           ResetLoadingScreens};
const Feature kTransitionTime{"TransitionTime", &Config::Patches::transitionscreenhooks, InstallTransitionTime};
