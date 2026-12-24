#include "app/window_internal.h"

#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <vector>

using namespace niri_ui;

namespace {

  enum class AnimationKind {
    Easing,
    CubicBezier,
    Spring,
  };

  struct ParsedAnimation {
    bool advanced = false;
    AnimationKind kind = AnimationKind::Easing;
    int durationMs = 150;
    std::string curve = "ease-out-cubic";
    std::array<double, 4> bezier{0.05, 0.7, 0.1, 1.0};
    double damping = 1.0;
    double stiffness = 800.0;
    double epsilon = 0.0001;
  };

  bool isSimpleCurve(std::string_view curve) {
    return curve == "linear" || curve == "ease-out-quad" || curve == "ease-out-cubic"
        || curve == "ease-out-expo";
  }

  bool parseDoubleValue(std::string_view text, double& value) {
    const std::string token = trim(text);
    if (token.empty()) {
      return false;
    }
    double parsed = 0.0;
    const auto [end, error] =
        std::from_chars(token.data(), token.data() + token.size(), parsed);
    if (error != std::errc{} || end != token.data() + token.size() || !std::isfinite(parsed)) {
      return false;
    }
    value = parsed;
    return true;
  }

  std::string formatAnimationNumber(double value) {
    if (std::abs(value - std::round(value)) < 1e-9) {
      return std::format("{}", static_cast<long long>(std::llround(value)));
    }
    std::string text = std::format("{:.8f}", value);
    while (!text.empty() && text.back() == '0') {
      text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
      text.pop_back();
    }
    return text;
  }

  ParsedAnimation defaultAnimationFor(std::string_view name) {
    ParsedAnimation parsed;
    if (name == "workspace-switch") {
      parsed.kind = AnimationKind::Spring;
      parsed.damping = 1.0;
      parsed.stiffness = 1000.0;
      parsed.epsilon = 0.0001;
    } else if (name == "window-open") {
      parsed.kind = AnimationKind::Easing;
      parsed.durationMs = 150;
      parsed.curve = "ease-out-expo";
    } else if (name == "window-close") {
      parsed.kind = AnimationKind::Easing;
      parsed.durationMs = 150;
      parsed.curve = "ease-out-quad";
    } else if (name == "screenshot-ui-open") {
      parsed.kind = AnimationKind::Easing;
      parsed.durationMs = 200;
      parsed.curve = "ease-out-quad";
    } else if (name == "config-notification-open-close") {
      parsed.kind = AnimationKind::Spring;
      parsed.damping = 0.6;
      parsed.stiffness = 1000.0;
      parsed.epsilon = 0.001;
    } else if (name == "exit-confirmation-open-close") {
      parsed.kind = AnimationKind::Spring;
      parsed.damping = 0.6;
      parsed.stiffness = 500.0;
      parsed.epsilon = 0.01;
    } else if (name == "recent-windows-close") {
      parsed.kind = AnimationKind::Spring;
      parsed.damping = 1.0;
      parsed.stiffness = 800.0;
      parsed.epsilon = 0.001;
    } else if (name == "horizontal-view-movement" || name == "window-movement"
               || name == "window-resize" || name == "overview-open-close") {
      parsed.kind = AnimationKind::Spring;
      parsed.damping = 1.0;
      parsed.stiffness = 800.0;
      parsed.epsilon = 0.0001;
    }
    return parsed;
  }

