#include "app/window.h"

#include "app/palette.h"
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
  constexpr float kWindowWidth = 1280.0F;
  constexpr float kWindowHeight = 600.0F;
  constexpr float kWindowMinWidth = 1020.0F;
  constexpr float kWindowMinHeight = 500.0F;
  constexpr float kSidebarWidth = 200.0F;
  constexpr float kSidebarPadding = 6.0F;
  constexpr float kSidebarGap = 2.0F;
  constexpr float kPrimaryNavGlyphSize = 18.0F;
  constexpr float kPrimaryNavGap = 6.0F;
  constexpr float kPrimaryNavPaddingH = 10.0F;
  constexpr float kCardFillOpacity = 0.4F;

  std::string lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
  }

  bool containsInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
      return true;
    }
    return lower(std::string(haystack)).find(lower(std::string(needle))) != std::string::npos;
  }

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

  std::unique_ptr<Flex> makeSectionTitle(std::string_view glyph, std::string_view title, float scale) {
    return ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
        },
        ui::glyph(
            {
                .glyph = std::string(glyph),
                .glyphSize = Style::fontSizeHeader * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        makeLabel(title, Style::fontSizeHeader * scale, colorSpecFromRole(ColorRole::Primary), FontWeight::Bold)
    );
  }

  Flex* addSettingsCard(Flex& parent, std::string_view title, float scale) {
    Flex* bodyRaw = nullptr;
    parent.addChild(
        ui::column(
            {
                .align = FlexAlign::Stretch,
                .gap = Style::spaceSm * scale,
                .configure =
                    [scale](Flex& container) {
                      container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                      container.setCardStyle(scale, kCardFillOpacity);
                    },
            },
            makeLabel(title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
            ui::column(
                {
                    .out = &bodyRaw,
                    .align = FlexAlign::Stretch,
                    .gap = Style::spaceSm * scale,
                }
            )
        )
    );
    return bodyRaw;
  }

  Flex* addSettingsGroupCard(
      Flex& parent, std::string_view title, const std::string& key, float scale,
      std::unordered_set<std::string>& expandedSet, Button* pill, ScrollView* scrollView
  ) {
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .configure =
                [scale](Flex& container) {
                  container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                  container.setCardStyle(scale, kCardFillOpacity);
                },
        }
    );
    auto body = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceSm * scale,
            .configure =
                [scale](Flex& container) {
                  container.setPadding(Style::spaceSm * scale, 0.0F, 0.0F, 0.0F);
                },
        }
    );
    Flex* bodyRaw = body.get();
    auto collapsible = std::make_unique<Collapsible>();
    collapsible->setScale(scale);
    collapsible->setHeaderPadding(Style::spaceXs, 0.0F);
    collapsible->setHeader(
        makeLabel(title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold)
    );
    collapsible->setBody(std::move(body));
    collapsible->setExpandedImmediate(expandedSet.contains(key));

    Collapsible* collapsibleRaw = collapsible.get();
    auto* expandedPtr = &expandedSet;
    const std::string sectionKey = key;
    if (pill != nullptr) {
      pill->setOnClick(
          [expandedPtr, sectionKey, pill, collapsibleRaw, scrollView, scale]() {
            if (expandedPtr->contains(sectionKey)) {
              expandedPtr->erase(sectionKey);
              pill->setVariant(ButtonVariant::Default);
              collapsibleRaw->setExpanded(false);
              return;
            }
            expandedPtr->insert(sectionKey);
            pill->setVariant(ButtonVariant::Primary);
            collapsibleRaw->setExpandedImmediate(true);
            if (scrollView != nullptr) {
              scrollNodeToScrollViewTop(*scrollView, *collapsibleRaw, Style::spaceMd * scale);
            }
          }
      );
    }
    collapsible->setOnToggle(
        [expandedPtr, sectionKey, pill](bool expanded) {
          if (expanded) {
            expandedPtr->insert(sectionKey);
          } else {
            expandedPtr->erase(sectionKey);
          }
          if (pill != nullptr) {
            pill->setVariant(expanded ? ButtonVariant::Primary : ButtonVariant::Default);
          }
        }
    );
    card->addChild(std::move(collapsible));
    parent.addChild(std::move(card));
    return bodyRaw;
  }

  std::unique_ptr<Flex> makeEmptyState(float scale) {
    auto emptyState = ui::column(
        {
            .align = FlexAlign::Center,
            .justify = FlexJustify::Center,
            .gap = Style::spaceSm * scale,
            .padding = (Style::spaceLg * 2.0F) * scale,
            .fill = colorSpecFromRole(ColorRole::SurfaceContainerLow),
            .styleRadius = Style::radiusMd,
            .styleRadiusScale = scale,
            .border = colorSpecFromRole(ColorRole::OutlineVariant),
            .minWidth = 360.0F * scale,
            .minHeight = 160.0F * scale,
            .fillWidth = true,
            .flexGrow = 2.0F,
        },
        makeLabel("No settings found", Style::fontSizeHeader * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeLabel(
            "Try a different setting name or config key.", Style::fontSizeBody * scale,
            colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    return ui::row(
        {.align = FlexAlign::Center, .fillWidth = true}, ui::box({.flexGrow = 0.5F}), std::move(emptyState),
        ui::box({.flexGrow = 0.5F})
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
  if (m_activePage == "overview" || m_activePage.empty() || findPage(m_activePage) == nullptr) {
    m_activePage = m_state.pages.empty() ? "General" : m_state.pages.front().id;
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

bool SettingsWindow::optionMatchesSearch(const schema::Option& option) const {
  if (m_searchQuery.empty()) {
    return true;
  }
  return containsInsensitive(option.label, m_searchQuery) || containsInsensitive(option.path, m_searchQuery)
      || containsInsensitive(option.description, m_searchQuery);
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
          .padding = Style::spaceMd * scale,
      }
  );
  page->addChild(
      makeLabel(
          "Nothing has been written yet. Review the pending changes below before confirming.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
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
      addDetail(value.is_null() ? "Reset to inherited KDL" : "Managed KDL updated");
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
          .padding = Style::spaceMd * scale,
      }
  );
  page->addChild(
      makeLabel(
          "Timestamped snapshots taken before each save. Restore one to bring that file back, or delete old snapshots.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  const std::vector<backend::BackupInfo> backups = backend::listBackups();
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
          backups.empty() ? "No backups yet"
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
  if (backups.empty()) {
    page->addChild(
        makeLabel(
            "Backups appear here after settings are applied or a config file is updated.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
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
          .gap = Style::spaceMd * scale,
      }
  );

  filters->addChild(
      ui::input(
          {
              .out = &m_searchInput,
              .value = m_searchQuery,
              .placeholder = "Search settings…",
              .fontSize = Style::fontSizeBody * scale,
              .controlHeight = Style::controlHeight * scale,
              .horizontalPadding = Style::spaceSm * scale,
              .clearButtonEnabled = true,
              .width = 320.0F * scale,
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
                    m_focusSearchOnRebuild = true;
                    requestRebuild();
                  },
          }
      )
  );
  filters->addChild(ui::spacer());
  filters->addChild(
      makeLabel(
          "Advanced", Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant), FontWeight::Normal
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
  filters->addChild(
      makeLabel(
          "Overridden", Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant), FontWeight::Normal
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

  bool pageHasOverrides = false;
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.page != m_activePage || option.form == "keybind" || option.form == "readonly") {
      continue;
    }
    if (m_state.managed.contains(option.path) || m_pending.contains(option.path)) {
      pageHasOverrides = true;
      break;
    }
  }
  if (pageHasOverrides) {
    filters->addChild(
        ui::button(
            {
                .text = m_pendingResetPage ? "Confirm Reset" : "Reset Page",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = m_pendingResetPage ? ButtonVariant::Destructive : ButtonVariant::Ghost,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this]() {
                      if (!m_pendingResetPage) {
                        m_pendingResetPage = true;
                        requestRebuild();
                        return;
                      }
                      m_pendingResetPage = false;
                      for (const schema::Option& option : m_state.catalog.options) {
                        if (option.page != m_activePage || option.form == "keybind"
                            || option.form == "readonly") {
                          continue;
                        }
                        if (m_state.managed.contains(option.path) || m_pending.contains(option.path)) {
                          m_pending[option.path] = nullptr;
                        }
                      }
                      m_notice.clear();
                      m_noticeError = false;
                      requestRebuild();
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

  const bool searchActive = !m_searchQuery.empty();
  for (const backend::Page& page : m_state.pages) {
    const bool selected = !searchActive && page.id == m_activePage;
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
          .configure = [scale](Flex& flex) { flex.setPadding(Style::spaceMd * scale, Style::spaceLg * scale, 0.0F, Style::spaceLg * scale); },
      }
  );
  auto groupJumpRow = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceXs * scale,
          .fillWidth = true,
          .configure = [scale](Flex& flex) { flex.setPadding(Style::spaceSm * scale, Style::spaceLg * scale, 0.0F, Style::spaceLg * scale); },
      }
  );

  auto scroll = ui::scrollView(
      {
          .state = &m_contentScrollState,
          .contentScale = scale,
          .scrollbarVisible = true,
          .viewportPaddingH = 0.0F,
          .viewportPaddingV = Style::spaceSm * scale,
          .flexGrow = 1.0F,
          .onScrollChanged = [](float) {},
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
  content->setGap(Style::spaceMd * scale);

  const bool searching = !m_searchQuery.empty();
  const auto isOverridden = [this](const schema::Option& option) {
    if (m_state.managed.contains(option.path)) {
      return true;
    }
    const auto pending = m_pending.find(option.path);
    return pending != m_pending.end() && !pending->second.is_null();
  };
  const auto passesFilters = [&](const schema::Option& option) {
    if (!m_showAdvanced && option.form == "raw") {
      return false;
    }
    return optionMatchesSearch(option) && (!m_showOverriddenOnly || isOverridden(option));
  };
  const auto resolveValue = [this](const schema::Option& option) -> std::pair<nlohmann::json, bool> {
    const auto pending = m_pending.find(option.path);
    if (pending != m_pending.end()) {
      if (pending->second.is_null()) {
        return {option.defaultValue, false};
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
    return {nullptr, false};
  };
  const auto stageValue = [this](std::string_view path, const nlohmann::json& value) {
    m_pending[std::string(path)] = value;
    m_notice.clear();
    m_noticeError = false;
    requestRebuild();
  };
  const auto clearValue = [this](std::string_view path) {
    m_pending[std::string(path)] = nullptr;
    m_notice.clear();
    m_noticeError = false;
    requestRebuild();
  };

  const auto addOptionRow = [&](Flex& parent, const schema::Option& option) {
    const auto [current, hasValue] = resolveValue(option);
    const bool overridden = isOverridden(option);
    const bool managed = m_state.managed.contains(option.path) || m_pending.contains(option.path);

    if (option.form == "keybind") {
      std::string chord = option.keyChord.empty() ? option.label : option.keyChord;
      std::string action = option.keyAction;
      bool stagedRemoval = false;
      const auto pendingIt = m_pending.find(option.path);
      if (pendingIt != m_pending.end()) {
        if (pendingIt->second.is_null()) {
          stagedRemoval = true;
        } else if (pendingIt->second.is_object()) {
          chord = pendingIt->second.value("chord", chord);
          action = pendingIt->second.value("action", action);
        }
      }
      auto chordState = std::make_shared<std::string>(chord);
      auto actionState = std::make_shared<std::string>(action);
      const auto stageKeybind = [this, path = option.path, chordState, actionState]() {
        m_pending[std::string(path)] = nlohmann::json{{"chord", *chordState}, {"action", *actionState}};
        m_notice.clear();
        m_noticeError = false;
        requestRebuild();
      };
      auto row = ui::row(
          {
              .align = FlexAlign::Center,
              .gap = Style::spaceSm * scale,
              .paddingV = 2.0F * scale,
              .minHeight = Style::controlHeightSm * scale,
              .fillWidth = true,
          }
      );
      if (stagedRemoval) {
        row->addChild(
            makeStatusBadge(
                "Removing", colorSpecFromRole(ColorRole::Error, 0.14F), colorSpecFromRole(ColorRole::Error), scale
            )
        );
      }
      row->addChild(
          ui::input(
              {
                  .value = chord,
                  .placeholder = "Mod+B",
                  .fontSize = Style::fontSizeCaption * scale,
                  .controlHeight = Style::controlHeightSm * scale,
                  .horizontalPadding = Style::spaceSm * scale,
                  .width = 160.0F * scale,
                  .height = Style::controlHeightSm * scale,
                  .onChange = [chordState](const std::string& value) { *chordState = value; },
                  .onSubmit = [chordState, stageKeybind](const std::string& value) {
                    *chordState = value;
                    stageKeybind();
                  },
                  .submitOnFocusLoss = true,
              }
          )
      );
      row->addChild(
          ui::input(
              {
                  .value = action,
                  .placeholder = "spawn \"firefox\"",
                  .fontSize = Style::fontSizeCaption * scale,
                  .controlHeight = Style::controlHeightSm * scale,
                  .horizontalPadding = Style::spaceSm * scale,
                  .width = 340.0F * scale,
                  .height = Style::controlHeightSm * scale,
                  .flexGrow = 1.0F,
                  .onChange = [actionState](const std::string& value) { *actionState = value; },
                  .onSubmit = [actionState, stageKeybind](const std::string& value) {
                    *actionState = value;
                    stageKeybind();
                  },
                  .submitOnFocusLoss = true,
              }
          )
      );
      if (stagedRemoval) {
        row->addChild(
            ui::button(
                {
                    .glyph = "arrow-back-up",
                    .glyphSize = Style::fontSizeBody * scale,
                    .variant = ButtonVariant::Ghost,
                    .tooltip = "Undo remove",
                    .minWidth = Style::controlHeightSm * scale,
                    .minHeight = Style::controlHeightSm * scale,
                    .padding = Style::spaceXs * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick =
                        [this, path = option.path]() {
                          m_pending.erase(std::string(path));
                          requestRebuild();
                        },
                }
            )
        );
      } else {
        row->addChild(
            ui::button(
                {
                    .glyph = "trash",
                    .glyphSize = Style::fontSizeBody * scale,
                    .variant = ButtonVariant::Ghost,
                    .tooltip = "Remove keybind",
                    .minWidth = Style::controlHeightSm * scale,
                    .minHeight = Style::controlHeightSm * scale,
                    .padding = Style::spaceXs * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick = [clearValue, path = option.path]() { clearValue(path); },
                }
            )
        );
      }
      parent.addChild(std::move(row));
      return;
    }

    auto copy = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceXs * scale,
            .flexGrow = 1.0F,
        }
    );
    auto titleRow = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    titleRow->addChild(
        makeLabel(
            option.label.empty() ? option.path : option.label, Style::fontSizeBody * scale,
            colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        )
    );
    copy->addChild(std::move(titleRow));
    if (!option.description.empty()) {
      copy->addChild(
          ui::label(
              {
                  .text = option.description,
                  .fontSize = Style::fontSizeCaption * scale,
                  .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
                  .maxLines = option.form == "readonly" ? 0 : 5,
              }
          )
      );
    }

    auto actions = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
        }
    );
    if (overridden) {
      actions->addChild(
          makeStatusBadge(
              "Override", colorSpecFromRole(ColorRole::PrimaryContainer),
              colorSpecFromRole(ColorRole::OnPrimaryContainer), scale
          )
      );
    }
    if (managed) {
      actions->addChild(
          ui::button(
              {
                  .text = "Reset",
                  .fontSize = Style::fontSizeCaption * scale,
                  .variant = ButtonVariant::Ghost,
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .onClick = [clearValue, path = option.path]() { clearValue(path); },
              }
          )
      );
    }

    const bool readOnlyOption = option.form == "readonly";
    std::unique_ptr<Node> control;
    if (!readOnlyOption) {
      schema_form::Context context{
          .option = option,
          .value = hasValue ? &current : nullptr,
          .hasValue = hasValue,
          .managed = managed,
          .enabled = m_state.loaded,
          .scale = scale,
          .unit = option.unit,
          .defaultLabel = "Default",
          .placeholder = option.placeholder,
          .stage = [stageValue, path = option.path](const nlohmann::json& value) { stageValue(path, value); },
          .clear = [clearValue, path = option.path]() { clearValue(path); },
      };
      control = schema_form::buildControl(context);
    }

    const bool blockLayout = option.kind == schema::Kind::StringArray
        || option.kind == schema::Kind::StringOrStringArray || option.kind == schema::Kind::Map;
    if (!blockLayout && control != nullptr) {
      actions->addChild(std::move(control));
    }
    if (blockLayout) {
      auto header = ui::row(
          {
              .align = FlexAlign::Center,
              .justify = FlexJustify::SpaceBetween,
              .gap = Style::spaceXs * scale,
              .paddingV = 2.0F * scale,
              .minHeight = Style::controlHeight * scale,
          },
          std::move(copy), std::move(actions)
      );
      auto block = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceSm * scale,
              .paddingV = 2.0F * scale,
              .fillWidth = true,
          },
          std::move(header)
      );
      control->setFlexGrow(1.0F);
      auto controlRow = ui::row(
          {
              .align = FlexAlign::Stretch,
              .fillWidth = true,
          },
          std::move(control)
      );
      block->addChild(std::move(controlRow));
      parent.addChild(std::move(block));
    } else {
      auto row = ui::row(
          {
              .align = FlexAlign::Center,
              .justify = FlexJustify::SpaceBetween,
              .gap = Style::spaceXs * scale,
              .paddingV = 2.0F * scale,
              .minHeight = Style::controlHeight * scale,
          },
          std::move(copy), std::move(actions)
      );
      parent.addChild(std::move(row));
    }
  };

  if (m_reviewOpen) {
    pageTitleRow->addChild(makeSectionTitle("check", "Review changes", scale));
    content->addChild(buildReviewPage(scale));
  } else if (searching) {
    std::string lastPage;
    Flex* pageSection = nullptr;
    std::string lastSection;
    Flex* sectionCard = nullptr;
    std::size_t matches = 0;
    for (const backend::Page& page : m_state.pages) {
      for (const schema::Option& option : m_state.catalog.options) {
        if (option.page != page.id || !passesFilters(option)) {
          continue;
        }
        if (lastPage != page.id) {
          lastPage = page.id;
          lastSection.clear();
          sectionCard = nullptr;
          auto section = ui::column(
              {
                  .align = FlexAlign::Stretch,
                  .gap = Style::spaceSm * scale,
                  .padding = Style::spaceLg * scale,
                  .fill = clearColorSpec(),
              },
              makeSectionTitle(page.glyph, page.title, scale)
          );
          pageSection = section.get();
          content->addChild(std::move(section));
        }
        if (pageSection == nullptr) {
          continue;
        }
        if (lastSection != option.section) {
          lastSection = option.section;
          sectionCard = addSettingsCard(*pageSection, option.section, scale);
        }
        if (sectionCard != nullptr) {
          addOptionRow(*sectionCard, option);
          ++matches;
        }
      }
    }
    if (matches == 0) {
      content->addChild(makeEmptyState(scale));
    }
  } else {
    const bool keybindsPage = m_activePage == "Keybinds";
    const bool backupsPage = m_activePage == "Backups";
    const backend::Page* info = findPage(m_activePage);
    if (info != nullptr) {
      pageTitleRow->addChild(makeSectionTitle(info->glyph, info->title, scale));
    }
    if (keybindsPage) {
      const std::filesystem::path bindsPath = m_state.configPath.parent_path() / "binds.kdl";
      std::error_code existsEc;
      const bool bindsExists = std::filesystem::exists(bindsPath, existsEc) && !existsEc;
      pageTitleRow->addChild(ui::spacer());
      pageTitleRow->addChild(
          ui::button(
              {
                  .text = displayPath(bindsPath),
                  .glyph = "file-text",
                  .fontSize = Style::fontSizeCaption * scale,
                  .glyphSize = Style::fontSizeCaption * scale,
                  .enabled = bindsExists,
                  .variant = ButtonVariant::Outline,
                  .tooltip = "Open keybinds file in editor",
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .onClick =
                      [this, bindsPath]() {
                        const command::Result result =
                            command::run({"gio", "open", bindsPath.string()}, std::chrono::milliseconds(1500));
                        if (!result.ok()) {
                          m_notice = "Could not open " + bindsPath.string() + " in the editor.";
                          m_noticeError = true;
                          requestRebuild();
                        }
                      },
              }
          )
      );
    }
    std::vector<const schema::Option*> options;
    for (const schema::Option& option : m_state.catalog.options) {
      if (option.page == m_activePage && passesFilters(option)) {
        options.push_back(&option);
      }
    }
    std::vector<std::string> sections;
    for (const schema::Option* option : options) {
      if (std::ranges::find(sections, option->section) == sections.end()) {
        sections.push_back(option->section);
      }
    }
    auto& expanded = m_expandedSections[m_activePage];
    if (!m_seededPages.contains(m_activePage)) {
      m_seededPages.insert(m_activePage);
      if (!sections.empty()) {
        expanded.insert(sections.front());
      }
    }

    if (!options.empty() || keybindsPage) {
      auto sectionColumn = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceSm * scale,
              .padding = Style::spaceLg * scale,
              .fill = clearColorSpec(),
          }
      );
      Flex* sectionColumnRaw = sectionColumn.get();
      content->addChild(std::move(sectionColumn));
      if (keybindsPage) {
        auto addCard = ui::column(
            {
                .align = FlexAlign::Stretch,
                .gap = Style::spaceSm * scale,
                .configure =
                    [scale](Flex& container) {
                      container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                      container.setCardStyle(scale, kCardFillOpacity);
                    },
            },
            makeLabel("Add keybind", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold)
        );
        auto addRow = ui::row(
            {
                .align = FlexAlign::Center,
                .gap = Style::spaceSm * scale,
                .fillWidth = true,
            }
        );
        addRow->addChild(
            ui::input(
                {
                    .value = m_newKeyChord,
                    .placeholder = "Mod+B",
                    .fontSize = Style::fontSizeCaption * scale,
                    .controlHeight = Style::controlHeightSm * scale,
                    .horizontalPadding = Style::spaceSm * scale,
                    .width = 160.0F * scale,
                    .height = Style::controlHeightSm * scale,
                    .onChange = [this](const std::string& value) { m_newKeyChord = value; },
                }
            )
        );
        addRow->addChild(
            ui::input(
                {
                    .value = m_newKeyAction,
                    .placeholder = "spawn \"firefox\"",
                    .fontSize = Style::fontSizeCaption * scale,
                    .controlHeight = Style::controlHeightSm * scale,
                    .horizontalPadding = Style::spaceSm * scale,
                    .width = 340.0F * scale,
                    .height = Style::controlHeightSm * scale,
                    .flexGrow = 1.0F,
                    .onChange = [this](const std::string& value) { m_newKeyAction = value; },
                }
            )
        );
        addRow->addChild(
            ui::button(
                {
                    .text = "Add",
                    .fontSize = Style::fontSizeCaption * scale,
                    .variant = ButtonVariant::Primary,
                    .minHeight = Style::controlHeightSm * scale,
                    .paddingV = Style::spaceXs * scale,
                    .paddingH = Style::spaceSm * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick =
                        [this]() {
                          if (m_newKeyChord.empty() || m_newKeyAction.empty()) {
                            m_notice = "Enter both a key chord and an action.";
                            m_noticeError = true;
                            requestRebuild();
                            return;
                          }
                          m_pending["keybind.new"] = nlohmann::json{
                              {"chord", m_newKeyChord},
                              {"action", m_newKeyAction},
                          };
                          m_newKeyChord.clear();
                          m_newKeyAction.clear();
                          m_notice = "Keybind staged. Review and press Apply.";
                          m_noticeError = false;
                          requestRebuild();
                        },
                }
            )
        );
        addCard->addChild(std::move(addRow));
        sectionColumnRaw->addChild(std::move(addCard));
      }
      for (const std::string& section : sections) {
        Button* pill = nullptr;
        groupJumpRow->addChild(
            ui::button(
                {
                    .out = &pill,
                    .text = section,
                    .fontSize = Style::fontSizeCaption * scale,
                    .variant = expanded.contains(section) ? ButtonVariant::Primary : ButtonVariant::Default,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                }
            )
        );
        Flex* cardBody = addSettingsGroupCard(
            *sectionColumnRaw, section, section, scale, expanded, pill, scroll.get()
        );
        for (const schema::Option* option : options) {
          if (option->section == section) {
            addOptionRow(*cardBody, *option);
          }
        }
      }
    } else if (backupsPage) {
      content->addChild(buildBackupsPage(scale));
    } else if (!keybindsPage) {
      content->addChild(makeEmptyState(scale));
    }
  }

  if (pageTitleRow->children().empty()) {
    pageTitleRow->setVisible(false);
    pageTitleRow->setParticipatesInLayout(false);
  }
  if (groupJumpRow->children().empty()) {
    groupJumpRow->setVisible(false);
    groupJumpRow->setParticipatesInLayout(false);
  }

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
