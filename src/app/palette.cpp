#include "app/palette.h"

#include "render/core/color.h"
#include "ui/palette.h"
#include "ui/style.h"

#include <algorithm>
#include <optional>
#include <string>

namespace {

  Color parseOr(std::string_view text, Color fallback) {
    Color parsed;
    if (!text.empty() && tryParseHexColor(text, parsed)) {
      return parsed;
    }
    return fallback;
  }

} // namespace

namespace app {

  void installPalette(const backend::State& state) {
    const backend::Colors& colors = state.colors;
    const auto color = [](const std::string& value, std::uint32_t fallback) {
      return parseOr(value, rgbaHex(fallback));
    };

    Palette palette;
    palette.primary = color(colors.primary, 0xcbbeffff);
    palette.onPrimary = color(colors.onPrimary, 0x32285eff);
    palette.primaryContainer = color(colors.primaryContainer, 0x493e76ff);
    palette.onPrimaryContainer = color(colors.onPrimaryContainer, 0xe6deffff);
    palette.secondary = color(colors.secondary, 0xcac3dcff);
    palette.onSecondary = color(colors.onSecondary, 0x322e41ff);
    palette.secondaryContainer = color(colors.secondaryContainer, 0x484458ff);
    palette.onSecondaryContainer = color(colors.onSecondaryContainer, 0xe6dff9ff);
    palette.tertiary = color(colors.tertiary, 0xedb8cbff);
    palette.onTertiary = color(colors.onTertiary, 0x492534ff);
    palette.tertiaryContainer = color(colors.tertiaryContainer, 0x623b4bff);
    palette.onTertiaryContainer = color(colors.onTertiaryContainer, 0xffd9e5ff);
    palette.error = color(colors.error, 0xffb4abff);
    palette.onError = color(colors.onError, 0x690005ff);
    palette.errorContainer = color(colors.errorContainer, 0x93000aff);
    palette.onErrorContainer = color(colors.onErrorContainer, 0xffdad6ff);
    palette.surface = color(colors.surface, 0x141318ff);
    palette.onSurface = color(colors.onSurface, 0xe6e1e9ff);
    palette.onSurfaceVariant = color(colors.onSurfaceVariant, 0xc9c4d0ff);
    palette.surfaceContainerLow = color(colors.surfaceContainerLow, 0x1c1b20ff);
    palette.surfaceContainer = color(colors.surfaceContainer, 0x201f24ff);
    palette.surfaceContainerHigh = color(colors.surfaceContainerHigh, 0x2b292fff);
    palette.surfaceContainerHighest = color(colors.surfaceContainerHighest, 0x36343aff);
    palette.outlineVariant = color(colors.outlineVariant, 0x48454eff);
    palette.shadow = color(colors.shadow, 0x000000ff);
    palette.scrim = color(colors.scrim, 0x000000ff);
    palette.hover = color(colors.hover, 0x623b4bff);
    palette.onHover = color(colors.onHover, 0xffd9e5ff);
    setPalette(palette);
    setResolvedThemeLight(relativeLuminance(palette.surface) > 0.5F);

    Style::setCornerRadiusScale(1.0F);
    Style::setButtonBordersEnabled(true);
    Style::setInputBordersEnabled(true);
    Style::setCardBordersEnabled(true);
    Style::setPopupShadowsEnabled(true);
    Style::setCloseButtonsEnabled(true);
    Style::setRtl(false);
  }

} // namespace app
