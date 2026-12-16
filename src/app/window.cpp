#include "app/window.h"

#include "app/palette.h"
#include "app/schema_form.h"
#include "core/backend.h"
#include "core/log.h"
#include "render/core/renderer.h"
#include "render/render_context.h"
#include "ui/builders.h"
#include "ui/controls/box.h"
#include "ui/controls/button.h"
#include "ui/controls/collapsible.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/image.h"
#include "ui/controls/input.h"
#include "ui/controls/label.h"
#include "ui/controls/separator.h"
#include "ui/palette.h"
#include "ui/scroll_into_view.h"
#include "ui/style.h"
#include "core/input/key_modifiers.h"
#include "util/string_utils.h"
#include "wayland/toplevel_surface.h"
#include "wayland/wayland_connection.h"
#include "wayland/wayland_seat.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
  constexpr Logger kLog("window");
  constexpr float kWindowWidth = 1100.0F;
  constexpr float kWindowHeight = 700.0F;
  constexpr float kWindowMinWidth = 860.0F;
  constexpr float kWindowMinHeight = 520.0F;
  constexpr float kSidebarWidth = 218.0F;
  constexpr float kContentMaxWidth = 1120.0F;

  std::unique_ptr<Label> makeLabel(
      std::string_view text, float size, const ColorSpec& color, FontWeight weight = FontWeight::Normal
  ) {
    return ui::label({.text = std::string(text), .fontSize = size, .fontWeight = weight, .color = color});
  }

  std::unique_ptr<Flex> makeBadge(
      std::string_view text, const ColorSpec& fill, const ColorSpec& color, float scale
  ) {
    return ui::row(
        {.align = FlexAlign::Center, .justify = FlexJustify::Center, .gap = 0.0F,
         .paddingV = 2.0F * scale, .paddingH = 7.0F * scale, .fill = fill,
         .radius = Style::scaledRadiusSm(scale)},
        makeLabel(text, Style::fontSizeMini * scale, color, FontWeight::Bold)
    );
  }

  std::unique_ptr<Flex> buildPageHero(
      std::string_view glyph, std::string_view title, std::string_view description, float scale
  ) {
    auto hero = ui::column({
        .align = FlexAlign::Start, .gap = Style::spaceXs * scale, .fillWidth = true,
        .configure = [scale](Flex& flex) { flex.setCardStyle(scale, 0.46F); flex.setPadding(Style::spaceLg * scale); },
    });
    auto row = ui::row({.align = FlexAlign::Center, .gap = Style::spaceMd * scale, .fillWidth = true});
    row->addChild(ui::row(
        {.align = FlexAlign::Center, .justify = FlexJustify::Center,
         .fill = colorSpecFromRole(ColorRole::Primary, 0.14F), .radius = Style::scaledRadiusMd(scale),
         .width = 48.0F * scale, .height = 48.0F * scale},
        ui::glyph({.glyph = std::string(glyph), .glyphSize = 26.0F * scale,
                   .color = colorSpecFromRole(ColorRole::Primary)})
    ));
    auto text = ui::column({.align = FlexAlign::Stretch, .gap = Style::spaceXs * scale, .flexGrow = 1.0F});
    auto titleRow = ui::row({.align = FlexAlign::Center, .wrap = true, .gap = Style::spaceXs * scale, .fillWidth = true});
    titleRow->addChild(makeLabel(title, Style::fontSizeHeader * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold));
    titleRow->addChild(makeBadge("Live", colorSpecFromRole(ColorRole::Primary, 0.16F), colorSpecFromRole(ColorRole::Primary), scale));
    text->addChild(std::move(titleRow));
    text->addChild(makeLabel(description, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)));
    row->addChild(std::move(text));
    hero->addChild(std::move(row));
    return hero;
  }

  Flex* addPillRow(Flex& parent, float scale) {
    auto row = ui::row({.align = FlexAlign::Center, .wrap = true, .gap = Style::spaceXs * scale, .fillWidth = true});
    Flex* raw = row.get();
    parent.addChild(std::move(row));
    return raw;
  }

  void hideEmptyPillRow(Flex* row) {
    if (row == nullptr || !row->children().empty()) return;
    row->setVisible(false);
    row->setParticipatesInLayout(false);
  }

  Flex* addSection(Flex& parent, std::string_view title, float scale) {
    auto card = ui::column({
        .align = FlexAlign::Stretch, .gap = Style::spaceSm * scale,
        .configure = [scale](Flex& flex) { flex.setCardStyle(scale, 0.42F); flex.setPadding(Style::cardPadding * scale); },
    });
    card->addChild(makeLabel(title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold));
    Flex* body = card.get();
    parent.addChild(std::move(card));
    return body;
  }

  Flex* addCollapsibleSection(
      Flex& parent, Flex* pillRow, std::string_view title, std::string_view key,
      std::unordered_set<std::string>& expandedSet, float scale
  ) {
    const std::string sectionKey(key);
    auto* expandedSetPtr = &expandedSet;
    auto card = ui::column({
        .align = FlexAlign::Stretch, .gap = Style::spaceSm * scale,
        .configure = [scale](Flex& flex) { flex.setCardStyle(scale, 0.42F); flex.setPadding(Style::cardPadding * scale); },
    });
    auto body = ui::column({
        .align = FlexAlign::Stretch, .gap = Style::spaceSm * scale,
        .configure = [scale](Flex& flex) { flex.setPadding(Style::spaceSm * scale, 0.0F, 0.0F, 0.0F); },
    });
    Flex* bodyRaw = body.get();
    auto collapsible = std::make_unique<Collapsible>();
    collapsible->setScale(scale);
    collapsible->setHeaderPadding(Style::spaceXs, 0.0F);
    collapsible->setHeader(makeLabel(title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold));
    collapsible->setBody(std::move(body));
    collapsible->setExpandedImmediate(expandedSetPtr->contains(sectionKey));
    Button* pill = nullptr;
    if (pillRow != nullptr) {
      pillRow->addChild(ui::button({
          .out = &pill, .text = std::string(title), .fontSize = Style::fontSizeCaption * scale,
          .variant = expandedSetPtr->contains(sectionKey) ? ButtonVariant::Primary : ButtonVariant::Default,
          .minHeight = Style::controlHeightSm * scale, .paddingV = Style::spaceXs * scale,
          .paddingH = Style::spaceSm * scale, .radius = Style::scaledRadiusMd(scale),
      }));
    }
    Collapsible* collapsibleRaw = collapsible.get();
    if (pill != nullptr) {
      pill->setOnClick([expandedSetPtr, sectionKey, pill, collapsibleRaw, scale]() {
        if (expandedSetPtr->contains(sectionKey)) {
          expandedSetPtr->erase(sectionKey);
          pill->setVariant(ButtonVariant::Default);
          collapsibleRaw->setExpanded(false);
          return;
        }
        expandedSetPtr->insert(sectionKey);
        pill->setVariant(ButtonVariant::Primary);
        collapsibleRaw->setExpandedImmediate(true);
        if (ScrollView* scrollView = findEnclosingScrollView(collapsibleRaw)) {
          scrollNodeToScrollViewTop(*scrollView, *collapsibleRaw, Style::spaceMd * scale);
        }
      });
    }
    collapsible->setOnToggle([expandedSetPtr, sectionKey, pill](bool expanded) {
      if (expanded) expandedSetPtr->insert(sectionKey);
      else expandedSetPtr->erase(sectionKey);
      if (pill != nullptr) pill->setVariant(expanded ? ButtonVariant::Primary : ButtonVariant::Default);
    });
    card->addChild(std::move(collapsible));
    parent.addChild(std::move(card));
    return bodyRaw;
  }

  std::string lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
  }

  bool containsInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    return lower(std::string(haystack)).find(lower(std::string(needle))) != std::string::npos;
  }

} // namespace

