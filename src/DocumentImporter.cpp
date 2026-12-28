#include "DocumentImporter.h"
#include "PdfDocument.h"
#include "DataLocation.h"
#include "Database.h"
#include "WorkspaceStore.h"
#include "BackupManager.h"
#include "NocturneStyle.h"
#include "MathSupport.h"
#include "SourceFile.h"
#include <QFont>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStringDecoder>
#include <QTextDocument>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextCursor>
#include <QTextImageFormat>
#include <QUrl>
#include <QSet>
#include <algorithm>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
QString decodeText(const QByteArray& data, bool* ok)
{
    const auto source = SourceFile::decode(data);
    *ok = source.has_value(); return source ? source->text : QString();
}

void copyImages(QTextDocument& document, const QString& sourceDirectory, const QString& attachments)
{
    struct ImageRun { int start; int length; QTextImageFormat format; };
    QList<ImageRun> images;
    for (auto block = document.begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (fragment.isValid() && fragment.charFormat().isImageFormat())
                images.append({fragment.position(), fragment.length(), fragment.charFormat().toImageFormat()});
        }
    for (auto& image : images) {
        QUrl url(image.format.name());
        if (!url.isRelative() && !url.isLocalFile()) continue;
        const QString source = DataLocation::mapPath(url.isRelative() ? QDir(sourceDirectory).absoluteFilePath(url.toString()) : url.toLocalFile());
        const QFileInfo info(source);
        if (!info.isFile() || info.size() > 20 * 1024 * 1024) continue;
        QFile file(source);
        if (!file.open(QIODevice::ReadOnly)) continue;
        const auto bytes = file.readAll();
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        const QString destination = QDir(attachments).filePath(hash + "." + info.suffix().toLower());
        if (!QFileInfo::exists(destination)) {
            QDir().mkpath(attachments);
            if (!QFile::copy(source, destination)) continue;
        }
        image.format.setName(QUrl::fromLocalFile(destination).toString());
        QTextCursor cursor(&document); cursor.setPosition(image.start);
        cursor.setPosition(image.start + image.length, QTextCursor::KeepAnchor);
        cursor.setCharFormat(image.format);
    }
}

void resolveImages(QTextDocument& document, const QString& sourceDirectory)
{
    struct ImageRun { int start; int length; QTextImageFormat format; };
    QList<ImageRun> images;
    for (auto block = document.begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (fragment.isValid() && fragment.charFormat().isImageFormat())
                images.append({fragment.position(), fragment.length(), fragment.charFormat().toImageFormat()});
        }
    for (auto& image : images) {
        const QUrl url(image.format.name());
        if (!url.isRelative() && !url.isLocalFile()) continue;
        const QString source = DataLocation::mapPath(url.isRelative()
            ? QDir(sourceDirectory).absoluteFilePath(url.toString()) : url.toLocalFile());
        if (!QFileInfo::exists(source)) continue;
        image.format.setName(QUrl::fromLocalFile(QFileInfo(source).absoluteFilePath()).toString());
        QTextCursor cursor(&document); cursor.setPosition(image.start);
        cursor.setPosition(image.start + image.length, QTextCursor::KeepAnchor);
        cursor.setCharFormat(image.format);
    }
}

