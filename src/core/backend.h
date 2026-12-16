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
    std::string background = "#141419ff";
    std::string textPrimary = "#e8e8eaff";
    std::string textMuted = "#8a8a92ff";
    std::string accentPrimary = "#7aa3ffff";
    std::string accentSecondary = "#f5c96bff";
    std::string warning = "#f5c96bff";
    std::string error = "#ff6b6bff";
    std::string backdrop = "#0000007f";
    std::string borderFocused = "#7aa3ffff";
    std::string borderUnfocused = "#292933ff";
  };

  struct Page {
    std::string id;
    std::string title;
    std::string glyph;
    std::string description;
    std::string keywords;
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
    Colors colors;
  };

  struct ApplyResult {
    bool ok = false;
    std::string message;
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

} // namespace backend