SettingsWindow::SettingsWindow() = default;
SettingsWindow::~SettingsWindow() { destroyWindow(); }

bool SettingsWindow::initialize(
    WaylandConnection& wayland, RenderContext& renderContext, float uiScale,
    backend::State state, app::AssetPaths assets, std::string initialPage
) {
  m_wayland = &wayland;
  m_renderContext = &renderContext;
  m_uiScale = std::max(0.5F, uiScale);
  m_state = std::move(state);
  m_assets = std::move(assets);
  m_activePage = initialPage;
  if (m_activePage == "overview" || m_activePage.empty() || findPage(m_activePage) == nullptr) {
    m_activePage = m_state.pages.empty() ? "General" : m_state.pages.front().id;
  }
  if (!m_state.loaded) {
    m_notice = m_state.error.empty() ? "Could not load the Niri backend state." : m_state.error;
    m_noticeError = true;
  }
  if (!m_state.warning.empty() && m_notice.empty()) {
    m_notice = m_state.warning;
    m_noticeError = false;
  }

  if (!m_wayland->hasXdgShell()) {
    kLog.error("the compositor does not expose xdg-shell");
    return false;
  }
  wl_output* output = m_wayland->lastPointerOutput();
  if (output == nullptr) {
    const auto& outputs = m_wayland->outputs();
    if (!outputs.empty()) output = outputs.front().output;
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
    desiredWidth = std::min(desiredWidth, outputWidth);
    desiredHeight = std::min(desiredHeight, outputHeight);
    minWidth = std::min(minWidth, outputWidth);
    minHeight = std::min(minHeight, outputHeight);
  }

  m_surface = std::make_unique<ToplevelSurface>(*m_wayland);
  m_surface->setRenderContext(m_renderContext);
  m_surface->setAnimationManager(&m_animations);
  m_surface->setClosedCallback([this]() { if (m_onClose) m_onClose(); });
  m_surface->setConfigureCallback([this](std::uint32_t, std::uint32_t) { if (m_surface) m_surface->requestLayout(); });
  m_surface->setPrepareFrameCallback([this](bool needsUpdate, bool needsLayout) { prepareFrame(needsUpdate, needsLayout); });
  m_surface->setScaleChangedCallback([this](float) { requestRebuild(); });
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
  m_inputDispatcher.setCursorShapeCallback([this](std::uint32_t serial, std::uint32_t shape) {
    if (m_wayland != nullptr) m_wayland->setCursorShape(serial, shape);
  });
  m_rebuildRequested = true;
  m_focusSearchOnRebuild = true;
  m_surface->requestLayout();
  m_wayland->activateSurface(m_surface->wlSurface());
  return true;
}

