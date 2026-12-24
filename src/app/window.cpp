#include "app/window.h"

#include "app/palette.h"
#include "app/window_internal.h"
#include "app/schema_form.h"
#include "core/backend.h"
#include "core/command.h"
#include "core/file_io.h"
#include "core/input/key_modifiers.h"
#include "core/log.h"
#include "render/core/renderer.h"
#include "render/render_context.h"
#include "ui/builders.h"
#include "ui/controls/box.h"
#include "ui/controls/button.h"
#include "ui/controls/collapsible.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/input.h"
#include "ui/controls/input.h"
#include "ui/controls/label.h"
#include "ui/controls/scroll_view.h"
#include "ui/controls/select_dropdown_popup.h"
#include "ui/controls/separator.h"
#include "ui/palette.h"
#include "ui/scroll_into_view.h"
#include "ui/style.h"
#include "wayland/toplevel_surface.h"
#include "wayland/wayland_connection.h"
#include "wayland/wayland_seat.h"

#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <format>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
  constexpr Logger kLog("window");

  // Match Noctalia's Settings window geometry and metrics.
  constexpr float kWindowOutputFraction = 0.66F;
  constexpr float kWindowWidth = 1100.0F;
  constexpr float kWindowHeight = 700.0F;
  constexpr float kWindowMinWidth = 860.0F;
  constexpr float kWindowMinHeight = 520.0F;
  constexpr float kSidebarWidth = 200.0F;
  constexpr float kSidebarPadding = 6.0F;
  constexpr float kSidebarGap = 2.0F;
  constexpr float kPrimaryNavGlyphSize = 18.0F;
  constexpr float kPrimaryNavGap = 6.0F;
  constexpr float kPrimaryNavPaddingH = 10.0F;
  constexpr float kCardFillOpacity = 0.4F;

  float clampOrdered(float value, float lowerBound, float upperBound) {
    if (upperBound < lowerBound) {
      std::swap(lowerBound, upperBound);
    }
    return std::clamp(value, lowerBound, upperBound);
  }

  std::string displayPath(const std::filesystem::path& path) {
    std::string text = path.string();
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
      const std::string prefix(home);
      if (text == prefix) {
        return "~";
      }
      if (text.starts_with(prefix + "/")) {
        return "~" + text.substr(prefix.size());
      }
    }
    return text;
  }

  std::string formatBackupBytes(std::uintmax_t bytes) {
    if (bytes < 1024) {
      return std::format("{} B", bytes);
    }
    if (bytes < 1024 * 1024) {
      return std::format("{:.1f} KB", static_cast<double>(bytes) / 1024.0);
    }
    return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
  }

  std::string formatPendingValue(const nlohmann::json& value) {
    if (value.is_null()) {
      return "default";
    }
    if (value.is_string()) {
      return value.get<std::string>();
    }
    if (value.is_boolean()) {
      return value.get<bool>() ? "true" : "false";
    }
    return value.dump();
  }

  bool isModifierKeysym(std::uint32_t sym) {
    switch (sym) {
    case XKB_KEY_Shift_L:
    case XKB_KEY_Shift_R:
    case XKB_KEY_Control_L:
    case XKB_KEY_Control_R:
    case XKB_KEY_Alt_L:
    case XKB_KEY_Alt_R:
    case XKB_KEY_Super_L:
    case XKB_KEY_Super_R:
    case XKB_KEY_Meta_L:
    case XKB_KEY_Meta_R:
    case XKB_KEY_Hyper_L:
    case XKB_KEY_Hyper_R:
    case XKB_KEY_Caps_Lock:
    case XKB_KEY_Num_Lock:
    case XKB_KEY_Scroll_Lock:
    case XKB_KEY_ISO_Level3_Shift:
    case XKB_KEY_ISO_Level5_Shift:
    case XKB_KEY_Mode_switch:
      return true;
    default:
      return false;
    }
  }

  std::string keyTokenFromKeyboardEvent(const KeyboardEvent& event) {
    switch (event.sym) {
    case XKB_KEY_exclam: return "1";
    case XKB_KEY_at: return "2";
    case XKB_KEY_numbersign: return "3";
    case XKB_KEY_dollar: return "4";
    case XKB_KEY_percent: return "5";
    case XKB_KEY_asciicircum: return "6";
    case XKB_KEY_ampersand: return "7";
    case XKB_KEY_asterisk: return "8";
    case XKB_KEY_parenleft: return "9";
    case XKB_KEY_parenright: return "0";
    case XKB_KEY_underscore: return "Minus";
    case XKB_KEY_plus: return "Equal";
    case XKB_KEY_braceleft: return "BracketLeft";
    case XKB_KEY_braceright: return "BracketRight";
    case XKB_KEY_bar: return "Backslash";
    case XKB_KEY_colon: return "Semicolon";
    case XKB_KEY_quotedbl: return "Apostrophe";
    case XKB_KEY_asciitilde: return "grave";
    case XKB_KEY_less: return "Comma";
    case XKB_KEY_greater: return "Period";
    case XKB_KEY_question: return "Slash";
    default:
      break;
    }
    if (event.sym >= XKB_KEY_a && event.sym <= XKB_KEY_z) {
      char letter = static_cast<char>('A' + (event.sym - XKB_KEY_a));
      return std::string(1, letter);
    }
    char name[64] = {};
    const int length =
        xkb_keysym_get_name(static_cast<xkb_keysym_t>(event.sym), name, sizeof(name));
    if (length <= 0 || length >= static_cast<int>(sizeof(name))) {
      return {};
    }
    std::string token(name);
    if (token == "space") {
      return "Space";
    }
    return token;
  }

  std::string chordFromKeyboardEvent(const KeyboardEvent& event) {
    if (isModifierKeysym(event.sym)) {
      return {};
    }
    const std::string key = keyTokenFromKeyboardEvent(event);
    if (key.empty()) {
      return {};
    }
    std::string chord;
    const auto append = [&chord](std::string_view token) {
      if (!chord.empty()) {
        chord += '+';
      }
      chord += token;
    };
    if ((event.modifiers & KeyMod::Super) != 0) {
      append("Mod");
    }
    if ((event.modifiers & KeyMod::Ctrl) != 0) {
      append("Ctrl");
    }
    if ((event.modifiers & KeyMod::Alt) != 0) {
      append("Alt");
    }
    if ((event.modifiers & KeyMod::Shift) != 0) {
      append("Shift");
    }
    append(key);
    return chord;
  }

  std::unique_ptr<Label> makeLabel(
      std::string_view text, float size, const ColorSpec& color, FontWeight weight = FontWeight::Normal
  ) {
    return ui::label({.text = std::string(text), .fontSize = size, .fontWeight = weight, .color = color});
  }

  std::unique_ptr<Flex> centeredRow(std::unique_ptr<Flex> child) {
    child->setFlexGrow(1.0F);
    return ui::row(
        {
            .align = FlexAlign::Stretch,
            .justify = FlexJustify::Center,
        },
        std::move(child)
    );
  }

  std::unique_ptr<Flex> makeStatusBadge(
      std::string_view label, const ColorSpec& fill, const ColorSpec& color, float scale
  ) {
    return ui::row(
        {
            .align = FlexAlign::Center,
            .paddingV = 0.0F,
            .paddingH = Style::spaceXs * scale,
            .fill = fill,
            .styleRadius = Style::radiusSm,
            .styleRadiusScale = scale,
        },
        makeLabel(label, Style::fontSizeCaption * scale, color, FontWeight::Bold)
    );
  }

} // namespace

SettingsWindow::SettingsWindow() = default;
SettingsWindow::~SettingsWindow() {
  saveDraft();
  destroyWindow();
}

bool SettingsWindow::initialize(
    WaylandConnection& wayland, RenderContext& renderContext, float uiScale, backend::State state,
    app::AssetPaths assets, std::string initialPage
) {
  m_wayland = &wayland;
  m_renderContext = &renderContext;
  m_uiScale = std::max(0.1F, uiScale);
  m_state = std::move(state);
  m_assets = std::move(assets);
  m_activePage = initialPage;
  if (m_activePage == "overview" || m_activePage == "general" || m_activePage.empty()
      || findPage(m_activePage) == nullptr) {
    m_activePage = m_state.pages.empty() ? "General" : m_state.pages.front().id;
  }
  if (m_state.welcome && findPage("Welcome") != nullptr
      && (initialPage == "Overview" || initialPage == "overview" || initialPage.empty())) {
    m_activePage = "Welcome";
  }
  if (!m_state.loaded) {
    m_notice = m_state.error.empty() ? "Could not load the Niri backend state." : m_state.error;
    m_noticeError = true;
  } else if (!m_state.warning.empty()) {
    m_notice = m_state.warning;
    m_noticeError = false;
  }
  restoreDraft();
  adoptPendingTrial();

  if (!m_wayland->hasXdgShell()) {
    kLog.error("the compositor does not expose xdg-shell");
    return false;
  }
  wl_output* output = m_wayland->lastPointerOutput();
  if (output == nullptr) {
    const auto& outputs = m_wayland->outputs();
    if (!outputs.empty()) {
      output = outputs.front().output;
    }
  }
  if (output == nullptr) {
    kLog.error("no Wayland output is available");
    return false;
  }

  const float scale = m_uiScale;
  float desiredWidth = kWindowWidth * scale;
  float desiredHeight = kWindowHeight * scale;
  float minWidth = kWindowMinWidth * scale;
  float minHeight = kWindowMinHeight * scale;
  if (const WaylandOutput* info = m_wayland->findOutputByWl(output); info != nullptr && info->hasUsableGeometry()) {
    const float outputWidth = static_cast<float>(info->effectiveLogicalWidth());
    const float outputHeight = static_cast<float>(info->effectiveLogicalHeight());
    minWidth = std::min(minWidth, outputWidth);
    if (outputHeight < outputWidth) {
      minWidth = std::min(minWidth, outputWidth * kWindowOutputFraction);
    }
    minHeight = std::min(minHeight, outputHeight);
    if (outputWidth >= outputHeight) {
      desiredHeight =
          clampOrdered(outputHeight * kWindowOutputFraction, std::min(minHeight, outputHeight), outputHeight);
      desiredWidth = clampOrdered(
          desiredHeight * std::numbers::phi_v<float>, std::min(minWidth, outputWidth), outputWidth
      );
    } else {
      desiredWidth = clampOrdered(outputWidth * kWindowOutputFraction, std::min(minWidth, outputWidth), outputWidth);
      desiredHeight = clampOrdered(
          desiredWidth * std::numbers::phi_v<float>, std::min(minHeight, outputHeight), outputHeight
      );
    }
  }

  m_surface = std::make_unique<ToplevelSurface>(*m_wayland);
  m_surface->setRenderContext(m_renderContext);
  m_surface->setAnimationManager(&m_animations);
  m_surface->setClosedCallback([this]() {
    if (m_onClose) {
      m_onClose();
    }
  });
  m_surface->setConfigureCallback([this](std::uint32_t, std::uint32_t) {
    if (m_surface) {
      m_surface->requestLayout();
    }
  });
  m_surface->setPrepareFrameCallback([this](bool needsUpdate, bool needsLayout) {
    prepareFrame(needsUpdate, needsLayout);
  });
  m_surface->setScaleChangedCallback([this](float) { requestRebuild(); });
  m_output = output;
  const ToplevelSurfaceConfig config{
      .width = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::round(desiredWidth))),
      .height = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::round(desiredHeight))),
      .minWidth = static_cast<std::uint32_t>(std::round(minWidth)),
      .minHeight = static_cast<std::uint32_t>(std::round(minHeight)),
      .title = "Niri Settings",
      .appId = "dev.noctalia.NiriSettings",
  };
  if (!m_surface->initialize(output, config)) {
    kLog.error("failed to create the settings toplevel");
    m_surface.reset();
    return false;
  }
  m_selectPopup = std::make_unique<SelectDropdownPopup>(*m_wayland, *m_renderContext);
  m_selectPopup->setParent(m_surface->xdgSurface(), m_surface->wlSurface(), m_output);
  m_inputDispatcher.setCursorShapeCallback([this](std::uint32_t serial, std::uint32_t shape) {
    if (m_wayland != nullptr) {
      m_wayland->setCursorShape(serial, shape);
    }
  });
  m_rebuildRequested = true;
  m_focusSearchOnRebuild = true;
  m_surface->requestLayout();
  m_wayland->activateSurface(m_surface->wlSurface());
  m_liveTimer.startRepeating(std::chrono::milliseconds(1500), [this]() { refreshLiveState(); });
  return true;
}