  ParsedAnimation parseAnimation(std::string_view raw, const ParsedAnimation& defaults) {
    ParsedAnimation parsed = defaults;
    const std::string text = trim(raw);
    if (text.empty()) {
      return parsed;
    }
    const ParsedAnimation springFallback = defaults.kind == AnimationKind::Spring
        ? defaults
        : ParsedAnimation{.kind = AnimationKind::Spring, .damping = 1.0, .stiffness = 800.0,
                          .epsilon = 0.0001};
    ParsedAnimation spring = springFallback;
    bool sawSpring = false;
    bool sawCurve = false;
    bool sawDuration = false;
    std::size_t start = 0;
    while (start <= text.size()) {
      std::size_t end = text.find_first_of(";\n", start);
      const std::string statement = trim(
          text.substr(start, end == std::string::npos ? std::string::npos : end - start)
      );
      if (!statement.empty()) {
        if (statement.starts_with("duration-ms")) {
          int duration = 0;
          const std::string number = trim(statement.substr(std::string("duration-ms").size()));
          try {
            std::size_t consumed = 0;
            const int parsedDuration = std::stoi(number, &consumed);
            if (consumed != number.size() || parsedDuration < 0) {
              parsed.advanced = true;
            } else {
              duration = parsedDuration;
            }
          } catch (const std::exception&) {
            parsed.advanced = true;
          }
          if (!parsed.advanced) {
            if (sawSpring) {
              parsed.advanced = true;
            } else {
              parsed.durationMs = duration;
              sawDuration = true;
            }
          }
        } else if (statement.starts_with("spring")) {
          if (sawCurve || sawDuration || sawSpring) {
            parsed.advanced = true;
          }
          sawSpring = true;
          const std::string rest = trim(statement.substr(std::string("spring").size()));
          double damping = std::numeric_limits<double>::quiet_NaN();
          double stiffness = std::numeric_limits<double>::quiet_NaN();
          double epsilon = std::numeric_limits<double>::quiet_NaN();
          std::vector<std::string> tokens;
          std::size_t tokenStart = 0;
          while (tokenStart < rest.size()) {
            while (tokenStart < rest.size() && std::isspace(static_cast<unsigned char>(rest[tokenStart]))) {
              ++tokenStart;
            }
            if (tokenStart >= rest.size()) {
              break;
            }
            std::size_t tokenEnd = tokenStart;
            while (tokenEnd < rest.size() && !std::isspace(static_cast<unsigned char>(rest[tokenEnd]))) {
              ++tokenEnd;
            }
            tokens.push_back(rest.substr(tokenStart, tokenEnd - tokenStart));
            tokenStart = tokenEnd;
          }
          for (const std::string& token : tokens) {
            const std::size_t equals = token.find('=');
            if (equals == std::string::npos || equals == 0 || equals + 1 >= token.size()) {
              parsed.advanced = true;
              continue;
            }
            const std::string key = token.substr(0, equals);
            double number = 0.0;
            if (!parseDoubleValue(token.substr(equals + 1), number)) {
              parsed.advanced = true;
              continue;
            }
            if (key == "damping-ratio" && std::isnan(damping)) {
              damping = number;
            } else if (key == "stiffness" && std::isnan(stiffness)) {
              stiffness = number;
            } else if (key == "epsilon" && std::isnan(epsilon)) {
              epsilon = number;
            } else {
              parsed.advanced = true;
            }
          }
          if (!std::isfinite(damping) || !std::isfinite(stiffness) || !std::isfinite(epsilon)
              || damping <= 0.0 || stiffness <= 0.0 || epsilon <= 0.0) {
            parsed.advanced = true;
          } else {
            spring.damping = damping;
            spring.stiffness = stiffness;
            spring.epsilon = epsilon;
          }
        } else if (statement.starts_with("curve")) {
          if (sawSpring) {
            parsed.advanced = true;
          }
          sawCurve = true;
          const std::string rest = trim(statement.substr(std::string("curve").size()));
          if (rest.size() < 2 || rest.front() != '"') {
            parsed.advanced = true;
          } else {
            const std::size_t close = rest.find('"', 1);
            if (close == std::string::npos) {
              parsed.advanced = true;
            } else {
              const std::string curveName = rest.substr(1, close - 1);
              const std::string tail = trim(rest.substr(close + 1));
              if (isSimpleCurve(curveName)) {
                if (!tail.empty()) {
                  parsed.advanced = true;
                } else {
                  parsed.kind = AnimationKind::Easing;
                  parsed.curve = curveName;
                }
              } else if (curveName == "cubic-bezier") {
                std::vector<double> values;
                std::size_t cursor = 0;
                while (cursor < tail.size()) {
                  while (cursor < tail.size() && std::isspace(static_cast<unsigned char>(tail[cursor]))) {
                    ++cursor;
                  }
                  if (cursor >= tail.size()) {
                    break;
                  }
                  std::size_t valueEnd = cursor;
                  while (valueEnd < tail.size()
                         && !std::isspace(static_cast<unsigned char>(tail[valueEnd]))) {
                    ++valueEnd;
                  }
                  double number = 0.0;
                  if (!parseDoubleValue(tail.substr(cursor, valueEnd - cursor), number)) {
                    parsed.advanced = true;
                    break;
                  }
                  values.push_back(number);
                  cursor = valueEnd;
                }
                if (values.size() == 4) {
                  parsed.kind = AnimationKind::CubicBezier;
                  parsed.bezier = {values[0], values[1], values[2], values[3]};
                } else {
                  parsed.advanced = true;
                }
              } else {
                parsed.advanced = true;
              }
            }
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
    if (!parsed.advanced && !sawSpring && sawDuration && !sawCurve
        && parsed.kind == AnimationKind::Spring) {
      parsed.kind = AnimationKind::Easing;
      parsed.curve = "ease-out-cubic";
    }
    if (!parsed.advanced && sawSpring) {
      parsed.kind = AnimationKind::Spring;
      parsed.damping = spring.damping;
      parsed.stiffness = spring.stiffness;
      parsed.epsilon = spring.epsilon;
    }
    return parsed;
  }

  std::string easingBody(int durationMs, std::string_view curve) {
    return std::format("duration-ms {}; curve \"{}\"", std::max(0, durationMs), curve);
  }

  std::string cubicBezierBody(int durationMs, const std::array<double, 4>& bezier) {
    return std::format(
        "duration-ms {}; curve \"cubic-bezier\" {} {} {} {}", std::max(0, durationMs),
        formatAnimationNumber(bezier[0]), formatAnimationNumber(bezier[1]),
        formatAnimationNumber(bezier[2]), formatAnimationNumber(bezier[3])
    );
  }

  std::string formatAnimationFloat(double value) {
    std::string text = formatAnimationNumber(value);
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos) {
      text += ".0";
    }
    return text;
  }

  std::string springBody(double damping, double stiffness, double epsilon) {
    return std::format(
        "spring damping-ratio={} stiffness={} epsilon={}", formatAnimationFloat(damping),
        static_cast<long long>(std::llround(stiffness)), formatAnimationFloat(epsilon)
    );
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

  const auto stageAllAnimations = [this, animationOptions](int durationMs, std::string_view curve) {
    for (const schema::Option* option : animationOptions) {
      m_pending[option->path] = easingBody(durationMs, curve);
    }
    m_notice = "Motion preset staged. Review and press Apply.";
    m_noticeError = false;
    requestRebuild();
  };
  const auto resetAllAnimations = [this, animationOptions]() {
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
          "Each animation can be left on Niri's default, or given an easing curve, a cubic Bézier, or a spring. "
          "Custom shaders and other extra KDL stay editable as raw KDL.",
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
    const ParsedAnimation defaults = defaultAnimationFor(animationName(*option));
    ParsedAnimation parsed = parseAnimation(raw, defaults);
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
    const auto stageEasing = [this, path = option->path](int durationMs, std::string_view curve) {
      m_pending[path] = easingBody(durationMs, curve);
      m_notice.clear();
      m_noticeError = false;
      requestRebuild();
    };
    const auto stageCubic = [this, path = option->path](
                                int durationMs, const std::array<double, 4>& bezier
                            ) {
      m_pending[path] = cubicBezierBody(durationMs, bezier);
      m_notice.clear();
      m_noticeError = false;
      requestRebuild();
    };
    const auto stageSpring = [this, path = option->path](
                                 double damping, double stiffness, double epsilon
                             ) {
      m_pending[path] = springBody(damping, stiffness, epsilon);
      m_notice.clear();
      m_noticeError = false;
      requestRebuild();
    };
    static constexpr std::array<const char*, 6> kKinds{{
        "ease-out-cubic", "ease-out-quad", "ease-out-expo", "linear", "spring", "cubic-bezier"
    }};
    const std::vector<std::string> kindLabels{
        "Ease out cubic", "Ease out quad", "Ease out expo", "Linear", "Spring", "Cubic bezier"
    };
    std::size_t selectedKind = 0;
    if (parsed.kind == AnimationKind::Spring) {
      selectedKind = 4;
    } else if (parsed.kind == AnimationKind::CubicBezier) {
      selectedKind = 5;
    } else {
      for (std::size_t i = 0; i < 4; ++i) {
        if (parsed.curve == kKinds[i]) {
          selectedKind = i;
          break;
        }
      }
    }
    const double defaultDamping = defaults.kind == AnimationKind::Spring ? defaults.damping : 1.0;
    const double defaultStiffness = defaults.kind == AnimationKind::Spring ? defaults.stiffness : 800.0;
    const double defaultEpsilon = defaults.kind == AnimationKind::Spring ? defaults.epsilon : 0.0001;
    controls->addChild(
        ui::select(
            {
                .options = kindLabels,
                .selectedIndex = selectedKind,
                .fontSize = Style::fontSizeBody * scale,
                .controlHeight = Style::controlHeight * scale,
                .glyphSize = Style::fontSizeBody * scale,
                .width = 175.0F * scale,
                .height = Style::controlHeight * scale,
                .onSelectionChanged =
                    [stageEasing, stageCubic, stageSpring, parsed, defaultDamping, defaultStiffness,
                     defaultEpsilon](std::size_t index, std::string_view) {
                      if (index < 4) {
                        stageEasing(parsed.durationMs, kKinds[index]);
                      } else if (index == 4) {
                        stageSpring(defaultDamping, defaultStiffness, defaultEpsilon);
                      } else if (index == 5) {
                        stageCubic(parsed.durationMs, parsed.bezier);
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

    auto params = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceSm * scale,
            .fillWidth = true,
        }
    );
    const auto addNumberInput = [&](const std::string& value, const std::string& placeholder,
                                    float width, std::function<void(double)> onCommit) {
      params->addChild(
          ui::input(
              {
                  .value = value,
                  .placeholder = placeholder,
                  .fontSize = Style::fontSizeMini * scale,
                  .controlHeight = Style::controlHeightSm * scale,
                  .horizontalPadding = Style::spaceSm * scale,
                  .width = width * scale,
                  .height = Style::controlHeightSm * scale,
                  .onSubmit =
                      [onCommit = std::move(onCommit)](const std::string& text) {
                        double number = 0.0;
                        if (parseDoubleValue(text, number)) {
                          onCommit(number);
                        }
                      },
                  .submitOnFocusLoss = true,
              }
          )
      );
    };
    if (parsed.kind == AnimationKind::Easing) {
      params->addChild(
          ui::stepper(
              {
                  .minValue = 0,
                  .maxValue = 2000,
                  .step = 10,
                  .value = parsed.durationMs,
                  .scale = scale,
                  .valueSuffix = " ms",
                  .width = 150.0F * scale,
                  .onValueCommitted =
                      [stageEasing, curve = parsed.curve](int value) {
                        stageEasing(value, curve);
                      },
              }
          )
      );
    } else if (parsed.kind == AnimationKind::CubicBezier) {
      params->addChild(
          ui::stepper(
              {
                  .minValue = 0,
                  .maxValue = 2000,
                  .step = 10,
                  .value = parsed.durationMs,
                  .scale = scale,
                  .valueSuffix = " ms",
                  .width = 150.0F * scale,
                  .onValueCommitted =
                      [stageCubic, bezier = parsed.bezier](int value) {
                        stageCubic(value, bezier);
                      },
              }
          )
      );
      params->addChild(
          makeLabel("Bezier x1 y1 x2 y2", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
      static constexpr std::array<const char*, 4> kBezierNames{{"x1", "y1", "x2", "y2"}};
      for (std::size_t i = 0; i < 4; ++i) {
        addNumberInput(
            formatAnimationNumber(parsed.bezier[i]), kBezierNames[i], 68.0F,
            [stageCubic, duration = parsed.durationMs, base = parsed.bezier, i](double value) {
              if ((i == 0 || i == 2) && (value < 0.0 || value > 1.0)) {
                return;
              }
              std::array<double, 4> bezier = base;
              bezier[i] = value;
              stageCubic(duration, bezier);
            }
        );
      }
    } else {
      params->addChild(
          makeLabel("Damping", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
      addNumberInput(
          formatAnimationNumber(parsed.damping), "1.0", 68.0F,
          [stageSpring, stiffness = parsed.stiffness, epsilon = parsed.epsilon](double value) {
            if (value > 0.0 && value <= 10.0) {
              stageSpring(value, stiffness, epsilon);
            }
          }
      );
      params->addChild(
          makeLabel("Stiffness", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
      addNumberInput(
          formatAnimationNumber(parsed.stiffness), "800", 78.0F,
          [stageSpring, damping = parsed.damping, epsilon = parsed.epsilon](double value) {
            if (value > 0.0) {
              stageSpring(damping, value, epsilon);
            }
          }
      );
      params->addChild(
          makeLabel("Epsilon", Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant))
      );
      addNumberInput(
          formatAnimationNumber(parsed.epsilon), "0.0001", 84.0F,
          [stageSpring, damping = parsed.damping, stiffness = parsed.stiffness](double value) {
            if (value > 0.0) {
              stageSpring(damping, stiffness, value);
            }
          }
      );
      params->addChild(
          makeLabel(
              "Springs ignore duration; damping below 1 bounces, lower stiffness is slower.",
              Style::fontSizeMini * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
    }
    row->addChild(std::move(top));
    row->addChild(std::move(params));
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
