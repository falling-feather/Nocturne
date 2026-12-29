#pragma once

#include "StyleLibrary.h"
#include <QWidget>

class QCheckBox;
class QComboBox;
class QHideEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QPushButton;
class QShowEvent;
class QStackedWidget;
class QTabWidget;
class QTimer;
class QToolButton;
class StylePoster;
class StylePreview;

class StyleLibraryView final : public QWidget
{
    Q_OBJECT
public:
    StyleLibraryView(Database& database, const QString& library, QWidget* parent = nullptr);
    ~StyleLibraryView() override;
    void reload();
    bool prepareToLeave();
    bool flushPendingEdits();
    void setNavigationWidth(int width);
    void setNavigationVisible(bool visible);
    void suspendPreview();
    void resumePreview();

signals:
    void notesRequested();

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    enum Tab { Web, Assets, Overview, Source };
    void refreshProjects(const QString& preferred = {}, bool reloadCurrent = true);
    void loadProject(const QString& id, bool keepTab = false);
    void selectProject(const QString& id);
    bool hasEdits() const;
    bool saveProject();
    void refreshAssets();
    void showAsset();
    void readSource();
    void startPreview();
    void addProject();
    void chooseEntry();
    void chooseSource();
    void addAsset();
    void removeProject();
    void preserveProject();
    void copyConfiguration();
    void refreshExternalChanges();
    QString locationLabel(const StyleProject& project) const;
    void refreshHeader();
    void say(const QString& message);
    void showGallery(bool on);
    void refreshThumbnails();
    QPixmap thumbnail(const StyleProject& project, const QSize& size) const;
    void setPreviewWidth(int width);
    void showPoster(const QString& message);

    StyleLibraryStore m_store;
    QString m_library;
    QString m_dataDirectory;
    std::optional<StyleProject> m_current;
    QList<StyleAsset> m_currentAssets;
    QString m_previewProject;
    bool m_loading = false;
    bool m_paused = false;
    qint64 m_dataVersion = -1;
    QTimer* m_updates = nullptr;
    QWidget* m_navigation = nullptr;
    QLabel* m_count = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_filter = nullptr;
    QListWidget* m_projects = nullptr;
    QListWidget* m_gallery = nullptr;
    QToolButton* m_galleryButton = nullptr;
    QPushButton* m_confirm = nullptr;
    QLabel* m_location = nullptr;
    StylePoster* m_poster = nullptr;
    QWidget* m_webFrame = nullptr;
    QLabel* m_heading = nullptr;
    QLabel* m_stageLabel = nullptr;
    QCheckBox* m_shared = nullptr;
    QStackedWidget* m_content = nullptr;
    QLabel* m_empty = nullptr;
    QTabWidget* m_tabs = nullptr;
    QLineEdit* m_title = nullptr;
    QComboBox* m_stage = nullptr;
    QLineEdit* m_entry = nullptr;
    QPlainTextEdit* m_description = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_message = nullptr;
    QPushButton* m_save = nullptr;
    QPushButton* m_discard = nullptr;
    QPushButton* m_preserve = nullptr;
    QPushButton* m_play = nullptr;
    QLabel* m_previewStatus = nullptr;
    QStackedWidget* m_previewStack = nullptr;
    StylePreview* m_web = nullptr;
    QListWidget* m_assets = nullptr;
    StylePoster* m_assetImage = nullptr;
    QLabel* m_assetDetails = nullptr;
    QComboBox* m_sourceFiles = nullptr;
    QPlainTextEdit* m_code = nullptr;
};
