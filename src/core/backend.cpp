#include "core/backend.h"

#include "core/command.h"
#include "core/file_io.h"
#include "core/log.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>

namespace {

  constexpr Logger kLog("backend");

  std::string backendExecutable() {
    if (const char* overridePath = std::getenv("NIRI_SETTINGS_BACKEND");
        overridePath != nullptr && overridePath[0] != '\0') {
      return overridePath;
    }
    return "niri-settings-backend";
  }

  std::filesystem::path homeDirectory() {
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
      return home;
    }
    return ".";
  }

  backend::Colors parseColors(const nlohmann::json& document) {
    backend::Colors colors;
    if (!document.is_object()) {
      return colors;
    }
    const auto str = [&](std::string_view key, std::string& target) {
      if (const auto found = document.find(std::string(key)); found != document.end() && found->is_string()) {
        target = found->get<std::string>();
      }
    };
    str("primary", colors.primary);
    str("on_primary", colors.onPrimary);
    str("primary_container", colors.primaryContainer);
    str("on_primary_container", colors.onPrimaryContainer);
    str("secondary", colors.secondary);
    str("on_secondary", colors.onSecondary);
    str("secondary_container", colors.secondaryContainer);
    str("on_secondary_container", colors.onSecondaryContainer);
    str("tertiary", colors.tertiary);
    str("on_tertiary", colors.onTertiary);
    str("tertiary_container", colors.tertiaryContainer);
    str("on_tertiary_container", colors.onTertiaryContainer);
    str("error", colors.error);
    str("on_error", colors.onError);
    str("error_container", colors.errorContainer);
    str("on_error_container", colors.onErrorContainer);
    str("surface", colors.surface);
    str("on_surface", colors.onSurface);
    str("on_surface_variant", colors.onSurfaceVariant);
    str("surface_container_low", colors.surfaceContainerLow);
    str("surface_container", colors.surfaceContainer);
    str("surface_container_high", colors.surfaceContainerHigh);
    str("surface_container_highest", colors.surfaceContainerHighest);
    str("outline_variant", colors.outlineVariant);
    str("shadow", colors.shadow);
    str("scrim", colors.scrim);
    str("hover", colors.hover);
    str("on_hover", colors.onHover);
    return colors;
  }

  std::vector<std::string> stateArgs(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath
  ) {
    return {
        "--config", configPath.string(),
        "--managed", managedPath.string(),
        "--outputs", outputsPath.string(),
    };
  }

} // namespace

namespace backend {

  std::filesystem::path defaultConfigPath() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const std::filesystem::path configHome = xdg != nullptr && xdg[0] != '\0'
        ? std::filesystem::path(xdg)
        : homeDirectory() / ".config";
    return configHome / "niri" / "config.kdl";
  }

  std::filesystem::path defaultManagedPath() {
    return defaultConfigPath().parent_path() / "niri-settings.kdl";
  }

  std::filesystem::path defaultOutputsPath() {
    return defaultConfigPath().parent_path() / "outputs.kdl";
  }

  State query(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath
  ) {
    State state;
    state.configPath = configPath;
    state.managedPath = managedPath;
    state.outputsPath = outputsPath;
    std::vector<std::string> args = {backendExecutable(), "--backend-state"};
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const command::Result result = command::run(args, std::chrono::seconds(20));
    if (!result.ok()) {
      state.error = !result.err.empty() ? result.err : !result.out.empty() ? result.out : "backend failed";
      return state;
    }
    try {
      const nlohmann::json document = nlohmann::json::parse(result.out);
      if (document.contains("pages") && document["pages"].is_array()) {
        for (const auto& item : document["pages"]) {
          Page page;
          page.id = item.value("id", "");
          page.title = item.value("title", "");
          page.glyph = item.value("glyph", "settings");
          page.description = item.value("description", "");
          page.keywords = item.value("keywords", "");
          state.pages.push_back(std::move(page));
        }
      }
      nlohmann::json schemaDocument = nlohmann::json::object();
      schemaDocument["options"] = document.value("options", nlohmann::json::array());
      schema::Result parsed = schema::parse(schemaDocument.dump());
      if (!parsed.ok()) {
        state.error = parsed.error;
        return state;
      }
      state.catalog = std::move(parsed.catalog);
      if (document.contains("values") && document["values"].is_object()) {
        for (const auto& [key, value] : document["values"].items()) {
          state.values[key] = value;
        }
      }
      if (document.contains("managed") && document["managed"].is_array()) {
        for (const auto& item : document["managed"]) {
          if (item.is_string()) {
            state.managed.insert(item.get<std::string>());
          }
        }
      }
      state.warning = document.value("warning", "");
      state.colors = parseColors(document.value("colors", nlohmann::json::object()));
      if (const auto scale = document.find("ui_scale"); scale != document.end() && scale->is_number()) {
        state.uiScale = scale->get<float>();
      }
      state.loaded = true;
    } catch (const std::exception& error) {
      state.error = std::format("could not parse backend state: {}", error.what());
    }
    return state;
  }

  ApplyResult apply(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const nlohmann::json& pending
  ) {
    ApplyResult out;
    const std::filesystem::path payload =
        std::filesystem::temp_directory_path() /
        std::format("niri-settings-apply-{}-{}.json", static_cast<long>(::getpid()),
                    std::chrono::steady_clock::now().time_since_epoch().count());
    std::string error;
    if (!files::writeTextAtomic(payload, nlohmann::json{{"values", pending}}.dump(), &error)) {
      out.message = "Could not write backend request: " + error;
      return out;
    }
    std::vector<std::string> args = {backendExecutable(), "--backend-apply", payload.string()};
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const command::Result result = command::run(args, std::chrono::seconds(30));
    std::error_code ec;
    std::filesystem::remove(payload, ec);
    try {
      const nlohmann::json document = nlohmann::json::parse(result.out);
      out.ok = document.value("ok", false);
      out.message = document.value("message", "");
      if (!out.ok && out.message.empty()) {
        out.message = result.err.empty() ? "backend failed" : result.err;
      }
    } catch (const std::exception&) {
      out.ok = false;
      out.message = !result.err.empty() ? result.err : result.out.empty() ? "backend failed" : result.out;
    }
    if (!out.ok) {
      kLog.warn("apply failed: {}", out.message);
    }
    return out;
  }

} // namespace backend