void SettingsWindow::setOnClose(std::function<void()> callback) { m_onClose = std::move(callback); }
void SettingsWindow::close() {
  saveDraft();
  if (m_onClose) {
    m_onClose();
  }
}
wl_surface* SettingsWindow::wlSurface() const noexcept { return m_surface ? m_surface->wlSurface() : nullptr; }
bool SettingsWindow::ownsKeyboardSurface(wl_surface* surface) const noexcept {
  if (m_surface == nullptr || surface == nullptr) {
    return false;
  }
  if (surface == m_surface->wlSurface()) {
    return true;
  }
  return m_selectPopup != nullptr && m_selectPopup->isSelectDropdownOpen()
      && surface == m_selectPopup->wlSurface();
}
void SettingsWindow::destroyWindow() {
  m_inputDispatcher.setSceneRoot(nullptr);
  if (m_surface != nullptr) {
    m_surface->setSceneRoot(nullptr);
  }
  if (m_selectPopup != nullptr) {
    m_selectPopup->closeSelectDropdown();
  }
  m_sceneRoot.reset();
  m_selectPopup.reset();
  if (m_surface != nullptr) {
    m_surface.reset();
  }
  m_background = nullptr;
  m_mainContainer = nullptr;
  m_searchInput = nullptr;
}
void SettingsWindow::requestRebuild() {
  if (m_surface == nullptr) {
    return;
  }
  scheduleDraftSave();
  m_rebuildRequested = true;
  m_surface->requestLayout();
}
void SettingsWindow::prepareFrame(bool, bool needsLayout) {
  if (m_renderContext == nullptr || m_surface == nullptr) {
    return;
  }
  const std::uint32_t width = m_surface->width();
  const std::uint32_t height = m_surface->height();
  if (width == 0 || height == 0) {
    return;
  }
  (void)m_renderContext->makeCurrent(m_surface->renderTarget());
  Renderer& renderer = m_surface->renderTarget().renderer();
  const float floatWidth = static_cast<float>(width);
  const float floatHeight = static_cast<float>(height);
  const bool firstBuild = m_sceneRoot == nullptr;
  const bool sizeChanged = !firstBuild && (m_lastWidth != floatWidth || m_lastHeight != floatHeight);
  if (firstBuild || m_rebuildRequested) {
    buildScene(floatWidth, floatHeight);
    m_lastWidth = floatWidth;
    m_lastHeight = floatHeight;
    m_rebuildRequested = false;
  } else if (sizeChanged || needsLayout) {
    m_sceneRoot->setSize(floatWidth, floatHeight);
    resizeSceneChrome(floatWidth, floatHeight);
    m_sceneRoot->layout(renderer);
    m_lastWidth = floatWidth;
    m_lastHeight = floatHeight;
  }
}
void SettingsWindow::resizeSceneChrome(float width, float height) {
  if (m_background != nullptr) {
    m_background->setSize(width, height);
  }
  if (m_mainContainer != nullptr) {
    m_mainContainer->setSize(width, height);
  }
}

const backend::Page* SettingsWindow::findPage(std::string_view id) const {
  for (const backend::Page& page : m_state.pages) {
    if (page.id == id || page.title == id) {
      return &page;
    }
  }
  return nullptr;
}

const schema::Option* SettingsWindow::findOption(std::string_view path) const {
  return m_state.catalog.find(path);
}

bool SettingsWindow::optionMatchesSearch(const schema::Option& option) const {
  if (m_searchQuery.empty()) {
    return true;
  }
  return niri_ui::containsInsensitive(option.label, m_searchQuery)
      || niri_ui::containsInsensitive(option.path, m_searchQuery)
      || niri_ui::containsInsensitive(option.description, m_searchQuery)
      || niri_ui::containsInsensitive(option.section, m_searchQuery)
      || niri_ui::containsInsensitive(option.keyChord, m_searchQuery)
      || niri_ui::containsInsensitive(option.keyAction, m_searchQuery);
}

std::pair<nlohmann::json, bool> SettingsWindow::resolveOptionValue(const schema::Option& option) const {
  const auto pending = m_pending.find(option.path);
  if (pending != m_pending.end()) {
    if (pending->second.is_null()) {
      return {option.hasDefault ? option.defaultValue : nlohmann::json(nullptr), false};
    }
    return {pending->second, true};
  }
  const auto found = m_state.values.find(option.path);
  if (found != m_state.values.end() && !found->second.is_null()) {
    return {found->second, true};
  }
  if (option.hasDefault) {
    return {option.defaultValue, false};
  }
  return {nlohmann::json(nullptr), false};
}

bool SettingsWindow::isOptionManaged(const schema::Option& option) const {
  return m_state.managed.contains(option.path);
}

void SettingsWindow::stageOptionValue(std::string_view path, const nlohmann::json& value) {
  m_pending[std::string(path)] = value;
  m_notice.clear();
  m_noticeError = false;
  requestRebuild();
}

void SettingsWindow::clearOptionValue(std::string_view path) {
  const std::string key(path);
  if (m_state.managed.contains(key)) {
    m_pending[key] = nullptr;
  } else {
    m_pending.erase(key);
  }
  m_notice.clear();
  m_noticeError = false;
  requestRebuild();
}

bool SettingsWindow::pageMatchesSearch(const backend::Page& page) const {
  if (m_searchQuery.empty()) {
    return true;
  }
  if (niri_ui::containsInsensitive(page.title, m_searchQuery)
      || niri_ui::containsInsensitive(page.id, m_searchQuery)
      || niri_ui::containsInsensitive(page.description, m_searchQuery)
      || niri_ui::containsInsensitive(page.keywords, m_searchQuery)) {
    return true;
  }
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.page == page.id && optionMatchesSearch(option)) {
      return true;
    }
  }
  if (page.id == "KDL") {
    for (const auto& [key, entries] : m_state.rawInherited) {
      (void)key;
      for (const backend::RawRuleEntry& entry : entries) {
        if (niri_ui::containsInsensitive(entry.label, m_searchQuery)
            || niri_ui::containsInsensitive(entry.body, m_searchQuery)) {
          return true;
        }
      }
    }
    for (const auto& [key, blocks] : m_state.rawBlocks) {
      (void)key;
      for (const std::string& block : blocks) {
        if (niri_ui::containsInsensitive(block, m_searchQuery)) {
          return true;
        }
      }
    }
  }
  if (page.id == "Autostart") {
    for (const auto* lists : {&m_state.autostartManaged, &m_state.autostartInherited}) {
      for (const auto* items : {&lists->command, &lists->shell}) {
        for (const std::string& item : *items) {
          if (niri_ui::containsInsensitive(item, m_searchQuery)) {
            return true;
          }
        }
      }
    }
  }
  return false;
}

bool SettingsWindow::isContentSearchPage(std::string_view pageId) const {
  return pageId == "Displays" || pageId == "Keybinds" || pageId == "Autostart" || pageId == "KDL"
      || pageId == "Backups" || pageId == "Gestures" || pageId == "Animations";
}

bool SettingsWindow::pageSupportsAdvancedFilter() const {
  return m_activePage == "General" || m_activePage == "Input" || m_activePage == "Layout"
      || m_activePage == "Gestures" || m_activePage == "Animations" || m_activePage == "System";
}

bool SettingsWindow::pageSupportsOverriddenFilter() const {
  return pageSupportsAdvancedFilter();
}

bool SettingsWindow::pageSupportsReset() const {
  return pageSupportsAdvancedFilter() || m_activePage == "Displays" || m_activePage == "Autostart"
      || m_activePage == "KDL";
}

std::string SettingsWindow::resetPageLabel() const {
  if (m_activePage == "Displays") {
    return "Reset Displays";
  }
  if (m_activePage == "Autostart") {
    return "Reset Autostart";
  }
  if (m_activePage == "KDL") {
    return "Reset Rules";
  }
  return "Reset Page";
}

