#pragma once

#include "app/assets.h"
#include "core/backend.h"
#include "core/timer_manager.h"
#include "render/animation/animation_manager.h"
#include "render/scene/input_dispatcher.h"
#include "ui/controls/scroll_view.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Box;
class Flex;
class Input;
class Node;
class RenderContext;
class Renderer;
class ScrollView;
class SelectDropdownPopup;
class ToplevelSurface;
class WaylandConnection;
struct KeyboardEvent;
struct PointerEvent;
struct wl_output;
struct wl_surface;

class SettingsWindow {
public:
  SettingsWindow();
  ~SettingsWindow();

  SettingsWindow(const SettingsWindow&) = delete;
  SettingsWindow& operator=(const SettingsWindow&) = delete;

  bool initialize(
      WaylandConnection& wayland, RenderContext& renderContext, float uiScale,
      backend::State state, app::AssetPaths assets, std::string initialPage = "Overview"
  );

  void close();
  void setOnClose(std::function<void()> callback);

  [[nodiscard]] bool ownsKeyboardSurface(wl_surface* surface) const noexcept;
  [[nodiscard]] bool onPointerEvent(const PointerEvent& event);
  void onKeyboardEvent(const KeyboardEvent& event);
  [[nodiscard]] wl_surface* wlSurface() const noexcept;

private:
  void destroyWindow();
  void prepareFrame(bool needsUpdate, bool needsLayout);
  void buildScene(float width, float height);
  void resizeSceneChrome(float width, float height);
  void requestRebuild();
  void reloadState();
  void openReview();
  void applyChanges(bool trialMode = false);
  void tryChanges();
  void discardChanges();
  [[nodiscard]] bool canTryDisplays() const;
  void keepTrial();
  void revertTrial();
  void updateTrialState();
  void adoptPendingTrial();
  void resetTrialState();
  void refreshLiveState();
  void scheduleDraftSave();
  [[nodiscard]] static std::filesystem::path draftPath();
  void saveDraft();
  void restoreDraft();
  void clearDraft();
  [[nodiscard]] bool hasPendingChanges() const noexcept { return !m_pending.empty(); }
  [[nodiscard]] const backend::Page* findPage(std::string_view id) const;
  [[nodiscard]] const schema::Option* findOption(std::string_view path) const;
  [[nodiscard]] bool optionMatchesSearch(const schema::Option& option) const;
  [[nodiscard]] std::pair<nlohmann::json, bool> resolveOptionValue(const schema::Option& option) const;
  [[nodiscard]] bool isOptionManaged(const schema::Option& option) const;
  void stageOptionValue(std::string_view path, const nlohmann::json& value);
  void clearOptionValue(std::string_view path);
  [[nodiscard]] bool pageMatchesSearch(const backend::Page& page) const;
  [[nodiscard]] bool isContentSearchPage(std::string_view pageId) const;
  [[nodiscard]] bool pageSupportsAdvancedFilter() const;
  [[nodiscard]] bool pageSupportsOverriddenFilter() const;
  [[nodiscard]] bool pageSupportsReset() const;
  [[nodiscard]] std::string resetPageLabel() const;
  void resetCurrentPage();
  void ensureExpandedDefault(std::string_view pageId, std::string_view firstSection);
  [[nodiscard]] std::unique_ptr<Node> buildReviewPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildBackupsPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildCheckPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildFilesPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildTransferPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildWelcomePage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildOverviewPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildDisplaysPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildKeybindsPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildAutostartPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildRulesPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildGesturesPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildAnimationsPage(float scale);
  void addOptionRowForPage(Flex& parent, const schema::Option& option, float scale);
  [[nodiscard]] std::unique_ptr<Node> buildSchemaPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildSearchPage(float scale);

  std::unique_ptr<Flex> buildHeader(Renderer& renderer, float scale);
  std::unique_ptr<Flex> buildFilterRow(float scale);
  std::unique_ptr<Flex> buildStatusBanner(float scale);
  std::unique_ptr<Node> buildSidebar(float scale);
  std::unique_ptr<Flex> buildBody(Renderer& renderer, float scale);
  std::unique_ptr<Node> buildContent(float scale);

