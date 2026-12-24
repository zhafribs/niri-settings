#include "app/window_internal.h"

#include <array>
#include <cctype>

using namespace niri_ui;

namespace {

  struct ParsedAnimation {
    bool advanced = false;
    bool hasDuration = false;
    bool hasCurve = false;
    int durationMs = 150;
    std::string curve = "ease-out-cubic";
  };

  bool isSimpleCurve(std::string_view curve) {
    return curve == "linear" || curve == "ease-out-quad" || curve == "ease-out-cubic"
        || curve == "ease-out-expo";
  }

  ParsedAnimation parseAnimation(std::string_view raw) {
    ParsedAnimation parsed;
    const std::string text = trim(raw);
    if (text.empty()) {
      return parsed;
    }
    std::size_t start = 0;
    while (start <= text.size()) {
      std::size_t end = text.find_first_of(";\n", start);
      const std::string statement = trim(
          text.substr(start, end == std::string::npos ? std::string::npos : end - start)
      );
      if (!statement.empty()) {
        if (statement.starts_with("duration-ms")) {
          const std::string number = trim(statement.substr(std::string("duration-ms").size()));
          try {
            std::size_t consumed = 0;
            const int value = std::stoi(number, &consumed);
            if (consumed != number.size() || value < 0) {
              parsed.advanced = true;
            } else {
              parsed.hasDuration = true;
              parsed.durationMs = value;
            }
          } catch (const std::exception&) {
            parsed.advanced = true;
          }
        } else if (statement.starts_with("curve")) {
          const std::string rest = trim(statement.substr(std::string("curve").size()));
          if (rest.size() >= 2 && rest.front() == '"') {
            const std::size_t close = rest.find('"', 1);
            if (close != std::string::npos && close == rest.size() - 1) {
              const std::string curve = rest.substr(1, close - 1);
              if (isSimpleCurve(curve)) {
                parsed.hasCurve = true;
                parsed.curve = curve;
              } else {
                parsed.advanced = true;
              }
            } else {
              parsed.advanced = true;
            }
          } else {
            parsed.advanced = true;
          }
        } else {
          parsed.advanced = true;
        }
      }
      if (end == std::string::npos) {
        break;
      }
      start = end + 1;
    }
    return parsed;
  }

  std::string animationBody(int durationMs, std::string_view curve) {
    return std::format("duration-ms {}; curve \"{}\"", std::max(0, durationMs), curve);
  }

  std::string animationLabel(const schema::Option& option) {
    std::string label = option.label.empty() ? option.path : option.label;
    if (label.starts_with("animations.")) {
      label = label.substr(std::string("animations.").size());
    }
    return enumLabel(label);
  }

  std::string_view animationHelp(std::string_view name) {
    if (name == "workspace-switch") return "Workspaces sliding when switching.";
    if (name == "window-open") return "New windows appearing.";
    if (name == "window-close") return "Closing windows disappearing.";
    if (name == "horizontal-view-movement") return "Scrolling the view horizontally.";
    if (name == "window-movement") return "Windows moving during reflow and moves.";
    if (name == "window-resize") return "Windows resizing when columns change.";
    if (name == "config-notification-open-close") return "Config notification popups.";
    if (name == "exit-confirmation-open-close") return "Exit confirmation dialog.";
    if (name == "screenshot-ui-open") return "Screenshot UI appearing.";
    if (name == "overview-open-close") return "Opening and closing the overview.";
    if (name == "recent-windows-close") return "Recent windows overlay closing.";
    return {};
  }

  std::string_view animationName(const schema::Option& option) {
    if (!option.path.starts_with("animations.")) {
      return {};
    }
    return std::string_view(option.path).substr(std::string("animations.").size());
  }

} // namespace

