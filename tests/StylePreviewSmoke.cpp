#include "StylePreview.h"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>
#include <QUuid>
#include <QWidget>
#include <QPdfWriter>
#include <QPainter>
#include <iostream>
#include <windows.h>
int main(int argc, char **argv) {
  QApplication app(argc, argv);
  if (app.arguments().size() < 3)
    return 2;
  qputenv("NOCTURNE_ALLOW_TEST_PROFILE", "1");
  QTemporaryDir data(QDir::tempPath() + "/NocturnePreviewTest-" +
                     QUuid::createUuid().toString(QUuid::Id128) + "-XXXXXX");
  if (!data.isValid()) return 2;
  const auto isolated = QDir::toNativeSeparators(data.path()).toStdWString();
  if (!SetEnvironmentVariableW(L"TMP", isolated.c_str())
      || !SetEnvironmentVariableW(L"TEMP", isolated.c_str())
      || QDir(QDir::tempPath()) != QDir(data.path())) {
    std::cerr << "preview test cannot isolate its temporary directory\n";
    return 2;
  }
  QWidget host;
  host.setWindowFlag(Qt::FramelessWindowHint);
  host.resize(1300, 900);
  host.setAttribute(Qt::WA_NativeWindow);
  StylePreview preview(&host);
  preview.setGeometry(0, 0, 1300, 900);
  const auto native = reinterpret_cast<HWND>(preview.winId());
  bool ok = true, loaded = false;
  const bool pdf=app.arguments().contains("--pdf-only");
  const auto pdfPath=data.filePath("fixture.pdf");
  if(pdf){
    QPdfWriter writer(pdfPath);writer.setResolution(96);QPainter painter(&writer);
    painter.setPen(Qt::black);painter.setFont(QFont("Arial",24));painter.drawText(60,100,"Nocturne PDF reading test");
    painter.fillRect(60,180,480,180,QColor("#418fbb"));writer.newPage();
    painter.drawText(60,100,"Second page / read only");painter.end();
  }
  int results = 0;
  QString profile;
  HANDLE held = INVALID_HANDLE_VALUE;
  auto profiles = [&] {
    return QDir(data.path()).entryInfoList({"NocturneWebView-*"}, QDir::Dirs);
  };
  const QString output = app.arguments()[2];
  QDir().mkpath(output);
  auto check = [&](bool condition, const char *text) {
    if (!condition) {
      ok = false;
      std::cerr << text << std::endl;
    }
  };
  QElapsedTimer stopping;
  QTimer stopProbe;
  stopProbe.setTimerType(Qt::PreciseTimer);
  const int releaseBudgetMs = pdf ? 4500 : 1700;
  auto stopAndCheck = [&] {
    stopping.start();
    preview.stop();
    stopProbe.start(15);
  };
  QObject::connect(&stopProbe, &QTimer::timeout, &app, [&] {
    if (preview.running() && stopping.elapsed() < releaseBudgetMs) return;
    stopProbe.stop();
    std::cout << "PREVIEW stop_ms=" << stopping.elapsed() << " running=" << preview.running() << '\n';
    check(!preview.running(), pdf ? "PDF process releases on close" : "preview host stopped while app alive");
    app.exit(ok ? 0 : 1);
  });
  QObject::connect(&preview, &StylePreview::failed, &app,
                   [&](const QString &error) {
                     std::cerr << error.toStdString() << std::endl;
                     ok = false;
                     app.exit(1);
                   });
  QObject::connect(&preview, &StylePreview::loaded, &app, [&] {
    const auto active = profiles();
    if (active.size() != 1) {
      check(false, "expected one isolated preview cache");
      app.exit(1);
      return;
    }
    profile = active.first().absoluteFilePath();
    // Simulate a browser file that outlives the GUI event loop.
    const auto lockPath = QDir::toNativeSeparators(QDir(profile).filePath("held.tmp")).toStdWString();
    held = CreateFileW(lockPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
    check(held != INVALID_HANDLE_VALUE, "hold generated profile for delayed cleanup");
    loaded = true;
    QTimer::singleShot(pdf?1600:500, &app, [&] { preview.probe(); });
  });
  QObject::connect(
      &preview, &StylePreview::snapshotSaved, &app, [&](const QString &path) {
        const QString target =
            QDir(output).filePath(pdf?"pdf.png":results ? "narrow.png" : "wide.png");
        QFile source(path), file(target);
        if (source.open(QIODevice::ReadOnly) && file.open(QIODevice::WriteOnly))
          file.write(source.readAll());
      });
  QObject::connect(
      &preview, &StylePreview::probeResult, &app,
      [&](const QJsonObject &result) {
        if(pdf){
          check(result.value("kind").toString()=="pdf"&&result.value("embedded").toBool(),"PDF native viewer loaded the actual file");
          check(!IsWindowVisible(reinterpret_cast<HWND>(host.winId())),"PDF test stayed hidden");
          preview.capture();
          QTimer::singleShot(500, &app, stopAndCheck);
          return;
        }
        check(result.value("images").toBool(), "local images");
        check(result.value("grid").toBool(), "CSS grid");
        if (!results) {
          check(result.value("saved").toBool(), "favorite interaction");
          check(result.value("filtered").toBool(), "category filter");
          check(result.value("detail").toBool(), "details dialog");
          ++results;
          SetWindowPos(native, nullptr, 0, 0,
                       qRound(500 * preview.devicePixelRatioF()),
                       qRound(900 * preview.devicePixelRatioF()),
                       SWP_NOACTIVATE | SWP_NOZORDER);
          QTimer::singleShot(500, &app, [&] {
            preview.capture();
            preview.probe();
          });
        } else {
          check(result.value("width").toInt() <= 510, "narrow viewport");
          check(!IsWindowVisible(reinterpret_cast<HWND>(host.winId())),
                "test window stayed hidden");
          QTimer::singleShot(300, &app, stopAndCheck);
        }
      });
  const auto start = [&] {
    if (pdf) preview.startPdf(pdfPath, data.filePath("snapshot.png"));
    else preview.start(app.arguments()[1], "index.html", data.filePath("snapshot.png"));
  };
  start();
  start();
  preview.stop();
  QApplication::processEvents();
  check(!preview.running() && profiles().isEmpty(), "cancelled launches create no process or profile");
  start();
  QTimer::singleShot(25000, &app, [&] {
    check(false, "preview timeout");
    app.exit(1);
  });
  const int code = app.exec();
  preview.stop();
  const auto loopFinished = stopping.isValid() ? stopping.elapsed() : 0;
  if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
  const bool drained = QThreadPool::globalInstance()->waitForDone(14500);
  std::cout << "PREVIEW loop_ms=" << loopFinished << " cleanup_ms="
            << (stopping.isValid() ? stopping.elapsed() - loopFinished : 0)
            << " drained=" << drained << '\n';
  check(drained && !profile.isEmpty() && profiles().isEmpty(),
        "preview cache is reclaimed after the GUI event loop exits");
  check(loaded, "preview loaded");
  std::cout << (ok && code == 0 ? "Native embedded preview tests passed"
                                : "Native embedded preview tests failed")
            << std::endl;
  return ok && code == 0 ? 0 : 1;
}
