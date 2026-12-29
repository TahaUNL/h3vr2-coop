// A failed assertion of the checked library ends the test program with a line of text. Without this it opens a
// window and waits for somebody to click it away.
#include <cstdlib>

#include <crtdbg.h>
#include <windows.h>

namespace {
const bool g_no_dialogs = [] {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    const int kinds[] = {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT};
    for (int kind : kinds) {
        (void)kind;  // the plain library knows nothing of this
        _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
    }
    return true;
}();
}  // namespace
