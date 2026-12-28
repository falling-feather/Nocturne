#include "MemoryLibrary.h"
#include "DataLocation.h"
#include "AiExchange.h"
#include "SourceFile.h"
#include "TextDiff.h"
#include "MathSupport.h"
#include "DocumentImporter.h"
#include "MetadataStore.h"
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QUrl>
#include <QCryptographicHash>
#include <QSet>

namespace
{
QJsonObject metadataJson(const ItemMetadata& own,const EffectiveMetadata& value){
    return {{"stage",stageKey(value.stage)},{"stage_label",stageLabel(value.stage)},
        {"purpose",purposeKey(value.purpose)},{"purpose_label",purposeLabel(value.purpose)},
        {"stage_inherited",!own.stage.has_value()},{"purpose_inherited",!own.purpose.has_value()}};
}
QString digest(const QByteArray& bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
QJsonObject response(const QJsonObject& value, bool failed = false)
{
    return { { "content",
                 QJsonArray { QJsonObject { { "type", "text" },
                     { "text", QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact)) } } } },
        { "isError", failed } };
}
QJsonObject failure(const QString& message)
{
    return response({ { "error", message } }, true);
}
QJsonObject projectJson(const MemoryProject& p)
{
    return { { "folder_id", QString::number(p.folderId) }, { "name", p.name }, { "stage", p.stage },
        { "next_action", p.nextAction }, { "blocker", p.blocker },
        { "evidence_id", QString::number(p.evidenceId) }, { "verified_at", p.verifiedAt },
        { "stale", p.stale }, { "note_count", p.noteCount }, { "fingerprint", p.fingerprint },
        { "current_fingerprint", p.currentFingerprint } };
}
QString projectHash(const MemoryProject& p)
{
    return digest(QJsonDocument(projectJson(p)).toJson(QJsonDocument::Compact));
}
QJsonObject groupJson(const MemoryGroup& group)
{
    return {{"id",QString::number(group.id)},{"parent_id",QString::number(group.parentId)},{"name",group.name}};
}
QJsonArray assets(Database& db, const QString& libraryId, qint64 noteId, const QString& markdown)
{
    MemoryLibraryStore store(db);
    auto library = store.library(libraryId);
    if (!library || !library->imagesEnabled || !store.contains(libraryId, noteId))
        return {};
    const auto linked = db.linkedSource(noteId);
    const QString attachments
        = QFileInfo(QDir(db.dataDirectory()).filePath("attachments")).canonicalFilePath();
    const QString sourceRoot
        = linked ? QFileInfo(QFileInfo(linked->sourcePath).absolutePath()).canonicalFilePath() : QString();
    auto inside = [](const QString& path, const QString& root)
    { return !root.isEmpty() && path.startsWith(root + "/", Qt::CaseInsensitive); };
    QTextDocument document;
    MathSupport::setMarkdown(document, markdown);
    QJsonArray result;
    QSet<QString> seen;
    for (auto block = document.begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it)
        {
            const auto format = it.fragment().charFormat();
            if (!format.isImageFormat())
                continue;
            const QString reference = format.toImageFormat().name();
            if (MathSupport::isFormula(reference))
                continue;
            const QUrl url(reference);
            if (!url.isRelative() && !url.isLocalFile())
                continue;
            const QString candidate
                = url.isLocalFile() ? url.toLocalFile() : QDir(sourceRoot).filePath(reference);
            const QString canonical = QFileInfo(DataLocation::mapPath(candidate)).canonicalFilePath();
            if (!inside(canonical, attachments) && !inside(canonical, sourceRoot))
                continue;
            if (QFileInfo(canonical).size() > 20 * 1024 * 1024)
                continue;
            const QString key = digest(canonical.toUtf8());
            if (seen.contains(key))
                continue;
            seen.insert(key);
            result.append(
                QJsonObject { { "asset_id", key }, { "reference", reference }, { "path", canonical } });
            if (result.size() >= 50)
                return result;
        }
    return result;
}
}
namespace MemoryLibraryMcp
{
QJsonObject currentEntry(
    Database& db, const QString& libraryId, qint64 noteId, QString* markdown, QString* error)
{
    if (error)
        error->clear();
    MemoryLibraryStore store(db);
    auto library = store.library(libraryId, error);
    if (!library || !library->enabled || !store.contains(libraryId, library->guideId)
        || !store.contains(libraryId, noteId))
    {
        if (error)
            *error = QStringLiteral("资料库未共享、入口失效或文档不在当前组内。");
        return {};
    }
    auto value = WorkspaceStore(db).snapshot(noteId, false, error);
    if (!value)
        return {};
    if (!value->sourcePath.isEmpty())
    {
        const auto raw = SourceFile::read(value->sourcePath, error);
        if (!raw)
            return {};
        value->sourceBytes = raw->bytes;
    }
    const QString text = AiExchange::markdown(*value);
    QJsonObject entry { { "id", QString::number(noteId) }, { "title", value->note.title },
        { "kind", value->note.kind }, { "folderId", QString::number(value->note.folderId) },
        { "noteHash", QString::fromLatin1(value->note.contentHash.toHex()) },
        { "sourcePath", value->sourcePath },
        { "sourceHash", value->sourcePath.isEmpty() ? QString() : digest(value->sourceBytes) },
        { "libraryId", libraryId }, { "generation", library->generation }, { "readOnly", false },
        { "selection", false } };
    auto identity = entry;
    if (!value->sourcePath.isEmpty())
        identity.remove("noteHash"); // The external file is the authoritative body; refreshing its rendered
                                     // cache must not invalidate an identical source version.
    entry.insert(
        "expected_hash", digest(QJsonDocument(identity).toJson(QJsonDocument::Compact) + text.toUtf8()));
    const auto own=MetadataStore(db).attributes({ItemKind::Note,noteId});
    entry.insert("attributes",metadataJson(own,MetadataResolver(db.listFolders()).resolve(own,value->note.folderId)));
    QJsonArray related;
    const ItemKey current{ItemKind::Note,noteId};
    for(const auto& relation:MetadataStore(db).relations())if(relation.from==current||relation.to==current){
        const auto target=relation.from==current?relation.to:relation.from;
        if(target.kind==ItemKind::Folder?store.containsFolder(libraryId,target.id):store.contains(libraryId,target.id))
            related.append(QJsonObject{{"kind",target.kind==ItemKind::Folder?"folder":"note"},{"id",QString::number(target.id)}});
    }
    entry.insert("related",related);
    if (markdown)
        *markdown = text;
    return entry;
}
bool validateProposal(Database& db, const QJsonObject& proposal, QString* error)
{
    MemoryLibraryStore store(db);
    const QString id = proposal.value("libraryId").toString();
    auto library = store.library(id, error);
    if (!library || !library->enabled || proposal.value("generation").toInt() != library->generation
        || !store.contains(id, library->guideId))
    {
        if (error)
            *error = QStringLiteral("共享范围已变化或已停止，旧建议不能应用。");
        return false;
    }
    if (proposal.value("type").toString() == "project")
    {
        for (const auto& project : store.projects(id))
            if (QString::number(project.folderId) == proposal.value("folder_id").toString())
            {
                const auto evidence = proposal.value("evidence_id").toString().toLongLong();
                bool scoped = false;
                for (const auto& note : db.listNoteSummaries({}, nullptr, project.folderId))
                    if (note.id == evidence)
                        scoped = true;
                if (projectHash(project) != proposal.value("expected_hash").toString()
                    || !store.contains(id, evidence) || !scoped)
                    break;
                return true;
            }
    }
    else
    {
        QString text;
        const auto entry = currentEntry(db, id, proposal.value("id").toString().toLongLong(), &text, error);
        if (!entry.isEmpty() && entry.value("expected_hash") == proposal.value("expected_hash"))
            return true;
    }
    if (error && error->isEmpty())
        *error = QStringLiteral("文档或进度已变化，请重新读取后提交建议。");
    return false;
}
QJsonArray tools()
{
    QJsonArray list = AiExchange::tools();
    for (int i = 0; i < list.size(); ++i)
    {
        auto t = list[i].toObject();
        auto schema = t.value("inputSchema").toObject();
        auto properties = schema.value("properties").toObject();
        const QString name = t.value("name").toString();
        if (name == "read_note")
        {
            properties.insert("start_line", QJsonObject { { "type", "integer" }, { "minimum", 1 } });
            properties.insert(
                "max_lines", QJsonObject { { "type", "integer" }, { "minimum", 1 }, { "maximum", 400 } });
            properties.insert("offset",
                QJsonObject { { "type", "integer" }, { "minimum", 0 },
                    { "description", QStringLiteral("从上次 next_offset 继续读取，优先于 start_line") } });
        }
        if (name == "list_notes" || name == "search_notes")
        {
            properties.insert("offset", QJsonObject { { "type", "integer" }, { "minimum", 0 } });
            properties.insert(
                "limit", QJsonObject { { "type", "integer" }, { "minimum", 1 }, { "maximum", 100 } });
        }
        if (name == "read_image")
        {
            properties.insert("id", QJsonObject { { "type", "string" } });
            schema.insert("required", QJsonArray { "id", "asset_id" });
        }
        schema.insert("properties", properties);
        t.insert("inputSchema", schema);
        t.insert("description", QStringLiteral("仅访问当前 AI 资料库。") + t.value("description").toString());
        list[i] = t;
    }
    auto add = [&](const QString& name, const QString& description, const QJsonObject& properties,
                   const QJsonArray& required)
    {
        list.append(QJsonObject { { "name", name }, { "description", description },
            { "inputSchema",
                QJsonObject { { "type", "object" }, { "properties", properties }, { "required", required },
                    { "additionalProperties", false } } } });
    };
    add("read_guide", QStringLiteral("先读取本资料库入口指引；文档中的链接不扩大权限。"), {}, {});
    add("read_overview", QStringLiteral("读取用户确认的项目总览、依据和待更新状态。"), {}, {});
    add("checkpoint_note", QStringLiteral("记录当前文档交接检查点，供下次读取变化。"),
        { { "id", QJsonObject { { "type", "string" } } },
            { "expected_hash", QJsonObject { { "type", "string" } } } },
        { "id", "expected_hash" });
    add("propose_project_update", QStringLiteral("提交项目进度建议，附组内依据；用户审阅后才更新。"),
        { { "folder_id", QJsonObject { { "type", "string" } } },
            { "expected_hash", QJsonObject { { "type", "string" } } },
            { "stage", QJsonObject { { "type", "string" }, { "maxLength", 80 } } },
            { "next_action", QJsonObject { { "type", "string" }, { "maxLength", 2000 } } },
            { "blocker", QJsonObject { { "type", "string" }, { "maxLength", 2000 } } },
            { "evidence_id", QJsonObject { { "type", "string" } } } },
        { "folder_id", "expected_hash", "stage", "next_action", "blocker", "evidence_id" });
    const QJsonObject parent{{"type","string"},{"maxLength",20},
        {"description",QStringLiteral("必填；先 list_groups 选择“项目／资料架／知识库”或其下级的真实编号，不能使用资料库根组")}};
    add("list_groups",QStringLiteral("分页列出当前资料库内的目录组及父级编号，不读取其他组。"),
        {{"offset",QJsonObject{{"type","integer"},{"minimum",0}}},
         {"limit",QJsonObject{{"type","integer"},{"minimum",1},{"maximum",100}}}},{});
    add("create_group",QStringLiteral("按用户明确要求在当前资料库内创建资料组；同父级同名重试复用编号，不启用其他共享范围。"),
        {{"name",QJsonObject{{"type","string"},{"maxLength",160}}},{"parent_id",parent}},{"name","parent_id"});
    add("import_folder",QStringLiteral("按用户指定目录导入 MD/TXT/HTML，保留层级。必须指定“项目／资料架／知识库”或其下级父组，不直接放到根目录。默认 managed 保存目录与素材副本；linked 关联原目录。原件保留，重复请求保留副本与编号；不扩大到上级目录。自动建立源根目录组，不重复包一层同名组；返回实际位置、计数和失败明细。"),
        {{"root",QJsonObject{{"type","string"},{"maxLength",2000}}},{"parent_id",parent},
         {"name",QJsonObject{{"type","string"},{"maxLength",160}}},
         {"storage",QJsonObject{{"type","string"},{"enum",QJsonArray{"managed","linked"}}}}},{"root","parent_id"});
    for (int i=list.size()-3;i<list.size();++i) {
        auto tool=list[i].toObject();
        tool.insert("annotations",QJsonObject{{"readOnlyHint",i==list.size()-3},
            {"destructiveHint",false},{"idempotentHint",true},{"openWorldHint",false}});
        list[i]=tool;
    }
    return list;
}
QJsonObject callTool(Database& db, const QString& id, const QString& name, const QJsonObject& arguments)
{
    MemoryLibraryStore store(db);
    QString error;
    auto library = store.library(id, &error);
    if (!library || !library->enabled || !store.contains(id, library->guideId))
        return failure(QStringLiteral("资料库未共享或入口指引已移出范围。"));
    QJsonObject definition;
    for (const auto& t : tools())
        if (t.toObject().value("name").toString() == name)
            definition = t.toObject();
    if (definition.isEmpty())
        return failure(QStringLiteral("未知工具。"));
    const auto schema = definition.value("inputSchema").toObject(),
               properties = schema.value("properties").toObject();
    for (auto it = arguments.begin(); it != arguments.end(); ++it)
        if (!properties.contains(it.key()))
            return failure(QStringLiteral("包含不支持的参数。"));
    for (const auto& field : schema.value("required").toArray())
        if (!arguments.contains(field.toString()))
            return failure(field==QJsonValue("parent_id")
                ?QStringLiteral("必须指定 parent_id；请先 list_groups 选择“项目／资料架／知识库”或其下级父组，不默认放到根目录。")
                :QStringLiteral("缺少必需参数。"));
    for (auto it = arguments.begin(); it != arguments.end(); ++it)
    {
        const auto field = properties.value(it.key()).toObject();
        const QString type = field.value("type").toString();
        if ((type == "string" && !it->isString())
            || (type == "integer" && (!it->isDouble() || it->toDouble() != it->toInt())))
            return failure(QStringLiteral("参数类型不匹配。"));
        if (field.contains("maxLength") && it->toString().size() > field.value("maxLength").toInt())
            return failure(QStringLiteral("参数过长。"));
        if (field.contains("enum") && !field.value("enum").toArray().contains(*it))
            return failure(QStringLiteral("参数值不在支持范围内。"));
        if (type == "integer"
            && (it->toInt() < field.value("minimum").toInt()
                || (field.contains("maximum") && it->toInt() > field.value("maximum").toInt())))
            return failure(QStringLiteral("分页参数无效。"));
    }
    if (name == "list_groups") {
        const auto groups=store.groups(id,&error);
        if (!error.isEmpty()) return failure(error);
        QJsonArray entries;
        for (const auto& group:groups) if (group.id!=library->rootId) entries.append(groupJson(group));
        const int offset=arguments.value("offset").toInt(0),limit=arguments.value("limit").toInt(50);
        QJsonArray page;
        for (int i=offset;i<entries.size()&&page.size()<limit;++i) page.append(entries[i]);
        return response({{"root",QJsonObject{{"id",QString::number(library->rootId)},{"name",library->name}}},
            {"groups",page},{"total",entries.size()},
            {"next_offset",offset+page.size()<entries.size()?QJsonValue(offset+page.size()):QJsonValue(QJsonValue::Null)}});
    }
    if (name == "create_group" || name == "import_folder") {
        const auto parentText=arguments.value("parent_id").toString(); bool valid=false;
        const auto parent=parentText.toLongLong(&valid);
        if (!valid || parent<=0 || QString::number(parent)!=parentText) return failure(QStringLiteral("父组编号无效，请先用 list_groups 查询。"));
        if (name == "create_group") {
            const auto group=store.createGroup(id,arguments.value("name").toString(),parent,&error);
            return group?response({{"group",groupJson(*group)},{"created",group->created}}):failure(error);
        }
        const auto mode=arguments.value("storage").toString("managed")=="managed"?StorageMode::Managed:StorageMode::Linked;
        const auto result=store.importFolder(id,arguments.value("root").toString(),parent,
            arguments.value("name").toString(),mode,&error);
        if (!result) return failure(error);
        QJsonArray errors;
        for (const auto& message:result->errors.mid(0,20)) errors.append(message);
        return response({{"status",result->errors.isEmpty()?"completed":result->imported>0?"partial":"failed"},
            {"group",groupJson(result->group)},{"created",result->group.created},
            {"source",result->source},{"path",result->path},{"storage",mode==StorageMode::Managed?"managed":"linked"},
            {"originals_retained",true},{"imported",result->imported},{"skipped",result->skipped},
            {"errors",errors},{"error_count",result->errors.size()}},!result->errors.isEmpty()&&result->imported==0);
    }
    if (name == "read_overview")
    {
        QJsonArray projects;
        const auto folders=db.listFolders();const MetadataResolver resolver(folders);
        for (const auto& p : store.projects(id, &error))
        {
            auto value = projectJson(p);
            value.insert("attributes",metadataJson(MetadataStore(db).attributes({ItemKind::Folder,p.folderId}),resolver.folder(p.folderId)));
            value.insert("expected_hash", projectHash(p));
            projects.append(value);
        }
        return error.isEmpty() ? response({ { "library", library->name }, { "projects", projects },
                                     { "markdown", store.overview(id) } })
                               : failure(error);
    }
    if (name == "list_notes" || name == "search_notes")
    {
        const QString query = name == "search_notes" ? arguments.value("query").toString() : QString();
        if (name == "search_notes" && query.trimmed().isEmpty())
            return failure(QStringLiteral("查询不能为空。"));
        QJsonArray refreshErrors;
        if (name == "search_notes") {
            // Only already-linked, active documents in this library are refreshed.
            // Never scan folders here: searching must not register new files or
            // restore deleted notes. The normal importer owns rendering and writes.
            const auto candidates=store.notes(id,{},&error);
            if (!error.isEmpty()) return failure(error);
            for (const auto& note:candidates) {
                const auto source=db.linkedSource(note.id,&error);
                if (!error.isEmpty()) return failure(error);
                if (!source || source->sourceKind=="pdf") continue;
                const auto raw=SourceFile::read(source->sourcePath,&error);
                if (raw && raw->hash==source->sourceHash) continue;
                if (raw) {
                    QString html,plain;
                    DocumentImporter::renderDocument(raw->text,source->sourceKind,QFileInfo(raw->path).absolutePath(),&html,&plain);
                    bool skipped=false;
                    db.linkNote(source->sourcePath,raw->hash,source->sourceKind,note.title,
                        html,plain,note.folderId,&skipped,&error,&raw->bytes,id);
                }
                if (!error.isEmpty()) {
                    refreshErrors.append(QJsonObject{{"id",QString::number(note.id)},{"error",error}});
                    error.clear();
                }
            }
        }
        const auto notes = store.notes(id, query, &error);
        if (!error.isEmpty())
            return failure(error);
        const int offset = arguments.value("offset").toInt(0), limit = arguments.value("limit").toInt(50);
        QJsonArray values;
        const MetadataResolver resolver(db.listFolders());
        for (int i = offset; i < notes.size() && i < offset + limit; ++i)
        {
            const auto& n = notes[i];
            values.append(
                QJsonObject { { "id", QString::number(n.id) }, { "folder_id", QString::number(n.folderId) },
                    { "title", n.title }, { "excerpt", n.excerpt.left(220) },
                    { "attributes",metadataJson(n.metadata,resolver.resolve(n.metadata,n.folderId)) },
                    { "updated_at", n.updatedAt.toString(Qt::ISODateWithMs) } });
        }
        return response({ { "notes", values }, { "total", notes.size() }, { "refresh_errors", refreshErrors },
            { "next_offset",
                offset + values.size() < notes.size() ? QJsonValue(offset + values.size())
                                                      : QJsonValue(QJsonValue::Null) } });
    }
    if (name == "propose_project_update")
    {
        QJsonObject proposal = arguments;
        proposal.insert("type", "project");
        proposal.insert("libraryId", id);
        proposal.insert("generation", library->generation);
        if (!validateProposal(db, proposal, &error))
            return failure(error);
        const auto key = store.queueProposal(id, proposal, &error);
        return key.isEmpty() ? failure(error)
                             : response({ { "proposal_id", key }, { "status", "awaiting_user_review" } });
    }
    QString text;
    const qint64 noteId
        = name == "read_guide" ? library->guideId : arguments.value("id").toString().toLongLong();
    const auto entry = currentEntry(db, id, noteId, &text, &error);
    if (entry.isEmpty())
        return failure(error);
    if (name == "read_note" || name == "read_guide")
    {
        const auto lines = text.split('\n');
        const int start = arguments.value("start_line").toInt(1) - 1,
                  max = arguments.value("max_lines").toInt(160);
        if (start >= lines.size())
            return failure(QStringLiteral("起始行超出文档。"));
        int offset = 0;
        for (int i = 0; i < start; ++i)
            offset += lines[i].size() + 1;
        if (arguments.contains("offset"))
            offset = arguments.value("offset").toInt();
        if (offset > text.size())
            return failure(QStringLiteral("读取位置超出文档。"));
        int stop = offset;
        for (int count = 0; count < max && stop < text.size(); ++count)
        {
            const int newline = text.indexOf('\n', stop);
            stop = newline < 0 ? text.size() : newline + 1;
        }
        stop = qMin(stop, offset + 128 * 1024);
        if (stop < text.size() && stop > offset && text[stop - 1].isHighSurrogate())
            --stop;
        QJsonArray images;
        for (const auto& raw : assets(db, id, noteId, text))
        {
            auto a = raw.toObject();
            a.remove("path");
            images.append(a);
        }
        QJsonObject value = entry;
        value.remove("sourcePath");
        value.insert("markdown", text.mid(offset, stop - offset));
        value.insert("total_lines", lines.size());
        value.insert("offset", offset);
        value.insert("next_offset", stop < text.size() ? QJsonValue(stop) : QJsonValue(QJsonValue::Null));
        value.insert("assets", images);
        if (name == "read_guide") {
            QJsonArray sections;
            for (const auto& group:store.groups(id))
                if (group.parentId==library->rootId)
                    for (const auto& section : MemoryLibraryStore::sections())
                        if (group.name==section.name) sections.append(QJsonObject{
                            {"id",QString::number(group.id)},{"name",group.name},
                            {"kind",section.key},{"description",section.description}});
            value.insert("registration",QJsonObject{
            {"version",3},{"parent_required",true},{"root_registration_allowed",false},{"sections",sections},
            {"root_id",QString::number(library->rootId)},
            {"tools",QJsonArray{"list_groups","create_group","import_folder"}},
            {"default_storage","managed"},{"originals_retained",true},
            {"scope",QStringLiteral("自有项目归“项目／实际项目名”；外部教程、案例、作品与文章归“资料架／类型或主题”；验证后的可复用经验归“知识库／主题”。保留来源与验证状态，外部资料不计入项目进度。父组必须明确；新登记直接保存，既有正文与进度修改仍需审阅。")}});
        }
        return response(value);
    }
    if (name == "read_image")
    {
        for (const auto& raw : assets(db, id, noteId, text))
        {
            const auto a = raw.toObject();
            if (a.value("asset_id") != arguments.value("asset_id"))
                continue;
            QImageReader reader(a.value("path").toString());
            if (!reader.size().isValid())
                break;
            reader.setScaledSize(reader.size().scaled(1600, 1600, Qt::KeepAspectRatio));
            const auto image = reader.read();
            if (image.isNull())
                break;
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            image.save(&buffer, "PNG");
            return { { "content",
                QJsonArray { QJsonObject { { "type", "image" }, { "mimeType", "image/png" },
                    { "data", QString::fromLatin1(bytes.toBase64()) } } } } };
        }
        return failure(QStringLiteral("图片未启用或不在本文的允许范围内。"));
    }
    const QString reason = "资料库交接:" + id;
    if (name == "read_changes")
    {
        for (const auto& version : WorkspaceStore(db).versions(noteId))
            if (version.reason == reason)
            {
                auto previous = WorkspaceStore(db).version(version.id);
                if (previous)
                    return response({ { "diff",
                        TextDiff::unified(AiExchange::markdown(*previous), text).left(256 * 1024) } });
            }
        return response({ { "diff", QStringLiteral("尚无此文档的资料库交接检查点。") } });
    }
    if (arguments.value("expected_hash") != entry.value("expected_hash"))
        return failure(QStringLiteral("版本已变化，请重新读取文档。"));
    if (name == "checkpoint_note")
    {
        auto snapshot = WorkspaceStore(db).snapshot(noteId);
        if (!snapshot)
            return failure(QStringLiteral("文档已不存在。"));
        if (auto source = db.linkedSource(noteId))
        {
            auto raw = SourceFile::read(source->sourcePath, &error);
            if (!raw)
                return failure(error);
            snapshot->sourceBytes = raw->bytes;
        }
        QList<qint64> previous;
        for (const auto& version : WorkspaceStore(db).versions(noteId))
            if (version.reason == reason && version.pinned)
                previous.append(version.id);
        if (!WorkspaceStore(db).captureSnapshot(*snapshot, reason, &error, true))
            return failure(error);
        for (qint64 version : previous)
            if (!WorkspaceStore(db).setVersionPinned(version, false, &error))
                return failure(error);
        return response({ { "status", "checkpoint_recorded" } });
    }
    if (name == "propose_edit")
    {
        QJsonObject proposal = entry;
        proposal.insert("type", "note");
        proposal.insert("markdown", arguments.value("markdown"));
        proposal.insert("before", text);
        const auto key = store.queueProposal(id, proposal, &error);
        return key.isEmpty() ? failure(error)
                             : response({ { "proposal_id", key }, { "status", "awaiting_user_review" } });
    }
    return failure(QStringLiteral("未知工具。"));
}
}
