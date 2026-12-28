#pragma once
#include <QPlainTextEdit>
class DiffGutter;
class DiffView final : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit DiffView(QWidget* parent=nullptr);
protected:
    void resizeEvent(QResizeEvent* event) override;
private:
    friend class DiffGutter;
    struct Row { int before=0,after=0; QChar kind; };
    void decorate();
    void paintGutter(QPaintEvent* event);
    QWidget* m_gutter;
    QList<Row> m_rows;
    int m_columnWidth=42;
};
