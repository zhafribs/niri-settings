#include "app/application.h"

#include "app/palette.h"
#include "app/window.h"
#include "core/backend.h"
#include "core/deferred_call.h"
#include "core/log.h"
#include "wayland/surface.h"
#include "wayland/toplevel_surface.h"
#include "wayland/wayland_seat.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>
#include <wayland-client-core.h>

namespace {
  constexpr Logger kLog("app");

  std::string toggleSocketPath() {
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    const std::filesystem::path directory = runtime != nullptr && runtime[0] != '\0'
        ? std::filesystem::path(runtime)
        : std::filesystem::path("/tmp");
    return (directory / ("niri-settings-" + std::to_string(::getuid()) + ".sock")).string();
  }

  bool makeToggleAddress(const std::string& path, sockaddr_un& address) {
    if (path.size() >= sizeof(address.sun_path)) {
      return false;
    }
    std::memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    std::strncpy(address.sun_path, path.c_str(), sizeof(address.sun_path) - 1);
    return true;
  }

  bool sendToggle(const std::string& path) {
    sockaddr_un address{};
    if (!makeToggleAddress(path, address)) {
      return false;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
      return false;
    }
    const bool connected = ::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
    bool sent = false;
    if (connected) {
      static constexpr char kMessage[] = "close\n";
      ssize_t result = 0;
      do {
        result = ::send(fd, kMessage, sizeof(kMessage) - 1, MSG_NOSIGNAL);
      } while (result < 0 && errno == EINTR);
      sent = result == static_cast<ssize_t>(sizeof(kMessage) - 1);
    }
    ::close(fd);
    return sent;
  }
} // namespace

Application::Application() = default;

Application::~Application() {
  // TextInputService is declared after WaylandConnection, so it would otherwise
  // be destroyed while the connection still holds a pointer to it.
  m_wayland.setTextInputService(nullptr);
  m_window.reset();
  if (m_toggleFd >= 0) {
    ::close(m_toggleFd);
    m_toggleFd = -1;
  }
  if (m_ownsToggleSocket) {
    ::unlink(m_togglePath.c_str());
    m_ownsToggleSocket = false;
  }
}

bool Application::forwardToggleToRunningInstance() {
  return sendToggle(toggleSocketPath());
}