QStringList recentDocumentationDirectories(const QString& root, int days)
{
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    if (canonicalRoot.isEmpty()) return {};
    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-qMax(1, days));
    QStringList found;
    const auto projects = QDir(canonicalRoot).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    for (const QFileInfo& project : projects) {
        if (project.fileName().compare(QStringLiteral("笔记本"), Qt::CaseInsensitive) == 0)
            continue;
        const bool projectRecent = project.lastModified() >= cutoff;
        for (const QString& name : {QStringLiteral("doc"), QStringLiteral("docs")}) {
            const QFileInfo documentation(project.absoluteFilePath() + QDir::separator() + name);
            if (!documentation.isDir() || documentation.isSymLink()) continue;
            const auto entries = QDir(documentation.absoluteFilePath()).entryInfoList(
                QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
            if (!entries.isEmpty() && (projectRecent || documentation.lastModified() >= cutoff))
                found.append(documentation.canonicalFilePath());
        }
    }
    found.removeDuplicates();
    std::sort(found.begin(), found.end(), [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return found;
}

}
DocumentImporter::DocumentImporter(QStringList paths, qint64 parentFolder, QObject* parent,
    bool linkSources, QString rootNameOverride)
    : QThread(parent), m_paths(std::move(paths)), m_parentFolder(parentFolder),
      m_linkSources(linkSources), m_rootNameOverride(std::move(rootNameOverride)) {}

bool DocumentImporter::readDocument(const QString& sourcePath, QString* html,
    QString* plainText, QByteArray* sourceBytes, QString* error)
{
    if (html) html->clear();
    if (plainText) plainText->clear();
    if (sourceBytes) sourceBytes->clear();
    if (error) error->clear();
    const QFileInfo info(sourcePath);
    if (!info.isFile()) { if (error) *error = QStringLiteral("源文件不存在：%1").arg(sourcePath); return false; }
    if(info.suffix().compare("pdf",Qt::CaseInsensitive)==0){
        const auto pdf=PdfDocument::inspect(sourcePath,error);
        if(!pdf)return false;
        PdfDocument::describe(*pdf,html,plainText);return true;
    }
    if (info.size() > 8 * 1024 * 1024) { if (error) *error = QStringLiteral("超过单文件 8 MiB 上限"); return false; }
    QFile file(info.canonicalFilePath());
    if (!file.open(QIODevice::ReadOnly)) { if (error) *error = file.errorString(); return false; }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFile::NoError) { if (error) *error = file.errorString(); return false; }
    bool decoded = false;
    const QString text = decodeText(bytes, &decoded);
    if (!decoded || text.contains(QChar::Null)) { if (error) *error = QStringLiteral("无法识别文本编码"); return false; }
    renderDocument(text, info.suffix().toLower(), info.absolutePath(), html, plainText);
    if (sourceBytes) *sourceBytes = bytes;
    return true;
}

void DocumentImporter::renderDocument(const QString& text, const QString& kind, const QString& directory,
                                      QString* html, QString* plainText)
{
    QTextDocument document;
    document.setDefaultFont(QFont(NocturneUi::sansFamily(), 12));
    if ((kind == "md" || kind == "markdown") && text.size() <= 512*1024) MathSupport::setMarkdown(document,text);
    else if (kind == "html" || kind == "htm") document.setHtml(MathSupport::normalizeHtml(text));
    else document.setPlainText(text);
    resolveImages(document,directory);
    if (html) *html=document.toHtml();
    if (plainText) *plainText=MathSupport::plainText(document);
}

void DocumentImporter::run()
{
    Database database; QString error;
    if (!database.open(&error)) { errors.append(error); return; }
    runWithDatabase(database);
}