void SettingsWindow::setOnClose(std::function<void()> callback) { m_onClose = std::move(callback); }
void SettingsWindow::close() { if (m_onClose) m_onClose(); }
wl_surface* SettingsWindow::wlSurface() const noexcept { return m_surface ? m_surface->wlSurface() : nullptr; }
bool SettingsWindow::ownsKeyboardSurface(wl_surface* surface) const noexcept {
  return m_surface != nullptr && surface != nullptr && surface == m_surface->wlSurface();
}
void SettingsWindow::destroyWindow() {
  m_inputDispatcher.setSceneRoot(nullptr);
  if (m_surface != nullptr) {
    m_surface->setSceneRoot(nullptr);
    m_surface.reset();
  }
  m_sceneRoot.reset();
  m_background = nullptr;
  m_mainContainer = nullptr;
  m_searchInput = nullptr;
}
void SettingsWindow::requestRebuild() {
  if (m_surface == nullptr) return;
  m_rebuildRequested = true;
  m_surface->requestLayout();
}
void SettingsWindow::prepareFrame(bool, bool needsLayout) {
  if (m_renderContext == nullptr || m_surface == nullptr) return;
  const std::uint32_t width = m_surface->width();
  const std::uint32_t height = m_surface->height();
  if (width == 0 || height == 0) return;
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
  if (m_background != nullptr) m_background->setSize(width, height);
  if (m_mainContainer != nullptr) m_mainContainer->setSize(width, height);
}

const backend::Page* SettingsWindow::findPage(std::string_view id) const {
  for (const backend::Page& page : m_state.pages) {
    if (page.id == id || page.title == id) return &page;
  }
  return nullptr;
}

bool SettingsWindow::pageMatchesSearch(const backend::Page& page) const {
  if (m_searchQuery.empty()) return true;
  return containsInsensitive(page.title, m_searchQuery) || containsInsensitive(page.keywords, m_searchQuery)
      || containsInsensitive(page.id, m_searchQuery);
}

std::vector<const backend::Page*> SettingsWindow::visiblePages() const {
  std::vector<const backend::Page*> pages;
  for (const backend::Page& page : m_state.pages) {
    if (pageMatchesSearch(page)) pages.push_back(&page);
  }
  return pages;
}

