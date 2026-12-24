#include "app/window_internal.h"

using namespace niri_ui;

namespace {

  std::unique_ptr<Node> makeWelcomePoint(std::string_view glyph, std::string_view title,
                                         std::string_view detail, float scale) {
    auto row = ui::row(
        {
            .align = FlexAlign::Start,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        },
        ui::glyph(
            {
                .glyph = std::string(glyph),
                .glyphSize = Style::fontSizeTitle * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        )
    );
    auto copy = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = 2.0F * scale,
            .flexGrow = 1.0F,
        },
        makeLabel(std::string(title), Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeLabel(std::string(detail), Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
    );
    row->addChild(std::move(copy));
    return row;
  }

} // namespace

std::unique_ptr<Node> SettingsWindow::buildWelcomePage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  auto intro = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceXs * scale,
          .padding = Style::spaceMd * scale,
          .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.24F),
          .styleRadius = Style::radiusLg,
          .styleRadiusScale = scale,
          .border = colorSpecFromRole(ColorRole::Primary, 0.35F),
          .borderWidth = Style::borderWidth,
          .fillWidth = true,
      },
      makeLabel("Welcome to Niri Settings", Style::fontSizeTitle * scale,
                colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
      makeLabel(
          "This app edits Niri configuration safely: changes are staged, checked with 'niri validate', backed up, "
          "reviewed and only then written. Nothing is overwritten by this welcome page.",
          Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  intro->addChild(
      makeWelcomePoint(
          "settings", "Managed overrides",
          "Schema settings and raw rules are written to niri-settings.kdl as sparse overrides.", scale
      )
  );
  intro->addChild(
      makeWelcomePoint(
          "device-desktop", "Displays and keybinds",
          "Displays write outputs.kdl (with trial rollback and profiles); keybinds edit binds.kdl with validation.",
          scale
      )
  );
  intro->addChild(
      makeWelcomePoint(
          "history", "Backups and review",
          "Every Apply opens a review first and keeps timestamped snapshots you can diff, restore or delete.", scale
      )
  );
  if (!m_state.managedIncluded) {
    intro->addChild(
        makeLabel(
            "Heads up: config.kdl does not include niri-settings.kdl yet. Add "
            "'include \"niri-settings.kdl\" optional=true' near the end of config.kdl, or check the Check page.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::Error)
        )
    );
  }
  page->addChild(std::move(intro));

  auto actions = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      }
  );
  actions->addChild(
      ui::button(
          {
              .text = "Dismiss and explore",
              .glyph = "check",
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
                    const backend::ApplyResult result = backend::dismissWelcome();
                    if (!result.ok) {
                      m_notice = result.message.empty() ? "Could not dismiss the welcome page." : result.message;
                      m_noticeError = true;
                      requestRebuild();
                      return;
                    }
                    m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
                    m_activePage = "Overview";
                    m_notice = "Welcome dismissed. Use Ctrl+F to search settings and Ctrl+S to review changes.";
                    m_noticeError = false;
                    requestRebuild();
                  },
          }
      )
  );
  const auto jump = [&](std::string_view label, std::string_view pageId, std::string_view glyph) {
    actions->addChild(
        ui::button(
            {
                .text = std::string(label),
                .glyph = std::string(glyph),
                .fontSize = Style::fontSizeCaption * scale,
                .glyphSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Outline,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, pageId = std::string(pageId)]() {
                      m_activePage = pageId;
                      m_contentScrollState.offset = 0.0F;
                      requestRebuild();
                    },
            }
        )
    );
  };
  jump("Open Check", "Check", "check");
  jump("Review keybinds", "Keybinds", "keyboard");
  jump("Open Displays", "Displays", "device-desktop");
  jump("Import settings", "Transfer", "arrow-back-up");
  page->addChild(std::move(actions));

  return page;
}
