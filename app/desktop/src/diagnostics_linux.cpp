#include "diagnostics.h"
#include "showfile_linux.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <cstring>
#include <execinfo.h>
#include <fcntl.h>
#include <link.h>
#include <private/qzipwriter_p.h>
#include <pthread.h>
#include <signal.h>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <ucontext.h>
#include <unistd.h>

namespace {
int g_log = -1;
pthread_t g_main;
QtMessageHandler g_before = nullptr;
constexpr off_t kLargest = 8 << 20;
QString g_folder;

void out(const char* p, size_t n) { while (n) { const ssize_t w = write(g_log, p, n); if (w <= 0) return; p += w; n -= size_t(w); } }
void put(const QByteArray& line) {   // one write a line: threads do not mix theirs
  if (g_log < 0) return;
  struct stat st;
  if (!fstat(g_log, &st) && st.st_size > kLargest && !ftruncate(g_log, 0)) out("(the log was full and starts again here)\n", 41);
  out(line.constData(), size_t(line.size()));
}
void message(QtMsgType type, const QMessageLogContext& c, const QString& text) {
  const char* kind = type == QtWarningMsg ? "warning: " : type == QtCriticalMsg ? "error: " : type == QtFatalMsg ? "fatal: " : "";
  put(QDateTime::currentDateTime().toString("HH:mm:ss.zzz ").toLatin1() + kind + text.toUtf8() + '\n');
  if (g_before) g_before(type, c, text);
}

// ---- The crash. Only what is safe inside a signal handler, up to the names of the functions, which come last.

void say(const char* s) { out(s, strlen(s)); }
void hex(uint64_t v) { char b[19] = "0x"; for (int i = 0; i < 16; i++) b[2 + i] = "0123456789abcdef"[v >> (60 - 4 * i) & 15]; b[18] = 0; say(b); }
const char* nameOf(int sig) {
  switch (sig) { case SIGSEGV: return "SIGSEGV (bad address)"; case SIGBUS: return "SIGBUS (bad address)"; case SIGILL: return "SIGILL"; case SIGFPE: return "SIGFPE"; case SIGTRAP: return "SIGTRAP"; default: return "SIGABRT (stopped by itself)"; }
}
void crashed(int sig, siginfo_t* info, void* context) {   // SA_RESETHAND: a second crash in here is the system's to report
  if (g_log >= 0) {
    uint64_t pc = 0;
#if defined(__x86_64__)
    pc = uint64_t(static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RIP]);
#elif defined(__aarch64__)
    pc = static_cast<ucontext_t*>(context)->uc_mcontext.pc;
#else
    (void)context;
#endif
    char thread[32] = ""; pthread_getname_np(pthread_self(), thread, sizeof thread);
    say("\n==== CRASH: "); say(nameOf(sig)); say(", address "); hex(info->si_code == SI_TKILL || info->si_code == SI_USER ? 0 : uint64_t(info->si_addr));
    say(", thread "); say(pthread_equal(pthread_self(), g_main) ? "main" : *thread ? thread : "without a name");
    say("\nat "); hex(pc); say("\n"); fsync(g_log);
    alarm(5);   // unwinding and finding the names can wait for a lock the crash left taken: then this ends it
    void* at[64]; const int n = backtrace(at, 64);
    say("addresses:"); for (int i = 0; i < n; i++) { say(i % 4 ? " " : "\n  "); hex(uint64_t(at[i])); }
    say("\nstack (this handler's own frames first):\n"); fsync(g_log);
    backtrace_symbols_fd(at, n, g_log);
    alarm(0);
    say("==== (all threads: the system's own report, where it keeps core dumps, beside this log at the next start)\n"); fsync(g_log);
  }
  if (sig == SIGABRT || info->si_code <= 0) raise(sig);   // the others happen again on return, and the system keeps its core dump
}
void catchCrashes() {
  static char stack[64 << 10]; stack_t s = {}; s.ss_sp = stack; s.ss_size = sizeof stack; sigaltstack(&s, nullptr);   // main thread: also when its stack is used up
  void* warm[2]; backtrace(warm, 2);   // (loads what it needs, which a crash could not)
  struct sigaction a = {}; a.sa_sigaction = crashed; a.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND; sigemptyset(&a.sa_mask);
  for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT}) sigaction(sig, &a, nullptr);
}