std::unique_ptr<Node> SettingsWindow::buildAnimationsPage(float scale) {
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
  const schema::Option* enabledOption = findOption("animations.enabled");
  const schema::Option* slowdownOption = findOption("animations.slowdown");
  std::vector<const schema::Option*> animationOptions;
  for (const schema::Option& option : m_state.catalog.options) {
    if (option.page == "Animations" && option.form == "children_raw") {
      animationOptions.push_back(&option);
    }
  }

  const auto stageAllAnimations = [this, &animationOptions](int durationMs, std::string_view curve) {
    for (const schema::Option* option : animationOptions) {
      m_pending[option->path] = animationBody(durationMs, curve);
    }
    m_notice = "Motion preset staged. Review and press Apply.";
    m_noticeError = false;
    requestRebuild();
  };
  const auto resetAllAnimations = [this, &animationOptions]() {
    bool changed = false;
    for (const schema::Option* option : animationOptions) {
      if (isOptionManaged(*option)) {
        m_pending[option->path] = nullptr;
        changed = true;
      } else if (m_pending.erase(option->path) > 0) {
        changed = true;
      }
    }
    m_notice = changed ? "Animation overrides reset and staged for Apply." : "No animation overrides to reset.";
    m_noticeError = false;
    requestRebuild();
  };

  const bool showStyleCard = !m_showOverriddenOnly
      && (!searching || containsInsensitive("motion style preset animation curve timing", m_searchQuery));

  ensureExpandedDefault(m_activePage, "timing");
  auto& expanded = m_expandedSections[m_activePage];

  std::size_t matchedAnimations = 0;
  for (const schema::Option* option : animationOptions) {
    if ((!m_showOverriddenOnly || overridden(*option)) && (!searching || optionMatchesSearch(*option))) {
      ++matchedAnimations;
    }
  }

  if (showStyleCard) {
    auto header = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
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
        makeLabel(
            "Motion style", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        )
    );
    Node* cardNode = nullptr;
    Flex* card = addSectionWithHeader(*page, std::move(header), scale, &cardNode);
    if (!searching) {
      addJumpPill(m_pagePillRow, "Motion style", cardNode, scale);
    }
    card->addChild(
        makeLabel(
            "Set the duration and curve for every per-animation override at once, or reset them to Niri's "
            "built-in defaults. Individual animations can still be tuned below.",
            Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
        )
    );
    auto presets = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    presets->addChild(
        ui::button(
            {
                .text = "Snappy",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Outline,
                .tooltip = "120 ms · ease-out-quad",
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [stageAllAnimations]() { stageAllAnimations(120, "ease-out-quad"); },
            }
        )
    );
    presets->addChild(
        ui::button(
            {
                .text = "Balanced",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Outline,
                .tooltip = "180 ms · ease-out-cubic",
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [stageAllAnimations]() { stageAllAnimations(180, "ease-out-cubic"); },
            }
        )
    );
    presets->addChild(
        ui::button(
            {
                .text = "Expressive",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Outline,
                .tooltip = "300 ms · ease-out-expo",
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = [stageAllAnimations]() { stageAllAnimations(300, "ease-out-expo"); },
            }
        )
    );
    presets->addChild(ui::spacer());
    presets->addChild(
        ui::button(
            {
                .text = "Niri defaults",
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Ghost,
                .tooltip = "Clear all per-animation overrides",
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick = resetAllAnimations,
            }
        )
    );
    card->addChild(std::move(presets));
  }

  if (enabledOption != nullptr || slowdownOption != nullptr) {
    const bool showGlobal = !searching
        || (enabledOption != nullptr && optionMatchesSearch(*enabledOption))
        || (slowdownOption != nullptr && optionMatchesSearch(*slowdownOption));
    if (showGlobal) {
      auto header = ui::row(
          {
              .align = FlexAlign::Center,
              .gap = Style::spaceXs * scale,
              .fillWidth = true,
          },
          makeLabel(
              "General", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
          )
      );
      Node* cardNode = nullptr;
      Flex* body = searching
          ? addSectionWithHeader(*page, std::move(header), scale, &cardNode)
          : addCollapsibleSectionWithHeader(
                *page, m_pagePillRow, std::move(header), "General", "general", expanded, scale, &cardNode
            );
      (void)cardNode;
      if (enabledOption != nullptr && (!searching || optionMatchesSearch(*enabledOption))) {
        addOptionRowForPage(*body, *enabledOption, scale);
      }
      if (slowdownOption != nullptr && (!searching || optionMatchesSearch(*slowdownOption))) {
        addOptionRowForPage(*body, *slowdownOption, scale);
      }
    }
  }

  auto timingHeader = ui::row(
      {
          .align = FlexAlign::Center,
          .wrap = true,
          .gap = Style::spaceSm * scale,
          .fillWidth = true,
      },
      ui::glyph(
          {
              .glyph = "clock",
              .glyphSize = Style::fontSizeTitle * scale,
              .color = colorSpecFromRole(ColorRole::Primary),
          }
      ),
      makeLabel(
          "Per-animation timing", Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
      ),
      makeBadge(
          std::format("{}", matchedAnimations), colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
          colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
      )
  );
  Node* timingCard = nullptr;
  Flex* timing = searching
      ? addSectionWithHeader(*page, std::move(timingHeader), scale, &timingCard)
      : addCollapsibleSectionWithHeader(
            *page, m_pagePillRow, std::move(timingHeader), "Per-animation timing", "timing", expanded, scale,
            &timingCard
        );
  (void)timingCard;
  timing->addChild(
      makeLabel(
          "Each animation can be left on Niri's default, or given a duration and easing curve. "
          "Spring definitions and custom expressions stay editable as raw KDL.",
          Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
      )
  );

  std::size_t renderedAnimations = 0;
  for (const schema::Option* option : animationOptions) {
    if (m_showOverriddenOnly && !overridden(*option)) {
      continue;
    }
    if (searching && !optionMatchesSearch(*option)) {
      continue;
    }
    const auto [value, hasValue] = resolveOptionValue(*option);
    (void)hasValue;
    const std::string raw = value.is_string() ? value.get<std::string>() : std::string{};
    ParsedAnimation parsed = parseAnimation(raw);
    const bool isManaged = isOptionManaged(*option);
    const auto pendingIt = m_pending.find(option->path);
    const bool staged = pendingIt != m_pending.end() && !pendingIt->second.is_null();
    const bool pendingReset = pendingIt != m_pending.end() && pendingIt->second.is_null();

    if (parsed.advanced) {
      addOptionRowForPage(*timing, *option, scale);
      ++renderedAnimations;
      continue;
    }

    auto row = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceXs * scale,
            .paddingV = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    auto top = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    auto copy = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = 1.0F * scale,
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
    titleRow->addChild(
        makeLabel(
            animationLabel(*option), Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface),
            FontWeight::Bold
        )
    );
    if (isManaged && !pendingReset) {
      titleRow->addChild(
          makeBadge(
              "Override", colorSpecFromRole(ColorRole::PrimaryContainer),
              colorSpecFromRole(ColorRole::OnPrimaryContainer), scale
          )
      );
    }
    if (staged) {
      titleRow->addChild(
          makeBadge(
              "Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F), colorSpecFromRole(ColorRole::Secondary), scale
          )
      );
    } else if (pendingReset) {
      titleRow->addChild(
          makeBadge(
              "Pending reset", colorSpecFromRole(ColorRole::Secondary, 0.16F),
              colorSpecFromRole(ColorRole::Secondary), scale
          )
      );
    }
    if (raw.empty() && !staged && !pendingReset) {
      titleRow->addChild(
          makeBadge(
              "Niri default", colorSpecFromRole(ColorRole::SurfaceContainerHighest, 0.55F),
              colorSpecFromRole(ColorRole::OnSurfaceVariant), scale
          )
      );
    }
    copy->addChild(std::move(titleRow));
    const std::string_view help = animationHelp(animationName(*option));
    if (!help.empty()) {
      copy->addChild(makeLabel(help, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)));
    }
    if (m_showAdvanced) {
      copy->addChild(
          makeLabel(
              raw.empty() ? std::string(option->path + "  ·  inherited default") : option->path + "  ·  " + raw,
              Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
    }
    top->addChild(std::move(copy));

    auto controls = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
        }
    );
    const int currentDuration = parsed.hasDuration ? parsed.durationMs : 150;
    const std::string currentCurve = parsed.hasCurve ? parsed.curve : "ease-out-cubic";
    const auto stageBody = [this, path = option->path](int durationMs, const std::string& curve) {
      m_pending[path] = animationBody(durationMs, curve);
      m_notice.clear();
      m_noticeError = false;
      requestRebuild();
    };
    controls->addChild(
        ui::stepper(
            {
                .minValue = 0,
                .maxValue = 2000,
                .step = 10,
                .value = currentDuration,
                .scale = scale,
                .valueSuffix = " ms",
                .width = 150.0F * scale,
                .onValueCommitted =
                    [stageBody, currentCurve](int value) { stageBody(value, currentCurve); },
            }
        )
    );
    static constexpr std::array<const char*, 4> kCurves{{
        "ease-out-cubic", "ease-out-quad", "ease-out-expo", "linear"
    }};
    std::vector<std::string> curveLabels;
    std::vector<std::string> curveValues;
    std::size_t selectedCurve = 0;
    for (const char* curve : kCurves) {
      if (currentCurve == curve) {
        selectedCurve = curveValues.size();
      }
      curveValues.emplace_back(curve);
      curveLabels.push_back(enumLabel(curve));
    }
    controls->addChild(
        ui::select(
            {
                .options = curveLabels,
                .selectedIndex = selectedCurve,
                .fontSize = Style::fontSizeBody * scale,
                .controlHeight = Style::controlHeight * scale,
                .glyphSize = Style::fontSizeBody * scale,
                .width = 175.0F * scale,
                .height = Style::controlHeight * scale,
                .onSelectionChanged =
                    [stageBody, currentDuration, curveValues](std::size_t index, std::string_view) {
                      if (index < curveValues.size()) {
                        stageBody(currentDuration, curveValues[index]);
                      }
                    },
            }
        )
    );
    if (isManaged || staged || pendingReset) {
      controls->addChild(
          ui::button(
              {
                  .text = "Reset",
                  .fontSize = Style::fontSizeCaption * scale,
                  .variant = ButtonVariant::Ghost,
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
                  .onClick =
                      [this, path = option->path]() {
                        clearOptionValue(path);
                      },
              }
          )
      );
    }
    top->addChild(std::move(controls));
    row->addChild(std::move(top));
    timing->addChild(std::move(row));
    if (renderedAnimations + 1 < matchedAnimations) {
      timing->addChild(ui::separator({}));
    }
    ++renderedAnimations;
  }

  if (matchedAnimations == 0 && (searching || m_showOverriddenOnly)) {
    addNoticeCard(
        *page, "No animations match",
        m_showOverriddenOnly ? "No animation overrides are configured."
                             : std::format("No animation settings match \"{}\".", m_searchQuery),
        false, scale
    );
  }
  return page;
}
