#pragma once
#include <QDir>
#include <QFileInfo>
#include <QString>
namespace StyleFiles {
inline bool isImage(const QString &path) {
  return QStringList{"png", "jpg", "jpeg", "webp", "gif"}.contains(QFileInfo(path).suffix().toLower());
}
inline bool isSource(const QString &path) {
  return QStringList{"html", "htm", "css", "js", "mjs", "json", "md", "txt", "svg"}
      .contains(QFileInfo(path).suffix().toLower());
}
inline QString resolve(const QString &root, const QString &relative,
                       QString *error = nullptr) {
  auto reject = [&](const QString &message) {
    if (error)
      *error = message;
    return QString();
  };
  if (relative.split('/').contains(".."))
    return reject(QStringLiteral("不允许访问项目目录外的父级路径（..）。"));
  if (relative.isEmpty() || QDir::isAbsolutePath(relative) ||
      relative.contains('\\') ||
      relative.contains(':'))
    return reject(QStringLiteral("只能访问项目目录内的相对文件路径。"));
  const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
  if (canonicalRoot.isEmpty())
    return reject(QStringLiteral("项目目录不存在。"));
  QString current = canonicalRoot;
  for (const auto &component : relative.split('/', Qt::SkipEmptyParts)) {
    current = QDir(current).filePath(component);
    const QFileInfo part(current);
    if (part.isSymLink() || part.isJunction())
      return reject(QStringLiteral("不读取符号链接或目录联接。"));
  }
  const QFileInfo file(current);
  const auto path = file.canonicalFilePath();
  if (!file.isFile())
    return reject(QStringLiteral("项目内文件不存在或不是普通文件。"));
  if (!path.startsWith(canonicalRoot + "/", Qt::CaseInsensitive))
    return reject(QStringLiteral("文件解析后超出项目目录。"));
  return path;
}
} // namespace StyleFiles
