#include "app/window_internal.h"

using namespace niri_ui;

std::unique_ptr<Node> SettingsWindow::buildTransferPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  if (m_exportPath.empty()) {
    m_exportPath = "~/niri-settings-export.json";
  }
  if (m_importPath.empty()) {
    m_importPath = m_exportPath;
  }

  page->addChild(
      makeLabel(
          "Bundles are JSON files containing managed overrides, keybinds, outputs and display profiles. "
          "Config.kdl itself is not exported (it is usually Nix-generated). Import previews every file before writing.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );

  auto exportCard = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceSm * scale,
          .padding = Style::spaceSm * scale,
          .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.22F),
          .styleRadius = Style::radiusMd,
          .styleRadiusScale = scale,
          .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.26F),
          .borderWidth = Style::borderWidth,
          .fillWidth = true,
      },
      makeLabel("Export bundle", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
      makeLabel(
          "Writes niri-settings.kdl, binds.kdl, outputs.kdl and saved display profiles to a single JSON file.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  auto exportRow = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      }
  );
  exportRow->addChild(
      ui::input(
          {
              .value = m_exportPath,
              .placeholder = "~/niri-settings-export.json",
              .fontSize = Style::fontSizeCaption * scale,
              .controlHeight = Style::controlHeightSm * scale,
              .horizontalPadding = Style::spaceSm * scale,
              .clearButtonEnabled = true,
              .width = 380.0F * scale,
              .height = Style::controlHeightSm * scale,
              .flexGrow = 1.0F,
              .onChange = [this](const std::string& value) { m_exportPath = value; },
          }
      )
  );
  exportRow->addChild(
      ui::button(
          {
              .text = "Export bundle",
              .glyph = "arrow-back-up",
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
                    const backend::ApplyResult result = backend::exportBundle(
                        m_state.configPath, m_state.managedPath, m_state.outputsPath, trim(m_exportPath)
                    );
                    if (!result.ok) {
                      m_transferError = result.message.empty() ? "Could not export the bundle." : result.message;
                      m_noticeError = true;
                      requestRebuild();
                      return;
                    }
                    m_transferError.clear();
                    m_notice = result.message;
                    m_noticeError = false;
                    requestRebuild();
                  },
          }
      )
  );
  exportCard->addChild(std::move(exportRow));
  page->addChild(std::move(exportCard));

  auto importCard = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceSm * scale,
          .padding = Style::spaceSm * scale,
          .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.22F),
          .styleRadius = Style::radiusMd,
          .styleRadiusScale = scale,
          .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.26F),
          .borderWidth = Style::borderWidth,
          .fillWidth = true,
      },
      makeLabel("Import bundle", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
      makeLabel(
          "Preview first: nothing is written until you press Confirm import. Existing files are backed up and validation runs before reload.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  auto importRow = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      }
  );
  importRow->addChild(
      ui::input(
          {
              .value = m_importPath,
              .placeholder = "~/niri-settings-export.json",
              .fontSize = Style::fontSizeCaption * scale,
              .controlHeight = Style::controlHeightSm * scale,
              .horizontalPadding = Style::spaceSm * scale,
              .clearButtonEnabled = true,
              .width = 380.0F * scale,
              .height = Style::controlHeightSm * scale,
              .flexGrow = 1.0F,
              .onChange = [this](const std::string& value) { m_importPath = value; },
          }
      )
  );
  importRow->addChild(
      ui::button(
          {
              .text = "Preview import",
              .glyph = "search",
              .fontSize = Style::fontSizeCaption * scale,
              .glyphSize = Style::fontSizeCaption * scale,
              .variant = ButtonVariant::Outline,
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick =
                  [this]() {
                    const backend::ImportPreview preview = backend::previewImport(
                        m_state.configPath, m_state.managedPath, m_state.outputsPath, trim(m_importPath)
                    );
                    m_importPreview = preview;
                    m_importPreviewHas = true;
                    m_transferError = preview.ok ? "" : preview.message;
                    requestRebuild();
                  },
          }
      )
  );
  importCard->addChild(std::move(importRow));

  if (!m_transferError.empty()) {
    importCard->addChild(
        makeLabel(m_transferError, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::Error))
    );
  }

  if (m_importPreviewHas && m_importPreview.ok) {
    importCard->addChild(
        makeLabel(
            m_importPreview.message.empty()
                ? std::format("Preview: {} profile(s)", m_importPreview.profiles)
                : m_importPreview.message,
            Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        )
    );
    for (const backend::ImportItem& item : m_importPreview.items) {
      auto row = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceXs * scale,
              .paddingV = 2.0F * scale,
              .fillWidth = true,
          }
      );
      row->addChild(
          makeLabel(item.label, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold)
      );
      row->addChild(
          makeBadge(
              item.changed ? (item.exists ? "Changed" : "New file") : "Unchanged",
              colorSpecFromRole(
                  item.changed ? ColorRole::SecondaryContainer : ColorRole::SurfaceContainerHighest, 0.45F
              ),
              colorSpecFromRole(item.changed ? ColorRole::OnSecondaryContainer : ColorRole::OnSurfaceVariant),
              scale
          )
      );
      row->addChild(
          makeLabel(
              std::format("{} bytes", item.bytes), Style::fontSizeMini * scale,
              colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
      row->addChild(
          makeLabel(
              std::string(item.path), Style::fontSizeMini * scale,
              colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
      importCard->addChild(std::move(row));
    }
    importCard->addChild(
        makeLabel(
            std::format("{} display profile(s) will replace the saved profiles.", m_importPreview.profiles),
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    auto confirmRow = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    confirmRow->addChild(
        ui::button(
            {
                .text = "Confirm import",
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
                      const backend::ApplyResult result = backend::applyImport(
                          m_state.configPath, m_state.managedPath, m_state.outputsPath, trim(m_importPath)
                      );
                      if (!result.ok) {
                        m_transferError = result.message.empty() ? "Could not import the bundle." : result.message;
                        m_noticeError = true;
                        requestRebuild();
                        return;
                      }
                      m_transferError.clear();
                      m_importPreviewHas = false;
                      m_importPreview = backend::ImportPreview{};
                      m_fileDrafts.clear();
                      m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
                      m_notice = result.message;
                      m_noticeError = false;
                      requestRebuild();
                    },
            }
        )
    );
    importCard->addChild(std::move(confirmRow));
  }

  page->addChild(std::move(importCard));
  return page;
}
