#include "core/backend.h"

#include "core/command.h"
#include "core/file_io.h"
#include "core/log.h"

#include <chrono>
#include <cstdint>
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

  nlohmann::json runJson(
      const std::vector<std::string>& args, std::chrono::milliseconds timeout, std::string& error,
      bool requireOk = true
  ) {
    const command::Result result = command::run(args, timeout);
    if (requireOk && !result.ok()) {
      error = !result.err.empty() ? result.err : !result.out.empty() ? result.out : "backend failed";
      return nlohmann::json();
    }
    try {
      return nlohmann::json::parse(result.out);
    } catch (const std::exception&) {
      error = !result.err.empty() ? result.err : result.out.empty() ? "backend returned invalid JSON" : result.out;
      return nlohmann::json();
    }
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
          page.group = item.value("group", "");
          page.keywords = item.value("keywords", "");
          state.pages.push_back(std::move(page));
        }
      }
      const auto parseStringList = [](const nlohmann::json& node) {
        std::vector<std::string> items;
        if (node.is_array()) {
          for (const auto& entry : node) {
            if (entry.is_string()) {
              items.push_back(entry.get<std::string>());
            }
          }
        }
        return items;
      };
      const auto parseAutostart = [&parseStringList](const nlohmann::json& node) {
        AutostartState result;
        if (!node.is_object()) {
          return result;
        }
        result.command = parseStringList(node.value("command", nlohmann::json::array()));
        result.shell = parseStringList(node.value("shell", nlohmann::json::array()));
        return result;
      };
      state.niriVersion = document.value("niri_version", "");
      state.managedExists = document.value("managed_exists", false);
      state.managedIncluded = document.value("managed_included", false);
      if (const auto found = document.find("raw_blocks"); found != document.end() && found->is_object()) {
        for (const auto& [key, value] : found->items()) {
          state.rawBlocks[key] = parseStringList(value);
        }
      }
      if (const auto found = document.find("raw_inherited");
          found != document.end() && found->is_object()) {
        for (const auto& [key, value] : found->items()) {
          std::vector<RawRuleEntry> entries;
          if (value.is_array()) {
            for (const auto& item : value) {
              if (!item.is_object()) {
                continue;
              }
              entries.push_back(RawRuleEntry{
                  .label = item.value("label", ""),
                  .body = item.value("body", ""),
              });
            }
          }
          state.rawInherited[key] = std::move(entries);
        }
      }
      if (const auto found = document.find("autostart"); found != document.end() && found->is_object()) {
        state.autostartManaged = parseAutostart(found->value("managed", nlohmann::json::object()));
        state.autostartInherited = parseAutostart(found->value("inherited", nlohmann::json::object()));
      }
      if (const auto found = document.find("display_profiles");
          found != document.end() && found->is_array()) {
        for (const auto& entry : *found) {
          if (!entry.is_object()) {
            continue;
          }
          DisplayProfile profile;
          profile.name = entry.value("name", "");
          if (profile.name.empty()) {
            continue;
          }
          profile.summary = entry.value("summary", "");
          profile.outputs = entry.value("outputs", 0);
          profile.matches = entry.value("matches", false);
          profile.autoUpdate = entry.value("auto", false);
          state.displayProfiles.push_back(std::move(profile));
        }
      }
      state.welcome = document.value("welcome", false);
      if (const auto found = document.find("config_files");
          found != document.end() && found->is_array()) {
        for (const auto& entry : *found) {
          if (!entry.is_object()) {
            continue;
          }
          ConfigFileInfo file;
          file.path = entry.value("path", "");
          file.name = entry.value("name", "");
          file.kind = entry.value("kind", "");
          file.content = entry.value("content", "");
          file.included = entry.value("included", false);
          file.writable = entry.value("writable", false);
          if (!file.path.empty()) {
            state.configFiles.push_back(std::move(file));
          }
        }
      }
      if (const auto found = document.find("niri_actions");
          found != document.end() && found->is_array()) {
        for (const auto& entry : *found) {
          if (!entry.is_object()) {
            continue;
          }
          NiriAction action;
          action.name = entry.value("name", "");
          action.description = entry.value("description", "");
          if (!action.name.empty()) {
            state.niriActions.push_back(std::move(action));
          }
        }
      }
      if (const auto found = document.find("windows");
          found != document.end() && found->is_array()) {
        for (const auto& entry : *found) {
          if (!entry.is_object()) {
            continue;
          }
          WindowInfo window;
          window.id = entry.value("id", 0);
          window.appId = entry.value("app_id", "");
          window.title = entry.value("title", "");
          window.focused = entry.value("is_focused", false);
          window.floating = entry.value("is_floating", false);
          state.windows.push_back(std::move(window));
        }
      }
      if (const auto found = document.find("layers");
          found != document.end() && found->is_array()) {
        for (const auto& entry : *found) {
          if (!entry.is_object()) {
            continue;
          }
          LayerInfo layer;
          layer.nameSpace = entry.value("namespace", "");
          layer.output = entry.value("output", "");
          layer.layer = entry.value("layer", "");
          layer.keyboardInteractivity = entry.value("keyboard_interactivity", "");
          state.layers.push_back(std::move(layer));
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

  TrialResult trialApply(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const nlohmann::json& pending
  ) {
    TrialResult out;
    const std::filesystem::path payload =
        std::filesystem::temp_directory_path() /
        std::format("niri-settings-trial-{}-{}.json", static_cast<long>(::getpid()),
                    std::chrono::steady_clock::now().time_since_epoch().count());
    std::string error;
    if (!files::writeTextAtomic(payload, nlohmann::json{{"values", pending}}.dump(), &error)) {
      out.message = "Could not write backend request: " + error;
      return out;
    }
    std::vector<std::string> args = {backendExecutable(), "--backend-trial-apply", payload.string()};
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const command::Result result = command::run(args, std::chrono::seconds(35));
    std::error_code ec;
    std::filesystem::remove(payload, ec);
    try {
      const nlohmann::json document = nlohmann::json::parse(result.out);
      out.ok = document.value("ok", false);
      out.message = document.value("message", "");
      out.id = document.value("trial_id", "");
      out.deadlineMs = document.value("trial_deadline_ms", 0LL);
      if (!out.ok && out.message.empty()) {
        out.message = result.err.empty() ? "backend failed" : result.err;
      }
    } catch (const std::exception&) {
      out.message = !result.err.empty() ? result.err : result.out.empty() ? "backend failed" : result.out;
    }
    return out;
  }

  TrialResult trialKeep(const std::filesystem::path& configPath, const std::string& id) {
    TrialResult out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-trial-keep", id, "--config", configPath.string()};
    const nlohmann::json document = runJson(args, std::chrono::seconds(10), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  TrialResult trialRestore(const std::filesystem::path& configPath, const std::string& id) {
    TrialResult out;
    std::string error;
    std::vector<std::string> args = {
        backendExecutable(), "--backend-trial-restore", id, "--config", configPath.string()
    };
    const nlohmann::json document = runJson(args, std::chrono::seconds(15), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  TrialPending trialPending(const std::filesystem::path& configPath) {
    TrialPending pending;
    std::string error;
    std::vector<std::string> args = {
        backendExecutable(), "--backend-trial-pending", "--config", configPath.string()
    };
    const nlohmann::json document = runJson(args, std::chrono::seconds(5), error);
    if (!document.is_object()) {
      return pending;
    }
    pending.active = document.value("active", false);
    pending.id = document.value("id", "");
    pending.deadlineMs = document.value("deadline_ms", 0LL);
    return pending;
  }

  TrialOutcome trialOutcome(const std::string& id) {
    TrialOutcome outcome;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-trial-outcome", id};
    const nlohmann::json document = runJson(args, std::chrono::seconds(5), error);
    if (!document.is_object()) {
      return outcome;
    }
    outcome.ended = document.value("ended", false);
    outcome.restored = document.value("restored", false);
    outcome.kept = document.value("kept", false);
    outcome.reason = document.value("reason", "");
    return outcome;
  }

  std::vector<BackupInfo> listBackups() {
    std::vector<BackupInfo> backups;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-backups"};
    const nlohmann::json document = runJson(args, std::chrono::seconds(10), error);
    if (!document.is_array()) {
      return backups;
    }
    for (const nlohmann::json& entry : document) {
      if (!entry.is_object()) {
        continue;
      }
      BackupInfo info;
      info.path = entry.value("path", std::string{});
      info.target = entry.value("target", std::string{});
      info.size = entry.value("size", static_cast<std::uintmax_t>(0));
      info.mtime = static_cast<long long>(entry.value("mtime", 0.0));
      backups.push_back(std::move(info));
    }
    return backups;
  }

  ApplyResult restoreBackup(const std::filesystem::path& backup) {
    ApplyResult out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-backup-restore", backup.string()};
    const nlohmann::json document = runJson(args, std::chrono::seconds(15), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  ApplyResult deleteBackup(const std::filesystem::path& backup) {
    ApplyResult out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-backup-delete", backup.string()};
    const nlohmann::json document = runJson(args, std::chrono::seconds(10), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  CheckResult check(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath
  ) {
    CheckResult out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-check"};
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const nlohmann::json document = runJson(args, std::chrono::seconds(25), error, false);
    if (!document.is_object()) {
      out.error = error.empty() ? "config check failed" : error;
      return out;
    }
    out.ok = document.value("ok", false);
    out.errors = document.value("errors", 0);
    out.warnings = document.value("warnings", 0);
    if (const auto items = document.find("items"); items != document.end() && items->is_array()) {
      for (const auto& entry : *items) {
        if (!entry.is_object()) {
          continue;
        }
        CheckItem item;
        item.severity = entry.value("severity", "warning");
        item.title = entry.value("title", "");
        item.detail = entry.value("detail", "");
        item.fix = entry.value("fix", "");
        if (!item.title.empty()) {
          out.items.push_back(std::move(item));
        }
      }
    }
    if (!out.ok && out.error.empty()) {
      out.error = document.value("message", "");
    }
    return out;
  }

  ApplyResult saveDisplayProfile(
      const std::filesystem::path& configPath, const std::filesystem::path& outputsPath,
      const std::string& name, bool autoUpdate
  ) {
    ApplyResult out;
    std::string error;
    std::vector<std::string> args = {
        backendExecutable(), "--backend-profile-save", name,
        "--config", configPath.string(), "--outputs", outputsPath.string()
    };
    if (autoUpdate) {
      args.push_back("--backend-profile-auto");
    }
    const nlohmann::json document = runJson(args, std::chrono::seconds(15), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  ApplyResult applyDisplayProfile(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& name
  ) {
    ApplyResult out;
    std::string error;
    std::vector<std::string> args = {
        backendExecutable(), "--backend-profile-apply", name
    };
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const nlohmann::json document = runJson(args, std::chrono::seconds(35), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  ApplyResult deleteDisplayProfile(const std::string& name) {
    ApplyResult out;
    std::string error;
    std::vector<std::string> args = {
        backendExecutable(), "--backend-profile-delete", name
    };
    const nlohmann::json document = runJson(args, std::chrono::seconds(10), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  ApplyResult saveFile(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& path, const std::string& content
  ) {
    ApplyResult out;
    const std::filesystem::path payload =
        std::filesystem::temp_directory_path() /
        std::format("niri-settings-file-save-{}-{}.json", static_cast<long>(::getpid()),
                    std::chrono::steady_clock::now().time_since_epoch().count());
    std::string error;
    if (!files::writeTextAtomic(payload, nlohmann::json{{"path", path}, {"content", content}}.dump(), &error)) {
      out.message = "Could not write backend request: " + error;
      return out;
    }
    std::vector<std::string> args = {backendExecutable(), "--backend-file-save", payload.string()};
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const command::Result result = command::run(args, std::chrono::seconds(30));
    std::error_code ec;
    std::filesystem::remove(payload, ec);
    try {
      const nlohmann::json document = nlohmann::json::parse(result.out);
      out.ok = document.value("ok", false);
      out.message = document.value("message", "");
    } catch (const std::exception&) {
      out.message = !result.err.empty() ? result.err : result.out.empty() ? "backend failed" : result.out;
    }
    return out;
  }

  ApplyResult dismissWelcome() {
    ApplyResult out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-welcome-dismiss"};
    const nlohmann::json document = runJson(args, std::chrono::seconds(10), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  DiffResult backupDiff(const std::filesystem::path& backup) {
    DiffResult out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-backup-diff", backup.string()};
    const nlohmann::json document = runJson(args, std::chrono::seconds(10), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    out.diff = document.value("diff", "");
    return out;
  }

  ApplyResult exportBundle(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& destination
  ) {
    ApplyResult out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-export", destination};
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const nlohmann::json document = runJson(args, std::chrono::seconds(20), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

  ImportPreview previewImport(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& source
  ) {
    ImportPreview out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-import-preview", source};
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const nlohmann::json document = runJson(args, std::chrono::seconds(20), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    out.path = document.value("path", "");
    out.profiles = document.value("profiles", 0);
    if (const auto items = document.find("items"); items != document.end() && items->is_array()) {
      for (const auto& entry : *items) {
        if (!entry.is_object()) {
          continue;
        }
        ImportItem item;
        item.key = entry.value("key", "");
        item.label = entry.value("label", "");
        item.path = entry.value("path", "");
        item.changed = entry.value("changed", false);
        item.exists = entry.value("exists", false);
        item.bytes = entry.value("bytes", 0LL);
        out.items.push_back(std::move(item));
      }
    }
    return out;
  }

  ApplyResult applyImport(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& source
  ) {
    ApplyResult out;
    std::string error;
    std::vector<std::string> args = {backendExecutable(), "--backend-import-apply", source};
    const auto paths = stateArgs(configPath, managedPath, outputsPath);
    args.insert(args.end(), paths.begin(), paths.end());
    const nlohmann::json document = runJson(args, std::chrono::seconds(40), error, false);
    out.ok = document.value("ok", false);
    out.message = document.value("message", error);
    return out;
  }

} // namespace backend