void SettingsWindow::resetCurrentPage() {
  m_pendingResetPage = false;
  if (m_activePage == "Displays") {
    for (auto it = m_pending.begin(); it != m_pending.end();) {
      if (it->first.starts_with("display.")) {
        it = m_pending.erase(it);
      } else {
        ++it;
      }
    }
    m_notice = "Discarded pending display edits.";
    m_noticeError = false;
    requestRebuild();
    return;
  }
  if (m_activePage == "Autostart") {
    const bool managed = !m_state.autostartManaged.command.empty()
        || !m_state.autostartManaged.shell.empty();
    if (managed) {
      m_pending["autostart"] = nlohmann::json{{"command", nlohmann::json::array()}, {"shell", nlohmann::json::array()}};
      m_notice = "Managed startup commands are staged for removal. Review and press Apply.";
    } else {
      m_pending.erase("autostart");
      m_notice = "No managed startup commands to reset.";
    }
    m_autostartError.clear();
    m_noticeError = false;
    requestRebuild();
    return;
  }
  if (m_activePage == "KDL") {
    bool staged = false;
    for (const char* rawKey : {"window-rule", "layer-rule", "workspace"}) {
      const std::string key(rawKey);
      const auto blocks = m_state.rawBlocks.find(key);
      const bool managed = blocks != m_state.rawBlocks.end() && !blocks->second.empty();
      const std::string path = "raw." + key;
      if (managed) {
        m_pending[path] = nullptr;
        staged = true;
      } else {
        m_pending.erase(path);
      }
    }
    m_ruleEditorOpen = false;
    m_ruleEditorNew = false;
    m_ruleEditIndex.reset();
    m_ruleDraftText.clear();
    m_ruleError.clear();
    m_notice = staged ? "Managed rules are staged for removal. Review and press Apply."
                      : "No managed rules to reset.";
    m_noticeError = false;
    requestRebuild();
    return;
  }

  bool staged = false;
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.page != m_activePage || option.form == "keybind" || option.form == "display"
        || option.form == "raw" || option.form == "readonly") {
      continue;
    }
    if (m_state.managed.contains(option.path)) {
      m_pending[option.path] = nullptr;
      staged = true;
    } else {
      m_pending.erase(option.path);
    }
  }
  m_notice = staged ? "Overrides on this page are staged for removal. Review and press Apply."
                   : "No overrides on this page.";
  m_noticeError = false;
  requestRebuild();
}

void SettingsWindow::ensureExpandedDefault(std::string_view pageId, std::string_view firstSection) {
  auto& expanded = m_expandedSections[std::string(pageId)];
  const std::string pageKey(pageId);
  if (!m_seededPages.contains(pageKey)) {
    m_seededPages.insert(pageKey);
    if (!firstSection.empty()) {
      expanded.insert(std::string(firstSection));
    }
  }
}

std::filesystem::path SettingsWindow::draftPath() { return files::stateDirectory() / "draft.json"; }

void SettingsWindow::scheduleDraftSave() {
  if (m_draftRestoring) {
    return;
  }
  m_draftTimer.start(std::chrono::milliseconds(250), [this]() { saveDraft(); });
}

void SettingsWindow::saveDraft() {
  if (m_draftRestoring) {
    return;
  }
  const auto path = draftPath();
  if (m_pending.empty()) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
    return;
  }
  nlohmann::json pending = nlohmann::json::object();
  for (const auto& [key, value] : m_pending) {
    pending[key] = value;
  }
  const nlohmann::json draft{
      {"version", 1},
      {"config", m_state.configPath.string()},
      {"pending", std::move(pending)},
  };
  std::string error;
  if (!files::writeTextAtomic(path, draft.dump(), &error)) {
    kLog.warn("could not save draft: {}", error);
    return;
  }
  std::error_code ec;
  std::filesystem::permissions(
      path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
      std::filesystem::perm_options::replace, ec
  );
}

void SettingsWindow::clearDraft() {
  m_draftTimer.stop();
  std::error_code ec;
  std::filesystem::remove(draftPath(), ec);
}

void SettingsWindow::restoreDraft() {
  std::string text;
  if (!files::readText(draftPath(), text, nullptr)) {
    return;
  }
  nlohmann::json draft;
  try {
    draft = nlohmann::json::parse(text);
  } catch (const nlohmann::json::exception&) {
    clearDraft();
    return;
  }
  if (!draft.is_object() || draft.value("config", std::string{}) != m_state.configPath.string()) {
    return;
  }
  const auto found = draft.find("pending");
  if (found == draft.end() || !found->is_object()) {
    clearDraft();
    return;
  }
  m_pending.clear();
  for (const auto& [key, value] : found->items()) {
    if (!key.empty()) {
      m_pending[key] = value;
    }
  }
  if (m_pending.empty()) {
    clearDraft();
    return;
  }
  const std::string restoredNotice = "Restored unsaved changes from the previous session.";
  m_notice = m_notice.empty() ? restoredNotice : m_notice + "\n" + restoredNotice;
}

void SettingsWindow::reloadState() {
  m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
  m_pending.clear();
  clearDraft();
  m_reviewOpen = false;
  m_ruleEditorOpen = false;
  m_ruleEditorNew = false;
  m_ruleEditIndex.reset();
  m_ruleDraftText.clear();
  m_ruleError.clear();
  m_keybindEditPath.clear();
  m_keybindDraftChord.clear();
  m_keybindDraftAction.clear();
  m_keybindRecording.clear();
  m_newKeyTitle.clear();
  m_newKeyRepeat = true;
  m_newKeyAllowLocked = false;
  m_newKeyAllowInhibiting = true;
  m_newKeyCooldownMs = 0;
  m_keybindDraftTitle.clear();
  m_keybindDraftRepeat = true;
  m_keybindDraftAllowLocked = false;
  m_keybindDraftAllowInhibiting = true;
  m_keybindDraftCooldownMs = 0;
  m_fileDrafts.clear();
  m_fileError.clear();
  m_ruleBuilderAppId.clear();
  m_ruleBuilderTitle.clear();
  m_ruleBuilderOpacity.clear();
  m_ruleBuilderNamespace.clear();
  m_ruleBuilderFloating = false;
  m_ruleBuilderMaximized = false;
  m_ruleBuilderFullscreen = false;
  m_ruleBuilderBackdrop = false;
  m_backupDiffPath.clear();
  m_backupDiffText.clear();
  m_backupDiffError.clear();
  m_importPreviewHas = false;
  m_importPreview = backend::ImportPreview{};
  m_transferError.clear();
  m_autostartError.clear();
  m_pendingResetPage = false;
  if (!m_state.loaded) {
    m_notice = m_state.error;
    m_noticeError = true;
  } else if (!m_state.warning.empty()) {
    m_notice = m_state.warning;
    m_noticeError = false;
  } else {
    m_notice = "Reloaded configuration from disk.";
    m_noticeError = false;
  }
  requestRebuild();
}

void SettingsWindow::openReview() {
  if (!hasPendingChanges()) {
    return;
  }
  m_reviewOpen = true;
  m_contentScrollState.offset = 0.0F;
  requestRebuild();
}

std::unique_ptr<Node> SettingsWindow::buildReviewPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );
  auto card = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = 2.0F * scale,
          .padding = Style::spaceMd * scale,
          .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.30F),
          .styleRadius = Style::radiusMd,
          .styleRadiusScale = scale,
          .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.45F),
          .borderWidth = Style::borderWidth,
      }
  );
  const auto optionFor = [this](const std::string& path) -> const schema::Option* {
    const auto found = m_state.catalog.byPath.find(path);
    if (found == m_state.catalog.byPath.end()) {
      return nullptr;
    }
    return &m_state.catalog.options[found->second];
  };
  const auto oldValueFor = [this](const schema::Option* option, const std::string& path) {
    const auto found = m_state.values.find(path);
    if (found != m_state.values.end()) {
      return found->second;
    }
    if (option != nullptr && option->hasDefault) {
      return option->defaultValue;
    }
    return nlohmann::json();
  };
  const auto addTitle = [&card, scale](const std::string& text, ColorRole role = ColorRole::OnSurface) {
    card->addChild(makeLabel(text, Style::fontSizeCaption * scale, colorSpecFromRole(role), FontWeight::Bold));
  };
  const auto addDetail = [&card, scale](const std::string& text) {
    card->addChild(
        makeLabel(text, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
    );
  };

  std::vector<std::string> keys;
  keys.reserve(m_pending.size());
  for (const auto& [key, value] : m_pending) {
    (void)value;
    keys.push_back(key);
  }
  std::ranges::sort(keys);
  for (const std::string& path : keys) {
    const nlohmann::json& value = m_pending.at(path);
    const schema::Option* option = optionFor(path);
    if (path == "autostart") {
      if (value.is_object()) {
        const auto count = [&value](std::string_view key) {
          if (!value.contains(std::string(key)) || !value[std::string(key)].is_array()) {
            return std::size_t{0};
          }
          return value[std::string(key)].size();
        };
        const std::size_t commands = count("command");
        const std::size_t shells = count("shell");
        addTitle("Autostart commands");
        addDetail(std::format(
            "{} startup command{}, {} shell command{}", commands, commands == 1 ? "" : "s", shells,
            shells == 1 ? "" : "s"
        ));
      } else {
        addTitle("Autostart commands");
        addDetail("Reset managed startup commands");
      }
      continue;
    }
    if (path == "keybind.new") {
      if (value.is_object()) {
        const std::string chord = value.value("chord", std::string{});
        const std::string action = value.value("action", std::string{});
        addTitle(std::format("Add keybind · {}", chord));
        addDetail(action);
      } else {
        addTitle("Add keybind");
        addDetail(formatPendingValue(value));
      }
      continue;
    }
    if (path.starts_with("keybind.")) {
      const std::string oldChord = option != nullptr
          ? (option->keyChord.empty() ? option->label : option->keyChord)
          : std::string{"?"};
      std::string oldAction = option != nullptr ? option->keyAction : std::string{};
      if (oldAction.empty()) {
        const auto found = m_state.values.find(path);
        if (found != m_state.values.end()) {
          oldAction = formatPendingValue(found->second);
        }
      }
      if (value.is_null()) {
        addTitle(std::format("Remove keybind · {}", oldChord), ColorRole::Error);
        addDetail(oldAction);
        continue;
      }
      std::string newChord = oldChord;
      std::string newAction = oldAction;
      if (value.is_object()) {
        newChord = value.value("chord", oldChord);
        newAction = value.value("action", oldAction);
      } else {
        newAction = formatPendingValue(value);
      }
      addTitle(std::format("Keybind · {} → {}", oldChord, newChord));
      if (oldAction != newAction) {
        addDetail(std::format("{} → {}", oldAction, newAction));
      }
      continue;
    }
    if (path.starts_with("raw.")) {
      const std::string label = option != nullptr && !option->label.empty() ? option->label : path;
      addTitle(std::format("{} · {}", label, path));
      if (value.is_null()) {
        addDetail("Reset to inherited KDL");
      } else if (value.is_string()) {
        const std::size_t blocks = niri_ui::splitTopLevelKdlBlocks(value.get<std::string>()).size();
        addDetail(
            blocks == 0 ? std::string("Managed KDL section cleared")
                        : std::format("{} managed block{}", blocks, blocks == 1 ? "" : "s")
        );
      } else {
        addDetail("Managed KDL updated");
      }
      continue;
    }
    const std::string label = option != nullptr && !option->label.empty() ? option->label : path;
    const std::string title = label == path ? path : std::format("{} · {}", label, path);
    const nlohmann::json oldValue = oldValueFor(option, path);
    const nlohmann::json nextValue = value.is_null()
        ? (option != nullptr && option->hasDefault ? option->defaultValue : nlohmann::json(nullptr))
        : value;
    addTitle(title);
    addDetail(std::format("{} → {}", formatPendingValue(oldValue), formatPendingValue(nextValue)));
  }
  if (m_pending.empty()) {
    addDetail("No pending changes.");
  }
  page->addChild(std::move(card));

  auto actions = ui::row(
      {
          .align = FlexAlign::Center,
          .justify = FlexJustify::End,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      }
  );
  actions->addChild(
      ui::button(
          {
              .text = "Back",
              .fontSize = Style::fontSizeCaption * scale,
              .variant = ButtonVariant::Ghost,
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick =
                  [this]() {
                    m_reviewOpen = false;
                    requestRebuild();
                  },
          }
      )
  );
  if (canTryDisplays()) {
    actions->addChild(
        ui::button(
            {
                .text = "Try displays",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Outline,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [this]() { tryChanges(); },
            }
        )
    );
  }
  actions->addChild(
      ui::button(
          {
              .text = "Confirm Apply",
              .fontSize = Style::fontSizeCaption * scale,
              .enabled = m_state.loaded,
              .variant = ButtonVariant::Primary,
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick = [this]() { applyChanges(); },
          }
      )
  );
  page->addChild(std::move(actions));
  return page;
}

