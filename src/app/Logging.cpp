/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "app/Logging.h"
#include "app/Paths.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSettings>

#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <share.h>
#endif

#ifndef SWIFTIFY_VERSION
#define SWIFTIFY_VERSION "0.0.0"
#endif

namespace swiftify::logging {

namespace {

bool s_active = false;
int s_consoleFd = -1;
std::atomic_flag s_crashLogged {};

void writeRaw(const char *data, size_t size)
{
    if (!data || size == 0) {
        return;
    }
#ifdef Q_OS_WIN
    const HANDLE hErr = GetStdHandle(STD_ERROR_HANDLE);
    if (hErr != INVALID_HANDLE_VALUE && hErr != nullptr) {
        DWORD written = 0;
        WriteFile(hErr, data, static_cast<DWORD>(size), &written, nullptr);
    }
    if (s_consoleFd >= 0) {
        _write(s_consoleFd, data, static_cast<unsigned int>(size));
    }
#else
    [[maybe_unused]] const ssize_t errWritten = ::write(STDERR_FILENO, data, size);
    if (s_consoleFd >= 0) {
        [[maybe_unused]] const ssize_t consoleWritten = ::write(s_consoleFd, data, size);
    }
#endif
}

void writeRawCString(const char *text)
{
    if (text) {
        writeRaw(text, std::strlen(text));
    }
}

void flushRawOutputs()
{
    fflush(stderr);
    fflush(stdout);
#ifdef Q_OS_WIN
    const HANDLE hErr = GetStdHandle(STD_ERROR_HANDLE);
    if (hErr != INVALID_HANDLE_VALUE && hErr != nullptr) {
        FlushFileBuffers(hErr);
    }
#endif
}

#ifdef Q_OS_WIN
const char *exceptionName(DWORD code)
{
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:         return "EXCEPTION_ACCESS_VIOLATION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
    case EXCEPTION_BREAKPOINT:               return "EXCEPTION_BREAKPOINT";
    case EXCEPTION_DATATYPE_MISALIGNMENT:    return "EXCEPTION_DATATYPE_MISALIGNMENT";
    case EXCEPTION_FLT_DENORMAL_OPERAND:     return "EXCEPTION_FLT_DENORMAL_OPERAND";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:       return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
    case EXCEPTION_FLT_INEXACT_RESULT:       return "EXCEPTION_FLT_INEXACT_RESULT";
    case EXCEPTION_FLT_INVALID_OPERATION:    return "EXCEPTION_FLT_INVALID_OPERATION";
    case EXCEPTION_FLT_OVERFLOW:             return "EXCEPTION_FLT_OVERFLOW";
    case EXCEPTION_FLT_STACK_CHECK:          return "EXCEPTION_FLT_STACK_CHECK";
    case EXCEPTION_FLT_UNDERFLOW:            return "EXCEPTION_FLT_UNDERFLOW";
    case EXCEPTION_ILLEGAL_INSTRUCTION:      return "EXCEPTION_ILLEGAL_INSTRUCTION";
    case EXCEPTION_IN_PAGE_ERROR:            return "EXCEPTION_IN_PAGE_ERROR";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "EXCEPTION_INT_DIVIDE_BY_ZERO";
    case EXCEPTION_INT_OVERFLOW:             return "EXCEPTION_INT_OVERFLOW";
    case EXCEPTION_INVALID_DISPOSITION:      return "EXCEPTION_INVALID_DISPOSITION";
    case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "EXCEPTION_NONCONTINUABLE_EXCEPTION";
    case EXCEPTION_PRIV_INSTRUCTION:         return "EXCEPTION_PRIV_INSTRUCTION";
    case EXCEPTION_STACK_OVERFLOW:           return "EXCEPTION_STACK_OVERFLOW";
    default:                                 return "UNKNOWN_EXCEPTION";
    }
}

void formatAddressWithModule(const void *address, char *out, size_t outSize)
{
    HMODULE module = nullptr;
    if (address && GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            static_cast<LPCWSTR>(address), &module) && module) {
        wchar_t path[MAX_PATH] = {};
        const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
        if (length > 0 && length < MAX_PATH) {
            const wchar_t *base = path;
            for (const wchar_t *p = path; *p; ++p) {
                if (*p == L'\\' || *p == L'/') {
                    base = p + 1;
                }
            }
            char name[MAX_PATH] = {};
            const int converted = WideCharToMultiByte(CP_UTF8, 0, base, -1, name, MAX_PATH, nullptr, nullptr);
            const auto offset = reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(module);
            if (converted > 0) {
                std::snprintf(out, outSize, "0x%p (%s+0x%llx)",
                              address, name, static_cast<unsigned long long>(offset));
                return;
            }
        }
    }
    std::snprintf(out, outSize, "0x%p", address);
}

