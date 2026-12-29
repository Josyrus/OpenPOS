#include "include/ErrorLog.h"
#include <QDateTime>
#include <QFile>
#include <QSysInfo>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <fcntl.h>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <execinfo.h>
#include <unistd.h>
#endif

static constexpr int MaxSize = 1024 * 1024;
static QString logPath;
static int fd = -1; // abierto desde el arranque: al fallar ya no se puede confiar en abrirlo
static std::atomic<int> budget{MaxSize}; // un aviso que se repite sin parar no llena el disco; el cierre sí se escribe siempre
static QtMessageHandler previousHandler = nullptr;

// Desde aquí hasta trace() se usa con el programa ya dañado: nada de Qt, ni de memoria dinámica.
static void put(const char *text, size_t size) {
    if (fd < 0) return;
#ifdef Q_OS_WIN
    [[maybe_unused]] const auto written = _write(fd, text, unsigned(size));
#else
    [[maybe_unused]] const auto written = ::write(fd, text, size);
#endif
}
static void put(const char *text) { put(text, std::strlen(text)); }
static void putNumber(unsigned long long n, unsigned base) {
    char digits[24];
    int i = sizeof digits;
    do digits[--i] = "0123456789abcdef"[n % base];
    while ((n /= base) > 0);
    put(digits + i, sizeof digits - i);
}
static void putCrash(const char *kind, unsigned long long code, unsigned base) {
    put("\n*** OpenPOS se cerró por un error: ");
    put(kind);
    putNumber(code, base);
    put(" (hora UNIX ");
    putNumber(static_cast<unsigned long long>(std::time(nullptr)), 10);
    put(")\n");
}

#ifdef Q_OS_WIN
// "OpenPOS.exe+0x1a2b": con el .exe de esa versión, addr2line dice la línea.
static void putAddress(void *address) {
    HMODULE module = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCSTR>(address), &module))
        GetModuleFileNameA(module, name, MAX_PATH - 1);
    const char *slash = std::strrchr(name, '\\'); // sin la carpeta: lleva el nombre del usuario
    put("  ");
    put(slash ? slash + 1 : name);
    put("+0x");
    putNumber(reinterpret_cast<unsigned long long>(address) - reinterpret_cast<unsigned long long>(module), 16);
    put("\n");
}
static void trace() {
    void *frames[48];
    const int n = CaptureStackBackTrace(0, 48, frames, nullptr);
    for (int i = 0; i < n; ++i) putAddress(frames[i]);
}
static LONG WINAPI onException(EXCEPTION_POINTERS *e) {
    putCrash("excepción 0x", e->ExceptionRecord->ExceptionCode, 16);
    putAddress(e->ExceptionRecord->ExceptionAddress);
    trace();
    return EXCEPTION_CONTINUE_SEARCH; // que Windows lo cierre como siempre
}
static void onAbort(int sig) {
    putCrash("señal ", sig, 10);
    trace();
}
static void catchCrashes() {
    SetUnhandledExceptionFilter(onException);
    std::signal(SIGABRT, onAbort);
}
#else
static void onSignal(int sig) {
    putCrash("señal ", sig, 10);
    void *frames[48];
    backtrace_symbols_fd(frames, backtrace(frames, 48), fd);
    raise(sig); // SA_RESETHAND: al regresar, el sistema lo cierra como siempre (y deja su volcado)
}
static void catchCrashes() {
    void *warmUp[1];
    backtrace(warmUp, 1); // la primera vez carga una biblioteca: que no sea al fallar
    static char stack[64 * 1024]; // si lo que se acabó es la pila, el aviso necesita otra
    stack_t alternate{};
    alternate.ss_sp = stack;
    alternate.ss_size = sizeof stack;
    sigaltstack(&alternate, nullptr);
    struct sigaction action{};
    action.sa_handler = onSignal;
    action.sa_flags = SA_RESETHAND | SA_ONSTACK;
    for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) sigaction(sig, &action, nullptr);
}
#endif

static void onMessage(QtMsgType type, const QMessageLogContext &context, const QString &text) {
    if (type != QtDebugMsg && type != QtInfoMsg) {
        const QByteArray line = (QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss ") + text + '\n').toUtf8();
        if (type == QtFatalMsg || budget.fetch_sub(int(line.size())) > 0) put(line.constData(), size_t(line.size()));
        else budget = 0;
    }
    if (previousHandler) previousHandler(type, context, text);
}

[[noreturn]] static void onTerminate() {
    if (const std::exception_ptr error = std::current_exception()) {
        try {
            std::rethrow_exception(error);
        } catch (const std::exception &e) {
            put("\nExcepción sin atender: ");
            put(e.what());
        } catch (...) {
            put("\nExcepción sin atender");
        }
    }
    std::abort(); // de aquí sale la traza
}

QString ErrorLog::path() { return logPath; }

void ErrorLog::install(const QString &file, const QString &version) {
    logPath = file;
    if (QFile f(file); f.size() > MaxSize && f.open(QIODevice::ReadWrite)) { // se queda la mitad más reciente
        f.seek(f.size() - MaxSize / 2);
        const QByteArray recent = f.readAll();
        f.seek(0);
        f.resize(qMax<qint64>(0, f.write(recent)));
    }
#ifdef Q_OS_WIN
    fd = _wopen(reinterpret_cast<const wchar_t *>(file.utf16()), _O_WRONLY | _O_CREAT | _O_APPEND | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE);
#else
    fd = ::open(QFile::encodeName(file).constData(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
#endif
    const QByteArray start = QString("\n=== %1 OpenPOS %2, Qt %3, %4\n")
                                 .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"), version, qVersion(), QSysInfo::prettyProductName()).toUtf8();
    put(start.constData(), size_t(start.size()));
    previousHandler = qInstallMessageHandler(onMessage);
    std::set_terminate(onTerminate);
    catchCrashes();
}
