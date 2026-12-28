#pragma once
#include <QJsonObject>
#include <QProcess>
#include <QWidget>
class StylePreview final : public QWidget {
  Q_OBJECT
public:
  explicit StylePreview(QWidget *parent = nullptr);
  ~StylePreview() override;
  void start(const QString &root, const QString &entry,
             const QString &snapshot);
  void startPdf(const QString& file,const QString& snapshot={});
  void stop();
  void capture();
  void probe();
  bool running() const;
signals:
  void loaded();
  void failed(const QString &error);
  void snapshotSaved(const QString &file);
  void probeResult(const QJsonObject &result);

private:
  void requestLaunch();
  void launch();
  QProcess m_process;
  QByteArray m_pending;
  QString m_root, m_entry, m_snapshot, m_cache;
  quint32 m_browserPid = 0;
  bool m_stopping = false, m_restart = false;
  bool m_pdf=false;
};
