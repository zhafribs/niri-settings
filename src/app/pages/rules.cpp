#include "app/window_internal.h"

#include <algorithm>

using namespace niri_ui;

namespace {

  struct RuleTab {
    std::string rawKey;
    std::string optionPath;
    std::string title;
    std::string singular;
    std::string glyph;
    std::string description;
    std::string placeholder;
    std::string templateText;
  };

  const std::vector<RuleTab>& ruleTabs() {
    static const std::vector<RuleTab> kTabs{
        RuleTab{
            .rawKey = "window-rule",
            .optionPath = "raw.window-rule",
            .title = "Window rules",
            .singular = "window rule",
            .glyph = "window",
            .description =
                "Match windows by app, title, or state and control how they open and behave. "
                "Later rules win; inherited rules can still override managed rules.",
            .placeholder = "window-rule {\n    match app-id=\"example\"\n    open-floating true\n}",
            .templateText = "window-rule {\n    match app-id=\"example\"\n    open-floating true\n}\n",
        },
        RuleTab{
            .rawKey = "layer-rule",
            .optionPath = "raw.layer-rule",
            .title = "Layer rules",
            .singular = "layer rule",
            .glyph = "stack-2",
            .description =
                "Match layer-shell surfaces such as bars, panels, notification popups, and wallpapers by "
                "namespace and layer.",
            .placeholder = "layer-rule {\n    match namespace=\"^noctalia-\"\n    place-within-backdrop true\n}",
            .templateText = "layer-rule {\n    match namespace=\"^noctalia-\"\n    place-within-backdrop true\n}\n",
        },
        RuleTab{
            .rawKey = "workspace",
            .optionPath = "raw.workspace",
            .title = "Workspaces",
            .singular = "workspace block",
            .glyph = "layout",
            .description =
                "Named workspace blocks control which output a workspace opens on and any per-workspace "
                "layout overrides.",
            .placeholder = "workspace \"name\" {\n    open-on-output \"HDMI-A-1\"\n}",
            .templateText = "workspace \"name\" {\n    open-on-output \"HDMI-A-1\"\n}\n",
        },
    };
    return kTabs;
  }

  std::string summarizeBlock(std::string_view block, std::string_view rawKey) {
    std::string firstLine;
    std::vector<std::string> extras;
    std::size_t start = 0;
    while (start < block.size()) {
      const std::size_t end = block.find('\n', start);
      std::string line = trim(block.substr(start, end == std::string_view::npos ? block.size() - start : end - start));
      if (!line.empty() && !line.starts_with("//")) {
        if (rawKey == "workspace" && line.starts_with("workspace")) {
          if (line.ends_with("{")) {
            line.pop_back();
          }
          return trim(line);
        }
        if (line.starts_with("match ")) {
          if (firstLine.empty()) {
            firstLine = line;
          }
        } else if (!line.starts_with("window-rule") && !line.starts_with("layer-rule")
                   && line != "{" && line != "}" && !line.starts_with("exclude ")) {
          if (extras.size() < 2 && line != ";") {
            if (line.ends_with(";")) {
              line.pop_back();
            }
            extras.push_back(trim(line));
          }
        }
      }
      if (end == std::string_view::npos) {
        break;
      }
      start = end + 1;
    }
    const auto joinExtras = [&extras](std::string text) {
      for (const std::string& extra : extras) {
        if (!extra.empty()) {
          text += " · " + extra;
        }
      }
      return text;
    };
    if (rawKey == "layer-rule") {
      return joinExtras(firstLine.empty() ? "Layer rule" : "Layer rule · " + firstLine);
    }
    if (rawKey == "window-rule") {
      return joinExtras(firstLine.empty() ? "Window rule" : "Window rule · " + firstLine);
    }
    return firstLine.empty() ? "Workspace block" : firstLine;
  }

} // namespace

