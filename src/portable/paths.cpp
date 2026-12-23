#include "paths.hpp"

#include <cstdlib>

namespace cpu {
namespace {

std::string joinRaw(char sep, std::initializer_list<std::string_view> parts) {
  std::string out;
  bool first = true;
  for (std::string_view part : parts) {
    while (!part.empty() && (part.back() == '/' || part.back() == '\\')) {
      part.remove_suffix(1);
    }
    if (!first) {
      while (!part.empty() && (part.front() == '/' || part.front() == '\\')) {
        part.remove_prefix(1);
      }
    }
    if (part.empty()) {
      continue;
    }
    if (!out.empty() && out.back() != sep) {
      out.push_back(sep);
    }
    out.append(part);
    first = false;
  }
  return out;
}

}  // namespace

std::string pathJoin(bool windows, std::initializer_list<std::string_view> parts) {
  return joinRaw(windows ? '\\' : '/', parts);
}

std::string cursorStateDbPathFor(std::string_view platform, std::string_view home,
                                 std::string_view appData) {
  const bool windows = platform == "win32";
  std::string root;
  if (windows) {
    if (!appData.empty()) {
      root = std::string(appData);
    } else {
      root = pathJoin(true, {home, "AppData", "Roaming"});
    }
  } else if (platform == "darwin") {
    root = pathJoin(false, {home, "Library", "Application Support"});
  } else {
    root = pathJoin(false, {home, ".config"});
  }
  // Folder name remains "Cursor" for Cursor and Grok Build desktop installs.
  return pathJoin(windows, {root, "Cursor", "User", "globalStorage", "state.vscdb"});
}

std::string localStatePathFor(std::string_view stateDbPath) {
  const bool windows = stateDbPath.find('\\') != std::string_view::npos;
  const char sep = windows ? '\\' : '/';
  std::string path(stateDbPath);
  for (int i = 0; i < 3; ++i) {
    const auto pos = path.find_last_of("/\\");
    if (pos == std::string::npos) {
      break;
    }
    path.resize(pos);
  }
  if (!path.empty() && path.back() != sep) {
    path.push_back(sep);
  }
  path += "Local State";
  return path;
}

std::string appConfigDirFor(std::string_view platform, std::string_view home,
                            std::string_view appData) {
  const bool windows = platform == "win32";
  std::string root;
  if (windows) {
    root = !appData.empty() ? std::string(appData) : pathJoin(true, {home, "AppData", "Roaming"});
  } else if (platform == "darwin") {
    root = pathJoin(false, {home, "Library", "Application Support"});
  } else {
    root = pathJoin(false, {home, ".config"});
  }
  return pathJoin(windows, {root, "cursor-plan-usage-windows"});
}

std::string defaultStateDbPath() {
#if defined(_WIN32)
  const char* appData = std::getenv("APPDATA");
  const char* home = std::getenv("USERPROFILE");
  return cursorStateDbPathFor("win32", home ? home : "", appData ? appData : "");
#elif defined(__APPLE__)
  const char* home = std::getenv("HOME");
  return cursorStateDbPathFor("darwin", home ? home : "", "");
#else
  const char* home = std::getenv("HOME");
  return cursorStateDbPathFor("linux", home ? home : "", "");
#endif
}

std::string defaultConfigDir() {
#if defined(_WIN32)
  const char* appData = std::getenv("APPDATA");
  const char* home = std::getenv("USERPROFILE");
  return appConfigDirFor("win32", home ? home : "", appData ? appData : "");
#elif defined(__APPLE__)
  const char* home = std::getenv("HOME");
  return appConfigDirFor("darwin", home ? home : "", "");
#else
  const char* home = std::getenv("HOME");
  return appConfigDirFor("linux", home ? home : "", "");
#endif
}

}  // namespace cpu
