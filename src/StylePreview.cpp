#include "StylePreview.h"
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <utility>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
void cleanupProfile(const QString &path, quint32 browserPid = 0) {
  if (path.isEmpty() ||
      QFileInfo(path).absolutePath().compare(QDir::tempPath(),
                                             Qt::CaseInsensitive) != 0 ||
      !QFileInfo(path).fileName().startsWith("NocturneWebView-"))
    return;
  // The browser can still hold profile files after the host has stopped.
  // Finish retries off the UI thread, even after the GUI event loop exits.
  // Only this instance's private directory is eligible, never a temp scan.
  QThreadPool::globalInstance()->start([path, browserPid] {
#ifdef Q_OS_WIN
    // WebView2 flushes browser state after the preview host has exited.
    // Synchronization only: never terminate or manipulate the browser.
    if (browserPid) {
      if (HANDLE browser = OpenProcess(SYNCHRONIZE, FALSE, browserPid)) {
        WaitForSingleObject(browser, 8000);
        CloseHandle(browser);
      }
    }
#else
    Q_UNUSED(browserPid)
#endif
    for (int attempt = 0; attempt <= 10; ++attempt) {
      if (attempt) QThread::msleep(500);
      const QFileInfo profile(path);
      if (!profile.isDir() || profile.isSymLink() || profile.isJunction())
        return;
      if (QDir(path).removeRecursively()) return;
    }
    qWarning("A WebView cache directory is still in use after cleanup retries.");
  }, -1);
}
} // namespace

StylePreview::StylePreview(QWidget *parent) : QWidget(parent) {
  setObjectName("styleWebPreview");
  setAttribute(Qt::WA_NativeWindow);
  setMinimumSize(320, 240);
  connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
    m_pending += m_process.readAllStandardOutput();
    while (m_pending.contains('\n')) {
      const auto line = m_pending.left(m_pending.indexOf('\n'));
      m_pending.remove(0, line.size() + 1);
      const auto v = QJsonDocument::fromJson(line).object();
      const auto event = v.value("event").toString();
      if (event == "ready") {
        m_browserPid = quint32(v.value("browserPid").toInteger());
        emit loaded();
      } else if (event == "error")
        emit failed(v.value("message").toString());
      else if (event == "snapshot")
        emit snapshotSaved(v.value("path").toString());
      else if (event == "probe")
        emit probeResult(v.value("result").toObject());
    }
    if (m_pending.size() > 64 * 1024) {
      m_pending.clear();
      emit failed(QStringLiteral("网页预览返回了无效信息。"));
      stop();
    }
  });
  connect(&m_process, &QProcess::errorOccurred, this,
          [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
              cleanupProfile(std::exchange(m_cache, {}));
              emit failed(
                  QStringLiteral("预览辅助程序无法启动，请检查分发包。"));
            }
          });
  connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
          this, [this](int code, QProcess::ExitStatus status) {
            cleanupProfile(std::exchange(m_cache, {}), std::exchange(m_browserPid, 0));
            m_stopping = false;
            if (code || status == QProcess::CrashExit)
              emit failed(
                  QStringLiteral("网页预览异常停止（%1）：%2")
                      .arg(code)
                      .arg(QString::fromUtf8(m_process.readAllStandardError())
                               .right(500)));
            if (std::exchange(m_restart, false)) requestLaunch();
          });
}
StylePreview::~StylePreview() {
  m_restart = false;
  stop();
  if (running()) {
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(&m_process,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished), &loop,
            &QEventLoop::quit);
    timeout.start(3500);
    loop.exec();
    if (running()) {
      m_process.kill();
      m_process.waitForFinished(500);
    }
  }
}
bool StylePreview::running() const {
  return m_process.state() != QProcess::NotRunning;
}
void StylePreview::start(const QString &root, const QString &entry,
                         const QString &snapshot) {
  m_pdf=false;
  m_root = root;
  m_entry = entry;
  m_snapshot = snapshot;
  requestLaunch();
}
void StylePreview::startPdf(const QString& file,const QString& snapshot) {
  const QFileInfo info(file);
  m_pdf = true;
  m_root = info.absolutePath();
  m_entry = info.fileName();
  m_snapshot = snapshot;
  requestLaunch();
}
void StylePreview::requestLaunch() {
  if (running()) {
    stop();
    m_restart = true;
    return;
  }
  // A single tab switch can select, reload and then suspend a project.
  // Only start the last requested preview when control returns to Qt.
  if (m_restart) return;
  m_restart = true;
  QTimer::singleShot(0, this, [this] {
    if (m_restart && !running()) {
      m_restart = false;
      launch();
    }
  });
}
void StylePreview::launch() {
  m_pending.clear();
  m_browserPid = 0;
  m_stopping = false;
  QTemporaryDir profile(QDir::tempPath() + "/NocturneWebView-XXXXXX");
  if (!profile.isValid()) {
    emit failed(QStringLiteral("无法建立预览缓存目录。"));
    return;
  }
  profile.setAutoRemove(false);
  m_cache = profile.path();
  // Cleanup belongs to this generated profile only; retry after the browser
  // process exits.
  auto environment = QProcessEnvironment::systemEnvironment();
  environment.remove("QT_QPA_PLATFORM");
  m_process.setProcessEnvironment(environment);
  QStringList arguments{"--root", m_root, "--entry", m_entry, "--parent",
                   QString::number(qulonglong(winId())), "--owner",
                   QString::number(QCoreApplication::applicationPid()),
                   "--profile", m_cache, "--snapshot", m_snapshot};
  if(m_pdf)arguments.append("--pdf");
  m_process.start(QCoreApplication::applicationDirPath()+"/NocturnePreview.exe",arguments);
}
void StylePreview::stop() {
  m_restart = false;
  if (!running() || m_stopping)
    return;
  m_stopping = true;
  m_process.write("stop\n");
  m_process.closeWriteChannel();
  const auto pid = m_process.processId();
  QTimer::singleShot(3500, this, [this, pid] {
    if (m_stopping && m_process.processId() == pid && running())
      m_process.kill();
  });
}
void StylePreview::capture() {
  if (running())
    m_process.write("capture\n");
}
void StylePreview::probe() {
  if (running() &&
      qEnvironmentVariableIntValue("NOCTURNE_ALLOW_TEST_PROFILE") == 1)
    m_process.write("probe\n");
}