std::unique_ptr<Node> SettingsWindow::buildRulesPage(float scale) {
  const auto& tabs = ruleTabs();
  const RuleTab* tab = &tabs.front();
  for (const RuleTab& candidate : tabs) {
    if (candidate.rawKey == m_rulesTab) {
      tab = &candidate;
      break;
    }
  }
  if (m_rulesTab != tab->rawKey) {
    m_rulesTab = tab->rawKey;
  }

  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  for (const RuleTab& candidate : tabs) {
    const bool selected = candidate.rawKey == tab->rawKey;
    m_pagePillRow->addChild(
        ui::button(
            {
                .text = candidate.title,
                .glyph = candidate.glyph,
                .fontSize = Style::fontSizeCaption * scale,
                .glyphSize = Style::fontSizeCaption * scale,
                .variant = selected ? ButtonVariant::Primary : ButtonVariant::Default,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, key = candidate.rawKey]() {
                      if (m_rulesTab == key) {
                        return;
                      }
                      m_rulesTab = key;
                      m_ruleEditorOpen = false;
                      m_ruleEditorNew = false;
                      m_ruleEditIndex.reset();
                      m_ruleDraftText.clear();
                      m_ruleError.clear();
                      m_contentScrollState.offset = 0.0F;
                      requestRebuild();
                    },
            }
        )
    );
  }

  page->addChild(
      makeLabel(tab->description, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
  );

  const auto beginEditor = [this](bool isNew, std::optional<std::size_t> index, const std::string& text) {
    m_ruleEditorOpen = true;
    m_ruleEditorNew = isNew;
    m_ruleEditIndex = index;
    m_ruleDraftText = text;
    m_ruleError.clear();
    m_notice.clear();
    m_noticeError = false;
    requestRebuild();
  };

  const auto escapeKdlText = [](const std::string& value) {
    std::string out;
    for (const char c : value) {
      if (c == '\\' || c == '"') {
        out += '\\';
      }
      if (c == '\n' || c == '\r') {
        out += ' ';
      } else {
        out += c;
      }
    }
    return out;
  };
  const auto escapeRegex = [](const std::string& value) {
    std::string out;
    for (const char c : value) {
      if (std::string_view("\\.^$|?*+()[]{}").find(c) != std::string_view::npos) {
        out += '\\';
      }
      out += c;
    }
    return out;
  };
  const auto builderText = [this, tab, escapeKdlText]() -> std::string {
    std::string text;
    const std::string opacity = trim(m_ruleBuilderOpacity);
    if (tab->rawKey == "window-rule") {
      text = "window-rule {\n";
      const std::string appId = trim(m_ruleBuilderAppId);
      const std::string title = trim(m_ruleBuilderTitle);
      if (!appId.empty()) {
        text += "    match app-id=\"" + escapeKdlText(appId) + "\"\n";
      }
      if (!title.empty()) {
        text += "    match title=\"" + escapeKdlText(title) + "\"\n";
      }
      if (m_ruleBuilderFloating) {
        text += "    open-floating true\n";
      }
      if (m_ruleBuilderMaximized) {
        text += "    open-maximized true\n";
      }
      if (m_ruleBuilderFullscreen) {
        text += "    open-fullscreen true\n";
      }
      if (!opacity.empty()) {
        text += "    opacity " + opacity + "\n";
      }
      text += "}";
      return text;
    }
    if (tab->rawKey == "layer-rule") {
      text = "layer-rule {\n";
      const std::string nameSpace = trim(m_ruleBuilderNamespace);
      if (!nameSpace.empty()) {
        text += "    match namespace=\"" + escapeKdlText(nameSpace) + "\"\n";
      }
      if (m_ruleBuilderBackdrop) {
        text += "    place-within-backdrop true\n";
      }
      if (!opacity.empty()) {
        text += "    opacity " + opacity + "\n";
      }
      text += "}";
      return text;
    }
    return tab->templateText;
  };
  const auto regenerateBuilder = [this, builderText]() {
    m_ruleDraftText = builderText();
    m_ruleError.clear();
    requestRebuild();
  };
  const auto resetBuilder = [this]() {
    m_ruleBuilderAppId.clear();
    m_ruleBuilderTitle.clear();
    m_ruleBuilderOpacity.clear();
    m_ruleBuilderNamespace.clear();
    m_ruleBuilderFloating = false;
    m_ruleBuilderMaximized = false;
    m_ruleBuilderFullscreen = false;
    m_ruleBuilderBackdrop = false;
  };

  auto currentBlocks = [this, tab]() {
    std::vector<std::string> blocks;
    const auto pending = m_pending.find(tab->optionPath);
    if (pending != m_pending.end()) {
      if (pending->second.is_null()) {
        return blocks;
      }
      if (pending->second.is_string()) {
        blocks = splitTopLevelKdlBlocks(pending->second.get<std::string>());
        return blocks;
      }
    }
    const auto managed = m_state.rawBlocks.find(tab->rawKey);
    if (managed != m_state.rawBlocks.end()) {
      blocks = managed->second;
    }
    return blocks;
  };

  auto stageBlocks = [this, tab](const std::vector<std::string>& blocks) {
    std::string joined;
    for (const std::string& block : blocks) {
      if (block.empty()) {
        continue;
      }
      if (!joined.empty()) {
        joined += "\n\n";
      }
      joined += block;
    }
    if (joined.empty()) {
      const auto managed = m_state.rawBlocks.find(tab->rawKey);
      const bool hadManaged = managed != m_state.rawBlocks.end() && !managed->second.empty();
      if (hadManaged) {
        m_pending[tab->optionPath] = nullptr;
      } else {
        m_pending.erase(tab->optionPath);
      }
    } else {
      m_pending[tab->optionPath] = joined;
    }
    m_notice.clear();
    m_noticeError = false;
  };

  const std::vector<std::string> blocks = currentBlocks();
  const auto pendingEntry = m_pending.find(tab->optionPath);
  const bool hasPendingSection = pendingEntry != m_pending.end();
  const auto matchesQuery = [this](std::string_view text) {
    return m_searchQuery.empty() || containsInsensitive(text, m_searchQuery);
  };

  // Open windows / layer surface picker for new rules.
  if (tab->rawKey == "window-rule" || tab->rawKey == "layer-rule") {
    auto& expandedPicker = m_expandedSections[m_activePage];
    const std::string pickerKey = "picker-" + tab->rawKey;
    if (!m_seededPages.contains(pickerKey)) {
      m_seededPages.insert(pickerKey);
      expandedPicker.insert(pickerKey);
    }
    const bool isWindow = tab->rawKey == "window-rule";
    const std::string title = isWindow ? "Open windows" : "Layer surfaces";
    auto pickerHeader = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        },
        ui::glyph(
            {
                .glyph = isWindow ? "window" : "stack-2",
                .glyphSize = Style::fontSizeTitle * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        makeLabel(title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeBadge(
            std::format("{}", isWindow ? m_state.windows.size() : m_state.layers.size()),
            colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
            colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
        ),
        makeLabel(
            isWindow ? "Pick an open window to prefill a new managed rule."
                     : "Pick a layer surface to prefill a new managed layer rule.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    Flex* pickerBody = addCollapsibleSectionWithHeader(
        *page, m_pagePillRow, std::move(pickerHeader), title, pickerKey, expandedPicker, scale
    );
    if (isWindow) {
      if (m_state.windows.empty()) {
        pickerBody->addChild(
            makeLabel("No open windows reported by 'niri msg --json windows'.", Style::fontSizeCaption * scale,
                      colorSpecFromRole(ColorRole::OnSurfaceVariant))
        );
      }
      for (const backend::WindowInfo& window : m_state.windows) {
        auto row = ui::row(
            {
                .align = FlexAlign::Center,
                .wrap = true,
                .gap = Style::spaceSm * scale,
                .paddingV = 3.0F * scale,
                .fillWidth = true,
            }
        );
        auto copy = ui::column(
            {
                .align = FlexAlign::Stretch,
                .gap = 1.0F * scale,
                .flexGrow = 1.0F,
            },
            makeLabel(
                window.appId.empty() ? "(no app id)" : window.appId,
                Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
            ),
            makeLabel(
                window.title.empty() ? "(no title)" : window.title,
                Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
            )
        );
        auto badges = ui::row({.align = FlexAlign::Center, .gap = Style::spaceXs * scale});
        if (window.focused) {
          badges->addChild(
              makeBadge("Focused", colorSpecFromRole(ColorRole::PrimaryContainer, 0.4F),
                        colorSpecFromRole(ColorRole::OnPrimaryContainer), scale)
          );
        }
        if (window.floating) {
          badges->addChild(
              makeBadge("Floating", colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
                        colorSpecFromRole(ColorRole::OnSurfaceVariant), scale)
          );
        }
        copy->addChild(std::move(badges));
        row->addChild(std::move(copy));
        row->addChild(
            ui::button(
                {
                    .text = "Use",
                    .fontSize = Style::fontSizeCaption * scale,
                    .variant = ButtonVariant::Outline,
                    .minHeight = Style::controlHeightSm * scale,
                    .paddingV = Style::spaceXs * scale,
                    .paddingH = Style::spaceSm * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick =
                        [this, window, escapeRegex, builderText, beginEditor]() {
                          m_ruleBuilderAppId.clear();
                          m_ruleBuilderTitle.clear();
                          if (!window.appId.empty()) {
                            m_ruleBuilderAppId = "^" + escapeRegex(window.appId) + "$";
                          } else if (!window.title.empty()) {
                            m_ruleBuilderTitle = "^" + escapeRegex(window.title) + "$";
                          }
                          m_ruleBuilderOpacity.clear();
                          m_ruleBuilderFloating = false;
                          m_ruleBuilderMaximized = false;
                          m_ruleBuilderFullscreen = false;
                          beginEditor(true, std::nullopt, builderText());
                        },
                }
            )
        );
        pickerBody->addChild(std::move(row));
      }
    } else {
      if (m_state.layers.empty()) {
        pickerBody->addChild(
            makeLabel("No layer surfaces reported by 'niri msg --json layers'.", Style::fontSizeCaption * scale,
                      colorSpecFromRole(ColorRole::OnSurfaceVariant))
        );
      }
      for (const backend::LayerInfo& layer : m_state.layers) {
        auto row = ui::row(
            {
                .align = FlexAlign::Center,
                .wrap = true,
                .gap = Style::spaceSm * scale,
                .paddingV = 3.0F * scale,
                .fillWidth = true,
            }
        );
        auto copy = ui::column(
            {
                .align = FlexAlign::Stretch,
                .gap = 1.0F * scale,
                .flexGrow = 1.0F,
            },
            makeLabel(
                layer.nameSpace.empty() ? "(no namespace)" : layer.nameSpace,
                Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
            ),
            makeLabel(
                std::format("{} · {} · keyboard {}", layer.layer, layer.output, layer.keyboardInteractivity),
                Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
            )
        );
        row->addChild(std::move(copy));
        row->addChild(
            ui::button(
                {
                    .text = "Use",
                    .fontSize = Style::fontSizeCaption * scale,
                    .variant = ButtonVariant::Outline,
                    .minHeight = Style::controlHeightSm * scale,
                    .paddingV = Style::spaceXs * scale,
                    .paddingH = Style::spaceSm * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick =
                        [this, layer, escapeRegex, builderText, beginEditor]() {
                          m_ruleBuilderNamespace = "^" + escapeRegex(layer.nameSpace) + "$";
                          m_ruleBuilderBackdrop = false;
                          m_ruleBuilderOpacity.clear();
                          beginEditor(true, std::nullopt, builderText());
                        },
                }
            )
        );
        pickerBody->addChild(std::move(row));
      }
    }
  }

  // Managed rules section.
  std::size_t visibleManaged = 0;
  for (const std::string& block : blocks) {
    if (matchesQuery(block)) {
      ++visibleManaged;
    }
  }
  auto managedHeader = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      },
      ui::glyph(
          {
              .glyph = tab->glyph,
              .glyphSize = Style::fontSizeTitle * scale,
              .color = colorSpecFromRole(ColorRole::Primary),
          }
      ),
      makeLabel(
          "Managed " + tab->title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface),
          FontWeight::Bold
      ),
      makeBadge(
          std::format("{}", blocks.size()), colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
          colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
      )
  );
  if (hasPendingSection) {
    managedHeader->addChild(
        makeBadge(
            "Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F), colorSpecFromRole(ColorRole::Secondary), scale
        )
    );
  }
  Flex* managedBody = addSectionWithHeader(*page, std::move(managedHeader), scale);
  managedBody->addChild(
      makeLabel(
          "Ordered top to bottom. Edit, duplicate, reorder, or remove blocks; Apply validates the combined "
          "KDL with 'niri validate' before writing niri-settings.kdl.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );

  if (m_ruleEditorOpen) {
    auto editor = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceSm * scale,
            .padding = Style::spaceSm * scale,
            .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.22F),
            .styleRadius = Style::radiusMd,
            .styleRadiusScale = scale,
            .border = colorSpecFromRole(ColorRole::Primary, 0.35F),
            .borderWidth = Style::borderWidth,
            .fillWidth = true,
        }
    );
    editor->addChild(
        makeLabel(
            m_ruleEditorNew ? "New " + tab->singular : "Edit " + tab->singular, Style::fontSizeBody * scale,
            colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        )
    );
    editor->addChild(
        makeLabel(
            "Enter a complete KDL block. It will be validated when you press Apply.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    if (m_ruleEditorNew && (tab->rawKey == "window-rule" || tab->rawKey == "layer-rule")) {
      auto builder = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceXs * scale,
              .padding = Style::spaceXs * scale,
              .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.2F),
              .styleRadius = Style::radiusSm,
              .styleRadiusScale = scale,
              .fillWidth = true,
          },
          makeLabel("Rule builder", Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurface),
                    FontWeight::Bold),
          makeLabel(
              "Set match fields and common properties, then press Update KDL. You can edit the generated block below before saving.",
              Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
      auto fields = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceSm * scale,
              .fillWidth = true,
          }
      );
      if (tab->rawKey == "window-rule") {
        fields->addChild(
            ui::input(
                {
                    .value = m_ruleBuilderAppId,
                    .placeholder = "App ID / regex (e.g. ^firefox$)",
                    .fontSize = Style::fontSizeMini * scale,
                    .controlHeight = Style::controlHeightSm * scale,
                    .horizontalPadding = Style::spaceSm * scale,
                    .clearButtonEnabled = true,
                    .width = 230.0F * scale,
                    .height = Style::controlHeightSm * scale,
                    .onChange = [this](const std::string& value) { m_ruleBuilderAppId = value; },
                }
            )
        );
        fields->addChild(
            ui::input(
                {
                    .value = m_ruleBuilderTitle,
                    .placeholder = "Title / regex (optional)",
                    .fontSize = Style::fontSizeMini * scale,
                    .controlHeight = Style::controlHeightSm * scale,
                    .horizontalPadding = Style::spaceSm * scale,
                    .clearButtonEnabled = true,
                    .width = 210.0F * scale,
                    .height = Style::controlHeightSm * scale,
                    .onChange = [this](const std::string& value) { m_ruleBuilderTitle = value; },
                }
            )
        );
      } else {
        fields->addChild(
            ui::input(
                {
                    .value = m_ruleBuilderNamespace,
                    .placeholder = "Namespace / regex (e.g. ^noctalia-bar$)",
                    .fontSize = Style::fontSizeMini * scale,
                    .controlHeight = Style::controlHeightSm * scale,
                    .horizontalPadding = Style::spaceSm * scale,
                    .clearButtonEnabled = true,
                    .width = 260.0F * scale,
                    .height = Style::controlHeightSm * scale,
                    .onChange = [this](const std::string& value) { m_ruleBuilderNamespace = value; },
                }
            )
        );
      }
      fields->addChild(
          ui::input(
              {
                  .value = m_ruleBuilderOpacity,
                  .placeholder = "Opacity 0.0-1.0",
                  .fontSize = Style::fontSizeMini * scale,
                  .controlHeight = Style::controlHeightSm * scale,
                  .horizontalPadding = Style::spaceSm * scale,
                  .clearButtonEnabled = true,
                  .width = 150.0F * scale,
                  .height = Style::controlHeightSm * scale,
                  .onChange = [this](const std::string& value) { m_ruleBuilderOpacity = value; },
              }
          )
      );
      builder->addChild(std::move(fields));
      auto toggles = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceSm * scale,
              .fillWidth = true,
          }
      );
      const auto addBuilderToggle = [&](std::string_view label, bool checked,
                                         std::function<void(bool)> onChange) {
        toggles->addChild(
            ui::row(
                {
                    .align = FlexAlign::Center,
                    .gap = Style::spaceXs * scale,
                },
                makeLabel(label, Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)),
                ui::toggle(
                    {
                        .checked = checked,
                        .scale = scale,
                        .onChange =
                            [onChange = std::move(onChange), regenerateBuilder](bool value) {
                              onChange(value);
                              regenerateBuilder();
                            },
                    }
                )
            )
        );
      };
      if (tab->rawKey == "window-rule") {
        addBuilderToggle("Open floating", m_ruleBuilderFloating,
                         [this](bool value) { m_ruleBuilderFloating = value; });
        addBuilderToggle("Open maximized", m_ruleBuilderMaximized,
                         [this](bool value) { m_ruleBuilderMaximized = value; });
        addBuilderToggle("Open fullscreen", m_ruleBuilderFullscreen,
                         [this](bool value) { m_ruleBuilderFullscreen = value; });
      } else {
        addBuilderToggle("Place within backdrop", m_ruleBuilderBackdrop,
                         [this](bool value) { m_ruleBuilderBackdrop = value; });
      }
      toggles->addChild(ui::spacer());
      toggles->addChild(
          ui::button(
              {
                  .text = "Update KDL",
                  .fontSize = Style::fontSizeMini * scale,
                  .variant = ButtonVariant::Outline,
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .onClick = regenerateBuilder,
              }
          )
      );
      builder->addChild(std::move(toggles));
      editor->addChild(std::move(builder));
    }
    editor->addChild(
        ui::input(
            {
                .value = m_ruleDraftText,
                .placeholder = tab->placeholder,
                .fontSize = Style::fontSizeBody * scale,
                .controlHeight = 170.0F * scale,
                .horizontalPadding = Style::spaceSm * scale,
                .width = 520.0F * scale,
                .height = 170.0F * scale,
                .flexGrow = 1.0F,
                .onChange = [this](const std::string& value) { m_ruleDraftText = value; },
                .configure = [](Input& input) { input.setMultiline(true); },
            }
        )
    );
    if (!m_ruleError.empty()) {
      editor->addChild(
          makeLabel(m_ruleError, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::Error))
      );
    }
    auto actions = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    actions->addChild(
        ui::button(
            {
                .text = "Save rule",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Primary,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, tab, currentBlocks, stageBlocks, resetBuilder]() {
                      const std::string text = trim(m_ruleDraftText);
                      if (text.empty()) {
                        m_ruleError = "Enter a KDL block before saving.";
                        requestRebuild();
                        return;
                      }
                      std::vector<std::string> updated = currentBlocks();
                      if (m_ruleEditIndex.has_value() && *m_ruleEditIndex < updated.size()) {
                        updated[*m_ruleEditIndex] = text;
                      } else {
                        updated.push_back(text);
                      }
                      stageBlocks(updated);
                      resetBuilder();
                      m_ruleEditorOpen = false;
                      m_ruleEditorNew = false;
                      m_ruleEditIndex.reset();
                      m_ruleDraftText.clear();
                      m_ruleError.clear();
                      m_notice = "Staged the " + tab->singular + " change. Press Apply to validate and publish.";
                      m_noticeError = false;
                      requestRebuild();
                    },
            }
        )
    );
    actions->addChild(
        ui::button(
            {
                .text = "Cancel",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Ghost,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, resetBuilder]() {
                      m_ruleEditorOpen = false;
                      m_ruleEditorNew = false;
                      m_ruleEditIndex.reset();
                      m_ruleDraftText.clear();
                      m_ruleError.clear();
                      resetBuilder();
                      requestRebuild();
                    },
            }
        )
    );
    editor->addChild(std::move(actions));
    managedBody->addChild(std::move(editor));
  } else {
    auto addRow = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    addRow->addChild(
        ui::button(
            {
                .text = "Add " + tab->singular,
                .glyph = "plus",
                .fontSize = Style::fontSizeCaption * scale,
                .glyphSize = Style::fontSizeCaption * scale,
                .enabled = m_state.loaded,
                .variant = ButtonVariant::Primary,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [beginEditor, tab, resetBuilder]() {
                  resetBuilder();
                  beginEditor(true, std::nullopt, tab->templateText);
                },
            }
        )
    );
    addRow->addChild(ui::spacer());
    addRow->addChild(
        makeLabel(
            visibleManaged == blocks.size() ? std::format("{} managed", blocks.size())
                                            : std::format("{} of {} match", visibleManaged, blocks.size()),
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    managedBody->addChild(std::move(addRow));
  }

  if (blocks.empty()) {
    managedBody->addChild(
        makeLabel(
            "No managed " + tab->title + " yet. Add a block or copy one from config.kdl below.",
            Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
  } else if (visibleManaged == 0 && !m_searchQuery.empty()) {
    managedBody->addChild(
        makeLabel(
            "No managed blocks match the search.", Style::fontSizeCaption * scale,
            colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
  } else {
    for (std::size_t index = 0; index < blocks.size(); ++index) {
      const std::string& block = blocks[index];
      if (!matchesQuery(block)) {
        continue;
      }
      auto card = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceXs * scale,
              .padding = Style::spaceSm * scale,
              .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.24F),
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.30F),
              .borderWidth = Style::borderWidth,
              .fillWidth = true,
          }
      );
      auto titleRow = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceXs * scale,
              .fillWidth = true,
          }
      );
      titleRow->addChild(
          makeLabel(
              summarizeBlock(block, tab->rawKey), Style::fontSizeBody * scale,
              colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
          )
      );
      titleRow->addChild(ui::spacer());
      const auto iconButton = [&](std::string_view glyph, std::string_view tooltip, bool enabled,
                                  std::function<void()> onClick) {
        titleRow->addChild(
            ui::button(
                {
                    .glyph = std::string(glyph),
                    .glyphSize = Style::fontSizeBody * scale,
                    .enabled = enabled,
                    .variant = ButtonVariant::Ghost,
                    .tooltip = std::string(tooltip),
                    .minWidth = Style::controlHeightSm * scale,
                    .minHeight = Style::controlHeightSm * scale,
                    .padding = Style::spaceXs * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick = std::move(onClick),
                }
            )
        );
      };
      iconButton(
          "pencil", "Edit block", true,
          [this, beginEditor, index, block]() { beginEditor(false, index, block); }
      );
      iconButton(
          "copy", "Duplicate block", true,
          [this, index, blocks, stageBlocks]() {
            std::vector<std::string> updated = blocks;
            if (index < updated.size()) {
              updated.insert(updated.begin() + static_cast<std::ptrdiff_t>(index + 1), updated[index]);
              stageBlocks(updated);
              m_notice = "Duplicated the block. Press Apply to validate and publish.";
              m_noticeError = false;
              requestRebuild();
            }
          }
      );
      iconButton(
          "trash", "Delete block", true,
          [this, index, blocks, stageBlocks]() {
            std::vector<std::string> updated = blocks;
            if (index < updated.size()) {
              updated.erase(updated.begin() + static_cast<std::ptrdiff_t>(index));
              stageBlocks(updated);
              if (m_ruleEditorOpen) {
                m_ruleEditorOpen = false;
                m_ruleEditIndex.reset();
              }
              m_notice = "Removed the block. Press Apply to validate and publish.";
              m_noticeError = false;
              requestRebuild();
            }
          }
      );
      iconButton(
          "arrow-up", "Move up", index > 0,
          [this, index, blocks, stageBlocks]() {
            if (index == 0 || index >= blocks.size()) {
              return;
            }
            std::vector<std::string> updated = blocks;
            std::swap(updated[index], updated[index - 1]);
            stageBlocks(updated);
            requestRebuild();
          }
      );
      iconButton(
          "arrow-down", "Move down", index + 1 < blocks.size(),
          [this, index, blocks, stageBlocks]() {
            if (index + 1 >= blocks.size()) {
              return;
            }
            std::vector<std::string> updated = blocks;
            std::swap(updated[index], updated[index + 1]);
            stageBlocks(updated);
            requestRebuild();
          }
      );
      card->addChild(std::move(titleRow));
      auto preview = makeLabel(block, Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant));
      preview->setMaxLines(8);
      preview->setEllipsize(TextEllipsize::End);
      preview->setTooltip(block);
      card->addChild(std::move(preview));
      managedBody->addChild(std::move(card));
    }
  }

  // Inherited rules section.
  const std::vector<backend::RawRuleEntry> inherited =
      m_state.rawInherited.contains(tab->rawKey) ? m_state.rawInherited.at(tab->rawKey)
                                                 : std::vector<backend::RawRuleEntry>{};
  std::vector<const backend::RawRuleEntry*> visibleInherited;
  for (const backend::RawRuleEntry& entry : inherited) {
    if (matchesQuery(entry.label) || matchesQuery(entry.body)) {
      visibleInherited.push_back(&entry);
    }
  }
  auto inheritedHeader = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      },
      ui::glyph(
          {
              .glyph = "file-text",
              .glyphSize = Style::fontSizeTitle * scale,
              .color = colorSpecFromRole(ColorRole::Secondary),
          }
      ),
      makeLabel(
          "From config.kdl", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
      ),
      makeBadge(
          std::format("{} inherited", inherited.size()),
          colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
          colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
      )
  );
  Flex* inheritedBody = addSectionWithHeader(*page, std::move(inheritedHeader), scale);
  inheritedBody->addChild(
      makeLabel(
          "These entries come from config.kdl or another include. They are shown read-only; copy one here "
          "to create an editable managed block.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  if (inherited.empty()) {
    inheritedBody->addChild(
        makeLabel(
            "No inherited " + tab->title + " were found in config.kdl.",
            Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
  } else if (visibleInherited.empty()) {
    inheritedBody->addChild(
        makeLabel(
            "No inherited entries match the search.", Style::fontSizeCaption * scale,
            colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
  } else {
    for (const backend::RawRuleEntry* entry : visibleInherited) {
      auto card = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceXs * scale,
              .padding = Style::spaceSm * scale,
              .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.16F),
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.24F),
              .borderWidth = Style::borderWidth,
              .fillWidth = true,
          }
      );
      auto titleRow = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceXs * scale,
              .fillWidth = true,
          }
      );
      titleRow->addChild(
          makeLabel(
              entry->label.empty() ? std::string("Rule") : entry->label, Style::fontSizeBody * scale,
              colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
          )
      );
      titleRow->addChild(
          makeBadge(
              "Inherited", colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
              colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
          )
      );
      titleRow->addChild(ui::spacer());
      titleRow->addChild(
          ui::button(
              {
                  .text = "Copy to managed",
                  .glyph = "copy",
                  .fontSize = Style::fontSizeMini * scale,
                  .glyphSize = Style::fontSizeMini * scale,
                  .variant = ButtonVariant::Outline,
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .onClick =
                      [this, tab, body = entry->body, blocks, stageBlocks]() {
                        std::vector<std::string> updated = blocks;
                        updated.push_back(body);
                        stageBlocks(updated);
                        m_notice = "Copied the " + tab->singular + " to managed blocks. Press Apply to validate.";
                        m_noticeError = false;
                        requestRebuild();
                      },
              }
          )
      );
      card->addChild(std::move(titleRow));
      auto preview = makeLabel(
          entry->body, Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      );
      preview->setMaxLines(6);
      preview->setEllipsize(TextEllipsize::End);
      preview->setTooltip(entry->body);
      card->addChild(std::move(preview));
      inheritedBody->addChild(std::move(card));
    }
  }

  if (!m_searchQuery.empty() && visibleManaged == 0 && visibleInherited.empty()) {
    addNoticeCard(
        *page, "No rules match",
        std::format("No {} match \"{}\".", tab->title, m_searchQuery), false, scale
    );
  }
  return page;
}
