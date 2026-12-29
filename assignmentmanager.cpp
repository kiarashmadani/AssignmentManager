#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include "assignmentmanager.h"
#include "moodleassignment.h"
#include <QFile>
#include <QSaveFile>
#include <QHash>

static QString getStorageFilePath();

static QDateTime assignmentDeadline(const Assignment &item)
{
    return item.remoteDeadline.isValid()
        ? item.remoteDeadline : QDateTime(item.dueDate, item.dueTime);
}

AssignmentManager::AssignmentManager(QObject *parent, const QString &storageFile)
    : QAbstractListModel{parent},
      m_storageFile(storageFile.isEmpty() ? getStorageFilePath() : storageFile)
{
    loadFromFiles();
}

int AssignmentManager::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;

    return static_cast<int>(m_assignments.size());
}

QHash<int, QByteArray> AssignmentManager::roleNames() const
{
    return {
        { TitleRole,           "title" },
        { DescriptionRole,     "descriptions" },
        { CourseRole,          "course" },
        { DayRole,             "day" },
        { DeadlineHoursRole,   "deadlineHours" },
        { DeadlineMinutesRole, "deadlineMinutes" },
        { IsCompletedRole,     "isCompleted" },
        { IsOverdueRole,       "isOverdue" },
        { IsUrgentRole,        "isUrgent" },
        { ExternalIdRole,      "externalId" },
        { SourceScopeRole,     "sourceScope" },
        { DeadlineRole,        "deadline" }
    };
}

QVariant AssignmentManager::data(const QModelIndex &index, int role) const
{
    int row = index.row();
    if (!index.isValid() || row < 0 || row >= static_cast<int>(m_assignments.size()))
        return QVariant();

    const Assignment &item = m_assignments[row];

    const QDateTime localDeadline = assignmentDeadline(item).toLocalTime();
    switch (role) {
    case ExternalIdRole:
        return item.externalId;
    case SourceScopeRole:
        return item.sourceScope;
    case DeadlineRole:
        return assignmentDeadline(item);
    case TitleRole:
        return item.title;
    case DescriptionRole:
        return item.description;
    case CourseRole:
        return item.course;
    case IsCompletedRole:
        return item.isCompleted;
    case IsUrgentRole:
        return item.isUrgent;
    case IsOverdueRole: {
        if (item.isCompleted)
            return false;
        const QDateTime deadline = assignmentDeadline(item);
        return deadline < QDateTime::currentDateTime();
    }
    case DayRole:
        if (localDeadline.date() == QDate::currentDate())
            return tr("Today");
        if (localDeadline.date() == QDate::currentDate().addDays(1))
            return tr("Tomorrow");
        return localDeadline.date().toString("MMM d");
    case DeadlineHoursRole:
        return localDeadline.time().toString("HH");
    case DeadlineMinutesRole:
        return localDeadline.time().toString("mm");
    default:
        return QVariant();
    }
}

bool AssignmentManager::addAssignment(
    const QString &title,
    const QString &description,
    const QString &course,
    int year, int month, int day,
    int hour, int minute,
    bool isUrgent)
{
    if (title.trimmed().isEmpty() || course.trimmed().isEmpty())
    {
        emit validationError(tr("Please fill at least Title and Course!"));
        return false;
    }

    QDate dueDate(year, month, day);
    if (!dueDate.isValid())
    {
        emit validationError(tr("Please select a valid date!"));
        return false;
    }

    Assignment addedAssignment;
    addedAssignment.title = title.trimmed();
    addedAssignment.description = description.trimmed();
    addedAssignment.course = course.trimmed();
    addedAssignment.dueTime = QTime(hour, minute);
    addedAssignment.dueDate = dueDate;
    addedAssignment.isCompleted = false;
    addedAssignment.isUrgent = isUrgent;

    int newRow = static_cast<int>(m_assignments.size());
    beginInsertRows(QModelIndex(), newRow, newRow);
    m_assignments.push_back(addedAssignment);
    endInsertRows();
    saveToFiles();
    emit statesChanged();
    return true;
}