void DocumentImporter::runWithDatabase(Database& database)
{
    QString error;
    QHash<qint64,LinkedSourceRecord> previousSources;
    QSet<qint64> existingFolders;
    QSet<QString> checkedRoots;
    if(m_collectChanges)for(const auto& folder:database.listFolders())existingFolders.insert(folder.id);
    auto inside=[](const QString& path,const QString& root){return path.compare(root,Qt::CaseInsensitive)==0
        ||path.startsWith(root.endsWith('/')?root:root+'/',Qt::CaseInsensitive);};
    auto label=[&](const QString& path){
        QString root;
        for(auto it=m_rootLabels.cbegin();it!=m_rootLabels.cend();++it)
            if(inside(path,it.key())&&it.key().size()>root.size())root=it.key();
        if(root.isEmpty())return QFileInfo(path).fileName();
        const auto relative=QDir(root).relativeFilePath(path);
        return m_rootLabels.value(root)+(relative=="."?QString():QStringLiteral(" / ")+relative);
    };
    struct Pending { QString path; qint64 parent; int depth; QString scope; };
    QList<Pending> pending;
    for (const auto& path : m_paths) {
        if (isInterruptionRequested()) break;
        QString target = path;
        if (m_managed) {
            ManagedStorage storage(database);
            const auto resources = !storage.fromSource(path, ContentKind::Documents) && !storage.containing(path)
                ? localResources(path, &error) : QStringList();
            if (!error.isEmpty()) { errors.append(error); error.clear(); continue; }
            emit progress(imported, skipped, QStringLiteral("保存副本：") + QFileInfo(path).fileName());
            const auto saved = storage.preserve(path, ContentKind::Documents, resources, &error);
            if (!saved) { errors.append(error); error.clear(); continue; }
            target = saved->path;
        }
        const auto canonical=QFileInfo(target).canonicalFilePath();
        if(m_collectChanges){
            const auto key=canonical.isEmpty()?QDir::cleanPath(target):canonical;
            m_rootLabels.insert(key,m_rootLabels.value(path,QFileInfo(path).fileName()));
            for(const auto& source:database.linkedSourcesUnder(target,&error))previousSources.insert(source.noteId,source);
            if(!error.isEmpty()){errors.append(error);error.clear();continue;}
        }
        pending.append({target, m_rootParents.value(path,qMax<qint64>(0, m_parentFolder)), 0, canonical});
    }
    QSet<QString> visited;
    const QSet<QString> ignored = {".git", ".svn", "node_modules", ".venv", ".idea", ".vs",
        "vendor", "third_party", "resources", "assets", "images", "attachments",
        "backups", "release", "releases", "build", "dist"};
    while (!pending.isEmpty() && !isInterruptionRequested()) {
        const Pending task = pending.takeLast();
        const QFileInfo info(task.path);
        const QString canonical = info.canonicalFilePath();
        if (canonical.isEmpty() || info.isSymLink() || info.isJunction()) {
            if (task.depth == 0) errors.append(label(task.path) + QStringLiteral("：目录不存在或是符号链接，未刷新。"));
            ++skipped; continue;
        }
        if (canonical.compare(task.scope, Qt::CaseInsensitive) != 0
            && !canonical.startsWith(task.scope.endsWith('/') ? task.scope : task.scope + '/', Qt::CaseInsensitive)) {
            errors.append(info.fileName() + QStringLiteral("：已超出指定目录，未导入。")); continue;
        }
        if (visited.contains(canonical.toCaseFolded())) { ++skipped; continue; }
        visited.insert(canonical.toCaseFolded());
        if(m_collectChanges&&m_linkSources){
            const auto owned=ManagedStorage(database).fromSource(canonical,ContentKind::Documents);
            if(owned&&owned->path.compare(canonical,Qt::CaseInsensitive)!=0){
                ++skipped;
                if(!QFileInfo::exists(owned->path))errors.append(label(canonical)+QStringLiteral("：已有夜航副本不可用，原件未重复导入。"));
                continue;
            }
        }
        if (info.isDir()) {
            if(!QDir(canonical).isReadable()){errors.append(label(canonical)+QStringLiteral("：目录不可读，未刷新。"));continue;}
            if (task.depth > 48) { errors.append(label(canonical) + QStringLiteral("：目录层级超过 48 层")); continue; }
            if (ignored.contains(info.fileName())) { ++skipped; continue; }
            const QString folderName = task.depth == 0 && !m_rootNameOverride.isEmpty()
                ? m_rootNameOverride
                : (info.fileName().isEmpty() ? QStringLiteral("导入文档") : info.fileName());
            const qint64 folder = m_linkSources
                ? database.ensureLinkedFolder(canonical, folderName, task.parent, &error, m_libraryScope)
                : database.ensureImportedFolder(canonical, folderName, task.parent, &error);
            if (!folder) { errors.append(label(canonical) + "：" + error); continue; }
            if(m_collectChanges){
                if(task.depth==0)checkedRoots.insert(canonical);
                if(!existingFolders.contains(folder))changes.append({DocumentChangeKind::FolderAdded,canonical,label(canonical)});
                existingFolders.insert(folder);
            }
            if (m_linkSources && m_registerScanRoots && task.depth == 0
                && !WorkspaceStore(database).setRefreshRoot(canonical, true, &error)) {
                errors.append(error); continue;
            }
            const auto children = QDir(canonical).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            for (auto it = children.crbegin(); it != children.crend(); ++it) {
                if (it->isDir() && ignored.contains(it->fileName())) continue;
                pending.append({it->absoluteFilePath(), folder, task.depth + 1, task.scope});
            }
            emit progress(imported, skipped, info.fileName());
            continue;
        }
        const QString extension = info.suffix().toLower();
        if (!QStringList{"md", "markdown", "txt", "html", "htm", "pdf"}.contains(extension)) { ++skipped; continue; }
        const bool pdf=extension=="pdf";
        QString html,plain;QByteArray bytes,hash;
        if(pdf){
            if(!m_linkSources){errors.append(label(canonical)+QStringLiteral("：PDF 请按原文件关联或保存副本导入。"));continue;}
            const auto reference=PdfDocument::inspect(canonical,&error);
            if(!reference){errors.append(label(canonical)+"："+error);continue;}
            PdfDocument::describe(*reference,&html,&plain);hash=reference->hash;
        }else{
            if(!readDocument(canonical,&html,&plain,&bytes,&error)){errors.append(label(canonical)+"："+error);continue;}
            hash=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
            if(!m_linkSources){
                QTextDocument document;document.setHtml(html);
                copyImages(document,info.absolutePath(),QDir(database.dataDirectory()).filePath("attachments"));
                html=document.toHtml();plain=MathSupport::plainText(document);
            }
        }
        bool duplicate = false;
        LinkedNoteChange change;
        const qint64 id = m_linkSources
            ? database.linkNote(canonical, hash, extension, info.completeBaseName(), html,plain, task.parent, &duplicate, &error,pdf?nullptr:&bytes,m_libraryScope,m_collectChanges?&change:nullptr)
            : database.importNote(canonical, hash, info.completeBaseName(),html,plain, task.parent, &duplicate, &error);
        if (!id) errors.append(label(canonical) + "：" + error);
        else if (duplicate) ++skipped;
        else {
            ++imported; lastNoteId = id;
            if(m_collectChanges)changes.append({change.kind,canonical,label(canonical),id,change.beforeVersion,change.afterVersion});
        }
        emit progress(imported, skipped, info.fileName());
    }
    if(m_collectChanges&&!isInterruptionRequested())
        for(const auto& source:previousSources){
            bool checked=false;
            for(const auto& root:checkedRoots)if(inside(source.sourcePath,root)){checked=true;break;}
            if(checked&&!QFileInfo(source.sourcePath).isFile())
                changes.append({DocumentChangeKind::Missing,source.sourcePath,label(source.sourcePath),source.noteId});
        }
}