  WaylandConnection* m_wayland = nullptr;
  RenderContext* m_renderContext = nullptr;
  backend::State m_state;
  app::AssetPaths m_assets;
  float m_uiScale = 1.0F;

  std::unique_ptr<ToplevelSurface> m_surface;
  std::unique_ptr<SelectDropdownPopup> m_selectPopup;
  wl_output* m_output = nullptr;
  std::unique_ptr<Node> m_sceneRoot;
  InputDispatcher m_inputDispatcher;
  AnimationManager m_animations;
  Box* m_background = nullptr;
  Flex* m_mainContainer = nullptr;
  Input* m_searchInput = nullptr;
  ScrollViewState m_sidebarScrollState;
  ScrollViewState m_contentScrollState;

  std::unordered_map<std::string, nlohmann::json> m_pending;
  std::unordered_map<std::string, std::unordered_set<std::string>> m_expandedSections;
  std::unordered_set<std::string> m_seededPages;
  Flex* m_pagePillRow = nullptr;
  std::string m_activePage;
  std::string m_searchQuery;
  std::string m_newKeyChord;
  std::string m_newKeyAction;
  std::string m_selectedOutput;
  std::string m_keybindEditPath;
  std::string m_keybindDraftChord;
  std::string m_keybindDraftAction;
  std::string m_keybindRecording;
  std::string m_newKeyTitle;
  bool m_newKeyRepeat = true;
  bool m_newKeyAllowLocked = false;
  bool m_newKeyAllowInhibiting = true;
  int m_newKeyCooldownMs = 0;
  std::string m_keybindDraftTitle;
  bool m_keybindDraftRepeat = true;
  bool m_keybindDraftAllowLocked = false;
  bool m_keybindDraftAllowInhibiting = true;
  int m_keybindDraftCooldownMs = 0;
  std::string m_profileName;
  std::string m_profilePendingDelete;
  bool m_profileAuto = true;
  std::string m_selectedConfigFile;
  std::unordered_map<std::string, std::string> m_fileDrafts;
  std::string m_fileError;
  std::string m_ruleBuilderAppId;
  std::string m_ruleBuilderTitle;
  std::string m_ruleBuilderOpacity;
  std::string m_ruleBuilderNamespace;
  bool m_ruleBuilderFloating = false;
  bool m_ruleBuilderMaximized = false;
  bool m_ruleBuilderFullscreen = false;
  bool m_ruleBuilderBackdrop = false;
  std::string m_backupDiffPath;
  std::string m_backupDiffText;
  std::string m_backupDiffError;
  std::string m_exportPath;
  std::string m_importPath;
  backend::ImportPreview m_importPreview;
  std::string m_transferError;
  bool m_importPreviewHas = false;
  std::string m_rulesTab = "window-rule";
  bool m_ruleEditorOpen = false;
  bool m_ruleEditorNew = false;
  std::optional<std::size_t> m_ruleEditIndex;
  std::string m_ruleDraftText;
  std::string m_ruleError;
  std::string m_autostartError;
  std::size_t m_searchCaret = 0;
  bool m_showAdvanced = false;
  bool m_showOverriddenOnly = false;
  bool m_pendingResetPage = false;
  bool m_restoreSearchCaret = false;
  bool m_focusSearchOnRebuild = false;
  bool m_rebuildRequested = false;
  std::string m_notice;
  bool m_noticeError = false;
  bool m_reviewOpen = false;
  bool m_draftRestoring = false;
  std::filesystem::path m_pendingDeleteBackup;
  std::string m_trialId;
  long long m_trialDeadlineMs = 0;
  int m_trialShownSeconds = -1;
  Timer m_draftTimer;
  Timer m_liveTimer;
  Timer m_trialTimer;
  bool m_pointerInside = false;
  float m_lastWidth = 0.0F;
  float m_lastHeight = 0.0F;
  std::function<void()> m_onClose;
};