void AssignmentManager::getCalendarOnline()
{
    QDate currentDate = QDate::currentDate();
    QTime currentTime = QTime::currentTime();

    int year = currentDate.year();
    int month = currentDate.month();
    int day = currentDate.day();
    int hour = currentTime.hour();
    int minute = currentTime.minute();

    emit onlineCalendarReady(year, month, day, hour, minute);
}

static QString getStorageFilePath()
{
#ifdef __EMSCRIPTEN__
    return QStringLiteral("/assignments_data/assignments.json");
#else
    QString folderPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir dir(folderPath);
    if (!dir.exists())
        dir.mkpath(".");
    return dir.filePath("assignments.json");
#endif
}

void AssignmentManager::saveToFiles()
{
    QString filePath = m_storageFile;

    QJsonArray array;
    for (const auto& item : m_assignments)
    {
        QJsonObject obj;
        obj["externalId"] = item.externalId;
        obj["sourceScope"] = item.sourceScope;
        obj["remoteDeadline"] = item.remoteDeadline.toUTC().toString(Qt::ISODateWithMs);
        obj["remoteUpdatedAt"] = item.remoteUpdatedAt;
        obj["title"]       = item.title;
        obj["description"] = item.description;
        obj["course"]      = item.course;
        obj["dueDate"]     = item.dueDate.toString(Qt::ISODate);
        obj["dueTime"]     = item.dueTime.toString("HH:mm");
        obj["isCompleted"] = item.isCompleted;
        obj["isUrgent"]    = item.isUrgent;

        array.append(obj);
    }

    QJsonDocument doc(array);
    QSaveFile file(filePath);
    if (file.open(QIODevice::WriteOnly))
    {
        const QByteArray json = doc.toJson();
        if (file.write(json) != json.size() || !file.commit()) {
            emit validationError(tr("Could not save assignments on this device."));
            return;
        }

#ifdef __EMSCRIPTEN__
        EM_ASM(
            FS.syncfs(false, function (err) {
                if (err) console.error("IDBFS save error:", err);
                else console.log("Assignments saved to browser IndexedDB!");
            });
        );
#endif
    } else {
        emit validationError(tr("Could not save assignments on this device."));
    }
}

void AssignmentManager::loadFromFiles()
{
    QString filePath = m_storageFile;

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return;

    QByteArray data = file.readAll();
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray())
        return;
    const QJsonArray array = doc.array();

    beginResetModel();
    m_assignments.clear();
    for (const auto& val : array)
    {
        QJsonObject obj = val.toObject();
        Assignment item;
        item.externalId = obj["externalId"].toString();
        item.sourceScope = obj["sourceScope"].toString();
        item.remoteDeadline = QDateTime::fromString(obj["remoteDeadline"].toString(), Qt::ISODateWithMs);
        item.remoteUpdatedAt = obj["remoteUpdatedAt"].toInteger();

        item.title       = obj["title"].toString();
        item.description = obj["description"].toString();
        item.course      = obj["course"].toString();
        item.dueDate     = QDate::fromString(obj["dueDate"].toString(), Qt::ISODate);
        item.dueTime     = QTime::fromString(obj["dueTime"].toString(), "HH:mm");
        item.isCompleted = obj["isCompleted"].toBool();
        item.isUrgent    = obj["isUrgent"].toBool();

        m_assignments.push_back(item);
    }
    endResetModel();
    emit statesChanged();
}


