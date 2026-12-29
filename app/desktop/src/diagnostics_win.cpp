// Windows: a log of each run and the stack of a crash (diagnostics.h; macOS: diagnostics.mm).
#include "diagnostics.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace {
HANDLE g_log = INVALID_HANDLE_VALUE;   // others may read it, not delete it: so it tells that its run goes on
std::mutex g_mu;
QtMessageHandler g_before = nullptr;
constexpr LONGLONG kLargest = 8 << 20;
QString g_folder;

void say(const char* s, size_t n) { DWORD done; if (g_log != INVALID_HANDLE_VALUE) WriteFile(g_log, s, DWORD(n), &done, nullptr); }
void say(const char* s) { say(s, strlen(s)); }
void put(const QByteArray& line) {
  std::lock_guard<std::mutex> l(g_mu);
  LARGE_INTEGER size;
  if (GetFileSizeEx(g_log, &size) && size.QuadPart > kLargest) { SetFilePointer(g_log, 0, nullptr, FILE_BEGIN); SetEndOfFile(g_log); say("(the log was full and starts again here)\n"); }
  say(line.constData(), size_t(line.size()));
}
void message(QtMsgType type, const QMessageLogContext& c, const QString& text) {
  const char* kind = type == QtWarningMsg ? "warning: " : type == QtCriticalMsg ? "error: " : type == QtFatalMsg ? "fatal: " : "";
  put(QDateTime::currentDateTime().toString("HH:mm:ss.zzz ").toLatin1() + kind + text.toUtf8() + '\n');
  if (g_before) g_before(type, c, text);
}

// ---- The crash: the stack as <module>+<offset>, written without taking memory (the heap may be what broke). The names
// come from the .pdb of that build (its stamp is in the log's first line): llvm-symbolizer --obj=boxtube.exe --relative-address 0x<offset>.

void crashed(DWORD code, const void* at, CONTEXT c) {
  static std::atomic<bool> once{false};
  if (once.exchange(true)) return;
  char b[MAX_PATH + 96];
  snprintf(b, sizeof b, "\n==== CRASH: %s 0x%08lx, address %p, thread %lu\nstack:\n",
           code == EXCEPTION_ACCESS_VIOLATION ? "bad address," : code == EXCEPTION_STACK_OVERFLOW ? "stack used up," : code ? "exception" : "stopped by itself (abort),", code, at, GetCurrentThreadId());
  say(b);
  for (int i = 0; i < 64 && c.Rip; i++) {
    HMODULE m = nullptr; char path[MAX_PATH] = "?";
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)c.Rip, &m);
    if (m) GetModuleFileNameA(m, path, sizeof path);
    const char* name = strrchr(path, '\\');
    snprintf(b, sizeof b, "  %s+0x%llx\n", name ? name + 1 : path, (unsigned long long)(c.Rip - (DWORD64)m));
    say(b);
    DWORD64 base = 0, frame = 0; void* data = nullptr;
    if (PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr)) RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
    else if (i == 0) {   // no entry: a function without a frame, or a call to nowhere; the way back is on top of the stack
      SIZE_T got = 0; DWORD64 back = 0;
      if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)c.Rsp, &back, sizeof back, &got)) break;
      c.Rip = back; c.Rsp += 8;
    } else break;
  }
  say("====\n");
  FlushFileBuffers(g_log);
}
LONG WINAPI onException(EXCEPTION_POINTERS* e) {
  crashed(e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress, *e->ContextRecord);
  return EXCEPTION_CONTINUE_SEARCH;   // Windows' own report still follows
}
void onAbort(int) { CONTEXT c; RtlCaptureContext(&c); crashed(0, (void*)c.Rip, c); }

void lastRuns(const QString& folder, const QString& mine) {
  int kept = 0;
  for (const QFileInfo& f : QDir(folder).entryInfoList({"BoxTube-*.log"}, QDir::Files, QDir::Name | QDir::Reversed)) {   // newest first
    if (f.filePath() == mine) continue;
    HANDLE h = CreateFileW((LPCWSTR)QDir::toNativeSeparators(f.filePath()).utf16(), GENERIC_READ | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) continue;   // still running
    CloseHandle(h);
    if (++kept > 9) { QFile::remove(f.filePath()); continue; }
    QFile l(f.filePath());
    if (kept > 1 || !l.open(QIODevice::ReadOnly)) continue;
    l.seek(std::max<qint64>(0, l.size() - 20000));
    const QByteArray end = l.readAll();
    if (!end.contains("closed normally"))
      qWarning("the last run %s: %s", end.contains("==== CRASH") ? "crashed" : "ended without closing (killed, or a crash that left no trace)", qPrintable(f.filePath()));
  }
}
}

