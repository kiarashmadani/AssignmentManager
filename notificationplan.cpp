#include "notificationplan.h"
#include <QFile>
#include <QJsonDocument>
#include <QSet>

QJsonObject NotificationPlan::build(const QJsonArray &assignments, const QString &language, qint64 now)
{
    static const auto copy = [] {
        QFile file(QStringLiteral(":/notifications/messages.json"));
        if (!file.open(QIODevice::ReadOnly))
            qFatal("Missing reminder message resource");
        return QJsonDocument::fromJson(file.readAll()).object();
    }();
    const QString locale = language == QStringLiteral("fa") ? QStringLiteral("fa") : QStringLiteral("en");
    const auto offsets = copy["offsets"].toArray();
    const auto messages = copy[locale].toArray();
    QJsonArray pending, reminders;
    QSet<QString> seen;
    for (const auto &value : assignments) {
        const auto assignment = value.toObject();
        const QString id = assignment["id"].toString();
        const qint64 deadline = assignment["deadline"].toInteger();
        if (id.isEmpty() || seen.contains(id) || deadline <= now || assignment["isCompleted"].toBool())
            continue;
        seen.insert(id);
        pending.append(assignment);
        for (qsizetype i = 0; i < offsets.size(); ++i) {
            const qint64 at = deadline - offsets[i].toInteger() * 1000;
            if (at <= now)
                continue;
            reminders.append(QJsonObject {
                {"id", id + QLatin1Char(':') + QString::number(i)},
                {"at", at}, {"deadline", deadline}, {"assignmentId", id},
                {"title", assignment["course"].toString() + QStringLiteral(" | ") + assignment["title"].toString()},
                {"body", messages[i]}, {"language", locale}
            });
        }
    }
    return {{"language", locale}, {"assignments", pending}, {"reminders", reminders}};
}
