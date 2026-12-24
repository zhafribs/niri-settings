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
      backend::State state, app::AssetPaths assets, std::string initialPage = "General"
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
  [[nodiscard]] bool optionMatchesSearch(const schema::Option& option) const;
  [[nodiscard]] std::unique_ptr<Node> buildReviewPage(float scale);
  [[nodiscard]] std::unique_ptr<Node> buildBackupsPage(float scale);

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
  std::string m_activePage;
  std::string m_searchQuery;
  std::string m_newKeyChord;
  std::string m_newKeyAction;
  std::size_t m_searchCaret = 0;
  bool m_showAdvanced = true;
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
