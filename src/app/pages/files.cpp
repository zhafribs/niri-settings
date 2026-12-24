#include "app/window_internal.h"

using namespace niri_ui;

namespace {

  std::string fileKindLabel(std::string_view kind) {
    if (kind == "config") return "Base config";
    if (kind == "managed") return "Managed overrides";
    if (kind == "binds") return "Keybinds";
    if (kind == "outputs") return "Outputs";
    return "Include";
  }

} // namespace

std::unique_ptr<Node> SettingsWindow::buildFilesPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  if (m_state.configFiles.empty()) {
    addNoticeCard(
        *page, "No config files found",
        "Create ~/.config/niri/config.kdl first, then reopen this page.", false, scale
    );
    return page;
  }

  if (m_selectedConfigFile.empty()
      || std::ranges::none_of(m_state.configFiles, [this](const backend::ConfigFileInfo& file) {
           return file.path == m_selectedConfigFile;
         })) {
    m_selectedConfigFile = m_state.configFiles.front().path;
  }

  for (const backend::ConfigFileInfo& file : m_state.configFiles) {
    const bool selected = file.path == m_selectedConfigFile;
    m_pagePillRow->addChild(
        ui::button(
            {
                .text = file.name,
                .glyph = "file-text",
                .fontSize = Style::fontSizeCaption * scale,
                .glyphSize = Style::fontSizeCaption * scale,
                .variant = selected ? ButtonVariant::Primary : ButtonVariant::Default,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [this, path = file.path]() {
                      m_selectedConfigFile = path;
                      m_fileError.clear();
                      requestRebuild();
                    },
            }
        )
    );
  }

  const backend::ConfigFileInfo* selected = nullptr;
  for (const backend::ConfigFileInfo& file : m_state.configFiles) {
    if (file.path == m_selectedConfigFile) {
      selected = &file;
      break;
    }
  }
  if (selected == nullptr) {
    return page;
  }

  auto draftIt = m_fileDrafts.find(selected->path);
  const bool hasDraft = draftIt != m_fileDrafts.end();
  const std::string current = hasDraft ? draftIt->second : selected->content;
  const bool dirty = current != selected->content;

  auto header = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceXs * scale,
          .fillWidth = true,
      },
      ui::glyph(
          {
              .glyph = "file-text",
              .glyphSize = Style::fontSizeTitle * scale,
              .color = colorSpecFromRole(ColorRole::Primary),
          }
      ),
      makeLabel(selected->name, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
      makeBadge(
          fileKindLabel(selected->kind), colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
          colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
      ),
      makeBadge(
          selected->included ? "Loaded" : "Not loaded",
          colorSpecFromRole(
              selected->included ? ColorRole::PrimaryContainer : ColorRole::ErrorContainer, 0.4F
          ),
          colorSpecFromRole(selected->included ? ColorRole::OnPrimaryContainer : ColorRole::Error), scale
      ),
      makeBadge(
          selected->writable ? "Editable" : "Read-only",
          colorSpecFromRole(selected->writable ? ColorRole::PrimaryContainer : ColorRole::SurfaceContainerHighest, 0.4F),
          colorSpecFromRole(selected->writable ? ColorRole::OnPrimaryContainer : ColorRole::OnSurfaceVariant), scale
      )
  );
  if (dirty) {
    header->addChild(
        makeBadge(
            "Modified draft", colorSpecFromRole(ColorRole::Secondary, 0.2F),
            colorSpecFromRole(ColorRole::Secondary), scale
        )
    );
  }
  page->addChild(std::move(header));
  page->addChild(
      makeLabel(
          selected->writable
              ? "Edit the KDL text directly. Save validates the file and the combined config with 'niri validate', backs up the previous version, then reloads Niri."
              : "This file is read-only (Nix-managed or not writable on disk). Edit its Nix source or the file it points to instead.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  page->addChild(
      makeLabel(
          selected->path, Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );

  page->addChild(
      ui::input(
          {
              .value = current,
              .placeholder = "KDL configuration...",
              .fontSize = Style::fontSizeBody * scale,
              .controlHeight = 420.0F * scale,
              .horizontalPadding = Style::spaceSm * scale,
              .enabled = selected->writable,
              .width = 620.0F * scale,
              .height = 420.0F * scale,
              .flexGrow = 1.0F,
              .onChange =
                  [this, path = selected->path](const std::string& value) {
                    m_fileDrafts[path] = value;
                    m_fileError.clear();
                  },
              .configure = [](Input& input) { input.setMultiline(true); },
          }
      )
  );

  if (!m_fileError.empty()) {
    page->addChild(
        makeLabel(m_fileError, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::Error))
    );
  }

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
              .text = "Save file",
              .glyph = "check",
              .fontSize = Style::fontSizeCaption * scale,
              .glyphSize = Style::fontSizeCaption * scale,
              .enabled = selected->writable && dirty && m_state.loaded,
              .variant = ButtonVariant::Primary,
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick =
                  [this, path = selected->path]() {
                    const auto found = m_fileDrafts.find(path);
                    if (found == m_fileDrafts.end()) {
                      return;
                    }
                    const backend::ApplyResult result = backend::saveFile(
                        m_state.configPath, m_state.managedPath, m_state.outputsPath,
                        path, found->second
                    );
                    if (!result.ok) {
                      m_fileError = result.message.empty() ? "Could not save the file." : result.message;
                      m_noticeError = true;
                      requestRebuild();
                      return;
                    }
                    m_fileDrafts.erase(path);
                    m_fileError.clear();
                    m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
                    m_notice = result.message;
                    m_noticeError = false;
                    requestRebuild();
                  },
          }
      )
  );
  actions->addChild(
      ui::button(
          {
              .text = "Discard draft",
              .fontSize = Style::fontSizeCaption * scale,
              .enabled = dirty,
              .variant = ButtonVariant::Ghost,
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .onClick =
                  [this, path = selected->path]() {
                    m_fileDrafts.erase(path);
                    m_fileError.clear();
                    requestRebuild();
                  },
          }
      )
  );
  actions->addChild(ui::spacer());
  actions->addChild(
      makeLabel(
          hasDraft ? "Draft text is kept while switching between files." : "",
          Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  page->addChild(std::move(actions));

  auto footer = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceXs * scale,
          .fillWidth = true,
      },
      ui::button(
          {
              .text = "Open Check page",
              .glyph = "check",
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
                    m_activePage = "Check";
                    m_contentScrollState.offset = 0.0F;
                    requestRebuild();
                  },
          }
      )
  );
  footer->addChild(
      makeLabel(
          "Raw edits are validated and backed up. Files managed by Nix (store symlinks) stay read-only.",
          Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  page->addChild(std::move(footer));
  return page;
}