QStringList DocumentImporter::localResources(const QString& file, QString* error)
{
    if (error) error->clear();
    if(QFileInfo(file).suffix().compare("pdf",Qt::CaseInsensitive)==0&&QFileInfo(file).isFile())return {};
    if (ManagedStorage::hasPathLink(file)) {
        if (error) *error = QStringLiteral("文档路径包含链接，未读取。"); return {};
    }
    if (QFileInfo(file).isDir()) {
        QStringList resources, pending{file};
        ContentCopyOptions limits;
        int files = 0, directories = 0;
        qint64 bytes = 0;
        while (!pending.isEmpty()) {
            const auto directory = pending.takeLast();
            if (++directories > limits.maxFiles) { if (error) *error = QStringLiteral("目录超过文档保存上限。"); return {}; }
            for (const auto& entry : QDir(directory).entryInfoList(
                     QDir::Files | QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name)) {
                if (entry.isDir() && ManagedStorage::isGeneratedDirectory(entry.fileName())) continue;
                if (entry.isSymLink() || entry.isJunction()) {
                    if (error) *error = QStringLiteral("文档目录包含链接，未保存：%1").arg(entry.fileName()); return {};
                }
                if (entry.isDir()) { pending.append(entry.absoluteFilePath()); continue; }
                if (++files > limits.maxFiles || (bytes += entry.size()) > limits.maxBytes) {
                    if (error) *error = QStringLiteral("目录超过文档保存上限，请选择具体的文档子目录。"); return {};
                }
                if (!QStringList{"md", "markdown", "txt", "html", "htm"}.contains(entry.suffix().toLower())) continue;
                QString parseError;
                resources.append(localResources(entry.absoluteFilePath(), &parseError));
                // Unreadable source documents remain in the copy; the normal
                // importer reports them without losing the other valid files.
            }
        }
        resources.removeDuplicates();
        return resources;
    }
    QString html, plain;
    if (!readDocument(file, &html, &plain, nullptr, error)) return {};
    QTextDocument document;
    document.setHtml(html);
    QStringList files;
    for (auto block = document.begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isImageFormat()) continue;
            const QUrl url(fragment.charFormat().toImageFormat().name());
            if (url.isLocalFile()) files.append(url.toLocalFile());
            else if (url.isRelative()) files.append(QDir(QFileInfo(file).absolutePath()).absoluteFilePath(url.toString()));
        }
    files.removeDuplicates();
    return files;
}

