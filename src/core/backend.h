#pragma once

#include "core/schema.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace backend {

  struct Colors {
    std::string primary = "#cbbeffff";
    std::string onPrimary = "#32285eff";
    std::string primaryContainer = "#493e76ff";
    std::string onPrimaryContainer = "#e6deffff";
    std::string secondary = "#cac3dcff";
    std::string onSecondary = "#322e41ff";
    std::string secondaryContainer = "#484458ff";
    std::string onSecondaryContainer = "#e6dff9ff";
    std::string tertiary = "#edb8cbff";
    std::string onTertiary = "#492534ff";
    std::string tertiaryContainer = "#623b4bff";
    std::string onTertiaryContainer = "#ffd9e5ff";
    std::string error = "#ffb4abff";
    std::string onError = "#690005ff";
    std::string errorContainer = "#93000aff";
    std::string onErrorContainer = "#ffdad6ff";
    std::string surface = "#141318ff";
    std::string onSurface = "#e6e1e9ff";
    std::string onSurfaceVariant = "#c9c4d0ff";
    std::string surfaceContainerLow = "#1c1b20ff";
    std::string surfaceContainer = "#201f24ff";
    std::string surfaceContainerHigh = "#2b292fff";
    std::string surfaceContainerHighest = "#36343aff";
    std::string outlineVariant = "#48454eff";
    std::string shadow = "#000000ff";
    std::string scrim = "#000000ff";
    std::string hover = "#623b4bff";
    std::string onHover = "#ffd9e5ff";
  };

  struct Page {
    std::string id;
    std::string title;
    std::string glyph;
    std::string description;
    std::string group;
    std::string keywords;
  };

  struct RawRuleEntry {
    std::string label;
    std::string body;
  };

  struct AutostartState {
    std::vector<std::string> command;
    std::vector<std::string> shell;
  };

  struct DisplayProfile {
    std::string name;
    std::string summary;
    int outputs = 0;
    bool matches = false;
    bool autoUpdate = false;
  };

  struct CheckItem {
    std::string severity;
    std::string title;
    std::string detail;
    std::string fix;
  };

  struct CheckResult {
    bool ok = false;
    std::string error;
    std::vector<CheckItem> items;
    int errors = 0;
    int warnings = 0;
  };

  struct ConfigFileInfo {
    std::string path;
    std::string name;
    std::string kind;
    std::string content;
    bool included = false;
    bool writable = false;
  };

  struct NiriAction {
    std::string name;
    std::string description;
  };

  struct WindowInfo {
    int id = 0;
    std::string appId;
    std::string title;
    bool focused = false;
    bool floating = false;
  };

  struct LayerInfo {
    std::string nameSpace;
    std::string output;
    std::string layer;
    std::string keyboardInteractivity;
  };

  struct ImportItem {
    std::string key;
    std::string label;
    std::string path;
    bool changed = false;
    bool exists = false;
    long long bytes = 0;
  };

  struct ImportPreview {
    bool ok = false;
    std::string message;
    std::string path;
    std::vector<ImportItem> items;
    int profiles = 0;
  };

  struct DiffResult {
    bool ok = false;
    std::string message;
    std::string diff;
  };

  struct State {
    bool loaded = false;
    std::string error;
    std::vector<Page> pages;
    schema::Catalog catalog;
    std::unordered_map<std::string, nlohmann::json> values;
    std::unordered_set<std::string> managed;
    std::string warning;
    std::filesystem::path configPath;
    std::filesystem::path managedPath;
    std::filesystem::path outputsPath;
    std::string niriVersion;
    bool managedExists = false;
    bool managedIncluded = false;
    std::unordered_map<std::string, std::vector<std::string>> rawBlocks;
    std::unordered_map<std::string, std::vector<RawRuleEntry>> rawInherited;
    AutostartState autostartManaged;
    AutostartState autostartInherited;
    std::vector<DisplayProfile> displayProfiles;
    std::vector<ConfigFileInfo> configFiles;
    std::vector<NiriAction> niriActions;
    std::vector<WindowInfo> windows;
    std::vector<LayerInfo> layers;
    bool welcome = false;
    Colors colors;
    float uiScale = 1.0F;
  };

  struct ApplyResult {
    bool ok = false;
    std::string message;
  };

  struct TrialResult {
    bool ok = false;
    std::string message;
    std::string id;
    long long deadlineMs = 0;
  };

  struct TrialPending {
    bool active = false;
    std::string id;
    long long deadlineMs = 0;
  };

  struct TrialOutcome {
    bool ended = false;
    bool restored = false;
    bool kept = false;
    std::string reason;
  };

  struct BackupInfo {
    std::filesystem::path path;
    std::filesystem::path target;
    std::uintmax_t size = 0;
    long long mtime = 0;
  };

  [[nodiscard]] std::filesystem::path defaultConfigPath();
  [[nodiscard]] std::filesystem::path defaultManagedPath();
  [[nodiscard]] std::filesystem::path defaultOutputsPath();

  [[nodiscard]] State query(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath
  );
  [[nodiscard]] ApplyResult apply(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const nlohmann::json& pending
  );
  [[nodiscard]] TrialResult trialApply(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const nlohmann::json& pending
  );
  [[nodiscard]] TrialResult trialKeep(
      const std::filesystem::path& configPath, const std::string& id
  );
  [[nodiscard]] TrialResult trialRestore(
      const std::filesystem::path& configPath, const std::string& id
  );
  [[nodiscard]] TrialPending trialPending(const std::filesystem::path& configPath);
  [[nodiscard]] TrialOutcome trialOutcome(const std::string& id);
  [[nodiscard]] std::vector<BackupInfo> listBackups();
  [[nodiscard]] ApplyResult restoreBackup(const std::filesystem::path& backup);
  [[nodiscard]] ApplyResult deleteBackup(const std::filesystem::path& backup);
  [[nodiscard]] CheckResult check(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath
  );
  [[nodiscard]] ApplyResult saveDisplayProfile(
      const std::filesystem::path& configPath, const std::filesystem::path& outputsPath,
      const std::string& name, bool autoUpdate = false
  );
  [[nodiscard]] ApplyResult applyDisplayProfile(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& name
  );
  [[nodiscard]] ApplyResult deleteDisplayProfile(const std::string& name);
  [[nodiscard]] ApplyResult saveFile(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& path, const std::string& content
  );
  [[nodiscard]] ApplyResult dismissWelcome();
  [[nodiscard]] DiffResult backupDiff(const std::filesystem::path& backup);
  [[nodiscard]] ApplyResult exportBundle(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& destination
  );
  [[nodiscard]] ImportPreview previewImport(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& source
  );
  [[nodiscard]] ApplyResult applyImport(
      const std::filesystem::path& configPath, const std::filesystem::path& managedPath,
      const std::filesystem::path& outputsPath, const std::string& source
  );

} // namespace backend
