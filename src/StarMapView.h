#pragma once
#include "MetadataStore.h"
#include <QWidget>
class StarMapCanvas;
class QLabel;
class QCheckBox;

class StarMapView final : public QWidget
{
    Q_OBJECT
  public:
    explicit StarMapView(QWidget *parent = nullptr);
    void setCatalog(const QList<FolderRecord> &folders, const QList<NoteSummary> &notes,
                    const QList<ItemRelation> &relations, const QString &scope);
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

  protected:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

  private:
    StarMapCanvas *m_canvas = nullptr;
    void updateLegend();
    QLabel *m_summary = nullptr;
    QLabel *m_legend = nullptr;
    QCheckBox *m_showNotes = nullptr;
};
QColor workStageColor(WorkStage stage);