bool AssignmentManager::mergeMoodleAssignments(const QJsonArray &array, const QString &sourceScope)
{
    QVector<MoodleAssignment> incoming;
    QString error;
    if (sourceScope.isEmpty() || !parseMoodleAssignments(array, &incoming, &error)) {
        emit validationError(error.isEmpty() ? tr("Missing Moodle connection scope.") : error);
        return false;
    }
    QHash<QString, int> rows;
    for (int row = 0; row < static_cast<int>(m_assignments.size()); ++row) {
        const auto &item = m_assignments[row];
        if (item.sourceScope == sourceScope && !item.externalId.isEmpty())
            rows.insert(item.externalId, row);
    }
    bool changed = false;
    for (const auto &remote : incoming) {
        const int existing = rows.value(remote.externalId, -1);
        if (existing >= 0) {
            auto &local = m_assignments[existing];
            if (local.title == remote.title && local.description == remote.description
                && local.course == remote.course && local.remoteDeadline == remote.deadline
                && local.remoteUpdatedAt == remote.updatedAt)
                continue;
            local.title = remote.title;
            local.description = remote.description;
            local.course = remote.course;
            local.remoteDeadline = remote.deadline;
            local.remoteUpdatedAt = remote.updatedAt;
            const auto date = remote.deadline.toLocalTime();
            local.dueDate = date.date();
            local.dueTime = date.time();
            const auto modelIndex = index(existing);
            emit dataChanged(modelIndex, modelIndex, {TitleRole, DescriptionRole, CourseRole,
                DayRole, DeadlineHoursRole, DeadlineMinutesRole, IsOverdueRole, DeadlineRole});
        } else {
            Assignment item;
            item.externalId = remote.externalId;
            item.sourceScope = sourceScope;
            item.title = remote.title;
            item.description = remote.description;
            item.course = remote.course;
            item.remoteDeadline = remote.deadline;
            item.remoteUpdatedAt = remote.updatedAt;
            const auto date = remote.deadline.toLocalTime();
            item.dueDate = date.date();
            item.dueTime = date.time();
            const int row = static_cast<int>(m_assignments.size());
            beginInsertRows(QModelIndex(), row, row);
            m_assignments.push_back(item);
            endInsertRows();
            rows.insert(item.externalId, row);
        }
        changed = true;
    }
    // A missing remote record is retained until the server defines deletion semantics.
    if (changed) {
        saveToFiles();
        emit statesChanged();
    }
    return true;
}

void AssignmentManager::clearMoodleAssignments(const QString &sourceScope)
{
    bool changed = false;
    for (int row = static_cast<int>(m_assignments.size()) - 1; row >= 0; --row) {
        const auto &item = m_assignments[row];
        if (item.externalId.isEmpty() || (!sourceScope.isEmpty() && item.sourceScope != sourceScope))
            continue;
        beginRemoveRows(QModelIndex(), row, row);
        m_assignments.erase(m_assignments.begin() + row);
        endRemoveRows();
        changed = true;
    }
    if (changed) {
        saveToFiles();
        emit statesChanged();
    }
}

void AssignmentManager::toggleCompleted(int row)
{
    if (row < 0 || row >= static_cast<int>(m_assignments.size()))
        return;

    m_assignments[row].isCompleted = !m_assignments[row].isCompleted;
    bool isCompleted = m_assignments[row].isCompleted;
    QString title = m_assignments[row].title;

    QModelIndex idx = index(row);
    emit dataChanged(idx, idx, { IsCompletedRole, IsOverdueRole, IsUrgentRole });
    saveToFiles();
    emit statesChanged();
    emit assignmentToggled(title, isCompleted);
}

bool AssignmentManager::deleteAssignment(int row)
{
    if (row < 0 || row >= static_cast<int>(m_assignments.size()))
        return false;

    QString title = m_assignments[row].title;
    beginRemoveRows(QModelIndex(), row, row);
    m_assignments.erase(m_assignments.begin() + row);
    endRemoveRows();
    saveToFiles();
    emit statesChanged();
    emit assignmentDeleted(title);
    return true;
}



int AssignmentManager::totalCount() const
{
    return static_cast<int>(m_assignments.size());
}

int AssignmentManager::totalCompleted() const
{
    int count = 0;
    for (const auto &item : m_assignments) {
        if (item.isCompleted)
            count++;
    }
    return count;
}

int AssignmentManager::dueCompleteToday() const
{
    int count = 0;
    QDate today = QDate::currentDate();
    for (const auto &item : m_assignments) {
        if (assignmentDeadline(item).toLocalTime().date() == today && !item.isCompleted)
            count++;
    }
    return count;
}

