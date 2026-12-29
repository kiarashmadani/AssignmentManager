#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QDateTime>

namespace NotificationPlan {
// Assignments contain persistent IDs and absolute UTC deadline milliseconds.
QJsonObject build(const QJsonArray &assignments, const QString &language,
                  qint64 now = QDateTime::currentMSecsSinceEpoch());
}