// ---- The start

struct Program { QByteArray build = "?"; uint64_t base = 0; };   // the build's own number, to find the program a trace belongs to
Program program() {
  Program p;
  dl_iterate_phdr([](dl_phdr_info* i, size_t, void* u) {   // the program itself comes first
    auto& p = *static_cast<Program*>(u); p.base = i->dlpi_addr;
    for (int k = 0; k < i->dlpi_phnum; k++) {
      if (i->dlpi_phdr[k].p_type != PT_NOTE) continue;
      const char* at = reinterpret_cast<const char*>(i->dlpi_addr + i->dlpi_phdr[k].p_vaddr); const char* end = at + i->dlpi_phdr[k].p_memsz;
      while (at + sizeof(ElfW(Nhdr)) <= end) {
        const auto* n = reinterpret_cast<const ElfW(Nhdr)*>(at); const char* name = at + sizeof *n; const char* desc = name + ((n->n_namesz + 3) & ~3u);
        if (n->n_type == NT_GNU_BUILD_ID && n->n_namesz == 4 && !memcmp(name, "GNU", 4)) p.build = QByteArray(desc, n->n_descsz).toHex();
        at = desc + ((n->n_descsz + 3) & ~3u);
      }
    }
    return 1;
  }, &p);
  return p;
}
QByteArray processor() {
  QFile f("/proc/cpuinfo");
  if (f.open(QIODevice::ReadOnly)) for (const QByteArray& l : f.readAll().split('\n')) if (l.startsWith("model name")) return l.mid(l.indexOf(':') + 1).trimmed();
  return QSysInfo::currentCpuArchitecture().toLatin1();
}

// systemd's report on a run that crashed (it has every thread), beside its log. Other systems keep none that can be read.
bool fetchReport(const QString& folder, qint64 pid) {
  const QString to = folder + "/crash-" + QString::number(pid) + ".txt";
  if (QFileInfo::exists(to)) return true;
  const QString tool = QStandardPaths::findExecutable("coredumpctl");
  if (tool.isEmpty()) return true;
  auto* p = new QProcess(qApp);
  QObject::connect(p, &QProcess::finished, p, [p, to](int code) {
    const QByteArray text = p->readAllStandardOutput(); QFile f(to);
    if (code == 0 && !text.isEmpty() && f.open(QIODevice::WriteOnly) && f.write(text) == text.size()) qWarning("the system's report on that run: %s", qPrintable(to));
    p->deleteLater();
  });
  QObject::connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
  p->start(tool, {"info", "-1", "--no-pager", QString::number(pid)});
  return false;
}

void lastRuns(const QString& folder, const QString& mine) {
  const QFileInfoList logs = QDir(folder).entryInfoList({"BoxTube-*.log"}, QDir::Files, QDir::Name | QDir::Reversed);   // newest first
  int kept = 0;
  for (const QFileInfo& f : logs) {
    if (f.filePath() == mine) continue;
    const qint64 pid = f.completeBaseName().section('-', -1).toLongLong();
    if (pid > 0 && !kill(pid_t(pid), 0) && QFileInfo(QString("/proc/%1/exe").arg(pid)).symLinkTarget() == QCoreApplication::applicationFilePath()) continue;   // still running
    if (++kept > 9) { QFile::remove(f.filePath()); continue; }
    if (kept > 1) continue;
    QFile l(f.filePath());
    if (!l.open(QIODevice::ReadOnly)) continue;
    l.seek(std::max<qint64>(0, l.size() - 20000));
    const QByteArray end = l.readAll();
    if (end.contains("closed normally")) continue;
    const bool crash = end.contains("==== CRASH");
    qWarning("the last run %s: %s", crash ? "crashed" : "ended without closing (killed, or a crash that left no trace)", qPrintable(f.filePath()));
    if (crash && !fetchReport(folder, pid)) QTimer::singleShot(20000, qApp, [folder, pid] { fetchReport(folder, pid); });   // the system may still be writing it
  }
  const QFileInfoList reports = QDir(folder).entryInfoList({"crash-*.txt"}, QDir::Files, QDir::Time);
  for (int i = 10; i < reports.size(); i++) QFile::remove(reports[i].filePath());
}
}