bool DocumentImporter::linkRecentProjectDocs(const QString& workspaceRoot, int days, QString* report)
{
    Database database; QString error;
    if (!database.open(&error)) { if (report) *report = error; return false; }
    const BackupResult backup = BackupManager(database.dataDirectory()).create(BackupKind::Manual);
    if (!backup.success) {
        if (report) *report = QStringLiteral("对接前备份失败：") + backup.error;
        return false;
    }
    const QString canonicalRoot = QFileInfo(workspaceRoot).canonicalFilePath();
    const QStringList documentation = recentDocumentationDirectories(canonicalRoot, days);
    qint64 rootFolder = database.ensureLinkedFolder(canonicalRoot, QStringLiteral("代码玩具测试"), 0, &error);
    if (!rootFolder) { if (report) *report = error; return false; }
    int imported = 0, skipped = 0;
    QStringList errors;
    for (const QString& directory : documentation) {
        const QString relative = QDir(canonicalRoot).relativeFilePath(directory);
        const QStringList parts = relative.split(QRegularExpression(QStringLiteral("[/\\\\]")), Qt::SkipEmptyParts);
        const QString project = parts.isEmpty() ? QStringLiteral("根目录") : parts.first();
        const QString projectPath = QDir(canonicalRoot).filePath(project);
        const qint64 projectFolder = database.ensureLinkedFolder(
            QFileInfo(projectPath).canonicalFilePath(), project, rootFolder, &error);
        if (!projectFolder) { errors.append(project + QStringLiteral("：") + error); continue; }
        DocumentImporter importer({directory}, projectFolder, nullptr, true, QStringLiteral("详细md文档"));
        importer.runNow();
        imported += importer.imported; skipped += importer.skipped; errors.append(importer.errors);
    }
    if (report) {
        *report = QStringLiteral("发现 %1 个文档目录，新增或更新 %2 篇，跳过 %3 篇。")
            .arg(documentation.size()).arg(imported).arg(skipped);
        if (!errors.isEmpty()) *report += QStringLiteral("\n") + errors.join(QStringLiteral("\n"));
    }
    return errors.isEmpty();
}