void SettingsWindow::reloadState() {
  m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
  m_pending.clear();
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

void SettingsWindow::applyChanges() {
  if (m_pending.empty()) return;
  backend::ApplyResult result = backend::apply(
      m_state.configPath, m_state.managedPath, m_state.outputsPath, m_pending
  );
  m_notice = result.message;
  m_noticeError = !result.ok;
  m_pending.clear();
  m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
  requestRebuild();
}

void SettingsWindow::discardChanges() {
  m_pending.clear();
  m_notice = "Discarded unapplied edits.";
  m_noticeError = false;
  requestRebuild();
}

std::unique_ptr<Node> SettingsWindow::buildHeader(Renderer& renderer, float scale) {
  auto header = ui::row({.align = FlexAlign::Center, .justify = FlexJustify::Start, .gap = Style::spaceMd * scale, .fillWidth = true});
  auto logo = ui::image({
      .fit = ImageFit::Contain, .width = 42.0F * scale, .height = 42.0F * scale,
      .configure = [this, &renderer, scale](Image& image) {
        image.setStyleRadius(10.0F, scale);
        image.setSourceFile(renderer, m_assets.icon.string(), {.targetSize = static_cast<int>(84.0F * scale), .mipmap = true});
      },
  });
  header->addChild(std::move(logo));
  auto titles = ui::column({.align = FlexAlign::Start, .gap = 0.0F});
  titles->addChild(makeLabel("Niri Settings", Style::fontSizeHeader * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold));
  titles->addChild(makeLabel("A standalone control center for the Niri compositor", Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)));
  header->addChild(std::move(titles));
  header->addChild(ui::spacer());
  header->addChild(ui::button({
      .text = "Reload", .glyph = "refresh", .fontSize = Style::fontSizeCaption * scale,
      .glyphSize = Style::fontSizeCaption * scale, .variant = ButtonVariant::Ghost,
      .tooltip = "Reload config.kdl and the managed settings from disk (Ctrl+R)",
      .minHeight = Style::controlHeightSm * scale, .paddingV = Style::spaceXs * scale,
      .paddingH = Style::spaceSm * scale, .radius = Style::scaledRadiusMd(scale),
      .onClick = [this]() { reloadState(); },
  }));
  header->addChild(ui::button({
      .glyph = "x", .glyphSize = 18.0F * scale, .variant = ButtonVariant::Ghost, .tooltip = "Close",
      .minWidth = Style::controlHeight * scale, .minHeight = Style::controlHeight * scale,
      .padding = Style::spaceXs * scale, .radius = Style::scaledRadiusMd(scale),
      .onClick = [this]() { close(); },
  }));
  return header;
}

std::unique_ptr<Node> SettingsWindow::buildFilterRow(float scale) {
  auto filters = ui::row({.align = FlexAlign::Center, .justify = FlexJustify::Start, .gap = Style::spaceMd * scale, .fillWidth = true});
  const backend::Page* page = findPage(m_activePage);
  std::string placeholder = page != nullptr ? "Search " + lower(page->title) + "…" : "Search settings…";
  filters->addChild(ui::input({
      .out = &m_searchInput, .value = m_searchQuery, .placeholder = placeholder,
      .fontSize = Style::fontSizeBody * scale, .controlHeight = Style::controlHeight * scale,
      .horizontalPadding = Style::spaceSm * scale, .clearButtonEnabled = true,
      .width = 330.0F * scale, .height = Style::controlHeight * scale,
      .onChange = [this](const std::string& value) {
        if (m_searchQuery != value) m_contentScrollState.offset = 0.0F;
        m_restoreSearchCaret = m_searchInput != nullptr;
        if (m_searchInput != nullptr) {
          const std::int32_t raw = m_searchInput->textInputState().cursor;
          const std::size_t caret = static_cast<std::size_t>(std::max<std::int32_t>(raw, 0));
          m_searchCaret = std::min({caret, m_searchInput->value().size(), value.size()});
        }
        m_searchQuery = value;
        m_focusSearchOnRebuild = true;
        requestRebuild();
      },
  }));
  filters->addChild(ui::spacer());
  filters->addChild(ui::button({
      .text = "Discard", .fontSize = Style::fontSizeCaption * scale, .enabled = hasPendingChanges(),
      .variant = ButtonVariant::Ghost, .minHeight = Style::controlHeightSm * scale,
      .paddingV = Style::spaceXs * scale, .paddingH = Style::spaceSm * scale,
      .radius = Style::scaledRadiusMd(scale), .onClick = [this]() { discardChanges(); },
  }));
  filters->addChild(ui::button({
      .text = "Apply", .fontSize = Style::fontSizeCaption * scale,
      .enabled = hasPendingChanges() && m_state.loaded, .variant = ButtonVariant::Primary,
      .minHeight = Style::controlHeightSm * scale, .paddingV = Style::spaceXs * scale,
      .paddingH = Style::spaceMd * scale, .radius = Style::scaledRadiusMd(scale),
      .onClick = [this]() { applyChanges(); },
  }));
  return filters;
}

