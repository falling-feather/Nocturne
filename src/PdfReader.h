#pragma once
#include <QWidget>
class QLabel;
class StylePreview;
class PdfReader final : public QWidget {
    Q_OBJECT
public:
    explicit PdfReader(QWidget* parent=nullptr);
    void load(const QString& path);
    void suspend();
    void resume();
protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
private:
    QString m_path;
    QLabel* m_status;
    StylePreview* m_preview;
};
