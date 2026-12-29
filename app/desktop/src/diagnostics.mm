#include "diagnostics.h"
#import <Foundation/Foundation.h>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTimer>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include <string>
#include <thread>
#include "decoderfreeze.h"

namespace {
int g_log = -1;
QtMessageHandler g_before = nullptr;
constexpr off_t kLargest = 8 << 20;
QString g_folder;

void put(const QByteArray& line) {   // one write a line: threads do not mix theirs
  if (g_log < 0) return;
  struct stat st;
  if (!fstat(g_log, &st) && st.st_size > kLargest) { ftruncate(g_log, 0); (void)write(g_log, "(the log was full and starts again here)\n", 41); }
  (void)write(g_log, line.constData(), size_t(line.size()));
}
void message(QtMsgType type, const QMessageLogContext& c, const QString& text) {
  const char* kind = type == QtWarningMsg ? "warning: " : type == QtCriticalMsg ? "error: " : type == QtFatalMsg ? "fatal: " : "";
  put(QDateTime::currentDateTime().toString("HH:mm:ss.zzz ").toLatin1() + kind + text.toUtf8() + '\n');
  if (g_before) g_before(type, c, text);
}

// ---- The crash. Only what is safe inside a signal handler, up to the names of the functions, which come last.

void say(const char* s) { (void)write(g_log, s, strlen(s)); }
void hex(uint64_t v) { char b[19] = "0x"; for (int i = 0; i < 16; i++) b[2 + i] = "0123456789abcdef"[v >> (60 - 4 * i) & 15]; b[18] = 0; say(b); }
const char* nameOf(int sig) {
  switch (sig) { case SIGSEGV: return "SIGSEGV (bad address)"; case SIGBUS: return "SIGBUS (bad address)"; case SIGILL: return "SIGILL"; case SIGFPE: return "SIGFPE"; case SIGTRAP: return "SIGTRAP"; default: return "SIGABRT (stopped by itself)"; }
}
void crashed(int sig, siginfo_t* info, void* context) {   // SA_RESETHAND: a second crash in here is macOS's to report
  if (g_log >= 0) {
    void* at[64]; int n = 0; uint64_t pc = 0, fp = 0, link = 0;
    if (const auto* m = ((ucontext_t*)context)->uc_mcontext) {
#if defined(__arm64__)
      pc = __darwin_arm_thread_state64_get_pc(m->__ss); fp = __darwin_arm_thread_state64_get_fp(m->__ss); link = __darwin_arm_thread_state64_get_lr(m->__ss);
#else
      pc = m->__ss.__rip; fp = m->__ss.__rbp;
#endif
    }
    auto add = [&](uint64_t a) { if ((a &= 0x00007fffffffffffull) && n < 64) at[n++] = (void*)a; };   // (Apple Silicon signs addresses in the high bits)
    add(pc); add(link);
    const uint64_t top = (uint64_t)pthread_get_stackaddr_np(pthread_self()), low = top - pthread_get_stacksize_np(pthread_self());
    while (n < 64 && fp >= low && fp + 16 <= top && !(fp & 7)) { const uint64_t* f = (const uint64_t*)fp; add(f[1]); if (f[0] <= fp) break; fp = f[0]; }
    char thread[64] = ""; pthread_getname_np(pthread_self(), thread, sizeof thread);
    say("\n==== CRASH: "); say(nameOf(sig)); say(", address "); hex((uint64_t)info->si_addr);
    say(", thread "); say(pthread_main_np() ? "main" : *thread ? thread : "without a name");
    say("\naddresses:"); for (int i = 0; i < n; i++) { say(i % 4 ? " " : "\n  "); hex((uint64_t)at[i]); }
    say("\nstack:\n"); fsync(g_log);
    alarm(5);   // finding the names can wait for a lock the crash left taken: then this ends it
    backtrace_symbols_fd(at, n, g_log);
    alarm(0);
    say("==== (all threads: macOS's own report, copied beside this log at the next start)\n"); fsync(g_log);
  }
  if (sig == SIGABRT || info->si_code == 0 || info->si_code == SI_USER) raise(sig);   // the others happen again on return, and macOS writes its report
}
void catchCrashes() {
  static char stack[64 << 10]; stack_t s = {}; s.ss_sp = stack; s.ss_size = sizeof stack; sigaltstack(&s, nullptr);   // main thread: also when its stack is used up
  void* warm[2]; backtrace(warm, 2);
  struct sigaction a = {}; a.sa_sigaction = crashed; a.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND; sigemptyset(&a.sa_mask);
  for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT}) sigaction(sig, &a, nullptr);
}

// ---- The start

QByteArray fact(const char* name) { char b[256] = ""; size_t n = sizeof b - 1; return sysctlbyname(name, b, &n, nullptr, 0) ? QByteArray("?") : QByteArray(b); }
QByteArray buildId() {   // the build's own number, to find the program a trace belongs to
  const auto* h = (const mach_header_64*)_dyld_get_image_header(0); const auto* c = (const load_command*)(h + 1);
  for (uint32_t i = 0; i < h->ncmds; i++, c = (const load_command*)((const char*)c + c->cmdsize)) if (c->cmd == LC_UUID) return QByteArray((const char*)((const uuid_command*)c)->uuid, 16).toHex();
  return "?";
}