int AssignmentManager::overdueCount() const
{
    int count = 0;
    QDateTime now = QDateTime::currentDateTime();
    for (const auto &item : m_assignments) {
        if (!item.isCompleted && assignmentDeadline(item) < now)
            count++;
    }
    return count;
}

int AssignmentManager::urgentCount() const
{
    int count = 0;
    for (const auto &item : m_assignments) {
        if (item.isUrgent && !item.isCompleted)
            count++;
    }
    return count;
}

int AssignmentManager::urgentPendingCount() const
{
    int count = 0;
    QDateTime now = QDateTime::currentDateTime();
    for (const auto &item : m_assignments) {
        if (item.isUrgent && !item.isCompleted && assignmentDeadline(item) >= now)
            count++;
    }
    return count;
}

int AssignmentManager::completionPercentage() const
{
    if (m_assignments.empty())
        return 0;

    return static_cast<int>((static_cast<double>(totalCompleted()) / m_assignments.size()) * 100.0);
}

qreal AssignmentManager::completionRatio() const
{
    if (m_assignments.empty())
        return 0.0;

    return static_cast<qreal>(totalCompleted()) / static_cast<qreal>(m_assignments.size());
}

qreal AssignmentManager::overdueRatio() const
{
    if (m_assignments.empty())
        return 0.0;

    return static_cast<qreal>(overdueCount()) / static_cast<qreal>(m_assignments.size());
}

qreal AssignmentManager::urgentRatio() const
{
    if (m_assignments.empty())
        return 0.0;

    return static_cast<qreal>(urgentCount()) / static_cast<qreal>(m_assignments.size());
}

qreal AssignmentManager::urgentPendingRatio() const
{
    if (m_assignments.empty())
        return 0.0;

    return static_cast<qreal>(urgentPendingCount()) / static_cast<qreal>(m_assignments.size());
}

void AssignmentManager::syncThemeToWeb(int themeIndex, const QString &languageCode, const QString &bg, const QString &primary, const QString &accent, const QString &secondary, bool isDark)
{
#ifdef __EMSCRIPTEN__
    EM_ASM({
        try {
            localStorage.setItem('mashghban_theme', JSON.stringify({
                themeIndex: $0,
                languageCode: UTF8ToString($1),
                bg: UTF8ToString($2),
                primary: UTF8ToString($3),
                accent: UTF8ToString($4),
                secondary: UTF8ToString($5),
                isDark: Boolean($6)
            }));
        } catch (e) {
            console.error("Theme sync error:", e);
        }
    }, themeIndex, languageCode.toUtf8().constData(), bg.toUtf8().constData(), primary.toUtf8().constData(), accent.toUtf8().constData(), secondary.toUtf8().constData(), isDark ? 1 : 0);
#else
    Q_UNUSED(themeIndex);
    Q_UNUSED(languageCode);
    Q_UNUSED(bg);
    Q_UNUSED(primary);
    Q_UNUSED(accent);
    Q_UNUSED(secondary);
    Q_UNUSED(isDark);
#endif
}

int AssignmentManager::getSavedThemeIndex() const
{
#ifdef __EMSCRIPTEN__
    return EM_ASM_INT({
        try {
            var data = JSON.parse(localStorage.getItem('mashghban_theme') || '{}');
            if (typeof data.themeIndex === 'number' && data.themeIndex >= 0) {
                return data.themeIndex;
            }
        } catch(e) {}
        return -1;
    });
#else
    return -1;
#endif
}

QString AssignmentManager::getSavedLanguage() const
{
#ifdef __EMSCRIPTEN__
    int langId = EM_ASM_INT({
        try {
            var data = JSON.parse(localStorage.getItem('mashghban_theme') || '{}');
            if (data.languageCode === 'fa') return 2;
            if (data.languageCode === 'en') return 1;
        } catch(e) {}
        return 0;
    });
    if (langId == 2) return QStringLiteral("fa");
    if (langId == 1) return QStringLiteral("en");
    return QString();
#else
    return QString();
#endif
}

