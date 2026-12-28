#pragma once
#include <QWidget>
#include <QJsonObject>
class Database;
class QLabel;
class ReviewTarget final : public QWidget {
public:
    explicit ReviewTarget(const QString& prefix,QWidget* parent=nullptr);
    void setEntry(Database& database,const QJsonObject& entry);
    QString confirmationText() const { return m_confirmation; }
private:
    QLabel* m_title;
    QLabel* m_destination;
    QString m_confirmation;
};
