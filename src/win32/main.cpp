#include "alerts.hpp"
#include "autostart.hpp"
#include "dpapi.hpp"
#include "log.hpp"
#include "paths.hpp"
#include "popup_window.hpp"
#include "safe_storage.hpp"
#include "settings.hpp"
#include "settings_dialog.hpp"
#include "tray_icon.hpp"
#include "usage_fetcher.hpp"
#include "usage_tracker.hpp"
#include "winhttp_client.hpp"

#include <commctrl.h>
#include <shlobj.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>

namespace {

constexpr UINT kFetchDone = WM_APP + 20;
constexpr UINT_PTR kRefreshTimer = 1;

int64_t nowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::vector<uint8_t> dpapiHook(const uint8_t* data, size_t len) {
  return cpu::win::dpapiUnprotect(data, len);
}

struct App {
  cpu::Settings settings;
  cpu::UsageTracker tracker;
  std::string settingsPath;
  std::string alertsPath;
  cpu::win::WinHttpClient http;
  cpu::PlanCache planCache;
  cpu::win::TrayIcon tray;
  cpu::win::PopupWindow popup;
  cpu::win::SettingsDialog settingsDialog;
  cpu::Settings fetchSettings;
  std::thread worker;
  std::mutex mu;
  std::condition_variable cv;
  std::atomic<bool> stop{false};
  bool fetchRequested = false;
  bool shuttingDown = false;
  cpu::FetchResult pending;
  bool hasPending = false;

  explicit App(cpu::Settings loaded)
      : settings(std::move(loaded)), tracker(settings), fetchSettings(settings) {}

