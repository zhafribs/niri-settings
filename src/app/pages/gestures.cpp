#include "app/window_internal.h"

#include "render/scene/input_area.h"

#include <linux/input-event-codes.h>

#include <array>

using namespace niri_ui;

std::unique_ptr<Node> SettingsWindow::buildGesturesPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  const bool searching = !m_searchQuery.empty();
  const auto overridden = [this](const schema::Option& option) {
    return isOptionManaged(option) || m_pending.contains(option.path);
  };
  const auto passesFilters = [&](const schema::Option& option) {
    if (option.page != m_activePage) {
      return false;
    }
    if (m_showOverriddenOnly && !overridden(option)) {
      return false;
    }
    return optionMatchesSearch(option);
  };

  const schema::Option* offOption = findOption("gestures.hot-corners.off");
  const schema::Option* cornerOptions[4] = {
      findOption("gestures.hot-corners.top-left"),
      findOption("gestures.hot-corners.top-right"),
      findOption("gestures.hot-corners.bottom-left"),
      findOption("gestures.hot-corners.bottom-right"),
  };
  bool showHotCorners = !m_showOverriddenOnly || (offOption != nullptr && overridden(*offOption));
  if (m_showOverriddenOnly) {
    for (const schema::Option* option : cornerOptions) {
      if (option != nullptr && overridden(*option)) {
        showHotCorners = true;
      }
    }
  }
  if (searching) {
    showHotCorners = containsInsensitive("hot corners", m_searchQuery)
        || containsInsensitive("overview corner", m_searchQuery)
        || containsInsensitive("top left top right bottom left bottom right", m_searchQuery);
    for (const schema::Option* option : cornerOptions) {
      if (option != nullptr && optionMatchesSearch(*option)) {
        showHotCorners = true;
      }
    }
    if (offOption != nullptr && optionMatchesSearch(*offOption)) {
      showHotCorners = true;
    }
  }

  const auto effectiveBool = [this](const schema::Option* option, bool fallback) {
    if (option == nullptr) {
      return fallback;
    }
    const auto [value, hasValue] = resolveOptionValue(*option);
    (void)hasValue;
    return value.is_boolean() ? value.get<bool>() : fallback;
  };
  const bool offValue = effectiveBool(offOption, false);
  bool anyHotCornerPending = m_pending.contains("gestures.hot-corners.off");
  for (const schema::Option* option : cornerOptions) {
    if (option != nullptr && m_pending.contains(option->path)) {
      anyHotCornerPending = true;
    }
  }

  if (showHotCorners) {
    auto header = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        },
        ui::glyph(
            {
                .glyph = "mouse-2",
                .glyphSize = Style::fontSizeTitle * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        makeLabel(
            "Hot corners", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        ),
        makeBadge(
            offValue ? "All off" : "Enabled", colorSpecFromRole(offValue ? ColorRole::SurfaceContainerHighest : ColorRole::Primary, offValue ? 0.55F : 0.16F),
            colorSpecFromRole(offValue ? ColorRole::OnSurfaceVariant : ColorRole::Primary), scale
        )
    );
    if (anyHotCornerPending) {
      header->addChild(
          makeBadge(
              "Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F), colorSpecFromRole(ColorRole::Secondary), scale
          )
      );
    }
    Node* cardNode = nullptr;
    Flex* card = addSectionWithHeader(*page, std::move(header), scale, &cardNode);
    if (!searching) {
      addJumpPill(m_pagePillRow, "Hot corners", cardNode, scale);
    }
    card->addChild(
        makeLabel(
            "Click a corner in the preview to toggle the overview trigger. Niri enables the top-left corner by "
            "default when no corner is configured.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );

    const float previewWidth = std::min(620.0F * scale, m_lastWidth > 0.0F ? m_lastWidth - 340.0F * scale : 520.0F * scale);
    const float previewHeight = 230.0F * scale;
    const float inset = 26.0F * scale;
    const float hotspotWidth = std::min(205.0F * scale, std::max(132.0F * scale, (previewWidth - inset * 2.0F) * 0.38F));
    const float hotspotHeight = 76.0F * scale;
    const float contentLeft = inset;
    const float contentTop = inset;
    const float contentRight = previewWidth - inset;
    const float contentBottom = previewHeight - inset;

    auto preview = ui::box(
        {
            .fill = colorSpecFromRole(ColorRole::SurfaceContainer, 0.28F),
            .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.35F),
            .borderWidth = 1.0F * scale,
            .styleRadius = Style::radiusLg,
            .styleRadiusScale = scale,
            .width = previewWidth,
            .height = previewHeight,
        }
    );
    preview->setClipChildren(true);
    for (float gx = 64.0F * scale; gx < previewWidth; gx += 64.0F * scale) {
      auto line = ui::box(
          {
              .fill = colorSpecFromRole(ColorRole::OutlineVariant, 0.07F),
              .width = 1.0F * scale,
              .height = previewHeight,
          }
      );
      line->setPosition(gx, 0.0F);
      preview->addChild(std::move(line));
    }
    for (float gy = 64.0F * scale; gy < previewHeight; gy += 64.0F * scale) {
      auto line = ui::box(
          {
              .fill = colorSpecFromRole(ColorRole::OutlineVariant, 0.07F),
              .width = previewWidth,
              .height = 1.0F * scale,
          }
      );
      line->setPosition(0.0F, gy);
      preview->addChild(std::move(line));
    }
    preview->addChild(
        ui::row(
            {
                .align = FlexAlign::Center,
                .justify = FlexJustify::Center,
                .width = previewWidth,
                .height = previewHeight,
            },
            ui::glyph(
                {
                    .glyph = "device-desktop",
                    .glyphSize = Style::fontSizeHeader * scale,
                    .color = colorSpecFromRole(ColorRole::OutlineVariant),
                }
            )
        )
    );

    static constexpr std::array<const char*, 4> kCornerTitles{{"Top left", "Top right", "Bottom left", "Bottom right"}};
    static constexpr std::array<const char*, 4> kCornerGlyphs{{
        "arrow-up-left", "arrow-up-right", "arrow-down-left", "arrow-down-right"
    }};
    for (std::size_t index = 0; index < 4; ++index) {
      const schema::Option* option = cornerOptions[index];
      if (option == nullptr) {
        continue;
      }
      const bool right = index == 1 || index == 3;
      const bool bottom = index >= 2;
      const bool cornerOn = !offValue && effectiveBool(option, index == 0);
      const bool cornerPending = m_pending.contains(option->path);

      auto hotspot = ui::inputArea({});
      hotspot->setPosition(
          right ? contentRight - hotspotWidth : contentLeft,
          bottom ? contentBottom - hotspotHeight : contentTop
      );
      hotspot->setSize(hotspotWidth, hotspotHeight);
      hotspot->setZIndex(10);
      hotspot->setAcceptedButtons(InputArea::buttonMask(BTN_LEFT));
      hotspot->setOnPress(
          [this, option, offOption, index, cornerOn, offValue](const InputArea::PointerData& data) {
            if (data.button != BTN_LEFT || data.pressed) {
              return;
            }
            if (!cornerOn && offValue && offOption != nullptr) {
              m_pending[offOption->path] = false;
            }
            m_pending[option->path] = !cornerOn;
            m_notice.clear();
            m_noticeError = false;
            requestRebuild();
            (void)index;
          }
      );
      hotspot->addChild(
          ui::box(
              {
                  .fill = colorSpecFromRole(
                      cornerOn ? ColorRole::PrimaryContainer : ColorRole::SurfaceContainerHighest,
                      cornerOn ? 0.42F : 0.32F
                  ),
                  .border = colorSpecFromRole(
                      cornerPending ? ColorRole::Primary
                                    : (cornerOn ? ColorRole::Primary : ColorRole::OutlineVariant),
                      cornerPending ? 0.95F : (cornerOn ? 0.65F : 0.35F)
                  ),
                  .borderWidth = (cornerPending ? 2.0F : 1.0F) * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .width = hotspotWidth,
                  .height = hotspotHeight,
              }
          )
      );
      auto content = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = 2.0F * scale,
              .padding = Style::spaceSm * scale,
              .width = hotspotWidth,
              .height = hotspotHeight,
          }
      );
      auto contentHeader = ui::row(
          {
              .align = FlexAlign::Center,
              .gap = Style::spaceXs * scale,
              .fillWidth = true,
          },
          ui::glyph(
              {
                  .glyph = kCornerGlyphs[index],
                  .glyphSize = Style::fontSizeBody * scale,
                  .color = colorSpecFromRole(cornerOn ? ColorRole::Primary : ColorRole::OnSurfaceVariant),
              }
          ),
          makeLabel(
              kCornerTitles[index], Style::fontSizeCaption * scale,
              colorSpecFromRole(cornerOn ? ColorRole::OnPrimaryContainer : ColorRole::OnSurface), FontWeight::Bold
          )
      );
      content->addChild(std::move(contentHeader));
      content->addChild(
          makeLabel(
              cornerOn ? "Overview trigger · On" : "Off · click to enable", Style::fontSizeMini * scale,
              colorSpecFromRole(cornerOn ? ColorRole::OnPrimaryContainer : ColorRole::OnSurfaceVariant)
          )
      );
      hotspot->addChild(std::move(content));
      preview->addChild(std::move(hotspot));
    }
    card->addChild(std::move(preview));

    if (offOption != nullptr) {
      addOptionRowForPage(*card, *offOption, scale);
    }
  }

  // Remaining Gestures sections rendered as collapsible schema cards.
  std::vector<const schema::Option*> options;
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.path.starts_with("gestures.hot-corners.") || !passesFilters(option)) {
      continue;
    }
    if (!m_showAdvanced && option.niriKind == "gradient" && !overridden(option)) {
      continue;
    }
    options.push_back(&option);
  }
  std::vector<std::string> sections;
  for (const schema::Option* option : options) {
    if (std::ranges::find(sections, option->section) == sections.end()) {
      sections.push_back(option->section);
    }
  }
  ensureExpandedDefault(m_activePage, sections.empty() ? std::string_view{} : std::string_view(sections.front()));
  auto& expanded = m_expandedSections[m_activePage];
  for (const std::string& section : sections) {
    std::size_t count = 0;
    for (const schema::Option* option : options) {
      if (option->section == section) {
        ++count;
      }
    }
    auto header = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceXs * scale,
            .fillWidth = true,
        },
        makeLabel(section, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeBadge(
            std::format("{}", count), colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
            colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
        )
    );
    Flex* body = searching
        ? addSectionWithHeader(*page, std::move(header), scale)
        : addCollapsibleSectionWithHeader(
              *page, m_pagePillRow, std::move(header), section, section, expanded, scale
          );
    for (const schema::Option* option : options) {
      if (option->section == section) {
        addOptionRowForPage(*body, *option, scale);
      }
    }
  }

  if (options.empty() && !showHotCorners) {
    addNoticeCard(
        *page, "No gestures match",
        m_showOverriddenOnly ? "No overridden gesture settings are on this page."
                             : std::format("No gesture settings match \"{}\".", m_searchQuery),
        false, scale
    );
  }
  return page;
}
