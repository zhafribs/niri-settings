#include "app/window_internal.h"
#include "app/schema_form.h"

#include "render/scene/input_area.h"

#include <linux/input-event-codes.h>

#include <cstdio>
#include <limits>
#include <map>
#include <set>

using namespace niri_ui;

namespace {

  struct ModeInfo {
    int width = 0;
    int height = 0;
    double refresh = 0.0;
    bool valid() const noexcept { return width > 0 && height > 0; }
  };

  ModeInfo parseModeInfo(std::string_view mode) {
    ModeInfo info;
    const std::string text(mode);
    if (std::sscanf(text.c_str(), "%dx%d@%lf", &info.width, &info.height, &info.refresh) != 3) {
      return {};
    }
    return info;
  }

  std::string modeLabel(std::string_view mode) {
    const ModeInfo info = parseModeInfo(mode);
    if (!info.valid()) {
      return std::string(mode);
    }
    std::string text = std::format("{} × {}", info.width, info.height);
    if (info.refresh > 0.0) {
      text += " · " + formatNumber(info.refresh) + " Hz";
    }
    return text;
  }

  bool rotatedTransform(std::string_view transform) {
    return transform == "90" || transform == "270" || transform == "flipped-90" || transform == "flipped-270";
  }

  struct OutputFields {
    std::string name;
    std::string description;
    std::map<std::string, const schema::Option*> options;
  };

  struct CanvasItem {
    std::string name;
    std::string description;
    std::string mode;
    int x = 0;
    int y = 0;
    float width = 1920.0F;
    float height = 1080.0F;
    bool enabled = true;
  };

  struct DragState {
    bool active = false;
    bool moved = false;
    float pressSceneX = 0.0F;
    float pressSceneY = 0.0F;
    int startX = 0;
    int startY = 0;
    int previewX = 0;
    int previewY = 0;
  };

} // namespace