bool SettingsWindow::canTryDisplays() const {
  if (!m_state.loaded || m_activePage != "Displays" || !m_trialId.empty() || m_pending.empty()) {
    return false;
  }
  return std::ranges::all_of(
             m_pending, [](const auto& item) { return item.first.starts_with("display."); }
         )
      && std::ranges::any_of(
             m_pending, [](const auto& item) { return !item.second.is_null(); }
         );
}

void SettingsWindow::resetTrialState() {
  m_trialTimer.stop();
  m_trialId.clear();
  m_trialDeadlineMs = 0;
  m_trialShownSeconds = -1;
}

void SettingsWindow::adoptPendingTrial() {
  const backend::TrialPending pending = backend::trialPending(m_state.configPath);
  if (!pending.active) {
    return;
  }
  m_trialId = pending.id;
  m_trialDeadlineMs = pending.deadlineMs;
  m_trialShownSeconds = -1;
  updateTrialState();
  m_trialTimer.startRepeating(std::chrono::milliseconds(500), [this]() { updateTrialState(); });
}

void SettingsWindow::updateTrialState() {
  if (m_trialId.empty()) {
    m_trialTimer.stop();
    return;
  }
  const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::system_clock::now().time_since_epoch()
  )
                         .count();
  if (nowMs < m_trialDeadlineMs) {
    const int seconds = static_cast<int>((m_trialDeadlineMs - nowMs + 999) / 1000);
    if (seconds != m_trialShownSeconds) {
      m_trialShownSeconds = seconds;
      m_notice = std::format(
          "Trying display changes. Press Keep to keep them; otherwise the previous settings will be restored "
          "automatically in {} second{}.",
          seconds, seconds == 1 ? "" : "s"
      );
      m_noticeError = false;
      requestRebuild();
    }
    return;
  }

  backend::TrialOutcome outcome = backend::trialOutcome(m_trialId);
  if (!outcome.ended && nowMs >= m_trialDeadlineMs + 1500) {
    const backend::TrialResult fallback = backend::trialRestore(m_state.configPath, m_trialId);
    if (fallback.ok) {
      outcome = backend::TrialOutcome{
          .ended = true, .restored = true, .kept = false, .reason = "timeout"
      };
    } else {
      outcome = backend::trialOutcome(m_trialId);
    }
  }
  if (!outcome.ended) {
    if (m_trialShownSeconds != 0) {
      m_trialShownSeconds = 0;
      m_notice = "Display trial ended. Waiting for the automatic rollback to finish…";
      m_noticeError = false;
      requestRebuild();
    }
    return;
  }
  if (outcome.restored) {
    resetTrialState();
    m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
    m_notice = "The display trial ended and the previous settings were restored automatically.";
    m_noticeError = false;
  } else if (outcome.kept) {
    resetTrialState();
    m_notice = "Kept the display changes.";
    m_noticeError = false;
  } else {
    resetTrialState();
    m_notice = "The display trial ended. Check the display overrides before continuing.";
    m_noticeError = true;
  }
  requestRebuild();
}

void SettingsWindow::keepTrial() {
  if (m_trialId.empty()) {
    return;
  }
  const backend::TrialResult result = backend::trialKeep(m_state.configPath, m_trialId);
  if (!result.ok) {
    m_notice = result.message.empty() ? "Could not keep the display trial." : result.message;
    m_noticeError = true;
    requestRebuild();
    return;
  }
  resetTrialState();
  m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
  m_notice = result.message.empty() ? "Kept the display changes." : result.message;
  m_noticeError = false;
  requestRebuild();
}

void SettingsWindow::revertTrial() {
  if (m_trialId.empty()) {
    return;
  }
  const backend::TrialResult result = backend::trialRestore(m_state.configPath, m_trialId);
  if (!result.ok) {
    m_notice = result.message.empty() ? "Could not restore the previous display settings." : result.message;
    m_noticeError = true;
    requestRebuild();
    return;
  }
  resetTrialState();
  m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
  m_notice = result.message.empty() ? "Restored the previous display settings." : result.message;
  m_noticeError = false;
  requestRebuild();
}

void SettingsWindow::tryChanges() { applyChanges(true); }

void SettingsWindow::applyChanges(bool trialMode) {
  if (!m_pending.empty() && !trialMode && !m_trialId.empty()) {
    m_notice = "Finish the display trial with Keep or Go back before applying other changes.";
    m_noticeError = true;
    requestRebuild();
    return;
  }
  if (trialMode) {
    if (!m_trialId.empty()) {
      m_notice = "A display trial is already waiting for an answer.";
      m_noticeError = true;
      requestRebuild();
      return;
    }
    if (!canTryDisplays()) {
      m_notice = "Try applies pending display changes only, from the Displays page.";
      m_noticeError = true;
      requestRebuild();
      return;
    }
  } else if (m_pending.empty()) {
    return;
  }

  bool ok = false;
  std::string message;
  if (trialMode) {
    const backend::TrialResult result =
        backend::trialApply(m_state.configPath, m_state.managedPath, m_state.outputsPath, m_pending);
    ok = result.ok;
    message = result.message;
    if (ok) {
      m_trialId = result.id;
      m_trialDeadlineMs = result.deadlineMs;
      m_trialShownSeconds = -1;
      m_trialTimer.startRepeating(std::chrono::milliseconds(500), [this]() { updateTrialState(); });
    }
  } else {
    const backend::ApplyResult result =
        backend::apply(m_state.configPath, m_state.managedPath, m_state.outputsPath, m_pending);
    ok = result.ok;
    message = result.message;
  }

  if (!ok) {
    m_notice = message.empty() ? "Could not apply the pending changes." : message;
    m_noticeError = true;
    requestRebuild();
    return;
  }
  m_pending.clear();
  clearDraft();
  m_reviewOpen = false;
  m_ruleEditorOpen = false;
  m_ruleEditorNew = false;
  m_ruleEditIndex.reset();
  m_ruleDraftText.clear();
  m_ruleError.clear();
  m_keybindEditPath.clear();
  m_keybindDraftChord.clear();
  m_keybindDraftAction.clear();
  m_keybindRecording.clear();
  m_newKeyTitle.clear();
  m_newKeyRepeat = true;
  m_newKeyAllowLocked = false;
  m_newKeyAllowInhibiting = true;
  m_newKeyCooldownMs = 0;
  m_keybindDraftTitle.clear();
  m_keybindDraftRepeat = true;
  m_keybindDraftAllowLocked = false;
  m_keybindDraftAllowInhibiting = true;
  m_keybindDraftCooldownMs = 0;
  m_fileDrafts.clear();
  m_fileError.clear();
  m_ruleBuilderAppId.clear();
  m_ruleBuilderTitle.clear();
  m_ruleBuilderOpacity.clear();
  m_ruleBuilderNamespace.clear();
  m_ruleBuilderFloating = false;
  m_ruleBuilderMaximized = false;
  m_ruleBuilderFullscreen = false;
  m_ruleBuilderBackdrop = false;
  m_backupDiffPath.clear();
  m_backupDiffText.clear();
  m_backupDiffError.clear();
  m_importPreviewHas = false;
  m_importPreview = backend::ImportPreview{};
  m_transferError.clear();
  m_autostartError.clear();
  m_pendingResetPage = false;
  m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
  m_notice = message.empty() ? (trialMode ? "Trying display changes." : "Saved and reloaded Niri.") : message;
  m_noticeError = false;
  if (trialMode) {
    updateTrialState();
  }
  requestRebuild();
}