void diagnosticsStart(const QString& folder) {
  g_main = pthread_self();
  QDir().mkpath(folder);
  g_folder = folder;
  const QString mine = folder + QDateTime::currentDateTime().toString("/BoxTube-yyyyMMdd-HHmmss-") + QString::number(getpid()) + ".log";
  g_log = open(QFile::encodeName(mine).constData(), O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0600);
  if (g_log < 0) { qWarning("no log can be written in %s", qPrintable(folder)); return; }
  const Program p = program();
  put("BoxTube " BOXTUBE_VERSION ", build " + p.build + ", loaded at 0x" + QByteArray::number(qulonglong(p.base), 16) + "\n" + QDateTime::currentDateTime().toString(Qt::ISODate).toLatin1() + ", "
      + QSysInfo::prettyProductName().toUtf8() + " (" + QSysInfo::kernelVersion().toLatin1() + "), " + qgetenv("XDG_CURRENT_DESKTOP") + ", Qt " + qVersion() + ", " + processor() + "\n");
  g_before = qInstallMessageHandler(message);
  catchCrashes();
  lastRuns(folder, mine);
  if (const char* how = getenv("BOXTUBE_TEST_CRASH")) {   // test hook: a crash 5 s from now, on the main thread or another
    const std::string h = how;
    QTimer::singleShot(5000, qApp, [h] { auto now = [h] { if (h == "abort") abort(); *reinterpret_cast<volatile int*>(8) = 1; }; if (h == "thread") std::thread([now] { pthread_setname_np(pthread_self(), "test thread"); now(); }).detach(); else now(); });
  }
}
void diagnosticsEnd() { put("closed normally\n"); }

namespace {
QString zipLogs(const QString& target) {   // why not, or nothing
  const QString name = QFileInfo(target).completeBaseName();
  const QString home = QRegularExpression::escape(QDir::homePath()); const QRegularExpression inHome(home + "(?=[/\\s\"']|$)", QRegularExpression::MultilineOption);
  QFile file(target + ".part");   // written whole, then in place of what the name had: the person agreed to that in the dialog
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return file.errorString();
  int n = 0;
  bool good;
  {
    QZipWriter zip(&file);
    for (const QFileInfo& f : QDir(g_folder).entryInfoList({"BoxTube-*.log", "crash-*.txt"}, QDir::Files)) {
      QFile from(f.filePath());
      if (!from.open(QIODevice::ReadOnly)) continue;
      zip.addFile(name + '/' + f.fileName(), QString::fromUtf8(from.readAll()).replace(inHome, "~").toUtf8());
      n++;
    }
    zip.close();
    good = zip.status() == QZipWriter::NoError;
  }
  good = file.flush() && good; file.close();
  if (!n || !good) { const QString why = n ? file.errorString() : Logs::tr("there are none in %1").arg(g_folder); file.remove(); return why; }
  if (rename(QFile::encodeName(file.fileName()).constData(), QFile::encodeName(target).constData())) { const QString why = QString::fromLocal8Bit(strerror(errno)); file.remove(); return why; }
  return QString();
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
      if (why.isEmpty()) showInFolder(target); else if (self) emit self->failed(why);
    }, Qt::QueuedConnection);
  }).detach();
}