std::unique_ptr<Node> SettingsWindow::buildSidebar(float scale) {
  auto sidebar = ui::scrollView({
      .state = &m_sidebarScrollState, .scrollbarVisible = true, .viewportPaddingH = 0.0F,
      .viewportPaddingV = 0.0F, .fill = colorSpecFromRole(ColorRole::SurfaceContainerLow, 0.32F),
      .radius = Style::scaledRadiusXl(scale), .minWidth = kSidebarWidth * scale,
      .fillHeight = true, .width = kSidebarWidth * scale,
      .configure = [](ScrollView& view) { view.clearBorder(); },
  });
  auto* nav = sidebar->content();
  nav->setDirection(FlexDirection::Vertical);
  nav->setAlign(FlexAlign::Stretch);
  nav->setGap(2.0F * scale);
  nav->setPadding(6.0F * scale);
  nav->addChild(makeLabel("SETTINGS", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant), FontWeight::Bold));
  for (const backend::Page* page : visiblePages()) {
    const bool selected = page->id == m_activePage;
    const std::string pageId = page->id;
    nav->addChild(ui::button({
        .text = page->title, .glyph = page->glyph, .fontSize = Style::fontSizeCaption * scale,
        .glyphSize = Style::fontSizeBody * scale, .selected = selected,
        .contentAlign = ButtonContentAlign::Start, .variant = ButtonVariant::Tab,
        .minHeight = Style::controlHeightSm * scale, .paddingTop = Style::spaceXs * scale,
        .paddingRight = Style::spaceMd * scale, .paddingBottom = Style::spaceXs * scale,
        .paddingLeft = Style::spaceSm * scale, .gap = Style::spaceSm * scale,
        .radius = Style::scaledRadiusMd(scale),
        .onClick = [this, pageId]() {
          m_activePage = pageId;
          m_searchQuery.clear();
          m_contentScrollState.offset = 0.0F;
          m_focusSearchOnRebuild = true;
          requestRebuild();
        },
        .configure = [selected](Button& button) {
          if (selected && button.label() != nullptr) button.label()->setFontWeight(FontWeight::Bold);
          button.setTabStop(false);
        },
    }));
  }
  if (visiblePages().empty()) {
    nav->addChild(ui::column({.align = FlexAlign::Stretch, .gap = Style::spaceXs * scale, .padding = Style::spaceSm * scale},
        makeLabel("No settings match", Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))));
  }
  nav->addChild(ui::spacer());
  auto footer = ui::column({.align = FlexAlign::Start, .gap = 2.0F * scale, .padding = Style::spaceSm * scale});
  footer->addChild(makeLabel("Managed settings", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant), FontWeight::Bold));
  footer->addChild(makeLabel(hasPendingChanges() ? "Unapplied edits — review and Apply." : "Changes validate before writing.",
      Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)));
  nav->addChild(std::move(footer));
  return sidebar;
}

std::unique_ptr<Node> SettingsWindow::buildContent(Renderer& renderer, float scale) {
  auto scroll = ui::scrollView({
      .state = &m_contentScrollState, .scrollbarVisible = true, .viewportPaddingH = 2.0F * scale,
      .viewportPaddingV = Style::spaceSm * scale, .fillHeight = true, .flexGrow = 1.0F,
      .onScrollChanged = [](float) {},
      .configure = [scale](ScrollView& view) {
        view.clearFill();
        view.clearBorder();
        view.setMaxWidth(kContentMaxWidth * scale);
      },
  });
  auto* content = scroll->content();
  content->setDirection(FlexDirection::Vertical);
  content->setAlign(FlexAlign::Stretch);
  content->setGap(Style::spaceMd * scale);
  auto pageColumn = ui::column({.align = FlexAlign::Stretch, .gap = Style::spaceMd * scale});
  pageColumn->setMaxWidth(kContentMaxWidth * scale);
  content = static_cast<Flex*>(content->addChild(std::move(pageColumn)));
  content->addChild(buildSettingsPage(renderer, scale));
  return scroll;
}