bool Application::createToggleSocket() {
  m_togglePath = toggleSocketPath();
  sockaddr_un address{};
  if (!makeToggleAddress(m_togglePath, address)) {
    kLog.warn("toggle socket path is too long: {}", m_togglePath);
    return true;
  }

  m_toggleFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (m_toggleFd < 0) {
    kLog.warn("could not create toggle socket: {}", std::strerror(errno));
    return true;
  }

  if (::bind(m_toggleFd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
    int bindErrno = errno;
    if (bindErrno == EADDRINUSE) {
      if (forwardToggleToRunningInstance()) {
        ::close(m_toggleFd);
        m_toggleFd = -1;
        m_forwardedToggle = true;
        return true;
      }
      ::unlink(m_togglePath.c_str());
      if (::bind(m_toggleFd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0) {
        bindErrno = 0;
      } else {
        bindErrno = errno;
      }
    }
    if (bindErrno != 0) {
      ::close(m_toggleFd);
      m_toggleFd = -1;
      kLog.warn("could not bind toggle socket: {}", std::strerror(bindErrno));
      return true;
    }
  }
  ::chmod(m_togglePath.c_str(), 0600);
  if (::listen(m_toggleFd, 4) != 0) {
    kLog.warn("could not listen on toggle socket: {}", std::strerror(errno));
    ::close(m_toggleFd);
    m_toggleFd = -1;
    ::unlink(m_togglePath.c_str());
    return true;
  }
  m_ownsToggleSocket = true;
  return true;
}

void Application::handleToggleSocket() {
  while (true) {
    const int client = ::accept4(m_toggleFd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (client < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    char buffer[32];
    ssize_t count = 0;
    do {
      count = ::read(client, buffer, sizeof(buffer));
    } while (count < 0 && errno == EINTR);
    ::close(client);
    if (count > 0) {
      if (m_window != nullptr) {
        m_window->close();
      }
      return;
    }
  }
}

bool Application::connectWayland() {
  m_wayland.setTextInputService(&m_textInput);
  if (!m_wayland.connect()) {
    kLog.error("failed to connect to the Wayland display");
    return false;
  }
  return true;
}

bool Application::initialize(
    float uiScale, bool scaleExplicit, const std::filesystem::path& configPath,
    const std::filesystem::path& managedPath, const std::filesystem::path& outputsPath,
    std::string initialPage
) {
  m_assets = app::locateAssets();
  m_state = backend::query(configPath, managedPath, outputsPath);
  m_uiScale = scaleExplicit ? std::max(0.5F, uiScale)
                            : std::clamp(m_state.uiScale, 0.5F, 4.0F);

  if (forwardToggleToRunningInstance()) {
    m_forwardedToggle = true;
    return true;
  }
  createToggleSocket();
  if (m_forwardedToggle) {
    return true;
  }

  m_wayland.setPointerEventCallback([this](const PointerEvent& event) {
    if (m_window != nullptr) {
      (void)m_window->onPointerEvent(event);
    }
  });
  m_wayland.setKeyboardEventCallback([this](const KeyboardEvent& event) {
    if (m_window != nullptr && m_window->ownsKeyboardSurface(m_wayland.lastKeyboardSurface())) {
      m_window->onKeyboardEvent(event);
    }
  });

  if (!connectWayland()) {
    return false;
  }

  try {
    m_glShared.initialize(m_wayland.display(), true);
  } catch (const std::exception& error) {
    kLog.error("failed to initialize the EGL share context: {}", error.what());
    return false;
  }

  m_asyncCache.initialize(&m_glShared);
  m_renderContext.initialize(m_glShared);
  m_renderContext.setAsyncTextureCache(&m_asyncCache);
  m_renderContext.setTextFontFamily("sans-serif");

  app::installPalette(m_state);

  m_window = std::make_unique<SettingsWindow>();
  m_window->setOnClose([this]() { m_running = false; });
  if (!m_window->initialize(
          m_wayland, m_renderContext, m_uiScale, m_state, m_assets, std::move(initialPage)
      )) {
    m_window.reset();
    return false;
  }

  m_running = true;
  return true;
}

bool Application::dispatchWaylandPending() {
  if (wl_display_dispatch_pending(m_wayland.display()) < 0) {
    kLog.error("Wayland dispatch failed: {}", m_wayland.describeDisplayError(errno));
    return false;
  }
  return true;
}

void Application::drainDeferred() {
  auto pending = DeferredCall::takePending();
  for (auto& callback : pending) {
    if (callback) {
      callback();
    }
  }
}

int Application::run() {
  if (m_forwardedToggle) {
    return 0;
  }
  if (!m_running || m_window == nullptr) {
    return 1;
  }

  while (m_running) {
    drainDeferred();

    while (wl_display_prepare_read(m_wayland.display()) != 0) {
      if (wl_display_dispatch_pending(m_wayland.display()) < 0) {
        kLog.error("Wayland dispatch failed: {}", m_wayland.describeDisplayError(errno));
        m_running = false;
        break;
      }
    }
    if (!m_running) {
      break;
    }

    int flushResult = 0;
    do {
      flushResult = wl_display_flush(m_wayland.display());
    } while (flushResult < 0 && errno == EINTR);

    bool flushBlocked = false;
    if (flushResult < 0) {
      if (errno != EAGAIN) {
        wl_display_cancel_read(m_wayland.display());
        kLog.error("Wayland flush failed: {}", m_wayland.describeDisplayError(errno));
        break;
      }
      flushBlocked = true;
    }

    std::vector<pollfd> fds;
    fds.push_back({
        .fd = wl_display_get_fd(m_wayland.display()),
        .events = static_cast<short>(POLLIN | (flushBlocked ? POLLOUT : 0)),
        .revents = 0,
    });

    const std::size_t asyncStart = m_asyncCache.addPollFds(fds);
    const std::size_t asyncCount = fds.size() - asyncStart;

    const int deferredFd = DeferredCall::wakeFd();
    if (deferredFd >= 0) {
      fds.push_back({.fd = deferredFd, .events = POLLIN, .revents = 0});
    }

    const std::size_t toggleIndex = fds.size();
    if (m_toggleFd >= 0) {
      fds.push_back({.fd = m_toggleFd, .events = POLLIN, .revents = 0});
    }

    int timeout = TimerManager::instance().pollTimeoutMs();
    const int repeatTimeout = m_wayland.repeatPollTimeoutMs();
    if (repeatTimeout >= 0) {
      timeout = timeout < 0 ? repeatTimeout : std::min(timeout, repeatTimeout);
    }
    if (Surface::hasPendingFrameWork() || Surface::hasPendingRenders()) {
      timeout = 0;
    }

    const int pollResult = ::poll(fds.data(), fds.size(), timeout);
    if (pollResult < 0) {
      wl_display_cancel_read(m_wayland.display());
      if (errno == EINTR) {
        continue;
      }
      kLog.error("poll failed: {}", errno);
      break;
    }

    const short waylandEvents = fds.front().revents;
    if ((waylandEvents & (POLLIN | POLLERR | POLLHUP)) != 0) {
      if (wl_display_read_events(m_wayland.display()) < 0) {
        kLog.error("Wayland read failed: {}", m_wayland.describeDisplayError(errno));
        break;
      }
    } else {
      wl_display_cancel_read(m_wayland.display());
    }

    if (!dispatchWaylandPending()) {
      break;
    }

    if ((waylandEvents & (POLLERR | POLLHUP)) != 0) {
      kLog.warn("Wayland connection hung up");
      break;
    }

    if (flushBlocked && (waylandEvents & POLLOUT) != 0) {
      int retry = 0;
      do {
        retry = wl_display_flush(m_wayland.display());
      } while (retry < 0 && errno == EINTR);
      (void)retry;
    }

    if (deferredFd >= 0 && (fds[fds.size() - (m_toggleFd >= 0 ? 2 : 1)].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
      DeferredCall::drainWakeFd();
    }

    if (m_toggleFd >= 0 && (fds[toggleIndex].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
      handleToggleSocket();
    }
    if (!m_running) {
      break;
    }

    if (asyncCount > 0) {
      m_asyncCache.dispatch(fds, asyncStart);
    }

    TimerManager::instance().tick();
    m_wayland.repeatTick();
    Surface::drainPendingFrameWork();
    Surface::drainPendingRenders();
  }

  m_window.reset();
  m_wayland.setTextInputService(nullptr);
  return 0;
}