void writeWindowsBacktrace(DWORD skipFrames)
{
    void *frames[32] = {};
    const USHORT captured = CaptureStackBackTrace(skipFrames, 32, frames, nullptr);
    if (captured == 0) {
        return;
    }
    writeRawCString("Stack backtrace:\n");
    for (USHORT i = 0; i < captured; ++i) {
        char location[320] = {};
        formatAddressWithModule(frames[i], location, sizeof(location));
        char line[384] = {};
        const int written = std::snprintf(line, sizeof(line), "  #%02u %s\n",
                                          static_cast<unsigned>(i), location);
        if (written > 0) {
            writeRaw(line, static_cast<size_t>(written));
        }
    }
}

LONG WINAPI unhandledExceptionFilter(EXCEPTION_POINTERS *info)
{
    if (s_crashLogged.test_and_set()) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    writeRawCString("\n================ SWIFTIFY CRASH REPORT ================\n");
    if (info && info->ExceptionRecord) {
        const EXCEPTION_RECORD *rec = info->ExceptionRecord;
        char buf[512] = {};
        int written = std::snprintf(buf, sizeof(buf), "Exception: 0x%08lX (%s)\n",
                                    static_cast<unsigned long>(rec->ExceptionCode),
                                    exceptionName(rec->ExceptionCode));
        if (written > 0) {
            writeRaw(buf, static_cast<size_t>(written));
        }

        char location[320] = {};
        formatAddressWithModule(rec->ExceptionAddress, location, sizeof(location));
        written = std::snprintf(buf, sizeof(buf), "Fault address: %s\n", location);
        if (written > 0) {
            writeRaw(buf, static_cast<size_t>(written));
        }

        if ((rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || rec->ExceptionCode == EXCEPTION_IN_PAGE_ERROR)
            && rec->NumberParameters >= 2) {
            const char *op = "access";
            if (rec->ExceptionInformation[0] == 0) op = "read";
            else if (rec->ExceptionInformation[0] == 1) op = "write";
            else if (rec->ExceptionInformation[0] == 8) op = "DEP execute";
            written = std::snprintf(buf, sizeof(buf), "Access violation: %s at 0x%llX\n",
                                    op, static_cast<unsigned long long>(rec->ExceptionInformation[1]));
            if (written > 0) {
                writeRaw(buf, static_cast<size_t>(written));
            }
        }
    }
    writeWindowsBacktrace(1);
    writeRawCString("=======================================================\n");
    flushRawOutputs();
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

void terminateHandler()
{
    if (!s_crashLogged.test_and_set()) {
        writeRawCString("\n================ SWIFTIFY CRASH REPORT ================\n");
        writeRawCString("Unhandled C++ exception (std::terminate)\n");
        if (const std::exception_ptr current = std::current_exception()) {
            try {
                std::rethrow_exception(current);
            } catch (const std::exception &e) {
                writeRawCString("what(): ");
                writeRawCString(e.what());
                writeRawCString("\n");
            } catch (...) {
                writeRawCString("Unknown non-std::exception type\n");
            }
        }
#ifdef Q_OS_WIN
        writeWindowsBacktrace(1);
#endif
        writeRawCString("=======================================================\n");
        flushRawOutputs();
    }
    std::abort();
}

void abortSignalHandler(int)
{
    if (!s_crashLogged.test_and_set()) {
        writeRawCString("\n================ SWIFTIFY CRASH REPORT ================\n");
        writeRawCString("Process aborted (SIGABRT)\n");
#ifdef Q_OS_WIN
        writeWindowsBacktrace(1);
#endif
        writeRawCString("=======================================================\n");
        flushRawOutputs();
    }
    std::signal(SIGABRT, SIG_DFL);
    std::raise(SIGABRT);
}

void installCrashHandlers()
{
    std::set_terminate(terminateHandler);
    std::signal(SIGABRT, abortSignalHandler);
#ifdef Q_OS_WIN
    SetUnhandledExceptionFilter(unhandledExceptionFilter);
#endif
}

void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    const char *level = "DEBUG";
    switch (type) {
    case QtDebugMsg:    level = "DEBUG"; break;
    case QtInfoMsg:     level = "INFO "; break;
    case QtWarningMsg:  level = "WARN "; break;
    case QtCriticalMsg: level = "CRIT "; break;
    case QtFatalMsg:    level = "FATAL"; break;
    }

    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss.zzz"));
    const char *category = (context.category && *context.category) ? context.category : "default";

    const QString line = QStringLiteral("[%1] [%2] [%3] %4\n")
        .arg(timestamp, QString::fromLatin1(level), QString::fromUtf8(category), message);
    const QByteArray utf8 = line.toUtf8();

    fwrite(utf8.constData(), 1, utf8.size(), stderr);
    fflush(stderr);

    if (s_consoleFd >= 0) {
#ifdef Q_OS_WIN
        _write(s_consoleFd, utf8.constData(), static_cast<unsigned int>(utf8.size()));
#else
        [[maybe_unused]] const ssize_t written = ::write(s_consoleFd, utf8.constData(), utf8.size());
#endif
    }

    if (type == QtFatalMsg) {
        abort();
    }
}

} // namespace

