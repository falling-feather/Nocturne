#pragma once
#include "MetadataStore.h"
#include <QHash>
#include <QWidget>
class StarMapCanvas;
class StarMapCard;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

// Every group is a small galaxy: its notes circle it, newest nearest the core,
// so size, colour and brightness read as amount, stage and recency.
class StarMapView final : public QWidget
{
    Q_OBJECT
  public:
    explicit StarMapView(QWidget *parent = nullptr);
    void setCatalog(const QList<FolderRecord> &folders, const QList<NoteSummary> &notes,
                    const QList<ItemRelation> &relations, const QString &scope);
    void setScoped(bool scoped);
    void releaseScene();
    int nodeCount() const;
    int manualEdgeCount() const;
    QPoint viewportPosition(ItemKey key) const;
  signals:
    void sceneRequested();
    void openRequested(ItemKey key);
    void attributesRequested(ItemKey key);
    void relationsRequested(ItemKey key);
    void notesVisibilityChanged();
    void scopeClearRequested();

  protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

  private:
    void updateLegend();
    void applyFilter();
    void placeCard();
    StarMapCanvas *m_canvas = nullptr;
    StarMapCard *m_card = nullptr;
    QLabel *m_summary = nullptr, *m_matches = nullptr, *m_help = nullptr;
    QLineEdit *m_search = nullptr;
    QCheckBox *m_showNotes = nullptr;
    QPushButton *m_all = nullptr;
    QHash<int, QToolButton *> m_stages;
};
QColor workStageColor(WorkStage stage);
