#include "app/window_internal.h"

#include <unordered_map>

using namespace niri_ui;

namespace {

  std::unique_ptr<Flex> makeChordBadges(std::string_view chord, float scale) {
    auto row = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = 4.0F * scale,
            .minWidth = 170.0F * scale,
            .maxWidth = 260.0F * scale,
        }
    );
    bool first = true;
    std::size_t start = 0;
    while (start <= chord.size()) {
      const std::size_t plus = chord.find('+', start);
      const std::size_t end = plus == std::string_view::npos ? chord.size() : plus;
      const std::string_view token = chord.substr(start, end - start);
      if (!token.empty()) {
        if (!first) {
          row->addChild(makeLabel("+", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)));
        }
        row->addChild(
            makeBadge(
                token, colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.7F),
                colorSpecFromRole(ColorRole::OnSurface), scale
            )
        );
        first = false;
      }
      if (plus == std::string_view::npos) {
        break;
      }
      start = plus + 1;
    }
    return row;
  }

  std::string bindPropTitle(const nlohmann::json& props) {
    if (!props.is_object()) {
      return {};
    }
    const auto found = props.find("hotkey-overlay-title");
    if (found == props.end()) {
      return {};
    }
    if (found->is_null()) {
      return "null";
    }
    return found->is_string() ? found->get<std::string>() : std::string{};
  }

  bool bindPropBool(const nlohmann::json& props, const char* key, bool fallback) {
    if (!props.is_object()) {
      return fallback;
    }
    const auto found = props.find(key);
    if (found != props.end() && found->is_boolean()) {
      return found->get<bool>();
    }
    return fallback;
  }

  int bindPropInt(const nlohmann::json& props, const char* key, int fallback) {
    if (!props.is_object()) {
      return fallback;
    }
    const auto found = props.find(key);
    if (found != props.end() && found->is_number()) {
      return static_cast<int>(found->get<double>());
    }
    return fallback;
  }

  nlohmann::json buildBindProps(const std::string& title, bool repeat, bool allowLocked,
                                bool allowInhibiting, int cooldownMs) {
    nlohmann::json props = nlohmann::json::object();
    const std::string clean = trim(title);
    if (clean == "null") {
      props["hotkey-overlay-title"] = nullptr;
    } else if (!clean.empty()) {
      props["hotkey-overlay-title"] = clean;
    }
    if (!repeat) {
      props["repeat"] = false;
    }
    if (allowLocked) {
      props["allow-when-locked"] = true;
    }
    if (!allowInhibiting) {
      props["allow-inhibiting"] = false;
    }
    if (cooldownMs > 0) {
      props["cooldown-ms"] = cooldownMs;
    }
    return props;
  }

  std::string bindPropsSummary(const nlohmann::json& props) {
    if (!props.is_object()) {
      return {};
    }
    std::string summary;
    const auto append = [&summary](const std::string& item) {
      if (!summary.empty()) {
        summary += " · ";
      }
      summary += item;
    };
    if (!bindPropBool(props, "repeat", true)) {
      append("No repeat");
    }
    if (bindPropBool(props, "allow-when-locked", false)) {
      append("Works when locked");
    }
    if (!bindPropBool(props, "allow-inhibiting", true)) {
      append("Ignores inhibitors");
    }
    const int cooldown = bindPropInt(props, "cooldown-ms", 0);
    if (cooldown > 0) {
      append(std::format("Cooldown {} ms", cooldown));
    }
    return summary;
  }

  std::string actionFromPicker(std::string_view name) {
    if (name == "spawn") {
      return "spawn \"firefox\"";
    }
    if (name == "spawn-sh") {
      return "spawn-sh \"command\"";
    }
    return std::string(name) + ";";
  }

} // namespace