void SettingsWindow::discardChanges() {
  m_pending.clear();
  clearDraft();
  m_reviewOpen = false;
  m_ruleEditorOpen = false;
  m_ruleEditorNew = false;
  m_ruleEditIndex.reset();
  m_ruleDraftText.clear();
  m_ruleError.clear();
  m_keybindEditPath.clear();
  m_keybindDraftChord.clear();
  m_keybindDraftAction.clear();
  m_keybindRecording.clear();
  m_newKeyTitle.clear();
  m_newKeyRepeat = true;
  m_newKeyAllowLocked = false;
  m_newKeyAllowInhibiting = true;
  m_newKeyCooldownMs = 0;
  m_keybindDraftTitle.clear();
  m_keybindDraftRepeat = true;
  m_keybindDraftAllowLocked = false;
  m_keybindDraftAllowInhibiting = true;
  m_keybindDraftCooldownMs = 0;
  m_fileDrafts.clear();
  m_fileError.clear();
  m_ruleBuilderAppId.clear();
  m_ruleBuilderTitle.clear();
  m_ruleBuilderOpacity.clear();
  m_ruleBuilderNamespace.clear();
  m_ruleBuilderFloating = false;
  m_ruleBuilderMaximized = false;
  m_ruleBuilderFullscreen = false;
  m_ruleBuilderBackdrop = false;
  m_backupDiffPath.clear();
  m_backupDiffText.clear();
  m_backupDiffError.clear();
  m_importPreviewHas = false;
  m_importPreview = backend::ImportPreview{};
  m_transferError.clear();
  m_autostartError.clear();
  m_pendingResetPage = false;
  m_notice = "Discarded unapplied edits.";
  m_noticeError = false;
  requestRebuild();
}

void SettingsWindow::refreshLiveState() {
  if (hasPendingChanges() || m_reviewOpen || !m_searchQuery.empty() || !m_trialId.empty()) {
    return;
  }
  if (m_activePage != "Displays" && m_activePage != "Keybinds") {
    return;
  }
  backend::State fresh = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
  if (!fresh.loaded) {
    return;
  }
  const std::string prefix = m_activePage == "Displays" ? "display." : "keybind.";
  nlohmann::json before = nlohmann::json::object();
  nlohmann::json after = nlohmann::json::object();
  const auto collect = [&prefix](const backend::State& state) {
    nlohmann::json summary = nlohmann::json::object();
    for (const schema::Option& option : state.catalog.options) {
      if (!option.path.starts_with(prefix)) {
        continue;
      }
      const auto value = state.values.find(option.path);
      summary[option.path] = nlohmann::json{
          {"label", option.label},
          {"description", option.description},
          {"chord", option.keyChord},
          {"action", option.keyAction},
          {"managed", state.managed.contains(option.path)},
          {"value", value == state.values.end() ? nlohmann::json(nullptr) : value->second},
      };
    }
    return summary;
  };
  before = collect(m_state);
  after = collect(fresh);
  if (before == after) {
    return;
  }
  m_state = std::move(fresh);
  requestRebuild();
}

std::unique_ptr<Node> SettingsWindow::buildBackupsPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );
  page->addChild(
      makeLabel(
          "Timestamped snapshots taken before each save. Restore one to bring that file back, or delete old snapshots.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  const std::vector<backend::BackupInfo> allBackups = backend::listBackups();
  std::vector<backend::BackupInfo> backups;
  for (const backend::BackupInfo& backup : allBackups) {
    if (!m_searchQuery.empty()
        && !niri_ui::containsInsensitive(backup.path.filename().string(), m_searchQuery)
        && !niri_ui::containsInsensitive(backup.target.string(), m_searchQuery)) {
      continue;
    }
    backups.push_back(backup);
  }
  auto summary = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      }
  );
  summary->addChild(
      makeLabel(
          allBackups.empty() ? "No backups yet"
              : !m_searchQuery.empty()
              ? std::format("{} of {} backup{} match", backups.size(), allBackups.size(),
                            allBackups.size() == 1 ? "" : "s")
              : std::format("{} backup{}", backups.size(), backups.size() == 1 ? "" : "s"),
          Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
      )
  );
  summary->addChild(ui::spacer());
  summary->addChild(
      makeLabel(
          displayPath(files::backupDirectory()), Style::fontSizeMini * scale,
          colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  page->addChild(std::move(summary));
  if (allBackups.empty()) {
    page->addChild(
        makeLabel(
            "Backups appear here after settings are applied or a config file is updated.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    return page;
  }
  if (backups.empty()) {
    page->addChild(
        makeLabel(
            std::format("No backups match \"{}\".", m_searchQuery),
            Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    return page;
  }

  for (const backend::BackupInfo& backup : backups) {
    const bool confirmingDelete = !m_pendingDeleteBackup.empty() && m_pendingDeleteBackup == backup.path;
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceXs * scale,
            .padding = Style::spaceSm * scale,
            .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.26F),
            .styleRadius = Style::radiusMd,
            .styleRadiusScale = scale,
            .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.35F),
            .borderWidth = Style::borderWidth,
        }
    );
    auto titleRow = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    titleRow->addChild(
        makeLabel(
            backup.path.filename().string(), Style::fontSizeBody * scale,
            colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        )
    );
    titleRow->addChild(
        makeStatusBadge(
            formatBackupBytes(backup.size), colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
            colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
        )
    );
    titleRow->addChild(ui::spacer());
    titleRow->addChild(
        ui::button(
            {
                .text = m_backupDiffPath == backup.path ? "Hide diff" : "Diff",
                .fontSize = Style::fontSizeMini * scale,
                .enabled = !backup.target.empty(),
                .variant = ButtonVariant::Ghost,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, path = backup.path]() {
                      if (m_backupDiffPath == path) {
                        m_backupDiffPath.clear();
                        m_backupDiffText.clear();
                        m_backupDiffError.clear();
                        requestRebuild();
                        return;
                      }
                      const backend::DiffResult result = backend::backupDiff(path);
                      m_backupDiffPath = path;
                      m_backupDiffText = result.diff;
                      m_backupDiffError = result.ok ? "" : (result.message.empty() ? "Could not load diff." : result.message);
                      requestRebuild();
                    },
            }
        )
    );
    titleRow->addChild(
        ui::button(
            {
                .text = "Restore",
                .fontSize = Style::fontSizeMini * scale,
                .enabled = !backup.target.empty(),
                .variant = ButtonVariant::Outline,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, backup]() {
                      if (!m_trialId.empty()) {
                        m_notice = "Finish the display trial with Keep or Go back before restoring a backup.";
                        m_noticeError = true;
                        requestRebuild();
                        return;
                      }
                      const backend::ApplyResult result = backend::restoreBackup(backup.path);
                      if (!result.ok) {
                        m_notice = result.message.empty() ? "Could not restore the backup." : result.message;
                        m_noticeError = true;
                        requestRebuild();
                        return;
                      }
                      m_pendingDeleteBackup.clear();
                      if (hasPendingChanges()) {
                        m_notice = result.message + " Apply or discard pending edits, then Reload to use it.";
                        m_noticeError = false;
                        requestRebuild();
                        return;
                      }
                      m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
                      m_notice = result.message;
                      m_noticeError = false;
                      requestRebuild();
                    },
            }
        )
    );
    titleRow->addChild(
        ui::button(
            {
                .text = confirmingDelete ? "Confirm delete" : "Delete",
                .fontSize = Style::fontSizeMini * scale,
                .variant = confirmingDelete ? ButtonVariant::Destructive : ButtonVariant::Ghost,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, backup, confirmingDelete]() {
                      if (!confirmingDelete) {
                        m_pendingDeleteBackup = backup.path;
                        requestRebuild();
                        return;
                      }
                      const backend::ApplyResult result = backend::deleteBackup(backup.path);
                      if (!result.ok) {
                        m_notice = result.message.empty() ? "Could not delete the backup." : result.message;
                        m_noticeError = true;
                      } else {
                        m_notice = result.message;
                        m_noticeError = false;
                      }
                      m_pendingDeleteBackup.clear();
                      requestRebuild();
                    },
            }
        )
    );
    card->addChild(std::move(titleRow));
    card->addChild(
        makeLabel(
            backup.target.empty()
                ? "Target path was not recorded for this older backup; only delete is available."
                : "Target: " + displayPath(backup.target),
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    if (m_backupDiffPath == backup.path) {
      if (!m_backupDiffError.empty()) {
        card->addChild(
            makeLabel(m_backupDiffError, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::Error))
        );
      } else {
        card->addChild(
            ui::label(
                {
                    .text = m_backupDiffText.empty() ? "No differences." : m_backupDiffText,
                    .fontSize = Style::fontSizeMini * scale,
                    .fontFamily = std::string("monospace"),
                    .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
                    .maxLines = 0,
                }
            )
        );
      }
    }
    page->addChild(std::move(card));
  }
  return page;
}

std::unique_ptr<Flex> SettingsWindow::buildHeader(Renderer& /*renderer*/, float scale) {
  auto row = ui::row(
      {
          .align = FlexAlign::Center,
          .justify = FlexJustify::SpaceBetween,
          .gap = Style::spaceSm * scale,
      },
      ui::label(
          {
              .text = "Settings",
              .fontSize = Style::fontSizeTitle * scale,
              .fontWeight = FontWeight::Bold,
              .color = colorSpecFromRole(ColorRole::OnSurface),
              .flexGrow = 1.0F,
          }
      ),
      ui::button(
          {
              .glyph = "refresh",
              .glyphSize = Style::fontSizeBody * scale,
              .variant = ButtonVariant::Ghost,
              .tooltip = "Reload config.kdl and managed settings (Ctrl+R)",
              .minWidth = Style::controlHeightSm * scale,
              .minHeight = Style::controlHeightSm * scale,
              .padding = Style::spaceXs * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick = [this]() { reloadState(); },
              .configure = [](Button& button) { button.setTabStop(false); },
          }
      ),
      ui::button(
          {
              .glyph = "close",
              .glyphSize = Style::fontSizeBody * scale,
              .variant = ButtonVariant::Default,
              .tooltip = "Close (Esc)",
              .minWidth = Style::controlHeightSm * scale,
              .minHeight = Style::controlHeightSm * scale,
              .padding = Style::spaceXs * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick = [this]() { close(); },
              .configure = [](Button& button) { button.setTabStop(false); },
          }
      )
  );
  return row;
}

