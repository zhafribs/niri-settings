#include "app/window_internal.h"

using namespace niri_ui;

namespace {

  std::unique_ptr<Node> makeCheckBadge(const backend::CheckItem& item, float scale) {
    const bool error = item.severity == "error";
    return makeBadge(
        error ? "Error" : "Warning",
        colorSpecFromRole(error ? ColorRole::ErrorContainer : ColorRole::PrimaryContainer, 0.4F),
        colorSpecFromRole(error ? ColorRole::Error : ColorRole::OnPrimaryContainer), scale
    );
  }

} // namespace

std::unique_ptr<Node> SettingsWindow::buildCheckPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  const backend::CheckResult result =
      backend::check(m_state.configPath, m_state.managedPath, m_state.outputsPath);

  auto summary = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      },
      ui::glyph(
          {
              .glyph = result.errors > 0 || !result.error.empty() ? "close" : "check",
              .glyphSize = Style::fontSizeTitle * scale,
              .color = colorSpecFromRole(
                  result.errors > 0 || !result.error.empty() ? ColorRole::Error : ColorRole::Primary
              ),
          }
      ),
      makeLabel(
          "Configuration check",
          Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
      ),
      makeBadge(
          std::format("{} error{} · {} warning{}", result.errors, result.errors == 1 ? "" : "s",
                      result.warnings, result.warnings == 1 ? "" : "s"),
          colorSpecFromRole(
              result.errors > 0 ? ColorRole::ErrorContainer : ColorRole::SurfaceContainerHighest, 0.55F
          ),
          colorSpecFromRole(
              result.errors > 0 ? ColorRole::Error : ColorRole::OnSurfaceVariant
          ), scale
      )
  );
  summary->addChild(ui::spacer());
  summary->addChild(
      ui::button(
          {
              .text = "Check again",
              .glyph = "refresh",
              .fontSize = Style::fontSizeCaption * scale,
              .glyphSize = Style::fontSizeCaption * scale,
              .variant = ButtonVariant::Outline,
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick = [this]() { requestRebuild(); },
          }
      )
  );
  page->addChild(std::move(summary));

  page->addChild(
      makeLabel(
          "Read-only checks for config syntax, includes, duplicate keybind chords, and missing programs "
          "referenced by keybinds or startup commands.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );

  if (!result.error.empty()) {
    addNoticeCard(*page, "Check could not run", result.error, true, scale);
    return page;
  }

  if (result.items.empty()) {
    auto healthy = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceXs * scale,
            .padding = Style::spaceSm * scale,
            .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.22F),
            .styleRadius = Style::radiusMd,
            .styleRadiusScale = scale,
            .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.26F),
            .borderWidth = Style::borderWidth,
            .fillWidth = true,
        },
        makeLabel(
            "Everything looks good", Style::fontSizeBody * scale,
            colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        ),
        makeLabel(
            "No syntax errors, include problems, duplicate shortcuts or missing programs were found.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    page->addChild(std::move(healthy));
    return page;
  }

  for (const backend::CheckItem& item : result.items) {
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = 3.0F * scale,
            .padding = Style::spaceSm * scale,
            .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.24F),
            .styleRadius = Style::radiusMd,
            .styleRadiusScale = scale,
            .border = colorSpecFromRole(
                item.severity == "error" ? ColorRole::Error : ColorRole::OutlineVariant, 0.35F
            ),
            .borderWidth = Style::borderWidth,
            .fillWidth = true,
        }
    );
    card->addChild(
        ui::row(
            {
                .align = FlexAlign::Center,
                .wrap = true,
                .gap = Style::spaceSm * scale,
                .fillWidth = true,
            },
            makeCheckBadge(item, scale),
            makeLabel(
                item.title, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
            )
        )
    );
    if (!item.detail.empty()) {
      card->addChild(
          makeLabel(item.detail, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
    }
    if (!item.fix.empty()) {
      card->addChild(
          makeLabel("Fix: " + item.fix, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::Primary))
      );
    }
    page->addChild(std::move(card));
  }
  return page;
}
