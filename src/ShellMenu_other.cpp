// Non-Windows systems have no shell context menu to borrow: the callers fall back to Directory Maestro's own menu.
#include "ShellMenu.h"

namespace ShellMenu {
bool showForItems(void*, const std::vector<std::wstring>&, bool, Extras*) { return false; }
bool showForFolder(void*, const std::wstring&, bool, Extras*) { return false; }
}
