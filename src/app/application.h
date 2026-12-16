#pragma once

#include "app/assets.h"
#include "core/backend.h"

#include "core/timer_manager.h"
#include "render/core/async_texture_cache.h"
#include "render/gl_shared_context.h"
#include "render/render_context.h"
#include "wayland/text_input_service.h"
#include "wayland/wayland_connection.h"

#include <filesystem>
#include <memory>
#include <string>



class SettingsWindow;

class Application {
public:
  Application();
  ~Application();

  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;

  bool initialize(float uiScale, bool scaleExplicit, const std::filesystem::path& configPath,
                  const std::filesystem::path& managedPath, const std::filesystem::path& outputsPath,
                  std::string initialPage = "overview");
  int run();

  // Sends a close toggle to an already-running instance, if any.
  [[nodiscard]] static bool forwardToggleToRunningInstance();

private:
  bool connectWayland();
  bool createToggleSocket();
  void handleToggleSocket();
  void drainDeferred();
  [[nodiscard]] bool dispatchWaylandPending();

  WaylandConnection m_wayland;
  TextInputService m_textInput;
  GlSharedContext m_glShared;
  RenderContext m_renderContext;
  AsyncTextureCache m_asyncCache;
  std::unique_ptr<SettingsWindow> m_window;

  backend::State m_state;
  app::AssetPaths m_assets;
  float m_uiScale = 1.0F;
  bool m_running = false;
  bool m_forwardedToggle = false;
  bool m_ownsToggleSocket = false;
  int m_toggleFd = -1;
  std::string m_togglePath;
};
