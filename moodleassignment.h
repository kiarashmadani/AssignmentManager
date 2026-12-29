#ifndef MOODLEASSIGNMENT_H
#define MOODLEASSIGNMENT_H

#include <QDateTime>
#include <QJsonArray>
#include <QString>
#include <QVector>

struct MoodleAssignment {
    QString externalId;
    QString title;
    QString description;
    QString course;
    QDateTime deadline;
    qint64 updatedAt = 0;
};

// Validate the complete batch before any local cards are changed.
bool parseMoodleAssignments(const QJsonArray &array,
                            QVector<MoodleAssignment> *assignments,
                            QString *error);

#endif
