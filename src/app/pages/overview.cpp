#include "app/window_internal.h"

using namespace niri_ui;

namespace {

  std::filesystem::path configHomeDirectory() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && xdg[0] != '\0') {
      return std::filesystem::path(xdg);
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
      return std::filesystem::path(home) / ".config";
    }
    return {};
  }

  std::unique_ptr<Flex> makeStatCard(
      std::string_view glyph, std::string_view value, std::string_view label, float scale
  ) {
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = 2.0F * scale,
            .minWidth = 148.0F * scale,
            .flexGrow = 1.0F,
            .configure =
                [scale](Flex& flex) {
                  flex.setCardStyle(scale, 0.4F);
                  flex.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                },
        }
    );
    card->addChild(
        ui::row(
            {
                .align = FlexAlign::Center,
                .gap = Style::spaceXs * scale,
            },
            ui::glyph(
                {
                    .glyph = std::string(glyph),
                    .glyphSize = Style::fontSizeTitle * scale,
                    .color = colorSpecFromRole(ColorRole::Primary),
                }
            ),
            makeLabel(label, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
        )
    );
    card->addChild(
        makeLabel(value, Style::fontSizeHeader * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold)
    );
    return card;
  }

} // namespace

std::unique_ptr<Node> SettingsWindow::buildOverviewPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  if (m_state.warning.empty() && m_state.managedIncluded) {
    // Healthy configuration: no warning card needed.
  } else if (!m_state.warning.empty()) {
    addNoticeCard(*page, "Configuration notice", m_state.warning, false, scale);
  }

  // Collect output summaries from the live display options.
  std::vector<std::string> outputNames;
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.form != "display" || !option.path.starts_with("display.")) {
      continue;
    }
    const std::string rest = option.path.substr(std::string("display.").size());
    const std::size_t dot = rest.rfind('.');
    if (dot == std::string::npos || dot == 0) {
      continue;
    }
    const std::string name = rest.substr(0, dot);
    if (std::ranges::find(outputNames, name) == outputNames.end()) {
      outputNames.push_back(name);
    }
  }
  std::ranges::sort(outputNames);
  std::string outputsSummary;
  std::size_t enabledOutputs = 0;
  for (const std::string& name : outputNames) {
    bool enabled = true;
    std::string mode;
    if (const schema::Option* option = findOption("display." + name + ".enabled"); option != nullptr) {
      const auto [value, hasValue] = resolveOptionValue(*option);
      (void)hasValue;
      if (value.is_boolean()) {
        enabled = value.get<bool>();
      }
    }
    if (const schema::Option* option = findOption("display." + name + ".mode"); option != nullptr) {
      const auto [value, hasValue] = resolveOptionValue(*option);
      (void)hasValue;
      if (value.is_string()) {
        mode = value.get<std::string>();
      }
    }
    if (enabled) {
      ++enabledOutputs;
    }
    if (!outputsSummary.empty()) {
      outputsSummary += "  ·  ";
    }
    outputsSummary += name;
    if (!enabled) {
      outputsSummary += " (disabled)";
    } else if (!mode.empty()) {
      outputsSummary += " (" + mode + ")";
    }
  }
  if (outputsSummary.empty()) {
    outputsSummary = "No outputs reported";
  }

  // Keybind count, including staged additions/removals.
  std::size_t keybindCount = 0;
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.form != "keybind") {
      continue;
    }
    const auto pending = m_pending.find(option.path);
    if (pending != m_pending.end() && pending->second.is_null()) {
      continue;
    }
    ++keybindCount;
  }
  if (const auto found = m_pending.find("keybind.new"); found != m_pending.end() && !found->second.is_null()) {
    ++keybindCount;
  }

  std::size_t overrideCount = 0;
  for (const schema::Option& option : m_state.catalog.options) {
    if (m_state.managed.contains(option.path)) {
      ++overrideCount;
    }
  }
  for (const auto& [key, value] : m_pending) {
    (void)value;
    if (key.starts_with("display.") || key.starts_with("keybind.") || key == "autostart"
        || key == "raw.window-rule" || key == "raw.layer-rule" || key == "raw.workspace") {
      continue;
    }
    if (!m_state.managed.contains(key)) {
      ++overrideCount;
    }
  }
  if (const auto found = m_pending.find("raw.window-rule");
      found != m_pending.end() && !(m_state.rawBlocks.contains("window-rule") && !m_state.rawBlocks.at("window-rule").empty())) {
    ++overrideCount;
  }
  if (const auto found = m_pending.find("raw.layer-rule");
      found != m_pending.end() && !(m_state.rawBlocks.contains("layer-rule") && !m_state.rawBlocks.at("layer-rule").empty())) {
    ++overrideCount;
  }
  if (const auto found = m_pending.find("raw.workspace");
      found != m_pending.end() && !(m_state.rawBlocks.contains("workspace") && !m_state.rawBlocks.at("workspace").empty())) {
    ++overrideCount;
  }

  const std::vector<backend::BackupInfo> backups = backend::listBackups();
  const bool paletteFileExists =
      !configHomeDirectory().empty()
      && std::filesystem::is_regular_file(configHomeDirectory() / "niri" / "noctalia-palette.json");

  auto stats = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      }
  );
  stats->addChild(
      makeStatCard("device-desktop", std::format("{} / {}", enabledOutputs, outputNames.size()), "Outputs", scale)
  );
  stats->addChild(makeStatCard("command", std::format("{}", keybindCount), "Keybinds", scale));
  stats->addChild(makeStatCard("adjustments", std::format("{}", overrideCount), "Managed overrides", scale));
  stats->addChild(makeStatCard("history", std::format("{}", backups.size()), "Backups", scale));
  page->addChild(std::move(stats));

  auto environmentHeader = ui::row(
      {
          .align = FlexAlign::Center,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      },
      ui::glyph(
          {
              .glyph = "settings",
              .glyphSize = Style::fontSizeTitle * scale,
              .color = colorSpecFromRole(ColorRole::Primary),
          }
      ),
      makeLabel("Environment", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold)
  );
  Node* environmentCard = nullptr;
  Flex* environment = addSectionWithHeader(*page, std::move(environmentHeader), scale, &environmentCard);
  addJumpPill(m_pagePillRow, "Environment", environmentCard, scale);
  addStatusRow(
      *environment, "Compositor",
      m_state.niriVersion.empty() ? std::string("Niri") : m_state.niriVersion, scale
  );
  addStatusRow(*environment, "Base config", displayPath(m_state.configPath), scale, true);
  addStatusRow(
      *environment, "Managed file",
      m_state.managedExists ? displayPath(m_state.managedPath) : std::string("Not created yet"), scale, true
  );
  addStatusRow(
      *environment, "Override include",
      m_state.managedIncluded ? "Present in config.kdl" : "Added on first Apply", scale
  );
  addStatusRow(
      *environment, "Editing model", "Sparse overrides; config.kdl and binds.kdl are edited only from their pages",
      scale
  );
  addStatusRow(*environment, "Outputs", outputsSummary, scale, true);
  addStatusRow(
      *environment, "Palette",
      paletteFileExists ? "Following Noctalia's Niri palette" : "Built-in fallback palette", scale
  );
  addStatusRow(
      *environment, "Keybind file", displayPath(m_state.configPath.parent_path() / "binds.kdl"), scale, true
  );

  auto buildHeader = ui::row(
      {
          .align = FlexAlign::Center,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      },
      ui::glyph(
          {
              .glyph = "sparkles",
              .glyphSize = Style::fontSizeTitle * scale,
              .color = colorSpecFromRole(ColorRole::Primary),
          }
      ),
      makeLabel("Build details", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold)
  );
  Node* buildCard = nullptr;
  Flex* build = addSectionWithHeader(*page, std::move(buildHeader), scale, &buildCard);
  addJumpPill(m_pagePillRow, "Build details", buildCard, scale);
  addStatusRow(*build, "UI library", "Noctalia noctalia-ui 5.6.0 (vendored)", scale);
  addStatusRow(*build, "App ID", "dev.noctalia.NiriSettings", scale);
  addStatusRow(*build, "Binary", std::format("niri-settings {}", NIRI_SETTINGS_VERSION), scale);
  addStatusRow(*build, "Asset root", m_assets.appRoot.string(), scale, true);
  if (const char* backend = std::getenv("NIRI_SETTINGS_BACKEND"); backend != nullptr && backend[0] != '\0') {
    addStatusRow(*build, "Backend", backend, scale, true);
  } else {
    addStatusRow(*build, "Backend", "niri-settings-backend (PATH)", scale, true);
  }
  return page;
}