std::unique_ptr<Flex> SettingsWindow::buildFilterRow(float scale) {
  auto filters = ui::row(
      {
          .align = FlexAlign::Center,
          .justify = FlexJustify::Start,
          .wrap = true,
          .gap = Style::spaceSm * scale,
      }
  );

  std::string placeholder = "Search pages…";
  if (m_activePage == "General" || m_activePage == "Input" || m_activePage == "Layout"
      || m_activePage == "System") {
    placeholder = "Search settings…";
  } else if (m_activePage == "Displays") {
    placeholder = "Search displays…";
  } else if (m_activePage == "Keybinds") {
    placeholder = "Search keybinds…";
  } else if (m_activePage == "Autostart") {
    placeholder = "Search autostart…";
  } else if (m_activePage == "KDL") {
    placeholder = "Search rules…";
  } else if (m_activePage == "Gestures") {
    placeholder = "Search gestures…";
  } else if (m_activePage == "Animations") {
    placeholder = "Search animations…";
  } else if (m_activePage == "Backups") {
    placeholder = "Search backups…";
  }

  filters->addChild(
      ui::input(
          {
              .out = &m_searchInput,
              .value = m_searchQuery,
              .placeholder = placeholder,
              .fontSize = Style::fontSizeBody * scale,
              .controlHeight = Style::controlHeight * scale,
              .horizontalPadding = Style::spaceSm * scale,
              .clearButtonEnabled = true,
              .width = 300.0F * scale,
              .height = Style::controlHeight * scale,
              .onChange =
                  [this](const std::string& value) {
                    if (m_searchQuery != value) {
                      m_contentScrollState.offset = 0.0F;
                    }
                    m_restoreSearchCaret = m_searchInput != nullptr;
                    if (m_searchInput != nullptr) {
                      const std::int32_t raw = m_searchInput->textInputState().cursor;
                      const std::size_t caret = static_cast<std::size_t>(std::max<std::int32_t>(raw, 0));
                      m_searchCaret = std::min({caret, m_searchInput->value().size(), value.size()});
                    }
                    m_searchQuery = value;
                    m_reviewOpen = false;
                    m_pendingResetPage = false;
                    m_focusSearchOnRebuild = true;
                    requestRebuild();
                  },
          }
      )
  );
  filters->addChild(ui::spacer());

  if (pageSupportsAdvancedFilter()) {
    filters->addChild(
        makeLabel(
            "Advanced", Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant),
            FontWeight::Normal
        )
    );
    filters->addChild(
        ui::toggle(
            {
                .checked = m_showAdvanced,
                .scale = scale,
                .onChange =
                    [this](bool value) {
                      m_showAdvanced = value;
                      m_pendingResetPage = false;
                      m_contentScrollState.offset = 0.0F;
                      requestRebuild();
                    },
            }
        )
    );
  }
  if (pageSupportsOverriddenFilter()) {
    filters->addChild(
        makeLabel(
            "Overridden", Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant),
            FontWeight::Normal
        )
    );
    filters->addChild(
        ui::toggle(
            {
                .checked = m_showOverriddenOnly,
                .scale = scale,
                .onChange =
                    [this](bool value) {
                      m_showOverriddenOnly = value;
                      m_pendingResetPage = false;
                      m_contentScrollState.offset = 0.0F;
                      requestRebuild();
                    },
            }
        )
    );
  }
  if (pageSupportsReset() && m_state.loaded) {
    const bool confirming = m_pendingResetPage;
    filters->addChild(
        ui::button(
            {
                .text = confirming ? "Confirm Reset" : resetPageLabel(),
                .fontSize = Style::fontSizeCaption * scale,
                .variant = confirming ? ButtonVariant::Destructive : ButtonVariant::Ghost,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, confirming]() {
                      if (!confirming) {
                        m_pendingResetPage = true;
                        requestRebuild();
                        return;
                      }
                      resetCurrentPage();
                    },
            }
        )
    );
  }

  if (!m_trialId.empty()) {
    const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch()
    )
                           .count();
    const long long remainingMs = std::max(0LL, m_trialDeadlineMs - nowMs);
    filters->addChild(
        makeLabel(
            std::format("Trial · {}s", (remainingMs + 999) / 1000), Style::fontSizeCaption * scale,
            colorSpecFromRole(ColorRole::OnSurfaceVariant), FontWeight::Bold
        )
    );
    filters->addChild(
        ui::button(
            {
                .text = "Keep",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Outline,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [this]() { keepTrial(); },
            }
        )
    );
    filters->addChild(
        ui::button(
            {
                .text = "Go back",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Ghost,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [this]() { revertTrial(); },
            }
        )
    );
  }

  if (hasPendingChanges()) {
    if (canTryDisplays()) {
      filters->addChild(
          ui::button(
              {
                  .text = "Try",
                  .fontSize = Style::fontSizeCaption * scale,
                  .enabled = canTryDisplays(),
                  .variant = ButtonVariant::Outline,
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .onClick = [this]() { tryChanges(); },
              }
          )
      );
    }
    filters->addChild(
        ui::button(
            {
                .text = "Discard",
                .fontSize = Style::fontSizeCaption * scale,
                .enabled = hasPendingChanges(),
                .variant = ButtonVariant::Ghost,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [this]() { discardChanges(); },
            }
        )
    );
    filters->addChild(
        ui::button(
            {
                .text = "Apply",
                .fontSize = Style::fontSizeCaption * scale,
                .enabled = hasPendingChanges() && m_state.loaded,
                .variant = ButtonVariant::Primary,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [this]() { openReview(); },
            }
        )
    );
  }
  return filters;
}

std::unique_ptr<Flex> SettingsWindow::buildStatusBanner(float scale) {
  if (m_notice.empty()) {
    return nullptr;
  }
  const bool error = m_noticeError;
  auto banner = ui::row(
      {
          .align = FlexAlign::Center,
          .gap = Style::spaceSm * scale,
          .configure =
              [scale, error](Flex& row) {
                row.setPadding(Style::spaceXs * scale, Style::spaceSm * scale);
                row.setStyleRadius(Style::radiusMd, scale);
                row.setFill(colorSpecFromRole(error ? ColorRole::Error : ColorRole::Secondary, 0.14F));
                row.setBorder(
                    colorSpecFromRole(error ? ColorRole::Error : ColorRole::Secondary, 0.45F), Style::borderWidth
                );
              },
      }
  );
  auto messageColumn = ui::column(
      {
          .align = FlexAlign::Stretch,
          .maxHeight = 160.0F * scale,
          .flexGrow = 1.0F,
      }
  );
  auto messageScroll = ui::scrollView(
      {
          .contentScale = scale,
          .scrollbarVisible = true,
          .viewportPaddingH = 0.0F,
          .viewportPaddingV = 0.0F,
          .flexGrow = 1.0F,
          .configure =
              [](ScrollView& scroll) {
                scroll.clearFill();
                scroll.clearBorder();
                scroll.content()->setAlign(FlexAlign::Stretch);
              },
      }
  );
  messageScroll->content()->addChild(
      ui::label(
          {
              .text = m_notice,
              .fontSize = Style::fontSizeCaption * scale,
              .fontWeight = FontWeight::Bold,
              .color = colorSpecFromRole(error ? ColorRole::Error : ColorRole::Secondary),
              .maxLines = 0,
          }
      )
  );
  messageColumn->addChild(std::move(messageScroll));
  banner->addChild(std::move(messageColumn));
  banner->addChild(
      ui::button(
          {
              .glyph = "close",
              .glyphSize = Style::fontSizeCaption * scale,
              .variant = ButtonVariant::Ghost,
              .minWidth = Style::controlHeightSm * scale,
              .minHeight = Style::controlHeightSm * scale,
              .padding = Style::spaceXs * scale,
              .styleRadius = Style::radiusSm,
              .styleRadiusScale = scale,
              .onClick =
                  [this]() {
                    m_notice.clear();
                    requestRebuild();
                  },
          }
      )
  );
  return banner;
}

std::unique_ptr<Node> SettingsWindow::buildSidebar(float scale) {
  auto sidebarScroll = ui::scrollView(
      {
          .state = &m_sidebarScrollState,
          .contentScale = scale,
          .scrollbarVisible = true,
          .viewportPaddingH = 0.0F,
          .viewportPaddingV = 0.0F,
          .fill = colorSpecFromRole(ColorRole::Surface),
          .styleRadius = Style::radiusXl,
          .styleRadiusScale = scale,
          .minWidth = kSidebarWidth * scale,
          .fillHeight = true,
          .width = kSidebarWidth * scale,
          .height = 0.0F,
          .configure = [](ScrollView& scrollView) { scrollView.clearBorder(); },
      }
  );
  auto* nav = sidebarScroll->content();
  nav->setDirection(FlexDirection::Vertical);
  nav->setAlign(FlexAlign::Stretch);
  nav->setGap(kSidebarGap * scale);
  nav->setPadding(kSidebarPadding * scale);

  const bool filteringContent = isContentSearchPage(m_activePage) && !m_searchQuery.empty();
  std::size_t visible = 0;
  std::string currentGroup;
  for (const backend::Page& page : m_state.pages) {
    if (!filteringContent && !pageMatchesSearch(page)) {
      continue;
    }
    if (!page.group.empty() && page.group != currentGroup) {
      currentGroup = page.group;
      auto groupRow = ui::row(
          {
              .align = FlexAlign::Center,
              .gap = Style::spaceXs * scale,
              .paddingV = 4.0F * scale,
              .paddingH = 10.0F * scale,
              .fillWidth = true,
          }
      );
      auto groupLabel = makeLabel(
          page.group, Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant), FontWeight::Bold
      );
      groupLabel->setFlexGrow(1.0F);
      groupRow->addChild(std::move(groupLabel));
      nav->addChild(std::move(groupRow));
    }
    ++visible;
    const bool selected = (m_searchQuery.empty() || filteringContent) && page.id == m_activePage;
    const std::string pageId = page.id;
    nav->addChild(
        ui::button(
            {
                .text = page.title,
                .glyph = page.glyph,
                .fontSize = Style::fontSizeCaption * scale,
                .glyphSize = kPrimaryNavGlyphSize * scale,
                .contentAlign = ButtonContentAlign::Start,
                .variant = selected ? ButtonVariant::TabActive : ButtonVariant::Tab,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = kPrimaryNavPaddingH * scale,
                .gap = kPrimaryNavGap * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, pageId]() {
                      m_activePage = pageId;
                      m_searchQuery.clear();
                      m_keybindRecording.clear();
                      m_pendingResetPage = false;
                      m_reviewOpen = false;
                      m_contentScrollState.offset = 0.0F;
                      requestRebuild();
                    },
                .configure =
                    [selected](Button& button) {
                      if (selected && button.label() != nullptr) {
                        button.label()->setFontWeight(FontWeight::Bold);
                      }
                      button.setTabStop(false);
                    },
            }
        )
    );
  }
  if (visible == 0) {
    auto empty = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceXs * scale,
            .padding = Style::spaceSm * scale,
        },
        makeLabel(
            "No pages match", Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    nav->addChild(std::move(empty));
  }
  return sidebarScroll;
}

