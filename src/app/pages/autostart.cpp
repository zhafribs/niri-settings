#include "app/window_internal.h"

using namespace niri_ui;

namespace {

  struct AutoLists {
    std::vector<std::string> command;
    std::vector<std::string> shell;
  };

  std::vector<std::string> stringList(const nlohmann::json& value) {
    std::vector<std::string> items;
    if (value.is_array()) {
      for (const nlohmann::json& item : value) {
        if (item.is_string()) {
          items.push_back(item.get<std::string>());
        }
      }
    }
    return items;
  }

  nlohmann::json listJson(const std::vector<std::string>& items) {
    nlohmann::json array = nlohmann::json::array();
    for (const std::string& item : items) {
      array.push_back(item);
    }
    return array;
  }

} // namespace

std::unique_ptr<Node> SettingsWindow::buildAutostartPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  AutoLists managed{
      .command = m_state.autostartManaged.command,
      .shell = m_state.autostartManaged.shell,
  };
  if (const auto pending = m_pending.find("autostart"); pending != m_pending.end()) {
    if (pending->second.is_null()) {
      managed = {};
    } else if (pending->second.is_object()) {
      managed.command = stringList(pending->second.value("command", nlohmann::json::array()));
      managed.shell = stringList(pending->second.value("shell", nlohmann::json::array()));
    }
  }
  AutoLists inherited{
      .command = m_state.autostartInherited.command,
      .shell = m_state.autostartInherited.shell,
  };
  const bool hasPendingAutostart = m_pending.contains("autostart");
  const bool searching = !m_searchQuery.empty();
  const auto matches = [this](std::string_view text) {
    return m_searchQuery.empty() || containsInsensitive(text, m_searchQuery);
  };
  bool anySearchMatch = false;
  if (searching) {
    for (const auto* lists : {&managed, &inherited}) {
      for (const auto* items : {&lists->command, &lists->shell}) {
        for (const std::string& item : *items) {
          if (matches(item)) {
            anySearchMatch = true;
          }
        }
      }
    }
  }

  auto updateLists = [this](AutoLists lists) {
    m_pending["autostart"] = nlohmann::json{
        {"command", listJson(lists.command)},
        {"shell", listJson(lists.shell)},
    };
    m_autostartError.clear();
    m_notice.clear();
    m_noticeError = false;
    requestRebuild();
  };
  const auto emitNotice = [this](std::string message, bool error) {
    m_autostartError.clear();
    m_notice = std::move(message);
    m_noticeError = error;
    requestRebuild();
  };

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
          std::format("Startup commands · {} managed", managed.command.size() + managed.shell.size()),
          Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
      )
  );
  summary->addChild(
      makeBadge(
          std::format("{} inherited", inherited.command.size() + inherited.shell.size()),
          colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
          colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
      )
  );
  if (hasPendingAutostart) {
    summary->addChild(
        makeBadge(
            "Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F),
            colorSpecFromRole(ColorRole::Secondary), scale
        )
    );
  }
  page->addChild(std::move(summary));
  page->addChild(
      makeLabel(
          "Commands managed here are written as spawn-at-startup and spawn-sh-at-startup nodes in "
          "niri-settings.kdl. They are appended after the inherited commands from config.kdl and take effect "
          "on the next Niri session; Apply validates and reloads the config.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  if (!m_autostartError.empty()) {
    addNoticeCard(*page, "Autostart", m_autostartError, true, scale);
  }
  if (!m_state.warning.empty()) {
    addNoticeCard(*page, "Configuration notice", m_state.warning, false, scale);
  }

  ensureExpandedDefault(m_activePage, "commands");
  auto& expanded = m_expandedSections[m_activePage];

  const auto buildKindCard = [&](std::string_view title, std::string_view key, std::string_view glyph,
                                 std::string_view placeholder, std::string_view hint,
                                 const std::vector<std::string>& managedItems,
                                 const std::vector<std::string>& inheritedItems, bool shellKind) {
    auto header = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        },
        ui::glyph(
            {
                .glyph = std::string(glyph),
                .glyphSize = Style::fontSizeTitle * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        makeLabel(title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeBadge(
            std::format("{} managed", managedItems.size()),
            colorSpecFromRole(ColorRole::Primary, 0.16F), colorSpecFromRole(ColorRole::Primary), scale
        ),
        makeBadge(
            std::format("{} inherited", inheritedItems.size()),
            colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
            colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
        )
    );
    Flex* body = searching
        ? addSectionWithHeader(*page, std::move(header), scale)
        : addCollapsibleSectionWithHeader(*page, m_pagePillRow, std::move(header), title, key, expanded, scale);
    body->addChild(
        makeLabel(hint, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
    );

    std::vector<std::string> shownInherited;
    for (const std::string& item : inheritedItems) {
      if (matches(item)) {
        shownInherited.push_back(item);
      }
    }
    std::vector<std::string> shownManaged;
    for (const std::string& item : managedItems) {
      if (matches(item)) {
        shownManaged.push_back(item);
      }
    }
    if (searching && shownInherited.empty() && shownManaged.empty()) {
      return;
    }

    if (!searching && !inheritedItems.empty()) {
      auto inheritedBox = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceXs * scale,
              .padding = Style::spaceSm * scale,
              .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.18F),
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .fillWidth = true,
          },
          ui::row(
              {
                  .align = FlexAlign::Center,
                  .gap = Style::spaceXs * scale,
              },
              makeLabel(
                  "Inherited from config.kdl", Style::fontSizeCaption * scale,
                  colorSpecFromRole(ColorRole::OnSurfaceVariant), FontWeight::Bold
              )
          )
      );
      for (const std::string& item : inheritedItems) {
        auto command = makeLabel(item, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurface));
        command->setMaxLines(2);
        command->setEllipsize(TextEllipsize::End);
        command->setTooltip(item);
        inheritedBox->addChild(std::move(command));
      }
      body->addChild(std::move(inheritedBox));
    }

    if (searching) {
      for (const std::string& item : shownManaged) {
        auto row = ui::row(
            {
                .align = FlexAlign::Center,
                .gap = Style::spaceXs * scale,
                .paddingV = Style::spaceXs * scale,
                .fillWidth = true,
            },
            makeBadge(
                "Managed", colorSpecFromRole(ColorRole::Primary, 0.16F), colorSpecFromRole(ColorRole::Primary), scale
            )
        );
        auto command = makeLabel(item, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface));
        command->setMaxLines(3);
        command->setTooltip(item);
        command->setFlexGrow(1.0F);
        row->addChild(std::move(command));
        body->addChild(std::move(row));
      }
      for (const std::string& item : shownInherited) {
        auto row = ui::row(
            {
                .align = FlexAlign::Center,
                .gap = Style::spaceXs * scale,
                .paddingV = Style::spaceXs * scale,
                .fillWidth = true,
            },
            makeBadge(
                "Inherited", colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
                colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
            )
        );
        auto command = makeLabel(item, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface));
        command->setMaxLines(3);
        command->setTooltip(item);
        command->setFlexGrow(1.0F);
        row->addChild(std::move(command));
        body->addChild(std::move(row));
      }
      return;
    }

    if (managedItems.empty()) {
      auto empty = ui::column(
          {
              .align = FlexAlign::Center,
              .justify = FlexJustify::Center,
              .gap = Style::spaceXs * scale,
              .padding = Style::spaceMd * scale,
              .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.18F),
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.26F),
              .borderWidth = Style::borderWidth,
              .fillWidth = true,
          },
          ui::glyph(
              {
                  .glyph = std::string(glyph),
                  .glyphSize = Style::fontSizeTitle * scale,
                  .color = colorSpecFromRole(ColorRole::Primary),
              }
          ),
          makeLabel(
              shellKind ? "No managed shell commands" : "No managed startup commands",
              Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
          ),
          makeLabel(
              "Add a command below; it is merged with the inherited commands above.",
              Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
      body->addChild(std::move(empty));
    } else {
      auto list = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceSm * scale,
              .fillWidth = true,
          }
      );
      Box* dropIndicator = nullptr;
      list->addChild(makeListDropIndicator(scale, &dropIndicator));
      auto itemNodes = std::make_shared<std::vector<Flex*>>();
      itemNodes->reserve(managedItems.size());
      for (std::size_t i = 0; i < managedItems.size(); ++i) {
        auto row = ui::row(
            {
                .align = FlexAlign::Center,
                .gap = Style::spaceSm * scale,
                .paddingV = Style::spaceSm * scale,
                .paddingH = Style::spaceSm * scale,
                .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.24F),
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.24F),
                .borderWidth = Style::borderWidth,
                .minHeight = 48.0F * scale,
                .fillWidth = true,
            }
        );
        Flex* rowPtr = row.get();
        const AutoLists currentLists = managed;
        row->addChild(
            makeListDragHandle(
                *rowPtr, *list, *dropIndicator, itemNodes, i, scale, "Drag to reorder",
                [this, currentLists, shellKind, updateLists](std::size_t from, std::size_t insertion) {
                  AutoLists next = currentLists;
                  std::vector<std::string>& items = shellKind ? next.shell : next.command;
                  if (moveListItem(items, from, insertion)) {
                    updateLists(std::move(next));
                  }
                }
            )
        );
        row->addChild(
            ui::glyph(
                {
                    .glyph = std::string(glyph),
                    .glyphSize = Style::fontSizeBody * scale,
                    .color = colorSpecFromRole(ColorRole::Primary),
                }
            )
        );
        auto command = makeLabel(
            managedItems[i], Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface)
        );
        command->setMaxLines(2);
        command->setEllipsize(TextEllipsize::End);
        command->setTooltip(managedItems[i]);
        command->setFlexGrow(1.0F);
        row->addChild(std::move(command));
        row->addChild(
            ui::button(
                {
                    .glyph = "trash",
                    .glyphSize = Style::fontSizeBody * scale,
                    .variant = ButtonVariant::Ghost,
                    .tooltip = "Remove command",
                    .minWidth = Style::controlHeightSm * scale,
                    .minHeight = Style::controlHeightSm * scale,
                    .padding = Style::spaceXs * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick =
                        [this, currentLists, shellKind, i, updateLists]() {
                          AutoLists next = currentLists;
                          std::vector<std::string>& items = shellKind ? next.shell : next.command;
                          if (i < items.size()) {
                            items.erase(items.begin() + static_cast<std::ptrdiff_t>(i));
                            updateLists(std::move(next));
                          }
                        },
                }
            )
        );
        itemNodes->push_back(rowPtr);
        list->addChild(std::move(row));
      }
      body->addChild(std::move(list));
    }

    auto appendCommand = [this, currentLists = managed, shellKind, updateLists, emitNotice](
                             const std::string& text) {
      const std::string command = trim(text);
      if (command.empty()) {
        return;
      }
      AutoLists next = currentLists;
      std::vector<std::string>& items = shellKind ? next.shell : next.command;
      if (std::ranges::find(items, command) != items.end()) {
        emitNotice("That command is already in the managed startup list.", true);
        return;
      }
      items.push_back(command);
      updateLists(std::move(next));
    };

    Input* addInput = nullptr;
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
                .out = &addInput,
                .placeholder = std::string(placeholder),
                .fontSize = Style::fontSizeBody * scale,
                .controlHeight = Style::controlHeight * scale,
                .horizontalPadding = Style::spaceSm * scale,
                .clearButtonEnabled = true,
                .width = 360.0F * scale,
                .height = Style::controlHeight * scale,
                .flexGrow = 1.0F,
                .onSubmit = [appendCommand](const std::string& text) { appendCommand(text); },
            }
        )
    );
    addRow->addChild(
        ui::button(
            {
                .text = shellKind ? "Add shell command" : "Add command",
                .glyph = "plus",
                .fontSize = Style::fontSizeCaption * scale,
                .glyphSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Primary,
                .minHeight = Style::controlHeight * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceMd * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [appendCommand, addInput]() {
                      if (addInput != nullptr) {
                        appendCommand(addInput->value());
                      }
                    },
            }
        )
    );
    body->addChild(std::move(addRow));
    body->addChild(
        makeLabel(
            shellKind ? "Runs through the shell. Shell commands support full shell syntax and expansion."
                      : "Commands are split into arguments with shell-style quoting.",
            Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
  };

  buildKindCard(
      "Startup commands", "commands", "rocket", "Command, for example kitty --single-instance",
      "Programs launched directly when Niri starts. Each entry becomes a spawn-at-startup node.",
      managed.command, inherited.command, false
  );
  buildKindCard(
      "Shell startup commands", "shell-commands", "terminal-2", "Shell command, for example sh -c 'echo hi'",
      "Commands executed by the shell when Niri starts. Each entry becomes a spawn-sh-at-startup node.",
      managed.shell, inherited.shell, true
  );

  if (searching && !anySearchMatch) {
    addNoticeCard(
        *page, "No autostart commands match",
        std::format("No command matches \"{}\".", m_searchQuery), false, scale
    );
  }
  return page;
}