std::unique_ptr<Node> SettingsWindow::buildSettingsPage(Renderer& renderer, float scale) {
  auto page = ui::column({.align = FlexAlign::Stretch, .gap = Style::spaceMd * scale});
  const backend::Page* info = findPage(m_activePage);
  if (info == nullptr) {
    Flex* empty = addSection(*page, "No page", scale);
    empty->addChild(makeLabel("The backend reported no settings page.", Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)));
    (void)renderer;
    return page;
  }
  page->addChild(buildPageHero(info->glyph, info->title, info->description, scale));

  if (!m_notice.empty()) {
    Flex* notice = addSection(*page, m_noticeError ? "Error" : "Notice", scale);
    notice->addChild(makeLabel(m_notice, Style::fontSizeCaption * scale,
        colorSpecFromRole(m_noticeError ? ColorRole::Error : ColorRole::OnSurfaceVariant)));
  }

  const std::string query = m_searchQuery;
  const bool searching = !query.empty();
  std::vector<const schema::Option*> options;
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.page != m_activePage) continue;
    if (searching && !containsInsensitive(option.label, query) && !containsInsensitive(option.path, query)
        && !containsInsensitive(option.description, query)) continue;
    options.push_back(&option);
  }

  std::vector<std::string> sections;
  for (const schema::Option* option : options) {
    if (std::ranges::find(sections, option->section) == sections.end()) sections.push_back(option->section);
  }

  std::unordered_set<std::string>& expanded = m_expandedSections[m_activePage];
  Flex* pillRow = searching ? nullptr : addPillRow(*page, scale);
  const auto resolveValue = [this](const schema::Option& option) -> std::pair<nlohmann::json, bool> {
    auto pending = m_pending.find(option.path);
    if (pending != m_pending.end()) {
      if (pending->second.is_null()) return {option.defaultValue, false};
      return {pending->second, true};
    }
    auto found = m_state.values.find(option.path);
    if (found != m_state.values.end() && !found->second.is_null()) return {found->second, true};
    if (option.hasDefault) return {option.defaultValue, false};
    return {nullptr, false};
  };
  const auto isManaged = [this](const schema::Option& option) {
    return m_state.managed.contains(option.path) || m_pending.contains(option.path);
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

  if (options.empty()) {
    Flex* empty = addSection(*page, "No matching settings", scale);
    empty->addChild(makeLabel(searching ? "No settings on this page match \"" + query + "\"." : "No settings are exposed on this page.",
        Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)));
  }

  for (const std::string& section : sections) {
    Flex* body = searching
        ? addSection(*page, section, scale)
        : addCollapsibleSection(*page, pillRow, section, m_activePage + ":" + section, expanded, scale);
    if (pillRow != nullptr) {
      // addCollapsibleSection adds its own pill; nothing else to do here.
    }
    for (const schema::Option* option : options) {
      if (option->section != section) continue;
      const auto [current, hasValue] = resolveValue(*option);
      const bool managed = isManaged(*option);
      auto row = ui::column({.align = FlexAlign::Stretch, .gap = Style::spaceXs * scale,
                             .paddingV = Style::spaceSm * scale, .fillWidth = true});
      auto titleRow = ui::row({.align = FlexAlign::Center, .wrap = true, .gap = Style::spaceXs * scale, .fillWidth = true});
      titleRow->addChild(makeLabel(option->label.empty() ? option->path : option->label,
          Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold));
      if (managed) {
        titleRow->addChild(makeBadge("Managed", colorSpecFromRole(ColorRole::Primary, 0.16F),
            colorSpecFromRole(ColorRole::Primary), scale));
      }
      if (m_pending.contains(option->path)) {
        titleRow->addChild(makeBadge("Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F),
            colorSpecFromRole(ColorRole::Secondary), scale));
      }
      titleRow->addChild(ui::spacer());
      if (managed) {
        titleRow->addChild(ui::button({
            .text = "Reset", .fontSize = Style::fontSizeMini * scale, .variant = ButtonVariant::Ghost,
            .minHeight = Style::controlHeightSm * scale, .paddingV = Style::spaceXs * scale,
            .paddingH = Style::spaceSm * scale, .radius = Style::scaledRadiusMd(scale),
            .onClick = [clearValue, path = option->path]() { clearValue(path); },
        }));
      }

      schema_form::Context context{
          .option = *option,
          .value = hasValue ? &current : nullptr,
          .hasValue = hasValue,
          .managed = managed,
          .enabled = m_state.loaded,
          .scale = scale,
          .unit = option->unit,
          .defaultLabel = "Default",
          .placeholder = option->placeholder,
          .stage = [stageValue, path = option->path](const nlohmann::json& value) { stageValue(path, value); },
          .clear = [clearValue, path = option->path]() { clearValue(path); },
      };
      auto control = schema_form::buildControl(context);
      const bool inlineBool = option->kind == schema::Kind::Bool && option->hasDefault;
      if (inlineBool) {
        titleRow->addChild(std::move(control));
      }
      row->addChild(std::move(titleRow));

      std::string caption = option->path;
      if (!option->description.empty()) caption = option->description;
      if (option->min.has_value() && option->max.has_value()) {
        caption += std::format("  ·  range {:.1F}..{:.1F}", *option->min, *option->max);
      }
      row->addChild(makeLabel(caption, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)));
      if (!inlineBool) {
        control->setFlexGrow(1.0F);
        auto controlRow = ui::row({.align = FlexAlign::Center, .gap = Style::spaceSm * scale, .fillWidth = true});
        controlRow->addChild(std::move(control));
        row->addChild(std::move(controlRow));
      }
      body->addChild(std::move(row));
      body->addChild(ui::separator({}));
    }
  }
  hideEmptyPillRow(pillRow);
  (void)renderer;
  return page;
}