void applyEnvironmentVariables()
{
    const auto setIfUnset = [](const char *name, const char *value) {
        if (!qEnvironmentVariableIsSet(name)) {
            qputenv(name, value);
        }
    };

    setIfUnset("QT_FORCE_STDERR_LOGGING", "1");
    setIfUnset("QT_LOGGING_RULES", "swiftify.*=true");
    setIfUnset("RUST_LOG", "info,spotify_core=debug,librespot=info");
    setIfUnset("QT_MESSAGE_PATTERN", "[%{time yyyy-MM-dd hh:mm:ss.zzz}] [%{type}] [%{category}] %{message}");

#ifdef Q_OS_WIN
    setIfUnset("QT_ASSUME_STDERR_HAS_CONSOLE", "1");
#endif
}

bool isTruthyEnvValue(const QByteArray &value)
{
    const QByteArray normalized = value.trimmed().toLower();
    if (normalized.isEmpty()) {
        return false;
    }
    return normalized != "0" && normalized != "false" && normalized != "no" && normalized != "off";
}

bool hasLogArgument(int argc, const char *const *argv)
{
    if (!argv || argc <= 1) {
        return false;
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i] && std::strcmp(argv[i], "--log") == 0) {
            return true;
        }
    }
    return false;
}

void setupLogging(int argc, char *argv[])
{
    const bool fromCli = hasLogArgument(argc, argv);
    const bool fromEnv = qEnvironmentVariableIsSet("SWIFTIFY_LOG")
        && isTruthyEnvValue(qgetenv("SWIFTIFY_LOG"));
    QSettings store(QSettings::IniFormat, QSettings::UserScope,
                    QStringLiteral("Swiftify"), QStringLiteral("Swiftify"));
    const bool fromSettings = store.value(QStringLiteral("loggingEnabled"), false).toBool();

    if (!fromCli && !fromEnv && !fromSettings) {
        return;
    }

    const char *trigger = fromCli ? "command-line (--log)"
        : (fromEnv ? "environment (SWIFTIFY_LOG)" : "settings");

    applyEnvironmentVariables();

    const QString logDir = paths::logDirectory();
    const QString logFile = paths::logFilePath();
    const QString prevLogFile = logDir + QStringLiteral("/swiftify.prev.log");

    if (QFile::exists(logFile)) {
        if (QFile::exists(prevLogFile)) {
            QFile::remove(prevLogFile);
        }
        QFile::rename(logFile, prevLogFile);
    }

#ifdef Q_OS_UNIX
    if (isatty(STDERR_FILENO)) {
        s_consoleFd = dup(STDERR_FILENO);
    }

    fflush(stderr);
    fflush(stdout);

    FILE *fp = fopen(logFile.toUtf8().constData(), "w");
    if (fp) {
        const int fd = fileno(fp);
        dup2(fd, STDERR_FILENO);
        dup2(fd, STDOUT_FILENO);
        fclose(fp);
        setvbuf(stderr, nullptr, _IONBF, 0);
        setvbuf(stdout, nullptr, _IONBF, 0);
    }
#endif

#ifdef Q_OS_WIN
    HANDLE hStdErr = GetStdHandle(STD_ERROR_HANDLE);
    if (hStdErr != INVALID_HANDLE_VALUE && hStdErr != nullptr) {
        const DWORD type = GetFileType(hStdErr);
        if (type == FILE_TYPE_CHAR || type == FILE_TYPE_PIPE) {
            HANDLE hConsole = INVALID_HANDLE_VALUE;
            if (DuplicateHandle(GetCurrentProcess(), hStdErr,
                                GetCurrentProcess(), &hConsole,
                                0, FALSE, DUPLICATE_SAME_ACCESS)) {
                s_consoleFd = _open_osfhandle(reinterpret_cast<intptr_t>(hConsole), _O_TEXT);
            }
        }
    }

    fflush(stderr);
    fflush(stdout);

    // In a GUI subsystem application (WIN32_EXECUTABLE), stderr and stdout do not have
    // backing CRT descriptors by default (_fileno returns -2). We must initialize them
    // (e.g. to NUL) before _dup2 can duplicate our log file descriptor onto them.
    FILE *dummy = nullptr;
    if (_fileno(stderr) < 0) {
        _wfreopen_s(&dummy, L"NUL", L"w", stderr);
    }
    if (_fileno(stdout) < 0) {
        _wfreopen_s(&dummy, L"NUL", L"w", stdout);
    }

    const std::wstring wpath = logFile.toStdWString();
    FILE *fp = _wfsopen(wpath.c_str(), L"w", _SH_DENYNO);
    if (!fp) {
        fp = _wfopen(wpath.c_str(), L"w");
    }
    if (fp) {
        const int fd = _fileno(fp);
        const int errFd = _fileno(stderr);
        const int outFd = _fileno(stdout);
        if (errFd >= 0) {
            _dup2(fd, errFd);
        }
        if (outFd >= 0) {
            _dup2(fd, outFd);
        }
        HANDLE hErr = reinterpret_cast<HANDLE>(_get_osfhandle(errFd >= 0 ? errFd : fd));
        HANDLE hOut = reinterpret_cast<HANDLE>(_get_osfhandle(outFd >= 0 ? outFd : fd));
        if (hErr != INVALID_HANDLE_VALUE && hErr != nullptr) {
            SetStdHandle(STD_ERROR_HANDLE, hErr);
        }
        if (hOut != INVALID_HANDLE_VALUE && hOut != nullptr) {
            SetStdHandle(STD_OUTPUT_HANDLE, hOut);
        }
        fclose(fp);
        setvbuf(stderr, nullptr, _IONBF, 0);
        setvbuf(stdout, nullptr, _IONBF, 0);
    }
#endif

    qInstallMessageHandler(messageHandler);
    installCrashHandlers();
    s_active = true;

    const char *osName =
#if defined(Q_OS_WIN)
        "Windows";
#elif defined(Q_OS_MACOS)
        "macOS";
#elif defined(Q_OS_LINUX)
        "Linux";
#else
        "Unknown";
#endif

    const QByteArray banner = QStringLiteral(
        "============================================================\n"
        "Swiftify %1 logging started at %2\n"
        "Operating System: %3\n"
        "Trigger: %4\n"
        "Log file: %5\n"
        "Log directory: %6\n"
        "Qt Version: %7\n"
        "QT_LOGGING_RULES: %8\n"
        "RUST_LOG: %9\n"
        "============================================================\n\n")
        .arg(QStringLiteral(SWIFTIFY_VERSION),
             QDateTime::currentDateTime().toString(Qt::ISODate),
             QString::fromLatin1(osName),
             QString::fromLatin1(trigger),
             logFile,
             logDir,
             QString::fromLatin1(qVersion()),
             QString::fromUtf8(qgetenv("QT_LOGGING_RULES")),
             QString::fromUtf8(qgetenv("RUST_LOG")))
        .toUtf8();

    fwrite(banner.constData(), 1, banner.size(), stderr);
    fflush(stderr);
    if (s_consoleFd >= 0) {
#ifdef Q_OS_WIN
        _write(s_consoleFd, banner.constData(), static_cast<unsigned int>(banner.size()));
#else
        [[maybe_unused]] const ssize_t written = ::write(s_consoleFd, banner.constData(), banner.size());
#endif
    }
}

bool isActive()
{
    return s_active;
}

} // namespace swiftify::logging