std::unique_ptr<Flex> SettingsWindow::buildBody(Renderer& /*renderer*/, float scale) {
  auto body = ui::row(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
      }
  );
  body->addChild(buildSidebar(scale));
  body->addChild(ui::separator());
  body->addChild(buildContent(scale));
  return body;
}

void SettingsWindow::addOptionRowForPage(Flex& parent, const schema::Option& option, float scale) {
  auto [value, hasValue] = resolveOptionValue(option);
  const auto pendingIt = m_pending.find(option.path);
  const bool staged = pendingIt != m_pending.end() && !pendingIt->second.is_null();
  const bool pendingReset = pendingIt != m_pending.end() && pendingIt->second.is_null();
  niri_ui::OptionRowSpec spec{
      .option = option,
      .value = &value,
      .hasValue = hasValue,
      .managed = isOptionManaged(option),
      .staged = staged,
      .pendingReset = pendingReset,
      .enabled = m_state.loaded,
      .advanced = m_showAdvanced,
      .stage =
          [this, path = option.path](const nlohmann::json& next) {
            stageOptionValue(path, next);
          },
      .clear =
          [this, path = option.path]() {
            clearOptionValue(path);
          },
      .scale = scale,
  };
  niri_ui::addOptionRow(parent, std::move(spec));
}

std::unique_ptr<Node> SettingsWindow::buildSchemaPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  const auto overridden = [this](const schema::Option& option) {
    return isOptionManaged(option) || m_pending.contains(option.path);
  };
  const auto passesFilters = [&](const schema::Option& option) {
    if (option.page != m_activePage || option.form == "keybind" || option.form == "display"
        || option.form == "raw" || option.form == "readonly") {
      return false;
    }
    if (m_showOverriddenOnly && !overridden(option)) {
      return false;
    }
    if (!m_showAdvanced && !overridden(option)) {
      if (option.page == "System" && option.section == "Debug") {
        return false;
      }
      if (option.niriKind == "gradient") {
        return false;
      }
    }
    return optionMatchesSearch(option);
  };
  const auto visibleValue = [this](const schema::Option& option) {
    const auto pending = m_pending.find(option.path);
    if (pending != m_pending.end() && !pending->second.is_null()) {
      return true;
    }
    return isOptionManaged(option);
  };
  (void)visibleValue;

  std::vector<const schema::Option*> options;
  for (const schema::Option& option : m_state.catalog.options) {
    if (passesFilters(option)) {
      options.push_back(&option);
    }
  }
  std::vector<std::string> sections;
  for (const schema::Option* option : options) {
    if (std::ranges::find(sections, option->section) == sections.end()) {
      sections.push_back(option->section);
    }
  }
  ensureExpandedDefault(m_activePage, sections.empty() ? std::string_view{} : std::string_view(sections.front()));
  auto& expanded = m_expandedSections[m_activePage];

  if (options.empty()) {
    niri_ui::addNoticeCard(
        *page, "No settings match",
        m_showOverriddenOnly ? "No overridden settings are on this page."
                             : "Try a different search term or turn off Overridden.",
        false, scale
    );
    return page;
  }

  for (const std::string& section : sections) {
    std::size_t count = 0;
    for (const schema::Option* option : options) {
      if (option->section == section) {
        ++count;
      }
    }
    auto header = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceXs * scale,
            .fillWidth = true,
        },
        niri_ui::makeLabel(
            section, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        ),
        niri_ui::makeBadge(
            std::format("{}", count), colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
            colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
        )
    );
    Flex* body = niri_ui::addCollapsibleSectionWithHeader(
        *page, m_pagePillRow, std::move(header), section, section, expanded, scale
    );
    for (const schema::Option* option : options) {
      if (option->section == section) {
        addOptionRowForPage(*body, *option, scale);
      }
    }
  }
  return page;
}

std::unique_ptr<Node> SettingsWindow::buildSearchPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );
  const auto searchable = [](const schema::Option& option) {
    return option.form != "keybind" && option.form != "display" && option.form != "raw"
        && option.form != "readonly";
  };
  std::size_t total = 0;
  for (const backend::Page& info : m_state.pages) {
    for (const schema::Option& option : m_state.catalog.options) {
      if (option.page == info.id && searchable(option) && optionMatchesSearch(option)) {
        ++total;
      }
    }
  }

  if (total == 0) {
    std::size_t pageMatches = 0;
    for (const backend::Page& info : m_state.pages) {
      if (!pageMatchesSearch(info)) {
        continue;
      }
      ++pageMatches;
      auto card = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceXs * scale,
              .configure =
                  [scale](Flex& flex) {
                    flex.setCardStyle(scale, 0.4F);
                    flex.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                  },
          }
      );
      auto row = ui::row(
          {
              .align = FlexAlign::Center,
              .gap = Style::spaceSm * scale,
              .fillWidth = true,
          },
          ui::glyph(
              {
                  .glyph = info.glyph,
                  .glyphSize = Style::fontSizeTitle * scale,
                  .color = colorSpecFromRole(ColorRole::Primary),
              }
          ),
          niri_ui::makeLabel(
              info.title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
          )
      );
      card->addChild(std::move(row));
      card->addChild(
          niri_ui::makeLabel(
              info.description, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
      const std::string pageId = info.id;
      card->addChild(
          ui::button(
              {
                  .text = "Open " + info.title,
                  .fontSize = Style::fontSizeCaption * scale,
                  .variant = ButtonVariant::Secondary,
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .onClick =
                      [this, pageId]() {
                        m_activePage = pageId;
                        m_searchQuery.clear();
                        m_reviewOpen = false;
                        m_pendingResetPage = false;
                        m_contentScrollState.offset = 0.0F;
                        requestRebuild();
                      },
              }
          )
      );
      page->addChild(std::move(card));
    }
    if (pageMatches == 0) {
      niri_ui::addNoticeCard(
          *page, "No settings found",
          "Try a different setting name, page name, or config key.", false, scale
      );
    }
    return page;
  }

  auto summary = ui::row(
      {
          .align = FlexAlign::Center,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      },
      niri_ui::makeBadge(
          std::format("{} matching setting{}", total, total == 1 ? "" : "s"),
          colorSpecFromRole(ColorRole::Primary, 0.16F), colorSpecFromRole(ColorRole::Primary), scale
      ),
      niri_ui::makeLabel(
          "Results across every settings page", Style::fontSizeCaption * scale,
          colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  page->addChild(std::move(summary));

  for (const backend::Page& info : m_state.pages) {
    std::vector<const schema::Option*> matches;
    for (const schema::Option& option : m_state.catalog.options) {
      if (option.page == info.id && searchable(option) && optionMatchesSearch(option)) {
        matches.push_back(&option);
      }
    }
    if (matches.empty()) {
      continue;
    }
    auto header = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceXs * scale,
            .fillWidth = true,
        },
        ui::glyph(
            {
                .glyph = info.glyph,
                .glyphSize = Style::fontSizeTitle * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        niri_ui::makeLabel(
            info.title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        ),
        niri_ui::makeBadge(
            std::format("{}", matches.size()), colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
            colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
        )
    );
    Flex* body = niri_ui::addSectionWithHeader(*page, std::move(header), scale);
    std::string lastSection;
    for (const schema::Option* option : matches) {
      if (option->section != lastSection) {
        lastSection = option->section;
        body->addChild(
            ui::row(
                {
                    .align = FlexAlign::Center,
                    .gap = Style::spaceXs * scale,
                    .paddingV = Style::spaceXs * scale,
                    .fillWidth = true,
                },
                niri_ui::makeLabel(
                    lastSection, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant),
                    FontWeight::Bold
                )
            )
        );
      }
      addOptionRowForPage(*body, *option, scale);
    }
  }
  return page;
}

