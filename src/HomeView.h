#pragma once
#include "Database.h"
#include <QHash>
#include <QWidget>
class QCheckBox;
class QLabel;
class QPushButton;
class QTimer;
class QVBoxLayout;
class SkyDial;

// "Tonight": the real sky above this place, the last thirty nights of
// writing, and the shortest way back to unfinished pages.
class HomeView final : public QWidget
{
    Q_OBJECT
public:
    explicit HomeView(QWidget* parent = nullptr);
    void setContent(const QList<NoteSummary>& notes, const QHash<qint64, QString>& folders,
                    const QList<TodoRecord>& todos);
    void refreshSky();
    void turnSky();
    static bool opensAtLaunch();
signals:
    void openNote(qint64 id);
    void createNote();
    void createSticky();
    void todoToggled(qint64 id, bool done);
    void latitudeRequested();
protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
private:
    void rebuildRows();
    SkyDial* m_dial;
    QLabel *m_date, *m_moon, *m_where, *m_place, *m_recentTitle, *m_todoTitle;
    QVBoxLayout *m_recent, *m_open;
    QTimer* m_clock;
    QList<NoteSummary> m_notes;
    QHash<qint64, QString> m_folders;
    QList<TodoRecord> m_todos;
    int m_noteRows = -1, m_todoRows = -1;
};