  void request(bool force) {
    if (!tracker.requestFetch(nowMs(), force)) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mu);
      fetchSettings = tracker.settings();
      fetchRequested = true;
    }
    cv.notify_one();
  }

  void applyPending() {
    cpu::FetchResult result;
    {
      std::lock_guard<std::mutex> lock(mu);
      if (!hasPending) {
        return;
      }
      result = std::move(pending);
      hasPending = false;
    }
    const auto applied = tracker.apply(result, nowMs());
    (void)applied;
    if (tracker.alertsDirty()) {
      saveAlerts();
      tracker.clearAlertsDirty();
    }
    if (result.ok) {
      cpu::logInfo("refresh ok");
    }
    refreshUi();
    for (const auto& alert : tracker.takeNewAlerts()) {
      tray.showBalloon(cpu::win::widen(cpu::alertMessage(alert)));
    }
    if (tracker.consumeAgain()) {
      request(true);
    }
  }

  void refreshUi() {
    const int64_t now = nowMs();
    const cpu::PopupModel model = tracker.popup(now);
    tray.update(model, tracker.tooltip(now), tracker.settings());
    if (popup.visible()) {
      popup.show(model, tracker.settings());
    }
  }

  void saveAlerts() {
    try {
      const auto parent = std::filesystem::path(alertsPath).parent_path();
      if (!parent.empty()) {
        std::filesystem::create_directories(parent);
      }
      std::ofstream out(alertsPath, std::ios::binary | std::ios::trunc);
      if (out) {
        out << cpu::serializeAlertState(tracker.alertState());
      }
    } catch (...) {
      cpu::logError("could not save alert state");
    }
  }

  void onSettingsSaved(const cpu::Settings& edited) {
    // The dialog still holds the Settings it copied in show(). Lite mode and the
    // popup position may have been saved since then, so take those from the tracker.
    const cpu::Settings next = cpu::applySettingsDialog(tracker.settings(), edited);
    settings = next;
    tracker.updateSettings(next);
    try {
      cpu::saveSettings(settingsPath, next);
    } catch (...) {
      cpu::logError("could not save settings");
    }
    cpu::win::setStartWithWindows(next.startWithWindows);
    if (tray.hwnd()) {
      KillTimer(tray.hwnd(), kRefreshTimer);
      SetTimer(tray.hwnd(), kRefreshTimer,
               static_cast<UINT>(next.refreshIntervalSeconds) * 1000u, nullptr);
    }
    refreshUi();
  }

  void togglePopup() {
    if (popup.visible()) {
      popup.hide();
      return;
    }
    popup.show(tracker.popup(nowMs()), tracker.settings());
  }

  void toggleLite() {
    cpu::Settings next = tracker.settings();
    next.liteMode = !next.liteMode;
    settings = next;
    tracker.updateSettings(next);
    try {
      cpu::saveSettings(settingsPath, next);
    } catch (...) {
      cpu::logError("could not save settings");
    }
    if (popup.visible()) {
      popup.show(tracker.popup(nowMs()), tracker.settings());
    }
  }

  void shutdown() {
    if (shuttingDown) {
      return;
    }
    shuttingDown = true;
    {
      std::lock_guard<std::mutex> lock(mu);
      stop.store(true);
    }
    cv.notify_one();
    if (worker.joinable()) {
      worker.join();
    }
    if (tray.hwnd()) {
      KillTimer(tray.hwnd(), kRefreshTimer);
    }
    popup.destroy();
    settingsDialog.destroy();
    tray.destroy();
    PostQuitMessage(0);
  }

  void workerMain() {
    for (;;) {
      std::unique_lock<std::mutex> lock(mu);
      cv.wait(lock, [&] { return stop.load() || fetchRequested; });
      if (stop.load()) {
        return;
      }
      fetchRequested = false;
      const cpu::Settings current = fetchSettings;
      lock.unlock();

      cpu::FetchRequest request;
      request.stateDbPath = cpu::defaultStateDbPath();
      request.apiBaseUrl = current.apiBaseUrl;
      request.unseal = cpu::defaultUnsealOptions(request.stateDbPath);
      request.http = &http;
      request.planCache = &planCache;
      request.cancelled = [this] { return stop.load(); };
      cpu::FetchResult result = cpu::fetchUsage(request);
      {
        std::lock_guard<std::mutex> guard(mu);
        if (stop.load()) {
          return;
        }
        pending = std::move(result);
        hasPending = true;
      }
      if (tray.hwnd()) {
        PostMessageW(tray.hwnd(), kFetchDone, 0, 0);
      }
    }
  }
};

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  // A stable AppUserModelID lets the shell keep the notification icons with this
  // program when the user drags them out of the overflow.
  SetCurrentProcessExplicitAppUserModelID(L"CodyKoInABox.CursorPlanUsageWindows");

  if (HMODULE user = GetModuleHandleW(L"user32.dll")) {
    using SetDpi = BOOL(WINAPI*)(HANDLE);
    if (auto setDpi = cpu::win::loadProc<SetDpi>(user, "SetProcessDpiAwarenessContext")) {
      setDpi(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)));  // PER_MONITOR_AWARE_V2
    }
  }

  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\CursorPlanUsageWindows");
  if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
    MessageBoxW(nullptr, L"Cursor Plan Usage is already running.", L"Cursor Plan Usage",
                MB_OK | MB_ICONINFORMATION);
    CloseHandle(mutex);
    return 0;
  }

  INITCOMMONCONTROLSEX controls{};
  controls.dwSize = sizeof(controls);
  controls.dwICC = ICC_STANDARD_CLASSES;
  InitCommonControlsEx(&controls);

  const std::string configDir = cpu::defaultConfigDir();
  try {
    std::filesystem::create_directories(configDir);
  } catch (...) {
  }
  cpu::setLogFile(cpu::pathJoin(true, {configDir, "app.log"}));
  cpu::setDpapiHook(dpapiHook);

  App app(cpu::loadSettings(cpu::pathJoin(true, {configDir, "settings.ini"})));
  app.settingsPath = cpu::pathJoin(true, {configDir, "settings.ini"});
  app.alertsPath = cpu::pathJoin(true, {configDir, "alerts.json"});
  if (std::ifstream in(app.alertsPath, std::ios::binary); in) {
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    if (auto state = cpu::parseAlertStateJson(text)) {
      app.tracker.setAlertState(*state);
    }
  }
  cpu::win::setStartWithWindows(app.settings.startWithWindows);

  app.tray.create(instance);
  if (!app.tray.hwnd()) {
    app.tray.destroy();
    MessageBoxW(nullptr, L"Could not create the tray window.", L"Cursor Plan Usage", MB_OK | MB_ICONERROR);
    if (mutex) {
      ReleaseMutex(mutex);
      CloseHandle(mutex);
    }
    return 1;
  }
  app.popup.create(instance, app.tray.hwnd());
  app.settingsDialog.create(instance, app.tray.hwnd());
  app.tray.setActions([&] { app.togglePopup(); }, [&] { app.request(true); },
                      [&] { app.settingsDialog.show(app.tracker.settings()); }, [&] { app.shutdown(); });
  app.tray.setMessageHook([&](UINT msg, WPARAM wparam, LPARAM) {
    if (msg == kFetchDone) {
      app.applyPending();
      return true;
    }
    if (msg == WM_TIMER && wparam == kRefreshTimer) {
      app.request(false);
      return true;
    }
    return false;
  });
  app.popup.setActions([&] { app.request(true); }, [&] { app.settingsDialog.show(app.tracker.settings()); },
                       [&] { app.shutdown(); });
  app.popup.setLiteToggle([&] { app.toggleLite(); });
  app.popup.setMoved([&](int x, int y) {
    cpu::Settings next = app.tracker.settings();
    next.hasPopupPosition = true;
    next.popupX = x;
    next.popupY = y;
    app.settings = next;
    app.tracker.updateSettings(next);
    try {
      cpu::saveSettings(app.settingsPath, next);
    } catch (...) {
      cpu::logError("could not save settings");
    }
  });
  app.settingsDialog.setSaved([&](const cpu::Settings& next) { app.onSettingsSaved(next); });

  app.refreshUi();
  SetTimer(app.tray.hwnd(), kRefreshTimer,
           static_cast<UINT>(app.settings.refreshIntervalSeconds) * 1000u, nullptr);
  app.request(true);
  app.worker = std::thread([&] { app.workerMain(); });

  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }

  if (!app.shuttingDown) {
    app.shutdown();
  }
  if (mutex) {
    ReleaseMutex(mutex);
    CloseHandle(mutex);
  }
  return 0;
}