std::unique_ptr<Node> SettingsWindow::buildKeybindsPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  struct Entry {
    const schema::Option* option = nullptr;
    std::string path;
    std::string chord;
    std::string action;
    std::string title;
    std::string category;
    std::string propsSummary;
    nlohmann::json props = nlohmann::json::object();
    bool stagedRemove = false;
    bool stagedEdit = false;
    bool editing = false;
    bool conflict = false;
  };

  std::vector<Entry> entries;
  std::vector<std::string> categories;
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.form != "keybind") {
      continue;
    }
    Entry entry;
    entry.option = &option;
    entry.path = option.path;
    entry.chord = option.keyChord.empty() ? option.label : option.keyChord;
    entry.action = option.keyAction;
    std::string actionText = entry.action;
    if (!option.description.empty()) {
      const std::string separator = " · ";
      const std::size_t at = option.description.find(separator);
      if (at != std::string::npos && !entry.action.empty() && option.description.ends_with(entry.action)) {
        entry.title = option.description.substr(0, at);
      } else if (entry.action.empty()) {
        actionText = option.description;
      }
    }
    if (actionText.empty()) {
      actionText = entry.action;
    }
    entry.action = std::move(actionText);
    entry.category = option.section.empty() ? "Keybinds" : option.section;
    entry.props = option.props.is_object() ? option.props : nlohmann::json::object();
    if (const auto pending = m_pending.find(entry.path); pending != m_pending.end()) {
      if (pending->second.is_null()) {
        entry.stagedRemove = true;
      } else if (pending->second.is_object()) {
        entry.stagedEdit = true;
        entry.chord = pending->second.value("chord", entry.chord);
        if (pending->second.contains("action") && pending->second["action"].is_string()) {
          entry.action = pending->second["action"].get<std::string>();
        }
        if (pending->second.contains("props") && pending->second["props"].is_object()) {
          entry.props = pending->second["props"];
        }
      }
    }
    entry.propsSummary = bindPropsSummary(entry.props);
    entry.editing = m_keybindEditPath == entry.path;
    if (std::ranges::find(categories, entry.category) == categories.end()) {
      categories.push_back(entry.category);
    }
    entries.push_back(std::move(entry));
  }

  std::string pendingNewChord;
  if (const auto stagedNew = m_pending.find("keybind.new");
      stagedNew != m_pending.end() && stagedNew->second.is_object()) {
    pendingNewChord = stagedNew->second.value("chord", std::string{});
  }
  std::unordered_map<std::string, std::size_t> chordCounts;
  for (const Entry& entry : entries) {
    if (!entry.stagedRemove) {
      ++chordCounts[entry.chord];
    }
  }
  if (!pendingNewChord.empty()) {
    ++chordCounts[pendingNewChord];
  }
  std::size_t conflictChords = 0;
  for (const auto& [chord, count] : chordCounts) {
    (void)chord;
    if (count > 1) {
      ++conflictChords;
    }
  }
  for (Entry& entry : entries) {
    entry.conflict = !entry.stagedRemove && chordCounts[entry.chord] > 1;
  }

  const auto addActionPicker = [this, scale](Flex& row, bool isNew) {
    if (m_state.niriActions.empty()) {
      return;
    }
    std::vector<std::string> options;
    options.reserve(m_state.niriActions.size() + 1);
    options.push_back("Choose action…");
    for (const backend::NiriAction& action : m_state.niriActions) {
      options.push_back(action.name);
    }
    row.addChild(
        ui::select(
            {
                .options = std::move(options),
                .selectedIndex = 0,
                .fontSize = Style::fontSizeCaption * scale,
                .controlHeight = Style::controlHeightSm * scale,
                .glyphSize = Style::fontSizeCaption * scale,
                .width = 170.0F * scale,
                .height = Style::controlHeightSm * scale,
                .onSelectionChanged =
                    [this, isNew](std::size_t index, std::string_view) {
                      if (index == 0 || index > m_state.niriActions.size()) {
                        return;
                      }
                      const std::string action =
                          actionFromPicker(m_state.niriActions[index - 1].name);
                      if (isNew) {
                        m_newKeyAction = action;
                      } else {
                        m_keybindDraftAction = action;
                      }
                      requestRebuild();
                    },
            }
        )
    );
  };

  const auto addPropsEditor = [this, scale](Flex& parent, bool isNew) {
    auto row = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    row->addChild(
        ui::input(
            {
                .value = isNew ? m_newKeyTitle : m_keybindDraftTitle,
                .placeholder = "Hotkey overlay title (optional, or null)",
                .fontSize = Style::fontSizeMini * scale,
                .controlHeight = Style::controlHeightSm * scale,
                .horizontalPadding = Style::spaceSm * scale,
                .clearButtonEnabled = true,
                .width = 250.0F * scale,
                .height = Style::controlHeightSm * scale,
                .onChange =
                    [this, isNew](const std::string& value) {
                      if (isNew) {
                        m_newKeyTitle = value;
                      } else {
                        m_keybindDraftTitle = value;
                      }
                    },
            }
        )
    );
    const auto addToggle = [&](std::string_view label, bool checked,
                               std::function<void(bool)> onChange) {
      row->addChild(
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
                      .onChange = std::move(onChange),
                  }
              )
          )
      );
    };
    addToggle("Repeat", isNew ? m_newKeyRepeat : m_keybindDraftRepeat, [this, isNew](bool value) {
      if (isNew) {
        m_newKeyRepeat = value;
      } else {
        m_keybindDraftRepeat = value;
      }
    });
    addToggle("Allow when locked", isNew ? m_newKeyAllowLocked : m_keybindDraftAllowLocked,
              [this, isNew](bool value) {
                if (isNew) {
                  m_newKeyAllowLocked = value;
                } else {
                  m_keybindDraftAllowLocked = value;
                }
              });
    addToggle("Allow when inhibited", isNew ? m_newKeyAllowInhibiting : m_keybindDraftAllowInhibiting,
              [this, isNew](bool value) {
                if (isNew) {
                  m_newKeyAllowInhibiting = value;
                } else {
                  m_keybindDraftAllowInhibiting = value;
                }
              });
    row->addChild(
        makeLabel("Cooldown", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
    );
    row->addChild(
        ui::stepper(
            {
                .minValue = 0,
                .maxValue = 5000,
                .step = 50,
                .value = isNew ? m_newKeyCooldownMs : m_keybindDraftCooldownMs,
                .scale = scale,
                .valueSuffix = " ms",
                .width = 150.0F * scale,
                .onValueCommitted =
                    [this, isNew](int value) {
                      if (isNew) {
                        m_newKeyCooldownMs = value;
                      } else {
                        m_keybindDraftCooldownMs = value;
                      }
                    },
            }
        )
    );
    parent.addChild(std::move(row));
  };

  const auto matchesQuery = [this](const Entry& entry) {
    if (m_searchQuery.empty()) {
      return true;
    }
    return containsInsensitive(entry.chord, m_searchQuery)
        || containsInsensitive(entry.action, m_searchQuery)
        || containsInsensitive(entry.title, m_searchQuery)
        || containsInsensitive(entry.category, m_searchQuery);
  };

  const std::size_t totalEntries = entries.size();
  std::size_t matchingEntries = 0;
  for (const Entry& entry : entries) {
    if (matchesQuery(entry)) {
      ++matchingEntries;
    }
  }

  const std::filesystem::path bindsPath = m_state.configPath.parent_path() / "binds.kdl";
  std::error_code existsEc;
  const bool bindsExists = std::filesystem::exists(bindsPath, existsEc) && !existsEc;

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
          std::format("Active keybinds ({})", totalEntries), Style::fontSizeTitle * scale,
          colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
      )
  );
  if (!m_searchQuery.empty()) {
    summary->addChild(
        makeBadge(
            std::format("{} matching", matchingEntries), colorSpecFromRole(ColorRole::Primary, 0.16F),
            colorSpecFromRole(ColorRole::Primary), scale
        )
    );
  } else {
    summary->addChild(
        makeBadge(
            std::format("{} categor{}", categories.size(), categories.size() == 1 ? "y" : "ies"),
            colorSpecFromRole(ColorRole::Primary, 0.16F), colorSpecFromRole(ColorRole::Primary), scale
        )
    );
  }
  if (conflictChords > 0) {
    summary->addChild(
        makeBadge(
            std::format("{} chord conflict{}", conflictChords, conflictChords == 1 ? "" : "s"),
            colorSpecFromRole(ColorRole::ErrorContainer, 0.4F), colorSpecFromRole(ColorRole::Error), scale
        )
    );
  }
  summary->addChild(ui::spacer());
  summary->addChild(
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
  page->addChild(std::move(summary));
  page->addChild(
      makeLabel(
          "Edits are staged and validated with 'niri validate' when you Apply. "
          "Keybinds live in binds.kdl; categories are preserved in file order.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );

  if (!entries.empty() && !m_searchQuery.empty() && matchingEntries == 0) {
    addNoticeCard(
        *page, "No keybinds match",
        std::format("No chord, action, or category matches \"{}\".", m_searchQuery), false, scale
    );
  }

  if (!m_keybindEditPath.empty() && m_keybindEditPath != "keybind.new") {
    auto editor = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
            .configure =
                [scale](Flex& container) {
                  container.setCardStyle(scale, 0.4F);
                  container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                },
        },
        makeLabel("Edit keybind", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeLabel(
            "Change the chord or action, then save it to the pending review.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    auto editRow = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    editRow->addChild(
        ui::input(
            {
                .value = m_keybindDraftChord,
                .placeholder = "Mod+T",
                .fontSize = Style::fontSizeCaption * scale,
                .controlHeight = Style::controlHeightSm * scale,
                .horizontalPadding = Style::spaceSm * scale,
                .width = 170.0F * scale,
                .height = Style::controlHeightSm * scale,
                .onChange = [this](const std::string& value) { m_keybindDraftChord = value; },
            }
        )
    );
    editRow->addChild(
        ui::button(
            {
                .text = m_keybindRecording == "edit" ? "Press keys…" : "Record",
                .glyph = "keyboard",
                .fontSize = Style::fontSizeCaption * scale,
                .glyphSize = Style::fontSizeCaption * scale,
                .variant = m_keybindRecording == "edit" ? ButtonVariant::Primary : ButtonVariant::Outline,
                .tooltip = "Record a key combination from the keyboard",
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this]() {
                      m_keybindRecording = m_keybindRecording == "edit" ? std::string{} : std::string{"edit"};
                      m_notice = m_keybindRecording.empty()
                          ? std::string{}
                          : "Press the key combination now. Escape cancels recording.";
                      m_noticeError = false;
                      requestRebuild();
                    },
            }
        )
    );
    addActionPicker(*editRow, false);
    editRow->addChild(
        ui::input(
            {
                .value = m_keybindDraftAction,
                .placeholder = "spawn \"firefox\"",
                .fontSize = Style::fontSizeCaption * scale,
                .controlHeight = Style::controlHeightSm * scale,
                .horizontalPadding = Style::spaceSm * scale,
                .width = 360.0F * scale,
                .height = Style::controlHeightSm * scale,
                .flexGrow = 1.0F,
                .onChange = [this](const std::string& value) { m_keybindDraftAction = value; },
            }
        )
    );
    editRow->addChild(
        ui::button(
            {
                .text = "Save",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Primary,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this]() {
                      if (trim(m_keybindDraftChord).empty() || trim(m_keybindDraftAction).empty()) {
                        m_notice = "Enter both a key chord and an action.";
                        m_noticeError = true;
                        requestRebuild();
                        return;
                      }
                      m_pending[m_keybindEditPath] = nlohmann::json{
                          {"chord", trim(m_keybindDraftChord)},
                          {"action", trim(m_keybindDraftAction)},
                          {"props",
                           buildBindProps(
                               m_keybindDraftTitle, m_keybindDraftRepeat, m_keybindDraftAllowLocked,
                               m_keybindDraftAllowInhibiting, m_keybindDraftCooldownMs
                           )},
                      };
                      m_keybindEditPath.clear();
                      m_keybindDraftChord.clear();
                      m_keybindDraftAction.clear();
                      m_keybindDraftTitle.clear();
                      m_keybindDraftRepeat = true;
                      m_keybindDraftAllowLocked = false;
                      m_keybindDraftAllowInhibiting = true;
                      m_keybindDraftCooldownMs = 0;
                      m_keybindRecording.clear();
                      m_notice = "Keybind edit staged. Review and press Apply.";
                      m_noticeError = false;
                      requestRebuild();
                    },
            }
        )
    );
    editRow->addChild(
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
                    [this]() {
                      m_keybindEditPath.clear();
                      m_keybindDraftChord.clear();
                      m_keybindDraftAction.clear();
                      m_keybindDraftTitle.clear();
                      m_keybindDraftRepeat = true;
                      m_keybindDraftAllowLocked = false;
                      m_keybindDraftAllowInhibiting = true;
                      m_keybindDraftCooldownMs = 0;
                      m_keybindRecording.clear();
                      requestRebuild();
                    },
            }
        )
    );
    editor->addChild(std::move(editRow));
    addPropsEditor(*editor, false);
    page->addChild(std::move(editor));
  }

  auto addCard = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
          .configure =
              [scale](Flex& container) {
                container.setCardStyle(scale, 0.4F);
                container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
              },
      },
      makeLabel("Add keybind", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
      makeLabel(
          "Enter a Niri chord (for example Mod+T) and an action (for example spawn \"firefox\").",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  if (const auto stagedNew = m_pending.find("keybind.new");
      stagedNew != m_pending.end() && stagedNew->second.is_object()) {
    auto stagedRow = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .padding = Style::spaceSm * scale,
            .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.24F),
            .styleRadius = Style::radiusMd,
            .styleRadiusScale = scale,
            .fillWidth = true,
        },
        makeBadge(
            "Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F), colorSpecFromRole(ColorRole::Secondary), scale
        ),
        makeChordBadges(stagedNew->second.value("chord", std::string{}), scale),
        makeLabel(
            stagedNew->second.value("action", std::string{}), Style::fontSizeCaption * scale,
            colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    if (!pendingNewChord.empty() && chordCounts[pendingNewChord] > 1) {
      stagedRow->addChild(
          makeBadge(
              "Conflict", colorSpecFromRole(ColorRole::ErrorContainer, 0.4F),
              colorSpecFromRole(ColorRole::Error), scale
          )
      );
    }
    stagedRow->addChild(ui::spacer());
    stagedRow->addChild(
        ui::button(
            {
                .glyph = "trash",
                .glyphSize = Style::fontSizeBody * scale,
                .variant = ButtonVariant::Ghost,
                .tooltip = "Remove staged keybind",
                .minWidth = Style::controlHeightSm * scale,
                .minHeight = Style::controlHeightSm * scale,
                .padding = Style::spaceXs * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this]() {
                      m_pending.erase("keybind.new");
                      requestRebuild();
                    },
            }
        )
    );
    addCard->addChild(std::move(stagedRow));
  }
  auto addRow = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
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
              .clearButtonEnabled = true,
              .width = 170.0F * scale,
              .height = Style::controlHeightSm * scale,
              .onChange = [this](const std::string& value) { m_newKeyChord = value; },
          }
      )
  );
  addRow->addChild(
      ui::button(
          {
              .text = m_keybindRecording == "new" ? "Press keys…" : "Record",
              .glyph = "keyboard",
              .fontSize = Style::fontSizeCaption * scale,
              .glyphSize = Style::fontSizeCaption * scale,
              .variant = m_keybindRecording == "new" ? ButtonVariant::Primary : ButtonVariant::Outline,
              .tooltip = "Record a key combination from the keyboard",
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick =
                  [this]() {
                    m_keybindRecording = m_keybindRecording == "new" ? std::string{} : std::string{"new"};
                    m_notice = m_keybindRecording.empty()
                        ? std::string{}
                        : "Press the key combination now. Escape cancels recording.";
                    m_noticeError = false;
                    requestRebuild();
                  },
          }
      )
  );
  addActionPicker(*addRow, true);
  addRow->addChild(
      ui::input(
          {
              .value = m_newKeyAction,
              .placeholder = "spawn \"firefox\"",
              .fontSize = Style::fontSizeCaption * scale,
              .controlHeight = Style::controlHeightSm * scale,
              .horizontalPadding = Style::spaceSm * scale,
              .clearButtonEnabled = true,
              .width = 360.0F * scale,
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
              .glyph = "plus",
              .fontSize = Style::fontSizeCaption * scale,
              .glyphSize = Style::fontSizeCaption * scale,
              .variant = ButtonVariant::Primary,
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick =
                  [this]() {
                    if (trim(m_newKeyChord).empty() || trim(m_newKeyAction).empty()) {
                      m_notice = "Enter both a key chord and an action.";
                      m_noticeError = true;
                      requestRebuild();
                      return;
                    }
                    m_pending["keybind.new"] = nlohmann::json{
                        {"chord", trim(m_newKeyChord)},
                        {"action", trim(m_newKeyAction)},
                        {"props",
                         buildBindProps(
                             m_newKeyTitle, m_newKeyRepeat, m_newKeyAllowLocked,
                             m_newKeyAllowInhibiting, m_newKeyCooldownMs
                         )},
                    };
                    m_newKeyChord.clear();
                    m_newKeyAction.clear();
                    m_newKeyTitle.clear();
                    m_newKeyRepeat = true;
                    m_newKeyAllowLocked = false;
                    m_newKeyAllowInhibiting = true;
                    m_newKeyCooldownMs = 0;
                    m_keybindRecording.clear();
                    m_notice = "Keybind staged. Review and press Apply.";
                    m_noticeError = false;
                    requestRebuild();
                  },
          }
      )
  );
  addCard->addChild(std::move(addRow));
  addPropsEditor(*addCard, true);
  page->addChild(std::move(addCard));

  if (entries.empty()) {
    addNoticeCard(
        *page, "No keybinds found",
        "binds.kdl has no binds block or no active bindings are configured.", false, scale
    );
    return page;
  }

  const bool searching = !m_searchQuery.empty();
  std::vector<std::string> visibleCategories;
  for (const std::string& category : categories) {
    const bool hasMatch = std::ranges::any_of(entries, [&](const Entry& entry) {
      return entry.category == category && matchesQuery(entry);
    });
    if (hasMatch) {
      visibleCategories.push_back(category);
    }
  }
  if (visibleCategories.empty()) {
    return page;
  }
  ensureExpandedDefault("Keybinds", visibleCategories.front());
  auto& expanded = m_expandedSections["Keybinds"];
  if (searching) {
    expanded.insert(visibleCategories.begin(), visibleCategories.end());
  }

  for (const std::string& category : visibleCategories) {
    std::size_t count = 0;
    for (const Entry& entry : entries) {
      if (entry.category == category && matchesQuery(entry)) {
        ++count;
      }
    }
    auto header = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        },
        ui::glyph(
            {
                .glyph = "command",
                .glyphSize = Style::fontSizeTitle * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        makeLabel(category, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeBadge(
            std::format("{} shortcut{}", count, count == 1 ? "" : "s"),
            colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
            colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
        )
    );
    Flex* body = nullptr;
    if (searching) {
      body = addSectionWithHeader(*page, std::move(header), scale);
    } else {
      body = addCollapsibleSectionWithHeader(
          *page, m_pagePillRow, std::move(header), category, category, expanded, scale
      );
    }

    for (const Entry& entry : entries) {
      if (entry.category != category || !matchesQuery(entry)) {
        continue;
      }
      auto row = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceMd * scale,
              .paddingV = 6.0F * scale,
              .fillWidth = true,
          }
      );
      row->addChild(makeChordBadges(entry.chord, scale));

      auto copy = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = 2.0F * scale,
              .flexGrow = 1.0F,
          }
      );
      auto titleRow = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceXs * scale,
          }
      );
      if (!entry.title.empty()) {
        auto action = makeLabel(
            entry.title, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::SemiBold
        );
        action->setMaxLines(2);
        action->setEllipsize(TextEllipsize::End);
        action->setTooltip(entry.action);
        titleRow->addChild(std::move(action));
      } else {
        auto action = makeLabel(
            entry.action, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::SemiBold
        );
        action->setMaxLines(2);
        action->setEllipsize(TextEllipsize::End);
        titleRow->addChild(std::move(action));
      }
      if (entry.conflict) {
        titleRow->addChild(
            makeBadge(
                "Conflict", colorSpecFromRole(ColorRole::ErrorContainer, 0.4F),
                colorSpecFromRole(ColorRole::Error), scale
            )
        );
      }
      if (entry.stagedRemove) {
        titleRow->addChild(
            makeBadge(
                "Removing", colorSpecFromRole(ColorRole::Error, 0.14F), colorSpecFromRole(ColorRole::Error), scale
            )
        );
      }
      if (entry.stagedEdit) {
        titleRow->addChild(
            makeBadge(
                "Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F),
                colorSpecFromRole(ColorRole::Secondary), scale
            )
        );
      }
      if (entry.editing) {
        titleRow->addChild(
            makeBadge(
                "Editing", colorSpecFromRole(ColorRole::Primary, 0.16F), colorSpecFromRole(ColorRole::Primary), scale
            )
        );
      }
      copy->addChild(std::move(titleRow));
      if (!entry.title.empty() && !entry.action.empty()) {
        copy->addChild(
            ui::label(
                {
                    .text = entry.action,
                    .fontSize = Style::fontSizeMini * scale,
                    .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
                    .maxLines = 2,
                }
            )
        );
      }
      if (!entry.propsSummary.empty()) {
        copy->addChild(
            ui::label(
                {
                    .text = entry.propsSummary,
                    .fontSize = Style::fontSizeMini * scale,
                    .color = colorSpecFromRole(ColorRole::Primary),
                    .maxLines = 2,
                }
            )
        );
      }
      row->addChild(std::move(copy));

      auto actions = ui::row(
          {
              .align = FlexAlign::Center,
              .gap = Style::spaceXs * scale,
          }
      );
      if (entry.stagedRemove) {
        actions->addChild(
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
                        [this, path = entry.path]() {
                          m_pending.erase(path);
                          requestRebuild();
                        },
                }
            )
        );
      } else {
        actions->addChild(
            ui::button(
                {
                    .glyph = "pencil",
                    .glyphSize = Style::fontSizeBody * scale,
                    .variant = ButtonVariant::Ghost,
                    .tooltip = "Edit keybind",
                    .minWidth = Style::controlHeightSm * scale,
                    .minHeight = Style::controlHeightSm * scale,
                    .padding = Style::spaceXs * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick =
                        [this, path = entry.path, chord = entry.chord, action = entry.action,
                         props = entry.props]() {
                          m_keybindEditPath = path;
                          m_keybindDraftChord = chord;
                          m_keybindDraftAction = action;
                          m_keybindDraftTitle = bindPropTitle(props);
                          m_keybindDraftRepeat = bindPropBool(props, "repeat", true);
                          m_keybindDraftAllowLocked = bindPropBool(props, "allow-when-locked", false);
                          m_keybindDraftAllowInhibiting = bindPropBool(props, "allow-inhibiting", true);
                          m_keybindDraftCooldownMs = bindPropInt(props, "cooldown-ms", 0);
                          m_keybindRecording.clear();
                          requestRebuild();
                        },
                }
            )
        );
        actions->addChild(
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
                    .onClick =
                        [this, path = entry.path]() {
                          m_pending[path] = nullptr;
                          if (m_keybindEditPath == path) {
                            m_keybindEditPath.clear();
                          }
                          m_notice.clear();
                          m_noticeError = false;
                          requestRebuild();
                        },
                }
            )
        );
      }
      row->addChild(std::move(actions));
      body->addChild(std::move(row));
    }
  }
  return page;
}