std::unique_ptr<Node> SettingsWindow::buildContent(float scale) {
  auto contentColumn = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceSm * scale,
          .flexGrow = 1.0F,
      }
  );

  auto pageTitleRow = ui::row(
      {
          .align = FlexAlign::Center,
          .fillWidth = true,
          .configure =
              [scale](Flex& flex) {
                flex.setPadding(Style::spaceMd * scale, Style::spaceLg * scale, 0.0F, Style::spaceLg * scale);
              },
      }
  );
  auto groupJumpRow = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceXs * scale,
          .fillWidth = true,
          .configure =
              [scale](Flex& flex) {
                flex.setPadding(Style::spaceXs * scale, Style::spaceLg * scale, 0.0F, Style::spaceLg * scale);
              },
      }
  );

  auto scroll = ui::scrollView(
      {
          .state = &m_contentScrollState,
          .contentScale = scale,
          .scrollbarVisible = true,
          .viewportPaddingH = 2.0F * scale,
          .viewportPaddingV = Style::spaceSm * scale,
          .flexGrow = 1.0F,
          .configure =
              [](ScrollView& scrollView) {
                scrollView.clearFill();
                scrollView.clearBorder();
              },
      }
  );
  auto* content = scroll->content();
  content->setDirection(FlexDirection::Vertical);
  content->setAlign(FlexAlign::Stretch);
  content->setGap(0.0F);
  m_pagePillRow = groupJumpRow.get();

  const auto setHero = [&](std::string_view glyph, std::string_view title, std::string_view description) {
    auto hero = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceXs * scale,
            .flexGrow = 1.0F,
        }
    );
    hero->addChild(niri_ui::makeSectionTitle(glyph, title, scale));
    if (!description.empty()) {
      hero->addChild(
          ui::label(
              {
                  .text = std::string(description),
                  .fontSize = Style::fontSizeCaption * scale,
                  .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
                  .maxLines = 2,
              }
          )
      );
    }
    pageTitleRow->addChild(std::move(hero));
  };

  if (m_reviewOpen) {
    setHero(
        "check", "Review changes",
        "Nothing has been written yet. Review the pending changes below before confirming."
    );
    content->addChild(buildReviewPage(scale));
  } else if (!m_searchQuery.empty() && !isContentSearchPage(m_activePage)) {
    setHero(
        "search", "Search results",
        std::format("Settings matching \"{}\" across all pages.", m_searchQuery)
    );
    content->addChild(buildSearchPage(scale));
  } else {
    const backend::Page* info = findPage(m_activePage);
    if (info != nullptr) {
      setHero(info->glyph, info->title, info->description);
    }
    if (m_activePage == "Overview") {
      content->addChild(buildOverviewPage(scale));
    } else if (m_activePage == "Welcome") {
      content->addChild(buildWelcomePage(scale));
    } else if (m_activePage == "Files") {
      content->addChild(buildFilesPage(scale));
    } else if (m_activePage == "Transfer") {
      content->addChild(buildTransferPage(scale));
    } else if (m_activePage == "Displays") {
      content->addChild(buildDisplaysPage(scale));
    } else if (m_activePage == "Keybinds") {
      content->addChild(buildKeybindsPage(scale));
    } else if (m_activePage == "Autostart") {
      content->addChild(buildAutostartPage(scale));
    } else if (m_activePage == "KDL") {
      content->addChild(buildRulesPage(scale));
    } else if (m_activePage == "Gestures") {
      content->addChild(buildGesturesPage(scale));
    } else if (m_activePage == "Animations") {
      content->addChild(buildAnimationsPage(scale));
    } else if (m_activePage == "Backups") {
      content->addChild(buildBackupsPage(scale));
    } else if (m_activePage == "Check") {
      content->addChild(buildCheckPage(scale));
    } else {
      content->addChild(buildSchemaPage(scale));
    }
  }

  niri_ui::hideEmptyRow(groupJumpRow.get());
  if (pageTitleRow->children().empty()) {
    pageTitleRow->setVisible(false);
    pageTitleRow->setParticipatesInLayout(false);
  }
  m_pagePillRow = nullptr;

  contentColumn->addChild(std::move(pageTitleRow));
  contentColumn->addChild(std::move(groupJumpRow));
  contentColumn->addChild(std::move(scroll));
  return contentColumn;
}

void SettingsWindow::buildScene(float width, float height) {
  const float scale = m_uiScale;
  if (m_selectPopup != nullptr) {
    m_selectPopup->closeSelectDropdown();
  }
  m_inputDispatcher.setSceneRoot(nullptr);
  if (m_surface != nullptr) {
    m_surface->setSceneRoot(nullptr);
  }
  m_sceneRoot.reset();
  m_background = nullptr;
  m_mainContainer = nullptr;
  m_searchInput = nullptr;
  Renderer& renderer = m_surface->renderTarget().renderer();

  m_sceneRoot = ui::node({.width = width, .height = height});
  if (m_selectPopup != nullptr) {
    m_sceneRoot->setPopupContext(m_selectPopup.get());
  }
  m_sceneRoot->setAnimationManager(&m_animations);
  m_sceneRoot->setSize(width, height);
  m_sceneRoot->addChild(
      ui::box(
          {
              .width = width,
              .height = height,
              .configure =
                  [this](Box& box) {
                    m_background = &box;
                    box.setPanelStyle();
                    box.setRadius(0.0F);
                    box.setBorder(clearColor(), 0.0F);
                    box.setPosition(0.0F, 0.0F);
                    box.setFill(colorSpecFromRole(ColorRole::Surface));
                  },
          }
      )
  );
  auto main = ui::column(
      {
          .align = FlexAlign::Stretch,
          .justify = FlexJustify::Start,
          .gap = Style::spaceMd * scale,
          .padding = Style::spaceLg * scale,
          .width = width,
          .height = height,
      }
  );
  main->addChild(centeredRow(buildHeader(renderer, scale)));
  main->addChild(centeredRow(buildFilterRow(scale)));
  if (auto status = buildStatusBanner(scale)) {
    main->addChild(centeredRow(std::move(status)));
  }
  auto bodyRow = centeredRow(buildBody(renderer, scale));
  bodyRow->setFlexGrow(1.0F);
  main->addChild(std::move(bodyRow));
  main->layout(renderer);
  m_mainContainer = static_cast<Flex*>(m_sceneRoot->addChild(std::move(main)));
  m_inputDispatcher.setSceneRoot(m_sceneRoot.get());
  m_inputDispatcher.setTextInputContext(m_surface->wlSurface(), m_wayland->textInputService());
  m_surface->setSceneRoot(m_sceneRoot.get());
  if (m_searchInput != nullptr && (m_focusSearchOnRebuild || m_lastWidth == 0.0F)) {
    m_inputDispatcher.setFocus(m_searchInput->inputArea());
    if (m_restoreSearchCaret && m_focusSearchOnRebuild) {
      const std::size_t caret = std::min(m_searchCaret, m_searchQuery.size());
      m_searchInput->selectRange(caret, caret);
    }
  }
  m_restoreSearchCaret = false;
  m_focusSearchOnRebuild = false;
}

bool SettingsWindow::onPointerEvent(const PointerEvent& event) {
  if (m_surface == nullptr) {
    return false;
  }
  if (m_selectPopup != nullptr && m_selectPopup->isSelectDropdownOpen()) {
    if (m_selectPopup->onPointerEvent(event)) {
      return true;
    }
    if (event.type == PointerEvent::Type::Button && event.pressed) {
      m_selectPopup->closeSelectDropdown();
      return true;
    }
  }
  const wl_surface* const surface = m_surface->wlSurface();
  const bool onThis = event.surface != nullptr && event.surface == surface;
  switch (event.type) {
  case PointerEvent::Type::Enter:
    if (onThis) {
      m_pointerInside = true;
      m_inputDispatcher.pointerEnter(static_cast<float>(event.sx), static_cast<float>(event.sy), event.serial);
    }
    break;
  case PointerEvent::Type::Leave:
    if (onThis) {
      m_pointerInside = false;
      m_inputDispatcher.pointerLeave();
    }
    break;
  case PointerEvent::Type::Motion:
    if (onThis || m_pointerInside) {
      m_pointerInside = true;
      m_inputDispatcher.pointerMotion(static_cast<float>(event.sx), static_cast<float>(event.sy), event.serial);
    }
    break;
  case PointerEvent::Type::Button:
    if (onThis || m_pointerInside) {
      m_pointerInside = true;
      m_inputDispatcher.pointerMotion(static_cast<float>(event.sx), static_cast<float>(event.sy), event.serial);
      (void)m_inputDispatcher.pointerButton(
          static_cast<float>(event.sx), static_cast<float>(event.sy), event.button, event.pressed, event.serial,
          event.time, event.touch
      );
    }
    break;
  case PointerEvent::Type::Axis:
    if (m_pointerInside) {
      (void)m_inputDispatcher.pointerAxis(
          static_cast<float>(event.sx), static_cast<float>(event.sy), event.axis, event.axisSource, event.axisValue,
          event.axisDiscrete, event.axisValue120, event.axisLines
      );
    }
    break;
  }
  return onThis || m_pointerInside;
}

void SettingsWindow::onKeyboardEvent(const KeyboardEvent& event) {
  if (m_surface == nullptr) {
    return;
  }
  if (m_selectPopup != nullptr && m_selectPopup->isSelectDropdownOpen()) {
    m_selectPopup->onKeyboardEvent(event);
    return;
  }
  if (!m_keybindRecording.empty()) {
    if (event.pressed && !event.preedit && !event.repeat) {
      if (event.sym == XKB_KEY_Escape) {
        m_keybindRecording.clear();
        m_notice = "Shortcut recording cancelled.";
        m_noticeError = false;
        requestRebuild();
        return;
      }
      const std::string chord = chordFromKeyboardEvent(event);
      if (!chord.empty()) {
        if (m_keybindRecording == "new") {
          m_newKeyChord = chord;
        } else {
          m_keybindDraftChord = chord;
        }
        m_keybindRecording.clear();
        m_notice = "Recorded " + chord + ". Press Add or Save when ready.";
        m_noticeError = false;
        requestRebuild();
      }
    }
    return;
  }
  if (event.pressed && !event.preedit && event.sym == XKB_KEY_Escape) {
    close();
    return;
  }
  if (event.pressed && !event.preedit && (event.modifiers & KeyMod::Ctrl) != 0
      && (event.sym == XKB_KEY_r || event.sym == XKB_KEY_R)) {
    reloadState();
    return;
  }
  if (event.pressed && !event.preedit && (event.modifiers & KeyMod::Ctrl) != 0
      && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) {
    if (m_reviewOpen) {
      applyChanges();
    } else if (hasPendingChanges()) {
      openReview();
    }
    return;
  }
  if (event.pressed && !event.preedit && (event.modifiers & KeyMod::Ctrl) != 0
      && (event.sym == XKB_KEY_f || event.sym == XKB_KEY_F)) {
    if (m_searchInput != nullptr) {
      m_inputDispatcher.setFocus(m_searchInput->inputArea());
    }
    return;
  }
  m_inputDispatcher.keyEvent(event.sym, event.utf32, event.modifiers, event.pressed, event.preedit);
}