// macOS's report on a run that crashed (it has every thread), beside its log. macOS removes its own after a while.
bool fetchReport(const QString& folder, qint64 pid) {
  const QString reports = QDir::homePath() + "/Library/Logs/DiagnosticReports";
  for (const QString& dir : {reports, reports + "/Retired"})
    for (const QFileInfo& f : QDir(dir).entryInfoList({"BoxTube-*.ips"}, QDir::Files, QDir::Time)) {
      QFile r(f.filePath());
      if (!r.open(QIODevice::ReadOnly) || !QRegularExpression(QString("\"pid\"\\s*:\\s*%1\\b").arg(pid)).match(QString::fromUtf8(r.readAll())).hasMatch()) continue;
      const QString to = folder + "/crash-" + f.fileName();
      if (QFileInfo::exists(to) || QFile::copy(f.filePath(), to)) { qWarning("macOS's report on that run: %s", qPrintable(to)); return true; }
    }
  return false;
}

void lastRuns(const QString& folder, const QString& mine) {
  const QFileInfoList logs = QDir(folder).entryInfoList({"BoxTube-*.log"}, QDir::Files, QDir::Name | QDir::Reversed);   // newest first
  int kept = 0;
  for (const QFileInfo& f : logs) {
    if (f.filePath() == mine) continue;
    const qint64 pid = f.completeBaseName().section('-', -1).toLongLong();
    if (pid > 0 && !kill(pid_t(pid), 0)) continue;   // still running
    if (++kept > 9) { QFile::remove(f.filePath()); continue; }
    if (kept > 1) continue;
    QFile l(f.filePath());
    if (!l.open(QIODevice::ReadOnly)) continue;
    l.seek(std::max<qint64>(0, l.size() - 20000));
    const QByteArray end = l.readAll();
    if (end.contains("closed normally")) continue;
    const bool crash = end.contains("==== CRASH");
    qWarning("the last run %s: %s", crash ? "crashed" : "ended without closing (killed, or a crash that left no trace)", qPrintable(f.filePath()));
    if (!fetchReport(folder, pid)) QTimer::singleShot(20000, [folder, pid] { fetchReport(folder, pid); });   // macOS may still be writing it
  }
  const QFileInfoList reports = QDir(folder).entryInfoList({"crash-*.ips"}, QDir::Files, QDir::Time);
  for (int i = 10; i < reports.size(); i++) QFile::remove(reports[i].filePath());
}
}

void diagnosticsStart(const QString& folder) {
  QDir().mkpath(folder);
  g_folder = folder;
  const QString mine = folder + QDateTime::currentDateTime().toString("/BoxTube-yyyyMMdd-HHmmss-") + QString::number(getpid()) + ".log";
  g_log = open(QFile::encodeName(mine).constData(), O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0600);
  if (g_log < 0) { qWarning("no log can be written in %s", qPrintable(folder)); return; }
  put("BoxTube " + QByteArray([[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"] UTF8String] ?: "?") + ", build " + buildId() + ", loaded at 0x" + QByteArray::number(qulonglong(_dyld_get_image_header(0)), 16)
      + "\n" + QDateTime::currentDateTime().toString(Qt::ISODate).toLatin1() + ", macOS " + fact("kern.osproductversion") + " (" + fact("kern.osversion") + "), " + fact("hw.model") + ", " + fact("machdep.cpu.brand_string") + "\n");
  g_before = qInstallMessageHandler(message);
  nativeLog = [](const char* line) { qWarning("%s", line); };
  nativeFreezeFolder = QFile::encodeName(folder).toStdString();
  catchCrashes();
  lastRuns(folder, mine);
  if (const char* how = getenv("BOXTUBE_TEST_CRASH")) {   // test hook: a crash 5 s from now, on the main thread or another
    const std::string h = how;
    QTimer::singleShot(5000, [h] { auto now = [h] { if (h == "abort") abort(); *(volatile int*)8 = 1; }; if (h == "thread") std::thread([now] { pthread_setname_np("test thread"); now(); }).detach(); else now(); });
  }
}
void diagnosticsEnd() { put("closed normally\n"); }

namespace {
QString zipLogs(const QString& target) {   // why not, or nothing
  QTemporaryDir temp;
  const QString name = QFileInfo(target).completeBaseName(), copy = temp.path() + '/' + name;
  if (!temp.isValid() || !QDir().mkpath(copy)) return Logs::tr("no temporary folder");
  const QByteArray home = QFile::encodeName(QDir::homePath());
  int n = 0;
  for (const QFileInfo& f : QDir(g_folder).entryInfoList({"*.log", "*.txt", "*.ips"}, QDir::Files)) {
    QFile from(f.filePath()), to(copy + '/' + f.fileName());
    if (!from.open(QIODevice::ReadOnly) || !to.open(QIODevice::WriteOnly)) continue;
    const QByteArray text = from.readAll().replace(home, "~");
    if (to.write(text) == text.size() && to.flush()) n++;
  }
  if (!n) return Logs::tr("there are none in %1").arg(g_folder);
  QProcess zip;
  zip.start("/usr/bin/ditto", {"-c", "-k", "--norsrc", "--keepParent", copy, temp.path() + "/logs.zip"});
  if (!zip.waitForFinished(60000) || zip.exitStatus() != QProcess::NormalExit || zip.exitCode()) return QString::fromUtf8(zip.readAllStandardError()).trimmed() + Logs::tr(" (making the zip failed)");
  QFile done(temp.path() + "/logs.zip"), out(target);   // written whole, then in place of what the name had: the person agreed to that in the dialog
  if (!done.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return out.errorString();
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
    if (why.isEmpty()) { qInfo("logs saved"); QProcess::startDetached("/usr/bin/open", {"-R", target}); return; }
    qWarning("logs not saved: %s", qPrintable(why));
    QMetaObject::invokeMethod(qApp, [self, why] { if (self) emit self->failed(why); }, Qt::QueuedConnection);
  }).detach();
}
