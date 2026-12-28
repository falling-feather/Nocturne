#pragma once
#include <QString>
#include <QByteArray>
#include <optional>
namespace PdfDocument {
struct Reference { QString path; QByteArray hash; qint64 bytes=0; };
std::optional<Reference> inspect(const QString& path,QString* error=nullptr,bool contentHash=true);
void describe(const Reference& reference,QString* html,QString* plain);
}
