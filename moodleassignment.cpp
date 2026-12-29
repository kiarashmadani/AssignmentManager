#include "moodleassignment.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <cmath>

bool parseMoodleAssignments(const QJsonArray &array,
                            QVector<MoodleAssignment> *assignments,
                            QString *error)
{
    static const QRegularExpression idPattern(QStringLiteral("^moodle_assign_[0-9]+$"));
    static const QRegularExpression offsetPattern(QStringLiteral("(Z|[+-][0-9]{2}:[0-9]{2})$"));
    QVector<MoodleAssignment> parsed;
    QSet<QString> ids;
    parsed.reserve(array.size());
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        MoodleAssignment item;
        item.externalId = object.value("id").toString();
        item.title = object.value("title").toString().trimmed();
        item.description = object.value("description").toString();
        item.course = object.value("course").toString().trimmed();
        const QString date = object.value("deadline").toString();
        item.deadline = QDateTime::fromString(date, Qt::ISODate);
        const double timestamp = object.value("updatedAt").toDouble(-1);
        if (!value.isObject() || !idPattern.match(item.externalId).hasMatch()
            || ids.contains(item.externalId) || item.title.isEmpty()
            || !object.value("description").isString() || item.course.isEmpty()
            || !item.deadline.isValid() || !offsetPattern.match(date).hasMatch()
            || !object.value("updatedAt").isDouble() || !std::isfinite(timestamp)
            || timestamp < 0 || timestamp > 9007199254740991.0
            || std::floor(timestamp) != timestamp) {
            if (error)
                *error = QCoreApplication::translate("MoodleClient",
                    "Moodle returned an invalid or duplicate assignment. Your saved cards were kept.");
            return false;
        }
        item.updatedAt = static_cast<qint64>(timestamp);
        ids.insert(item.externalId);
        parsed.append(item);
    }
    if (assignments)
        *assignments = parsed;
    return true;
}