std::unique_ptr<Node> SettingsWindow::buildDisplaysPage(float scale) {
  auto page = ui::column(
      {
          .align = FlexAlign::Stretch,
          .gap = Style::spaceMd * scale,
          .paddingV = Style::spaceSm * scale,
          .paddingH = Style::spaceLg * scale,
      }
  );

  std::vector<OutputFields> outputs;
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
    const std::string field = rest.substr(dot + 1);
    auto found = std::ranges::find_if(outputs, [&name](const OutputFields& entry) {
      return entry.name == name;
    });
    if (found == outputs.end()) {
      outputs.push_back(OutputFields{.name = name, .description = option.section});
      found = outputs.end() - 1;
    }
    if (found->description.empty()) {
      found->description = option.section;
    }
    found->options[field] = &option;
  }

  const auto fieldJson = [this](const OutputFields& output, std::string_view field) -> nlohmann::json {
    const auto found = output.options.find(std::string(field));
    if (found == output.options.end() || found->second == nullptr) {
      return nullptr;
    }
    return resolveOptionValue(*found->second).first;
  };
  const auto fieldString = [&fieldJson](const OutputFields& output, std::string_view field, std::string fallback = {}) {
    const nlohmann::json value = fieldJson(output, field);
    return value.is_string() ? value.get<std::string>() : fallback;
  };
  const auto fieldDouble = [&fieldJson](const OutputFields& output, std::string_view field, double fallback = 1.0) {
    const nlohmann::json value = fieldJson(output, field);
    if (value.is_number()) {
      return value.get<double>();
    }
    if (value.is_string()) {
      try {
        return std::stod(value.get<std::string>());
      } catch (const std::exception&) {
      }
    }
    return fallback;
  };
  const auto fieldInt = [&fieldJson](const OutputFields& output, std::string_view field, int fallback = 0) {
    const nlohmann::json value = fieldJson(output, field);
    if (value.is_number_integer()) {
      return value.get<int>();
    }
    if (value.is_number()) {
      return static_cast<int>(std::llround(value.get<double>()));
    }
    if (value.is_string()) {
      try {
        return std::stoi(value.get<std::string>());
      } catch (const std::exception&) {
      }
    }
    return fallback;
  };
  const auto fieldBool = [&fieldJson](const OutputFields& output, std::string_view field, bool fallback = false) {
    const nlohmann::json value = fieldJson(output, field);
    return value.is_boolean() ? value.get<bool>() : fallback;
  };
  const auto outputHasPending = [this](const std::string& name) {
    const std::string prefix = "display." + name + ".";
    for (const auto& [key, value] : m_pending) {
      (void)value;
      if (key.starts_with(prefix)) {
        return true;
      }
    }
    return false;
  };
  const auto stageField = [this](const std::string& name, std::string_view field, const nlohmann::json& value) {
    stageOptionValue("display." + name + "." + std::string(field), value);
  };

  // Arrangement canvas.
  std::vector<CanvasItem> items;
  items.reserve(outputs.size());
  for (const OutputFields& output : outputs) {
    const std::string mode = fieldString(output, "mode");
    ModeInfo info = parseModeInfo(mode);
    if (!info.valid()) {
      info.width = 1920;
      info.height = 1080;
    }
    const double outputScale = std::max(0.01, fieldDouble(output, "scale", 1.0));
    const std::string transform = fieldString(output, "transform", "normal");
    float logicalWidth = static_cast<float>(info.width) / static_cast<float>(outputScale);
    float logicalHeight = static_cast<float>(info.height) / static_cast<float>(outputScale);
    if (rotatedTransform(transform)) {
      std::swap(logicalWidth, logicalHeight);
    }
    items.push_back(CanvasItem{
        .name = output.name,
        .description = output.description,
        .mode = mode,
        .x = fieldInt(output, "x", 0),
        .y = fieldInt(output, "y", 0),
        .width = std::max(1.0F, logicalWidth),
        .height = std::max(1.0F, logicalHeight),
        .enabled = fieldBool(output, "enabled", true),
    });
  }

  auto& expanded = m_expandedSections[m_activePage];
  ensureExpandedDefault(m_activePage, "arrangement");

  auto arrangementHeader = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      },
      makeLabel("Arrangement", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
      makeBadge(
          std::format("{} of {} enabled", static_cast<std::size_t>(std::ranges::count_if(
                                              items, [](const CanvasItem& item) { return item.enabled; }
                                          )),
                      items.size()),
          colorSpecFromRole(ColorRole::PrimaryContainer, 0.55F),
          colorSpecFromRole(ColorRole::OnPrimaryContainer), scale
      ),
      makeLabel(
          "Drag a display to move it. Edges snap when they align.", Style::fontSizeCaption * scale,
          colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );
  Node* arrangementCard = nullptr;
  Flex* arrangement = addCollapsibleSectionWithHeader(
      *page, m_pagePillRow, std::move(arrangementHeader), "Arrangement", "arrangement", expanded, scale,
      &arrangementCard
  );

  const float canvasWidth = std::max(480.0F * scale, m_lastWidth > 0.0F ? m_lastWidth - 300.0F * scale : 760.0F * scale);
  float minX = std::numeric_limits<float>::max();
  float minY = std::numeric_limits<float>::max();
  float maxX = std::numeric_limits<float>::lowest();
  float maxY = std::numeric_limits<float>::lowest();
  for (const CanvasItem& item : items) {
    minX = std::min(minX, static_cast<float>(item.x));
    minY = std::min(minY, static_cast<float>(item.y));
    maxX = std::max(maxX, static_cast<float>(item.x) + item.width);
    maxY = std::max(maxY, static_cast<float>(item.y) + item.height);
  }
  const float modelWidth = items.empty() ? 1920.0F : std::max(1.0F, maxX - minX);
  const float modelHeight = items.empty() ? 1080.0F : std::max(1.0F, maxY - minY);
  const float baseWidth = canvasWidth / scale;
  const float canvasHeight = std::clamp(baseWidth * modelHeight / modelWidth, 220.0F, 620.0F) * scale;

  auto canvas = ui::box(
      {
          .fill = colorSpecFromRole(ColorRole::SurfaceContainer, 0.26F),
          .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.35F),
          .borderWidth = 1.0F * scale,
          .styleRadius = Style::radiusLg,
          .styleRadiusScale = scale,
          .width = canvasWidth,
          .height = canvasHeight,
      }
  );
  canvas->setClipChildren(true);
  for (float gx = 64.0F * scale; gx < canvasWidth; gx += 64.0F * scale) {
    auto line = ui::box(
        {
            .fill = colorSpecFromRole(ColorRole::OutlineVariant, 0.10F),
            .width = 1.0F * scale,
            .height = canvasHeight,
        }
    );
    line->setPosition(gx, 0.0F);
    canvas->addChild(std::move(line));
  }
  for (float gy = 64.0F * scale; gy < canvasHeight; gy += 64.0F * scale) {
    auto line = ui::box(
        {
            .fill = colorSpecFromRole(ColorRole::OutlineVariant, 0.10F),
            .width = canvasWidth,
            .height = 1.0F * scale,
        }
    );
    line->setPosition(0.0F, gy);
    canvas->addChild(std::move(line));
  }

  if (items.empty()) {
    auto empty = ui::column(
        {
            .align = FlexAlign::Center,
            .justify = FlexJustify::Center,
            .width = canvasWidth,
            .height = canvasHeight,
        },
        makeLabel(
            "No displays detected. Start inside a Niri session, or press Refresh after connecting a display.",
            Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    canvas->addChild(std::move(empty));
  } else {
    const float padding = 22.0F * scale;
    const float availableWidth = std::max(1.0F, canvasWidth - 2.0F * padding);
    const float availableHeight = std::max(1.0F, canvasHeight - 2.0F * padding);
    const float canvasScale = std::clamp(
        std::min(availableWidth / modelWidth, availableHeight / modelHeight), 0.02F * scale, 0.65F * scale
    );
    const float contentWidth = modelWidth * canvasScale;
    const float contentHeight = modelHeight * canvasScale;
    const float originX = (canvasWidth - contentWidth) / 2.0F;
    const float originY = (canvasHeight - contentHeight) / 2.0F;
    constexpr float snapDistance = 16.0F;

    const auto snapPosition = [items, canvasScale](
                                  std::string_view name, int x, int y, float width, float height
                              ) {
      const float threshold = snapDistance / std::max(0.01F, canvasScale);
      for (const CanvasItem& other : items) {
        if (other.name == name || !other.enabled) {
          continue;
        }
        const float otherX = static_cast<float>(other.x);
        const float otherY = static_cast<float>(other.y);
        const float otherRight = otherX + other.width;
        const float otherBottom = otherY + other.height;
        const float right = static_cast<float>(x) + width;
        const float bottom = static_cast<float>(y) + height;
        const bool verticalOverlap = bottom > otherY && static_cast<float>(y) < otherBottom;
        const bool horizontalOverlap = right > otherX && static_cast<float>(x) < otherRight;
        if (verticalOverlap && std::abs(right - otherX) <= threshold) {
          x = static_cast<int>(std::lround(otherX - width));
        } else if (verticalOverlap && std::abs(static_cast<float>(x) - otherRight) <= threshold) {
          x = static_cast<int>(std::lround(otherRight));
        }
        if (horizontalOverlap && std::abs(bottom - otherY) <= threshold) {
          y = static_cast<int>(std::lround(otherY - height));
        } else if (horizontalOverlap && std::abs(static_cast<float>(y) - otherBottom) <= threshold) {
          y = static_cast<int>(std::lround(otherBottom));
        }
      }
      return std::pair{x, y};
    };

    for (const CanvasItem& item : items) {
      const float width = std::max(72.0F * scale, item.width * canvasScale);
      const float height = std::max(48.0F * scale, item.height * canvasScale);
      const float x = originX + (static_cast<float>(item.x) - minX) * canvasScale;
      const float y = originY + (static_cast<float>(item.y) - minY) * canvasScale;
      const bool selected = m_selectedOutput == item.name;

      auto area = ui::inputArea({});
      area->setPosition(x, y);
      area->setSize(width, height);
      area->setZIndex(10);
      area->setAcceptedButtons(InputArea::buttonMask(BTN_LEFT));
      auto* areaPtr = area.get();

      area->addChild(
          ui::box(
              {
                  .fill = selected
                      ? colorSpecFromRole(ColorRole::PrimaryContainer, 0.42F)
                      : colorSpecFromRole(
                            item.enabled ? ColorRole::SurfaceContainerHighest : ColorRole::Surface, 0.92F
                        ),
                  .border = colorSpecFromRole(
                      selected ? ColorRole::Primary : ColorRole::OutlineVariant, selected ? 0.95F : 0.55F
                  ),
                  .borderWidth = (selected ? 2.0F : 1.0F) * scale,
                  .styleRadius = Style::radiusLg,
                  .styleRadiusScale = scale,
                  .width = width,
                  .height = height,
              }
          )
      );

      auto labels = ui::column(
          {
              .align = FlexAlign::Center,
              .justify = FlexJustify::Center,
              .gap = 3.0F * scale,
              .width = width,
              .height = height,
          }
      );
      auto nameLabel = makeLabel(
          item.name, Style::fontSizeBody * scale,
          colorSpecFromRole(selected ? ColorRole::OnPrimaryContainer : ColorRole::OnSurface), FontWeight::Bold
      );
      nameLabel->setMaxLines(1);
      nameLabel->setEllipsize(TextEllipsize::End);
      labels->addChild(std::move(nameLabel));
      if (!item.mode.empty()) {
        auto detailLabel = makeLabel(
            modeLabel(item.mode), Style::fontSizeMini * scale,
            colorSpecFromRole(selected ? ColorRole::OnPrimaryContainer : ColorRole::OnSurfaceVariant)
        );
        detailLabel->setMaxLines(1);
        detailLabel->setEllipsize(TextEllipsize::End);
        labels->addChild(std::move(detailLabel));
      }
      if (!item.enabled) {
        labels->addChild(
            makeLabel(
                "Disabled", Style::fontSizeMini * scale,
                colorSpecFromRole(selected ? ColorRole::OnPrimaryContainer : ColorRole::Error)
            )
        );
      }
      area->addChild(std::move(labels));

      auto state = std::make_shared<DragState>();
      area->setOnPress(
          [this, item, state, areaPtr](const InputArea::PointerData& data) {
            if (data.button != BTN_LEFT) {
              return;
            }
            if (data.pressed) {
              state->active = true;
              state->moved = false;
              state->pressSceneX = data.sceneX;
              state->pressSceneY = data.sceneY;
              state->startX = item.x;
              state->startY = item.y;
              state->previewX = item.x;
              state->previewY = item.y;
              return;
            }
            if (!state->active) {
              return;
            }
            state->active = false;
            m_selectedOutput = item.name;
            if (state->moved) {
              m_pending["display." + item.name + ".x"] = state->previewX;
              m_pending["display." + item.name + ".y"] = state->previewY;
              m_notice.clear();
              m_noticeError = false;
            }
            requestRebuild();
            (void)areaPtr;
          }
      );
      area->setOnMotion(
          [state, areaPtr, item, canvasScale, originX, originY, minX, minY, snapPosition](
              const InputArea::PointerData& data
          ) {
            if (!state->active || !areaPtr->pressed()) {
              return;
            }
            float absoluteX = 0.0F;
            float absoluteY = 0.0F;
            Node::absolutePosition(areaPtr, absoluteX, absoluteY);
            const float sceneX = absoluteX + data.localX;
            const float sceneY = absoluteY + data.localY;
            const float deltaX = sceneX - state->pressSceneX;
            const float deltaY = sceneY - state->pressSceneY;
            if (std::max(std::abs(deltaX), std::abs(deltaY)) >= 3.0F) {
              state->moved = true;
            }
            if (!state->moved) {
              return;
            }
            int nextX = static_cast<int>(
                std::lround(static_cast<float>(state->startX) + deltaX / std::max(0.01F, canvasScale))
            );
            int nextY = static_cast<int>(
                std::lround(static_cast<float>(state->startY) + deltaY / std::max(0.01F, canvasScale))
            );
            nextX = std::clamp(nextX, -20000, 20000);
            nextY = std::clamp(nextY, -20000, 20000);
            const auto [snappedX, snappedY] = snapPosition(item.name, nextX, nextY, item.width, item.height);
            state->previewX = std::clamp(snappedX, -20000, 20000);
            state->previewY = std::clamp(snappedY, -20000, 20000);
            areaPtr->setPosition(
                originX + (static_cast<float>(state->previewX) - minX) * canvasScale,
                originY + (static_cast<float>(state->previewY) - minY) * canvasScale
            );
          }
      );
      area->setOnCancel([state]() { state->active = false; });
      canvas->addChild(std::move(area));
    }
  }
  arrangement->addChild(std::move(canvas));

  {
    auto profilesHeader = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        },
        ui::glyph(
            {
                .glyph = "device-desktop",
                .glyphSize = Style::fontSizeTitle * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        makeLabel("Display profiles", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeBadge(
            std::format("{}", m_state.displayProfiles.size()),
            colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
            colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
        ),
        makeLabel(
            "Save a setup for this set of monitors and apply it again later.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    Flex* profiles = addCollapsibleSectionWithHeader(
        *page, m_pagePillRow, std::move(profilesHeader), "Profiles", "profiles", expanded, scale
    );
    auto saveRow = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    saveRow->addChild(
        ui::input(
            {
                .value = m_profileName,
                .placeholder = "Profile name (e.g. Desk)",
                .fontSize = Style::fontSizeCaption * scale,
                .controlHeight = Style::controlHeightSm * scale,
                .horizontalPadding = Style::spaceSm * scale,
                .clearButtonEnabled = true,
                .width = 260.0F * scale,
                .height = Style::controlHeightSm * scale,
                .onChange = [this](const std::string& value) { m_profileName = value; },
            }
        )
    );
    saveRow->addChild(
        ui::row(
            {
                .align = FlexAlign::Center,
                .gap = Style::spaceXs * scale,
            },
            makeLabel("Auto-switch", Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)),
            ui::toggle(
                {
                    .checked = m_profileAuto,
                    .scale = scale,
                    .onChange = [this](bool value) { m_profileAuto = value; },
                }
            )
        )
    );
    saveRow->addChild(
        ui::button(
            {
                .text = "Save current display setup",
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
                      if (hasPendingChanges() || !m_trialId.empty()) {
                        m_notice = "Apply or discard pending display edits before saving a profile.";
                        m_noticeError = true;
                        requestRebuild();
                        return;
                      }
                      const std::string name = trim(m_profileName);
                      if (name.empty()) {
                        m_notice = "Enter a profile name first.";
                        m_noticeError = true;
                        requestRebuild();
                        return;
                      }
                      const backend::ApplyResult result = backend::saveDisplayProfile(
                          m_state.configPath, m_state.outputsPath, name, m_profileAuto
                      );
                      if (!result.ok) {
                        m_notice = result.message.empty() ? "Could not save the display profile." : result.message;
                        m_noticeError = true;
                        requestRebuild();
                        return;
                      }
                      m_profileName.clear();
                      m_profilePendingDelete.clear();
                      m_state = backend::query(m_state.configPath, m_state.managedPath, m_state.outputsPath);
                      m_notice = result.message;
                      m_noticeError = false;
                      requestRebuild();
                    },
            }
        )
    );
    profiles->addChild(std::move(saveRow));

    if (m_state.displayProfiles.empty()) {
      profiles->addChild(
          makeLabel(
              "No display profiles saved yet. Connect the displays for a setup, then save it here.",
              Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
    } else {
      for (const backend::DisplayProfile& profile : m_state.displayProfiles) {
        auto row = ui::row(
            {
                .align = FlexAlign::Center,
                .wrap = true,
                .gap = Style::spaceSm * scale,
                .padding = Style::spaceSm * scale,
                .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.22F),
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.26F),
                .borderWidth = Style::borderWidth,
                .fillWidth = true,
            }
        );
        auto copy = ui::column(
            {
                .align = FlexAlign::Stretch,
                .gap = 2.0F * scale,
                .flexGrow = 1.0F,
            },
            makeLabel(
                profile.name, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
            ),
            makeLabel(
                profile.summary, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
            )
        );
        auto badges = ui::row(
            {
                .align = FlexAlign::Center,
                .wrap = true,
                .gap = Style::spaceXs * scale,
            },
            makeBadge(
                profile.matches ? "Connected displays match" : "Different displays",
                colorSpecFromRole(
                    profile.matches ? ColorRole::PrimaryContainer : ColorRole::SurfaceContainerHighest, 0.4F
                ),
                colorSpecFromRole(
                    profile.matches ? ColorRole::OnPrimaryContainer : ColorRole::OnSurfaceVariant
                ), scale
            )
        );
        if (profile.autoUpdate) {
          badges->addChild(
              makeBadge(
                  "Auto", colorSpecFromRole(ColorRole::Secondary, 0.16F),
                  colorSpecFromRole(ColorRole::Secondary), scale
              )
          );
        }
        copy->addChild(std::move(badges));
        row->addChild(std::move(copy));
        auto actions = ui::row(
            {
                .align = FlexAlign::Center,
                .gap = Style::spaceXs * scale,
            }
        );
        actions->addChild(
            ui::button(
                {
                    .text = "Apply",
                    .fontSize = Style::fontSizeCaption * scale,
                    .enabled = profile.matches && m_state.loaded,
                    .variant = ButtonVariant::Primary,
                    .tooltip = profile.matches
                        ? "Apply this display profile"
                        : "Connect the displays this profile was saved for",
                    .minHeight = Style::controlHeightSm * scale,
                    .paddingV = Style::spaceXs * scale,
                    .paddingH = Style::spaceSm * scale,
                    .styleRadius = Style::radiusMd,
                    .styleRadiusScale = scale,
                    .onClick =
                        [this, name = profile.name]() {
                          if (hasPendingChanges() || !m_trialId.empty()) {
                            m_notice = "Apply or discard pending display edits before applying a profile.";
                            m_noticeError = true;
                            requestRebuild();
                            return;
                          }
                          const backend::ApplyResult result = backend::applyDisplayProfile(
                              m_state.configPath, m_state.managedPath, m_state.outputsPath, name
                          );
                          if (!result.ok) {
                            m_notice = result.message.empty()
                                ? "Could not apply the display profile."
                                : result.message;
                            m_noticeError = true;
                            requestRebuild();
                            return;
                          }
                          m_state = backend::query(
                              m_state.configPath, m_state.managedPath, m_state.outputsPath
                          );
                          m_notice = result.message;
                          m_noticeError = false;
                          requestRebuild();
                        },
                }
            )
        );
        if (m_profilePendingDelete == profile.name) {
          actions->addChild(
              ui::button(
                  {
                      .text = "Confirm delete",
                      .fontSize = Style::fontSizeCaption * scale,
                      .variant = ButtonVariant::Secondary,
                      .minHeight = Style::controlHeightSm * scale,
                      .paddingV = Style::spaceXs * scale,
                      .paddingH = Style::spaceSm * scale,
                      .styleRadius = Style::radiusMd,
                      .styleRadiusScale = scale,
                      .onClick =
                          [this, name = profile.name]() {
                            const backend::ApplyResult result = backend::deleteDisplayProfile(name);
                            m_profilePendingDelete.clear();
                            if (!result.ok) {
                              m_notice = result.message.empty()
                                  ? "Could not delete the display profile."
                                  : result.message;
                              m_noticeError = true;
                              requestRebuild();
                              return;
                            }
                            m_state = backend::query(
                                m_state.configPath, m_state.managedPath, m_state.outputsPath
                            );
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
                            m_profilePendingDelete.clear();
                            requestRebuild();
                          },
                  }
              )
          );
        } else {
          actions->addChild(
              ui::button(
                  {
                      .glyph = "trash",
                      .glyphSize = Style::fontSizeBody * scale,
                      .variant = ButtonVariant::Ghost,
                      .tooltip = "Delete display profile",
                      .minWidth = Style::controlHeightSm * scale,
                      .minHeight = Style::controlHeightSm * scale,
                      .padding = Style::spaceXs * scale,
                      .styleRadius = Style::radiusMd,
                      .styleRadiusScale = scale,
                      .onClick =
                          [this, name = profile.name]() {
                            m_profilePendingDelete = name;
                            requestRebuild();
                          },
                  }
              )
          );
        }
        row->addChild(std::move(actions));
        profiles->addChild(std::move(row));
      }
    }
    profiles->addChild(
        makeLabel(
            "Profiles remember resolution, scale, rotation, position, VRR, colors, hot corners and startup "
            "focus for the connected display set. Apply unlocks when the same monitors are connected; "
            "Auto-switch applies the profile when that set is plugged in or unplugged.",
            Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
  }

  if (outputs.empty()) {
    addNoticeCard(
        *page, "No outputs reported",
        "The Displays page reads outputs from 'niri msg --json outputs'. Start Niri Settings inside Niri, then press Refresh.",
        false, scale
    );
    return page;
  }

  const auto outputMatches = [&](const OutputFields& output) {
    if (m_searchQuery.empty()) {
      return true;
    }
    if (containsInsensitive(output.name, m_searchQuery)
        || containsInsensitive(output.description, m_searchQuery)) {
      return true;
    }
    for (const auto& [field, option] : output.options) {
      (void)field;
      if (option != nullptr && optionMatchesSearch(*option)) {
        return true;
      }
    }
    return false;
  };

  std::size_t visibleOutputs = 0;
  for (const OutputFields& output : outputs) {
    if (!outputMatches(output)) {
      continue;
    }
    ++visibleOutputs;
    const bool pending = outputHasPending(output.name);
    const bool enabled = fieldBool(output, "enabled", true);
    const std::string mode = fieldString(output, "mode");
    const float scaleValue = static_cast<float>(fieldDouble(output, "scale", 1.0));

    auto heading = ui::column(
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
        },
        ui::glyph(
            {
                .glyph = "device-desktop",
                .glyphSize = Style::fontSizeTitle * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        makeLabel(output.name, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        makeBadge(
            enabled ? "Enabled" : "Disabled",
            enabled ? colorSpecFromRole(ColorRole::Primary, 0.16F)
                    : colorSpecFromRole(ColorRole::ErrorContainer, 0.35F),
            enabled ? colorSpecFromRole(ColorRole::Primary) : colorSpecFromRole(ColorRole::Error), scale
        )
    );
    if (!mode.empty()) {
      titleRow->addChild(
          makeBadge(
              mode, colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.7F),
              colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
          )
      );
    }
    if (pending) {
      titleRow->addChild(
          makeBadge(
              "Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F),
              colorSpecFromRole(ColorRole::Secondary), scale
          )
      );
    }
    heading->addChild(std::move(titleRow));
    if (!output.description.empty()) {
      heading->addChild(
          makeLabel(output.description, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
    }

    auto actions = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
        }
    );
    actions->addChild(
        makeLabel("Enabled", Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
    );
    actions->addChild(
        ui::toggle(
            {
                .checked = enabled,
                .enabled = m_state.loaded,
                .scale = scale,
                .onChange =
                    [stageField, name = output.name](bool value) {
                      stageField(name, "enabled", value);
                    },
            }
        )
    );
    if (pending) {
      actions->addChild(
          ui::button(
              {
                  .text = "Reset",
                  .fontSize = Style::fontSizeMini * scale,
                  .variant = ButtonVariant::Ghost,
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .onClick =
                      [this, name = output.name]() {
                        const std::string prefix = "display." + name + ".";
                        for (auto it = m_pending.begin(); it != m_pending.end();) {
                          if (it->first.starts_with(prefix)) {
                            it = m_pending.erase(it);
                          } else {
                            ++it;
                          }
                        }
                        m_notice.clear();
                        m_noticeError = false;
                        requestRebuild();
                      },
              }
          )
      );
    }

    auto headerRow = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        },
        std::move(heading), std::move(actions)
    );
    const std::string sectionKey = "output-" + output.name;
    Flex* card = addCollapsibleSectionWithHeader(
        *page, m_pagePillRow, std::move(headerRow), output.name, sectionKey, expanded, scale
    );

    const auto addGroup = [&](std::string_view title, std::string_view description) {
      auto group = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceXs * scale,
              .padding = Style::spaceSm * scale,
              .fill = colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.18F),
              .styleRadius = Style::radiusMd,
              .styleRadiusScale = scale,
              .border = colorSpecFromRole(ColorRole::OutlineVariant, 0.26F),
              .borderWidth = Style::borderWidth,
              .fillWidth = true,
          },
          makeLabel(title, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
          makeLabel(description, Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
      Flex* body = group.get();
      card->addChild(std::move(group));
      return body;
    };
    const auto addControlRow = [&](Flex& group, std::string_view title, std::string_view description,
                                   std::unique_ptr<Node> control) {
      auto copy = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = 2.0F * scale,
              .minWidth = 190.0F * scale,
              .maxWidth = 280.0F * scale,
              .flexGrow = 1.0F,
          },
          makeLabel(title, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
          ui::label(
              {
                  .text = std::string(description),
                  .fontSize = Style::fontSizeCaption * scale,
                  .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
                  .maxLines = 2,
              }
          )
      );
      auto row = ui::row(
          {
              .align = FlexAlign::Center,
              .justify = FlexJustify::SpaceBetween,
              .gap = Style::spaceSm * scale,
              .paddingV = Style::spaceXs * scale,
              .fillWidth = true,
          },
          std::move(copy)
      );
      if (control != nullptr) {
        row->addChild(std::move(control));
      }
      group.addChild(std::move(row));
    };

    Flex* picture = addGroup(
        "Picture and position", "Resolution, scale, orientation, and placement on the desktop."
    );

    const auto* modeOption = output.options.contains("mode") ? output.options.at("mode") : nullptr;
    if (modeOption != nullptr && !modeOption->values.empty()) {
      std::vector<std::string> modeValues;
      std::vector<std::string> modeLabels;
      std::size_t selectedMode = 0;
      for (const std::string& value : modeOption->values) {
        if (std::ranges::find(modeValues, value) != modeValues.end()) {
          continue;
        }
        if (value == mode) {
          selectedMode = modeValues.size();
        }
        modeValues.push_back(value);
        modeLabels.push_back(modeLabel(value));
      }
      if (!mode.empty() && std::ranges::find(modeValues, mode) == modeValues.end()) {
        selectedMode = modeValues.size();
        modeValues.push_back(mode);
        modeLabels.push_back(modeLabel(mode));
      }
      auto modeRow = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceSm * scale,
          }
      );
      modeRow->addChild(
          ui::select(
              {
                  .options = modeLabels,
                  .selectedIndex = selectedMode,
                  .fontSize = Style::fontSizeBody * scale,
                  .controlHeight = Style::controlHeight * scale,
                  .glyphSize = Style::fontSizeBody * scale,
                  .width = 230.0F * scale,
                  .height = Style::controlHeight * scale,
                  .onSelectionChanged =
                      [stageField, name = output.name, modeValues](std::size_t index, std::string_view) {
                        if (index < modeValues.size()) {
                          stageField(name, "mode", modeValues[index]);
                        }
                      },
              }
          )
      );
      const ModeInfo currentInfo = parseModeInfo(mode);
      if (currentInfo.valid()) {
        std::string autoMax;
        double bestRefresh = currentInfo.refresh;
        for (const std::string& candidate : modeValues) {
          const ModeInfo info = parseModeInfo(candidate);
          if (!info.valid() || info.width != currentInfo.width || info.height != currentInfo.height) {
            continue;
          }
          if (info.refresh > bestRefresh + 0.0005) {
            bestRefresh = info.refresh;
            autoMax = candidate;
          }
        }
        if (!autoMax.empty()) {
          modeRow->addChild(
              ui::button(
                  {
                      .text = "Auto max · " + modeLabel(autoMax),
                      .fontSize = Style::fontSizeMini * scale,
                      .variant = ButtonVariant::Secondary,
                      .tooltip = "Highest refresh rate at the current resolution",
                      .minHeight = Style::controlHeightSm * scale,
                      .paddingV = Style::spaceXs * scale,
                      .paddingH = Style::spaceSm * scale,
                      .styleRadius = Style::radiusMd,
                      .styleRadiusScale = scale,
                      .onClick =
                          [stageField, name = output.name, autoMax]() {
                            stageField(name, "mode", autoMax);
                          },
                  }
              )
          );
        }
      }
      addControlRow(*picture, "Mode", "Resolution and refresh rate for this display.", std::move(modeRow));
    }

    {
      std::vector<double> scales{0.75, 1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0};
      if (std::ranges::none_of(scales, [scaleValue](double candidate) {
            return std::abs(candidate - static_cast<double>(scaleValue)) < 0.001;
          })) {
        scales.push_back(static_cast<double>(scaleValue));
        std::ranges::sort(scales);
      }
      std::vector<std::string> labels;
      std::size_t selected = 0;
      for (std::size_t i = 0; i < scales.size(); ++i) {
        labels.push_back(formatNumber(scales[i]) + "×");
        if (std::abs(scales[i] - static_cast<double>(scaleValue)) < 0.001) {
          selected = i;
        }
      }
      addControlRow(
          *picture, "Scale", "Desktop scale factor; higher values make windows larger.",
          ui::select(
              {
                  .options = labels,
                  .selectedIndex = selected,
                  .fontSize = Style::fontSizeBody * scale,
                  .controlHeight = Style::controlHeight * scale,
                  .glyphSize = Style::fontSizeBody * scale,
                  .width = 140.0F * scale,
                  .height = Style::controlHeight * scale,
                  .onSelectionChanged =
                      [stageField, name = output.name, scales](std::size_t index, std::string_view) {
                        if (index < scales.size()) {
                          stageField(name, "scale", scales[index]);
                        }
                      },
              }
          )
      );
    }

    {
      static constexpr std::pair<std::string_view, std::string_view> kTransforms[] = {
          {"normal", "Normal"},       {"90", "90°"},         {"180", "180°"},
          {"270", "270°"},            {"flipped", "Flip"},   {"flipped-90", "Flip 90°"},
          {"flipped-180", "Flip 180°"}, {"flipped-270", "Flip 270°"},
      };
      const std::string current = fieldString(output, "transform", "normal");
      std::vector<std::string> labels;
      std::vector<std::string> values;
      std::size_t selected = 0;
      for (const auto& [value, label] : kTransforms) {
        if (value == current) {
          selected = values.size();
        }
        values.emplace_back(value);
        labels.emplace_back(label);
      }
      addControlRow(
          *picture, "Rotation", "Rotate or flip the display output.",
          ui::select(
              {
                  .options = labels,
                  .selectedIndex = selected,
                  .fontSize = Style::fontSizeBody * scale,
                  .controlHeight = Style::controlHeight * scale,
                  .glyphSize = Style::fontSizeBody * scale,
                  .width = 140.0F * scale,
                  .height = Style::controlHeight * scale,
                  .onSelectionChanged =
                      [stageField, name = output.name, values](std::size_t index, std::string_view) {
                        if (index < values.size()) {
                          stageField(name, "transform", values[index]);
                        }
                      },
              }
          )
      );
    }

    {
      const int currentX = fieldInt(output, "x", 0);
      const int currentY = fieldInt(output, "y", 0);
      auto positionRow = ui::row(
          {
              .align = FlexAlign::Center,
              .wrap = true,
              .gap = Style::spaceXs * scale,
          }
      );
      positionRow->addChild(
          makeLabel("X", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
      positionRow->addChild(
          ui::stepper(
              {
                  .minValue = -20000,
                  .maxValue = 20000,
                  .step = 10,
                  .value = currentX,
                  .scale = scale,
                  .valueSuffix = " px",
                  .width = 160.0F * scale,
                  .onValueCommitted =
                      [stageField, name = output.name](int value) {
                        stageField(name, "x", value);
                      },
              }
          )
      );
      positionRow->addChild(
          makeLabel("Y", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
      positionRow->addChild(
          ui::stepper(
              {
                  .minValue = -20000,
                  .maxValue = 20000,
                  .step = 10,
                  .value = currentY,
                  .scale = scale,
                  .valueSuffix = " px",
                  .width = 160.0F * scale,
                  .onValueCommitted =
                      [stageField, name = output.name](int value) {
                        stageField(name, "y", value);
                      },
              }
          )
      );
      addControlRow(
          *picture, "Position", "Location in the desktop layout, in pixels.", std::move(positionRow)
      );
    }

    const auto addSchemaRow = [&](Flex& group, std::string_view field, std::string_view title,
                                  std::string_view description) {
      const auto found = output.options.find(std::string(field));
      if (found == output.options.end() || found->second == nullptr) {
        return;
      }
      const schema::Option& option = *found->second;
      auto [value, hasValue] = resolveOptionValue(option);
      schema_form::Context context{
          .option = option,
          .value = &value,
          .hasValue = hasValue,
          .managed = isOptionManaged(option),
          .enabled = m_state.loaded,
          .scale = scale,
          .unit = option.unit,
          .placeholder = option.placeholder,
          .stage =
              [stageField, name = output.name, field = std::string(field)](const nlohmann::json& next) {
                stageField(name, field, next);
              },
          .clear =
              [stageField, name = output.name, field = std::string(field)]() {
                stageField(name, field, "");
              },
      };
      addControlRow(group, title, description, schema_form::buildControl(context));
    };

    Flex* features = addGroup(
        "Display features", "Adaptive sync for this output."
    );
    addSchemaRow(*features, "vrr", "Variable refresh rate",
                 "Adaptive sync mode: off, always on, or on demand for VRR window rules.");

    Flex* extras = addGroup(
        "Colors and corners", "Per-output overview colors and hot-corner overrides."
    );
    addSchemaRow(*extras, "backdrop_color", "Backdrop color",
                 "Color behind workspaces and the overview for this output.");
    addSchemaRow(*extras, "background_color", "Background color",
                 "Workspace background color for this output.");
    addSchemaRow(*extras, "hot_corners", "Hot corners",
                 "Override the global hot corners for this output.");

    Flex* startup = addGroup("Startup", "How this output behaves when Niri starts.");
    auto focusRow = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
        },
        ui::toggle(
            {
                .checked = fieldBool(output, "focus_at_startup", false),
                .enabled = m_state.loaded,
                .scale = scale,
                .onChange =
                    [stageField, name = output.name](bool value) {
                      stageField(name, "focus_at_startup", value);
                    },
            }
        )
    );
    addControlRow(
        *startup, "Focus at startup", "Focus this output when Niri starts.", std::move(focusRow)
    );
  }

  if (visibleOutputs == 0) {
    addNoticeCard(
        *page, "No displays match",
        std::format("No output name, description, or setting matches \"{}\".", m_searchQuery), false, scale
    );
  }
  return page;
}
