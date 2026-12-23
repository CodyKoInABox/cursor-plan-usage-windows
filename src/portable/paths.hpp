#pragma once

#include <initializer_list>
#include <string>
#include <string_view>

namespace cpu {

// Join with '\' on Windows-style paths and '/' otherwise. Empty parts are skipped.
std::string pathJoin(bool windows, std::initializer_list<std::string_view> parts);

// Cursor (also called Grok Build) globalStorage state.vscdb. appData is used
// only for win32. The desktop app still stores data under the Cursor folder
// name, so paths stay Cursor-named for both brands.
std::string cursorStateDbPathFor(std::string_view platform, std::string_view home,
                                 std::string_view appData = {});

// …/Cursor/User/globalStorage/state.vscdb → …/Cursor/Local State
std::string localStatePathFor(std::string_view stateDbPath);

std::string appConfigDirFor(std::string_view platform, std::string_view home,
                            std::string_view appData = {});

// Host paths. The Linux build resolves the Linux location; the Windows app resolves APPDATA.
std::string defaultStateDbPath();
std::string defaultConfigDir();

}  // namespace cpu
