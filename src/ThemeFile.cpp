#include "NocturneStyle.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <cmath>

namespace {
using NocturneUi::Theme;
struct Field { const char* key; const char* meaning; QColor Theme::*color; };
const Field fields[] = {
    {"rail", "窗口底色（下方）", &Theme::rail}, {"title", "窗口底色（上方）", &Theme::titleBar},
    {"sidebar", "禁用控件底色", &Theme::sidebar}, {"paper", "书页", &Theme::paper},
    {"panel", "弹窗与菜单", &Theme::panel}, {"border", "分隔线", &Theme::border},
    {"text", "正文", &Theme::text}, {"muted", "次要文字", &Theme::muted}, {"heading", "标题", &Theme::heading},
    {"accent", "当前位置的灯火", &Theme::accent}, {"accentText", "灯火上的文字", &Theme::accentText},
    {"primary", "主按钮", &Theme::primary}, {"primaryText", "主按钮文字", &Theme::primaryText},
    {"selected", "选中项底色", &Theme::selected}, {"hover", "悬停底色", &Theme::hover},
    {"selection", "文字选区", &Theme::selection}, {"success", "已保存", &Theme::success},
    {"glow", "天光", &Theme::glow}, {"star", "星光与月光", &Theme::star}
};

double luminance(const QColor& c)
{
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
}
double contrast(const QColor& a, const QColor& b)
{
    const double x = luminance(a), y = luminance(b);
    return (std::max(x, y) + .05) / (std::min(x, y) + .05);
}
}

namespace NocturneUi {
QString themeDirectory(const QString& dataDirectory) { return QDir(dataDirectory).filePath("themes"); }

ThemeFiles readThemeFiles(const QString& dataDirectory)
{
    ThemeFiles result;
    const auto builtIn = [] {
        QStringList ids;
        for (const auto& t : availableThemes()) if (!t.id.startsWith("file-")) ids.append(t.id);
        return ids;
    }();
    const QDir directory(themeDirectory(dataDirectory));
    static const QRegularExpression safeName("^[A-Za-z0-9_-]{1,40}$");
    for (const auto& info : directory.entryInfoList({"*.json"}, QDir::Files, QDir::Name)) {
        auto reject = [&](const QString& reason) { result.problems.append(info.fileName() + QStringLiteral("：") + reason); };
        if (result.themes.size() >= 24) { reject(QStringLiteral("最多读取 24 套配色，这一套未载入")); break; }
        if (!safeName.match(info.completeBaseName()).hasMatch()) { reject(QStringLiteral("文件名请只用字母、数字、连字符")); continue; }
        if (info.size() > 64 * 1024) { reject(QStringLiteral("文件过大")); continue; }
        QFile file(info.absoluteFilePath());
        QJsonParseError parse;
        const auto json = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll(), &parse).object() : QJsonObject();
        if (json.isEmpty()) { reject(QStringLiteral("不是有效的 JSON，请检查逗号和引号")); continue; }
        const auto base = json.value("base").toString("night");
        if (!builtIn.contains(base)) { reject(QStringLiteral("base 需为内置配色之一：") + builtIn.join(QStringLiteral("、"))); continue; }
        Theme theme;
        for (const auto& t : availableThemes()) if (t.id == base) theme = t;
        theme.id = "file-" + info.completeBaseName();
        theme.name = json.value("name").toString().simplified().left(12);
        if (theme.name.isEmpty()) theme.name = info.completeBaseName();
        const auto colors = json.value("colors").toObject();
        QString invalid;
        for (const auto& field : fields) {
            if (!colors.contains(field.key)) continue;
            const QColor color(colors.value(field.key).toString());
            if (!color.isValid()) { invalid = field.key; break; }
            theme.*field.color = color;
        }
        if (!invalid.isEmpty()) { reject(QStringLiteral("%1 不是有效颜色").arg(invalid)); continue; }
        // A palette that cannot be read would lock the user out of its own settings.
        if (contrast(theme.text, theme.paper) < 4.5 || contrast(theme.text, theme.panel) < 4.5) { reject(QStringLiteral("正文与底色太接近，无法阅读")); continue; }
        if (contrast(theme.muted, theme.paper) < 3 || contrast(theme.muted, theme.rail) < 3) { reject(QStringLiteral("次要文字与底色太接近")); continue; }
        if (contrast(theme.primaryText, theme.primary) < 4.5) { reject(QStringLiteral("主按钮文字与按钮太接近")); continue; }
        result.themes.append(theme);
    }
    return result;
}

QString writeThemeTemplate(const QString& dataDirectory, const Theme& base, QString* error)
{
    const auto folder = themeDirectory(dataDirectory);
    if (!QDir().mkpath(folder)) { if (error) *error = QStringLiteral("无法建立配色文件夹"); return {}; }
    QString path;
    for (int i = 1; i < 100; ++i) {
        path = QDir(folder).filePath(QStringLiteral("my-theme-%1.json").arg(i));
        if (!QFileInfo::exists(path)) break;
        path.clear();
    }
    if (path.isEmpty()) { if (error) *error = QStringLiteral("配色文件过多，请先整理文件夹"); return {}; }
    // A palette file always starts from a built-in one; missing colours fall back to it.
    QString origin = "night";
    for (const auto& t : availableThemes()) if (t.id == base.id && !t.id.startsWith("file-")) origin = t.id;
    QString text = QStringLiteral("{\n  \"name\": \"我的配色\",\n  \"base\": \"%1\",\n  \"colors\": {\n").arg(origin);
    for (const auto& field : fields)
        text += QStringLiteral("    \"%1\": \"%2\"%3\n").arg(field.key, (base.*field.color).name(),
            &field == std::end(fields) - 1 ? QString() : QStringLiteral(","));
    text += QStringLiteral("  },\n  \"meaning\": {\n");
    for (const auto& field : fields)
        text += QStringLiteral("    \"%1\": \"%2\"%3\n").arg(field.key, QString::fromUtf8(field.meaning),
            &field == std::end(fields) - 1 ? QString() : QStringLiteral(","));
    text += "  }\n}\n";
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0 || !file.commit()) {
        if (error) *error = file.errorString();
        return {};
    }
    return path;
}
}
