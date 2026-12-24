#pragma once

#include "app/window.h"

#include "app/schema_form.h"
#include "core/backend.h"
#include "core/command.h"
#include "core/file_io.h"
#include "core/log.h"
#include "render/core/renderer.h"
#include "render/render_context.h"
#include "ui/builders.h"
#include "ui/controls/box.h"
#include "ui/controls/button.h"
#include "ui/controls/collapsible.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/input.h"
#include "ui/controls/label.h"
#include "ui/controls/list_drag.h"
#include "ui/controls/scroll_view.h"
#include "ui/controls/select.h"
#include "ui/controls/separator.h"
#include "ui/controls/toggle.h"
#include "ui/palette.h"
#include "ui/scroll_into_view.h"
#include "ui/style.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace niri_ui {

  inline constexpr float kCardFillOpacity = 0.4F;

  // Standard card gap for collapsible sections.
  inline constexpr float kSectionGap = Style::spaceSm;

  inline std::string lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
    return text;
  }

  inline bool containsInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
      return true;
    }
    return lower(std::string(haystack)).find(lower(std::string(needle))) != std::string::npos;
  }

  inline std::string trim(std::string_view text) {
    const auto isSpace = [](unsigned char c) {
      return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    };
    const auto begin = std::find_if_not(text.begin(), text.end(), isSpace);
    if (begin == text.end()) {
      return {};
    }
    const auto end = std::find_if_not(text.rbegin(), text.rend(), isSpace).base();
    return std::string(begin, end);
  }

  inline std::unique_ptr<Label> makeLabel(
      std::string_view text, float size, const ColorSpec& color, FontWeight weight = FontWeight::Normal
  ) {
    return ui::label({.text = std::string(text), .fontSize = size, .fontWeight = weight, .color = color});
  }

  inline std::unique_ptr<Flex> makeBadge(
      std::string_view label, const ColorSpec& fill, const ColorSpec& color, float scale
  ) {
    return ui::row(
        {
            .align = FlexAlign::Center,
            .paddingV = 2.0F * scale,
            .paddingH = 7.0F * scale,
            .fill = fill,
            .radius = Style::scaledRadiusSm(scale),
        },
        makeLabel(label, Style::fontSizeMini * scale, color, FontWeight::Bold)
    );
  }

  inline std::unique_ptr<Flex> makeSectionTitle(std::string_view glyph, std::string_view title, float scale) {
    return ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
        },
        ui::glyph(
            {
                .glyph = std::string(glyph),
                .glyphSize = Style::fontSizeHeader * scale,
                .color = colorSpecFromRole(ColorRole::Primary),
            }
        ),
        makeLabel(title, Style::fontSizeHeader * scale, colorSpecFromRole(ColorRole::Primary), FontWeight::Bold)
    );
  }

  inline std::string displayPath(const std::filesystem::path& path) {
    std::string text = path.string();
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
      const std::string prefix(home);
      if (text == prefix) {
        return "~";
      }
      if (text.starts_with(prefix + "/")) {
        return "~" + text.substr(prefix.size());
      }
    }
    return text;
  }

  inline std::string formatNumber(double value) {
    std::string text = std::format("{:.3F}", value);
    while (!text.empty() && text.back() == '0') {
      text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
      text.pop_back();
    }
    return text;
  }

  inline std::string enumLabel(std::string_view value) {
    std::string text(value);
    bool capitalize = true;
    for (char& c : text) {
      if (c == '_' || c == '-') {
        c = ' ';
        capitalize = true;
        continue;
      }
      if (capitalize && c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - ('a' - 'A'));
      }
      capitalize = c == ' ';
    }
    return text;
  }

  inline void addNoticeCard(
      Flex& parent, std::string_view title, std::string_view message, bool error, float scale
  ) {
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceXs * scale,
            .padding = Style::spaceMd * scale,
            .fill = colorSpecFromRole(error ? ColorRole::ErrorContainer : ColorRole::PrimaryContainer, 0.45F),
            .styleRadius = Style::radiusMd,
            .styleRadiusScale = scale,
            .border = colorSpecFromRole(error ? ColorRole::Error : ColorRole::Primary, 0.45F),
            .borderWidth = Style::borderWidth,
            .fillWidth = true,
        }
    );
    if (!title.empty()) {
      card->addChild(
          makeLabel(
              title, Style::fontSizeBody * scale,
              colorSpecFromRole(error ? ColorRole::OnErrorContainer : ColorRole::OnPrimaryContainer),
              FontWeight::Bold
          )
      );
    }
    if (!message.empty()) {
      card->addChild(
          makeLabel(
              message, Style::fontSizeCaption * scale,
              colorSpecFromRole(error ? ColorRole::OnErrorContainer : ColorRole::OnPrimaryContainer)
          )
      );
    }
    parent.addChild(std::move(card));
  }

  inline Flex* addSection(Flex& parent, std::string_view title, float scale) {
    Flex* body = nullptr;
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceSm * scale,
            .configure =
                [scale](Flex& container) {
                  container.setCardStyle(scale, kCardFillOpacity);
                  container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                },
        },
        makeLabel(title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        ui::column(
            {
                .out = &body,
                .align = FlexAlign::Stretch,
                .gap = Style::spaceSm * scale,
            }
        )
    );
    parent.addChild(std::move(card));
    return body;
  }

  inline Flex* addSectionWithHeader(
      Flex& parent, std::unique_ptr<Node> header, float scale, Node** cardOut = nullptr
  ) {
    Flex* body = nullptr;
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceSm * scale,
            .configure =
                [scale](Flex& container) {
                  container.setCardStyle(scale, kCardFillOpacity);
                  container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                },
        }
    );
    card->addChild(std::move(header));
    card->addChild(
        ui::column(
            {
                .out = &body,
                .align = FlexAlign::Stretch,
                .gap = Style::spaceSm * scale,
            }
        )
    );
    if (cardOut != nullptr) {
      *cardOut = card.get();
    }
    parent.addChild(std::move(card));
    return body;
  }

  inline Flex* addCollapsibleSectionWithHeader(
      Flex& parent, Flex* pillRow, std::unique_ptr<Node> header, std::string_view pillTitle,
      std::string_view key, std::unordered_set<std::string>& expandedSet, float scale, Node** cardOut = nullptr
  ) {
    const std::string sectionKey(key);
    auto* expandedPtr = &expandedSet;
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .configure =
                [scale](Flex& container) {
                  container.setCardStyle(scale, kCardFillOpacity);
                  container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                },
        }
    );
    auto body = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceSm * scale,
            .configure =
                [scale](Flex& container) {
                  container.setPadding(Style::spaceSm * scale, 0.0F, 0.0F, 0.0F);
                },
        }
    );
    Flex* bodyRaw = body.get();
    auto collapsible = std::make_unique<Collapsible>();
    collapsible->setScale(scale);
    collapsible->setHeaderPadding(Style::spaceXs, 0.0F);
    collapsible->setHeader(std::move(header));
    collapsible->setBody(std::move(body));
    collapsible->setExpandedImmediate(expandedPtr->contains(sectionKey));

    Button* pill = nullptr;
    if (pillRow != nullptr) {
      pillRow->addChild(
          ui::button(
              {
                  .out = &pill,
                  .text = std::string(pillTitle),
                  .fontSize = Style::fontSizeCaption * scale,
                  .variant = expandedPtr->contains(sectionKey) ? ButtonVariant::Primary
                                                               : ButtonVariant::Default,
                  .minHeight = Style::controlHeightSm * scale,
                  .paddingV = Style::spaceXs * scale,
                  .paddingH = Style::spaceSm * scale,
                  .styleRadius = Style::radiusMd,
                  .styleRadiusScale = scale,
              }
          )
      );
    }
    Collapsible* collapsibleRaw = collapsible.get();
    if (pill != nullptr) {
      pill->setOnClick(
          [expandedPtr, sectionKey, pill, collapsibleRaw, scale]() {
            if (expandedPtr->contains(sectionKey)) {
              expandedPtr->erase(sectionKey);
              pill->setVariant(ButtonVariant::Default);
              collapsibleRaw->setExpanded(false);
              return;
            }
            expandedPtr->insert(sectionKey);
            pill->setVariant(ButtonVariant::Primary);
            collapsibleRaw->setExpandedImmediate(true);
            if (ScrollView* scrollView = findEnclosingScrollView(collapsibleRaw)) {
              scrollNodeToScrollViewTop(*scrollView, *collapsibleRaw, Style::spaceMd * scale);
            }
          }
      );
    }
    collapsible->setOnToggle(
        [expandedPtr, sectionKey, pill](bool expanded) {
          if (expanded) {
            expandedPtr->insert(sectionKey);
          } else {
            expandedPtr->erase(sectionKey);
          }
          if (pill != nullptr) {
            pill->setVariant(expanded ? ButtonVariant::Primary : ButtonVariant::Default);
          }
        }
    );
    card->addChild(std::move(collapsible));
    if (cardOut != nullptr) {
      *cardOut = card.get();
    }
    parent.addChild(std::move(card));
    return bodyRaw;
  }

  inline Flex* addCollapsibleSection(
      Flex& parent, Flex* pillRow, std::string_view title, std::string_view key,
      std::unordered_set<std::string>& expandedSet, float scale, Node** cardOut = nullptr
  ) {
    return addCollapsibleSectionWithHeader(
        parent, pillRow,
        makeLabel(title, Style::fontSizeTitle * scale, colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold),
        title, key, expandedSet, scale, cardOut
    );
  }

  inline void addJumpPill(Flex* pillRow, std::string_view title, Node* target, float scale) {
    if (pillRow == nullptr || target == nullptr) {
      return;
    }
    pillRow->addChild(
        ui::button(
            {
                .text = std::string(title),
                .fontSize = Style::fontSizeCaption * scale,
                .variant = ButtonVariant::Default,
                .minHeight = Style::controlHeightSm * scale,
                .paddingV = Style::spaceXs * scale,
                .paddingH = Style::spaceSm * scale,
                .styleRadius = Style::radiusMd,
                .styleRadiusScale = scale,
                .onClick =
                    [target, scale]() {
                      if (ScrollView* scrollView = findEnclosingScrollView(target)) {
                        scrollNodeToScrollViewTop(*scrollView, *target, Style::spaceMd * scale);
                      }
                    },
            }
        )
    );
  }

  inline void hideEmptyRow(Flex* row) {
    if (row == nullptr || !row->children().empty()) {
      return;
    }
    row->setVisible(false);
    row->setParticipatesInLayout(false);
  }

  inline std::string optionTechnicalDetails(const schema::Option& option) {
    std::string caption = option.path + "  ·  " + std::string(schema::kindName(option.kind));
    if (option.min.has_value() && option.max.has_value()) {
      caption += "  ·  range " + formatNumber(*option.min) + ".." + formatNumber(*option.max);
    }
    if (option.hasDefault) {
      caption += "  ·  default " + option.defaultValue.dump();
    }
    if (!option.format.empty()) {
      caption += "  ·  format " + option.format;
    }
    if (!option.values.empty()) {
      caption += "  ·  values";
      for (const std::string& value : option.values) {
        caption += " " + value;
      }
    }
    return caption;
  }

  inline void addStatusRow(
      Flex& parent, std::string_view key, std::string_view value, float scale, bool ellipsize = false
  ) {
    auto row = ui::row(
        {
            .align = FlexAlign::Center,
            .justify = FlexJustify::Start,
            .gap = Style::spaceMd * scale,
            .fillWidth = true,
        }
    );
    auto keyLabel = makeLabel(key, Style::fontSizeCaption * scale, colorSpecFromRole(ColorRole::OnSurfaceVariant));
    keyLabel->setMinWidth(132.0F * scale);
    row->addChild(std::move(keyLabel));
    auto valueLabel = makeLabel(value, Style::fontSizeBody * scale, colorSpecFromRole(ColorRole::OnSurface));
    valueLabel->setMaxLines(1);
    if (ellipsize) {
      valueLabel->setEllipsize(TextEllipsize::Middle);
    }
    valueLabel->setFlexGrow(1.0F);
    row->addChild(std::move(valueLabel));
    parent.addChild(std::move(row));
  }

  struct OptionRowSpec {
    const schema::Option& option;
    const nlohmann::json* value = nullptr;
    bool hasValue = false;
    bool managed = false;
    bool staged = false;
    bool pendingReset = false;
    bool enabled = true;
    bool advanced = false;
    std::string defaultLabel = "Default";
    std::string placeholder;
    std::function<void(const nlohmann::json&)> stage;
    std::function<void()> clear;
    float scale = 1.0F;
  };

  inline void addOptionRow(Flex& parent, OptionRowSpec spec) {
    const float scale = spec.scale;
    const schema::Option& option = spec.option;
    const bool readOnly = option.form == "readonly";

    auto copy = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceXs * scale,
            .flexGrow = 1.0F,
        }
    );
    auto titleRow = ui::row(
        {
            .align = FlexAlign::Center,
            .wrap = true,
            .gap = Style::spaceXs * scale,
            .fillWidth = true,
        }
    );
    titleRow->addChild(
        makeLabel(
            option.label.empty() ? option.path : option.label, Style::fontSizeBody * scale,
            colorSpecFromRole(ColorRole::OnSurface), FontWeight::Bold
        )
    );
    copy->addChild(std::move(titleRow));
    if (!option.description.empty()) {
      copy->addChild(
          ui::label(
              {
                  .text = option.description,
                  .fontSize = Style::fontSizeCaption * scale,
                  .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
                  .maxLines = readOnly ? 0 : 5,
              }
          )
      );
    }
    if (spec.advanced) {
      copy->addChild(
          makeLabel(
              optionTechnicalDetails(option), Style::fontSizeMini * scale,
              colorSpecFromRole(ColorRole::OnSurfaceVariant)
          )
      );
    }

    auto actions = ui::row(
        {
            .align = FlexAlign::Center,
            .gap = Style::spaceSm * scale,
        }
    );
    if (spec.managed && !spec.pendingReset) {
      actions->addChild(
          makeBadge(
              "Override", colorSpecFromRole(ColorRole::PrimaryContainer),
              colorSpecFromRole(ColorRole::OnPrimaryContainer), scale
          )
      );
    }
    if (spec.staged) {
      actions->addChild(
          makeBadge(
              "Staged", colorSpecFromRole(ColorRole::Secondary, 0.16F),
              colorSpecFromRole(ColorRole::Secondary), scale
          )
      );
    } else if (spec.pendingReset) {
      actions->addChild(
          makeBadge(
              "Pending reset", colorSpecFromRole(ColorRole::Secondary, 0.16F),
              colorSpecFromRole(ColorRole::Secondary), scale
          )
      );
    }
    if ((spec.managed || spec.staged || spec.pendingReset) && spec.clear != nullptr && !readOnly) {
      actions->addChild(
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
                  .onClick = spec.clear,
              }
          )
      );
    }

    std::unique_ptr<Node> control;
    if (!readOnly && spec.enabled) {
      schema_form::Context context{
          .option = option,
          .value = spec.hasValue ? spec.value : nullptr,
          .hasValue = spec.hasValue,
          .managed = spec.managed,
          .enabled = spec.enabled,
          .scale = scale,
          .unit = option.unit,
          .defaultLabel = spec.defaultLabel,
          .placeholder = spec.placeholder.empty() ? option.placeholder : spec.placeholder,
          .stage = spec.stage,
          .clear = spec.clear,
      };
      control = schema_form::buildControl(context);
    } else if (!readOnly) {
      control = ui::label(
          {
              .text = spec.hasValue && spec.value != nullptr && spec.value->is_string()
                  ? spec.value->get<std::string>()
                  : std::string("Unset"),
              .fontSize = Style::fontSizeBody * scale,
              .color = colorSpecFromRole(ColorRole::OnSurface),
          }
      );
    }

    const bool blockLayout = option.kind == schema::Kind::StringArray
        || option.kind == schema::Kind::StringOrStringArray || option.kind == schema::Kind::Map
        || option.kind == schema::Kind::ArrayOfTables || option.form == "children_raw"
        || option.niriKind == "kdl_children";
    if (!blockLayout && control != nullptr) {
      actions->addChild(std::move(control));
    }
    if (blockLayout) {
      auto header = ui::row(
          {
              .align = FlexAlign::Center,
              .justify = FlexJustify::SpaceBetween,
              .gap = Style::spaceXs * scale,
              .paddingV = 2.0F * scale,
              .minHeight = Style::controlHeight * scale,
              .fillWidth = true,
          },
          std::move(copy), std::move(actions)
      );
      auto block = ui::column(
          {
              .align = FlexAlign::Stretch,
              .gap = Style::spaceSm * scale,
              .paddingV = 2.0F * scale,
              .fillWidth = true,
          },
          std::move(header)
      );
      if (control != nullptr) {
        control->setFlexGrow(1.0F);
        auto controlRow = ui::row(
            {
                .align = FlexAlign::Stretch,
                .fillWidth = true,
            },
            std::move(control)
        );
        block->addChild(std::move(controlRow));
      }
      parent.addChild(std::move(block));
    } else {
      auto row = ui::row(
          {
              .align = FlexAlign::Center,
              .justify = FlexJustify::SpaceBetween,
              .gap = Style::spaceXs * scale,
              .paddingV = 2.0F * scale,
              .minHeight = Style::controlHeight * scale,
              .fillWidth = true,
          },
          std::move(copy), std::move(actions)
      );
      parent.addChild(std::move(row));
    }
  }

  // Splits a managed KDL fragment into top-level node blocks. Handles nested
  // braces, comments, and quoted strings well enough for rule cards; the full
  // parser remains in the Python backend for validation and persistence.
  inline std::vector<std::string> splitTopLevelKdlBlocks(std::string_view text) {
    std::vector<std::string> blocks;
    std::string current;
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    bool lineComment = false;
    bool blockComment = false;
    int rawHashes = -1;
    for (std::size_t i = 0; i < text.size(); ++i) {
      const char c = text[i];
      if (lineComment) {
        current.push_back(c);
        if (c == '\n') {
          lineComment = false;
          if (depth == 0) {
            const std::string block = trim(current);
            if (!block.empty()) {
              blocks.push_back(block);
            }
            current.clear();
          }
        }
        continue;
      }
      if (blockComment) {
        current.push_back(c);
        if (c == '*' && i + 1 < text.size() && text[i + 1] == '/') {
          current.push_back('/');
          ++i;
          blockComment = false;
        }
        continue;
      }
      if (rawHashes >= 0) {
        current.push_back(c);
        if (c == '"') {
          std::size_t hashes = 0;
          while (i + 1 + hashes < text.size() && text[i + 1 + hashes] == '#') {
            ++hashes;
          }
          if (static_cast<int>(hashes) == rawHashes) {
            for (std::size_t h = 0; h < hashes; ++h) {
              current.push_back('#');
            }
            i += hashes;
            rawHashes = -1;
          }
        }
        continue;
      }
      if (inString) {
        current.push_back(c);
        if (escaped) {
          escaped = false;
        } else if (c == '\\') {
          escaped = true;
        } else if (c == '"') {
          inString = false;
        }
        continue;
      }
      if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
        current.push_back(c);
        current.push_back('/');
        ++i;
        lineComment = true;
        continue;
      }
      if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
        current.push_back(c);
        current.push_back('*');
        ++i;
        blockComment = true;
        continue;
      }
      if (c == 'r') {
        std::size_t hashes = 0;
        while (i + 1 + hashes < text.size() && text[i + 1 + hashes] == '#') {
          ++hashes;
        }
        if (i + 1 + hashes < text.size() && text[i + 1 + hashes] == '"') {
          rawHashes = static_cast<int>(hashes);
          current.push_back(c);
          for (std::size_t h = 0; h < hashes; ++h) {
            current.push_back('#');
          }
          current.push_back('"');
          i += hashes + 1;
          continue;
        }
      }
      if (c == '"') {
        inString = true;
        current.push_back(c);
        continue;
      }
      current.push_back(c);
      if (c == '{') {
        ++depth;
      } else if (c == '}') {
        depth = std::max(0, depth - 1);
      }
      if (depth == 0 && (c == '\n' || c == ';') && !trim(current).empty()) {
        const std::string block = trim(current);
        if (!block.empty()) {
          blocks.push_back(block);
        }
        current.clear();
      }
    }
    const std::string tail = trim(current);
    if (!tail.empty()) {
      blocks.push_back(tail);
    }
    return blocks;
  }

} // namespace niri_ui
