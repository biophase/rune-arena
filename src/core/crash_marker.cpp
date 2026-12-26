#include "core/crash_marker.h"

#ifdef _WIN32
#include <io.h>
#include <windows.h>
namespace {
HANDLE destination = INVALID_HANDLE_VALUE;
LPTOP_LEVEL_EXCEPTION_FILTER previous = nullptr;

LONG WINAPI MarkException(EXCEPTION_POINTERS* info) {
    char text[] = "fatal windows exception 0x00000000\n";
    DWORD code = info->ExceptionRecord->ExceptionCode;
    for (int i = 0; i < 8; ++i) {
        text[sizeof(text) - 3 - i] = "0123456789ABCDEF"[code & 15u];
        code >>= 4;
    }
    DWORD written = 0;
    WriteFile(destination, text, sizeof(text) - 1, &written, nullptr);
    return previous ? previous(info) : EXCEPTION_CONTINUE_SEARCH;
}
}  // namespace

void InstallCrashMarker(FILE* file) {
    destination = reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(file)));
    previous = SetUnhandledExceptionFilter(MarkException);
}

void RemoveCrashMarker() {
    SetUnhandledExceptionFilter(previous);
    destination = INVALID_HANDLE_VALUE;
}

#else
#include <signal.h>
#include <unistd.h>

namespace {
volatile sig_atomic_t destination = -1;
constexpr int signals[] = {SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS};
struct sigaction previous[sizeof(signals) / sizeof(*signals)]{};
bool installed[sizeof(signals) / sizeof(*signals)]{};

void MarkSignal(int signal) {
    // Use only async-signal-safe operations. SA_RESETHAND preserves the OS
    // crash behaviour, including the exit status and any enabled core dump.
    char text[] = "fatal signal 00\n";
    text[13] = char('0' + signal / 10);
    text[14] = char('0' + signal % 10);
    const auto ignored = write(destination, text, sizeof(text) - 1);
    (void)ignored;
    raise(signal);
}
}  // namespace

void InstallCrashMarker(FILE* file) {
    destination = fileno(file);
    struct sigaction action{};
    sigemptyset(&action.sa_mask);
    action.sa_handler = MarkSignal;
    action.sa_flags = SA_RESETHAND;
    int index = 0;
    for (int signal : signals) {
        auto& old = previous[index];
        // Respect handlers already installed by the debugger or sanitizers.
        installed[index] = !sigaction(signal, nullptr, &old) && old.sa_handler == SIG_DFL &&
                           !sigaction(signal, &action, nullptr);
        ++index;
    }
}

void RemoveCrashMarker() {
    int index = 0;
    for (int signal : signals) {
        if (installed[index]) sigaction(signal, &previous[index], nullptr);
        ++index;
    }
    destination = -1;
}
#endif
