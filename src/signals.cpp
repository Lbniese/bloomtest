#include "signals.hpp"

#include <cstdio>
#include <cstring>
#include <signal.h>
#include <unistd.h>

namespace bloom::test::detail {

namespace {

constexpr int kFatalSignals[] = {SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE};
constexpr std::size_t kSignalCount = sizeof(kFatalSignals) / sizeof(kFatalSignals[0]);

char g_context[1024];
std::size_t g_context_length = 0;

constexpr std::size_t kStackSize = 64u * 1024u;
char g_alternate_stack[kStackSize];
bool g_installed = false;

void write_all(const char* text, std::size_t length) noexcept {
    while (length > 0) {
        const ssize_t put = ::write(STDERR_FILENO, text, length);
        if (put <= 0) {
            return;
        }
        text += put;
        length -= static_cast<std::size_t>(put);
    }
}

void write_literal(const char* text) noexcept { write_all(text, std::strlen(text)); }

const char* signal_text(int signal_number) noexcept {
    switch (signal_number) {
        case SIGSEGV:
            return "SIGSEGV";
        case SIGBUS:
            return "SIGBUS";
        case SIGABRT:
            return "SIGABRT";
        case SIGILL:
            return "SIGILL";
        case SIGFPE:
            return "SIGFPE";
        default:
            return "an unexpected fatal signal";
    }
}

void crash_handler(int signal_number) {
    write_literal("\nbloomtest: fatal signal ");
    write_literal(signal_text(signal_number));
    write_literal(" while running ");
    write_all(g_context, g_context_length);
    write_literal("\nThe process now ends as it would without BloomTest.\n");
    ::raise(signal_number);
}

}

bool install_crash_handlers() {
    if (g_installed) {
        return true;
    }
    stack_t stack{};
    stack.ss_sp = g_alternate_stack;
    stack.ss_size = sizeof g_alternate_stack;
    stack.ss_flags = 0;
    if (::sigaltstack(&stack, nullptr) != 0) {
        return false;
    }
    struct sigaction action {};
    action.sa_handler = crash_handler;
    sigemptyset(&action.sa_mask);

    action.sa_flags = static_cast<int>(SA_RESETHAND | SA_ONSTACK);
    for (std::size_t index = 0; index < kSignalCount; ++index) {
        if (::sigaction(kFatalSignals[index], &action, nullptr) != 0) {
            return false;
        }
    }
    g_installed = true;
    return true;
}

void set_crash_context(const TestInfo* info) {
    if (info == nullptr) {
        g_context_length = 0;
        return;
    }
    const int written = std::snprintf(g_context, sizeof g_context, "test '%s' (%.*s:%u)", info->id.c_str(),
                                      static_cast<int>(info->where.file.size()), info->where.file.data(),
                                      info->where.line);
    g_context_length = written > 0 ? static_cast<std::size_t>(written) : 0;
    if (g_context_length >= sizeof g_context) {
        g_context_length = sizeof g_context - 1;
    }
}

}