void diagnosticsStart(const QString& folder) {
  QDir().mkpath(folder);
  g_folder = folder;
  const QString mine = folder + QDateTime::currentDateTime().toString("/BoxTube-yyyyMMdd-HHmmss-") + QString::number(GetCurrentProcessId()) + ".log";
  g_log = CreateFileW((LPCWSTR)QDir::toNativeSeparators(mine).utf16(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (g_log == INVALID_HANDLE_VALUE) { qWarning("no log can be written in %s", qPrintable(folder)); return; }
  const auto* exe = (const char*)GetModuleHandleW(nullptr);
  const auto* nt = (const IMAGE_NT_HEADERS*)(exe + ((const IMAGE_DOS_HEADER*)exe)->e_lfanew);
  put("BoxTube " BOXTUBE_VERSION ", build " + QByteArray::number(uint(nt->FileHeader.TimeDateStamp), 16) + "\n" + QDateTime::currentDateTime().toString(Qt::ISODate).toLatin1()
      + ", " + QSysInfo::prettyProductName().toUtf8() + " (" + QSysInfo::kernelVersion().toLatin1() + "), " + qgetenv("PROCESSOR_IDENTIFIER") + "\n");
  g_before = qInstallMessageHandler(message);
  SetUnhandledExceptionFilter(onException);
  std::signal(SIGABRT, onAbort);   // qFatal, a failed assertion, an uncaught C++ exception
  ULONG room = 32 << 10; SetThreadStackGuarantee(&room);   // main thread: also when its stack is used up
  lastRuns(folder, mine);
  if (const char* how = getenv("BOXTUBE_TEST_CRASH")) {   // test hook: a crash 5 s from now, on the main thread or another
    const std::string h = how;
    QTimer::singleShot(5000, [h] { auto now = [h] { if (h == "abort") abort(); *(volatile int*)8 = 1; }; if (h == "thread") std::thread(now).detach(); else now(); });
  }
}
void diagnosticsEnd() { put("closed normally\n"); }

namespace {
QString zipLogs(const QString& target) {   // why not, or nothing
  QTemporaryDir temp;
  const QString name = QFileInfo(target).completeBaseName(), copy = temp.path() + '/' + name;
  if (!temp.isValid() || !QDir().mkpath(copy)) return Logs::tr("no temporary folder");
  QStringList parts = QDir::homePath().split('/');   // C:\Users\<name>, with either slash, also doubled as in JSON
  for (QString& p : parts) p = QRegularExpression::escape(p);
  const QRegularExpression home(parts.join("[\\\\/]+") + "(?=[\\\\/\\s\"']|$)", QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
  int n = 0;
  for (const QFileInfo& f : QDir(g_folder).entryInfoList({"BoxTube-*.log"}, QDir::Files)) {
    QFile from(f.filePath()), to(copy + '/' + f.fileName());
    if (!from.open(QIODevice::ReadOnly) || !to.open(QIODevice::WriteOnly)) continue;
    const QByteArray text = QString::fromUtf8(from.readAll()).replace(home, "~").toUtf8();
    if (to.write(text) == text.size() && to.flush()) n++;
  }
  if (!n) return Logs::tr("there are none in %1").arg(QDir::toNativeSeparators(g_folder));
  QProcess zip;   // Windows' own tar (since Windows 10 1803) writes zips too
  zip.start(qEnvironmentVariable("SystemRoot") + "/System32/tar.exe", {"-a", "-c", "-f", temp.path() + "/logs.zip", "-C", temp.path(), name});
  if (!zip.waitForFinished(60000) || zip.exitStatus() != QProcess::NormalExit || zip.exitCode()) return QString::fromLocal8Bit(zip.readAllStandardError()).trimmed() + Logs::tr(" (making the zip failed)");
  QFile done(temp.path() + "/logs.zip"), out(target);   // written whole, then in place of what the name had: the person agreed to that in the dialog
  if (!done.open(QIODevice::ReadOnly)) return done.errorString();
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return out.errorString();
  const QByteArray bytes = done.readAll();
  return out.write(bytes) == bytes.size() && out.flush() ? QString() : out.errorString();
}
}

QUrl Logs::suggestedFile() const {
  return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + QDateTime::currentDateTime().toString("/'BoxTube-logs'-yyyyMMdd-HHmm.'zip'"));
}

void Logs::save(const QUrl& file) {
  QPointer<Logs> self(this);
  std::thread([self, target = file.toLocalFile()] {
    const QString why = zipLogs(target);
    if (!why.isEmpty()) qWarning("logs not saved: %s", qPrintable(why)); else qInfo("logs saved");
    QMetaObject::invokeMethod(qApp, [self, why, target] {
      if (!why.isEmpty()) { if (self) emit self->failed(why); return; }
      QProcess p;   // shown in Explorer (quoted as in Downloads::showFile)
      p.setProgram(QStringLiteral("explorer.exe"));
      p.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(target)));
      p.startDetached();
    }, Qt::QueuedConnection);
  }).detach();
}