void SettingsWindow::buildScene(float width, float height) {
  const float scale = m_uiScale;
  m_inputDispatcher.setSceneRoot(nullptr);
  if (m_surface != nullptr) m_surface->setSceneRoot(nullptr);
  m_sceneRoot.reset();
  m_background = nullptr;
  m_mainContainer = nullptr;
  m_searchInput = nullptr;
  Renderer& renderer = m_surface->renderTarget().renderer();

  m_sceneRoot = ui::node({.width = width, .height = height});
  m_sceneRoot->setAnimationManager(&m_animations);
  m_sceneRoot->setSize(width, height);
  m_sceneRoot->addChild(ui::box({
      .width = width, .height = height,
      .configure = [this](Box& box) {
        m_background = &box;
        box.setPanelStyle();
        box.setRadius(0.0F);
        box.setBorder(clearColor(), 0.0F);
        box.setPosition(0.0F, 0.0F);
        box.setFill(colorSpecFromRole(ColorRole::Surface));
      },
  }));
  auto main = ui::column({
      .align = FlexAlign::Stretch, .justify = FlexJustify::Start, .gap = Style::spaceMd * scale,
      .padding = Style::spaceLg * scale, .width = width, .height = height,
  });
  main->addChild(buildHeader(renderer, scale));
  main->addChild(buildFilterRow(scale));
  auto body = ui::row({.align = FlexAlign::Stretch, .gap = Style::spaceMd * scale, .flexGrow = 1.0F});
  body->addChild(buildSidebar(scale));
  body->addChild(ui::separator({.orientation = SeparatorOrientation::VerticalRule}));
  body->addChild(buildContent(renderer, scale));
  main->addChild(std::move(body));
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
  if (m_surface == nullptr) return false;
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
      (void)m_inputDispatcher.pointerButton(static_cast<float>(event.sx), static_cast<float>(event.sy),
          event.button, event.pressed, event.serial, event.time, event.touch);
    }
    break;
  case PointerEvent::Type::Axis:
    if (m_pointerInside) {
      (void)m_inputDispatcher.pointerAxis(static_cast<float>(event.sx), static_cast<float>(event.sy),
          event.axis, event.axisSource, event.axisValue, event.axisDiscrete, event.axisValue120, event.axisLines);
    }
    break;
  }
  return onThis || m_pointerInside;
}

void SettingsWindow::onKeyboardEvent(const KeyboardEvent& event) {
  if (m_surface == nullptr) return;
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
      && (event.sym == XKB_KEY_f || event.sym == XKB_KEY_F)) {
    if (m_searchInput != nullptr) m_inputDispatcher.setFocus(m_searchInput->inputArea());
    return;
  }
  m_inputDispatcher.keyEvent(event.sym, event.utf32, event.modifiers, event.pressed, event.preedit);
}
