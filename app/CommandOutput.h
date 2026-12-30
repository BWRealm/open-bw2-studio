#pragma once

#ifdef _WIN32
#include <windows.h>

#include <cstdio>
#include <initializer_list>
#include <io.h>
#endif

namespace studio {
// GUI launches never allocate a console. Explicit CLI commands may reuse a terminal
// they were started from. Preserve redirected pipes and files used by scripts.
inline void AttachCommandOutput() {
#ifdef _WIN32
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    for (auto* stream : {stdout, stderr}) {
        if (_fileno(stream) >= 0) continue;
#ifdef _MSC_VER
        FILE* attached{};
        freopen_s(&attached, "CONOUT$", "w", stream);
#else
        std::freopen("CONOUT$", "w", stream);
#endif
    }
#endif
}
}  // namespace studio
