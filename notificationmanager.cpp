#include "notificationmanager.h"
#include "notificationplan.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QSettings>
#include <QJsonDocument>
#include <QSaveFile>
#include <QFile>
#include <QDir>
#include <QStandardPaths>
#include <QTimer>
#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif
#ifdef Q_OS_WIN
#include "windowsnotificationregistration.h"
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

NotificationManager::NotificationManager(QObject *parent) : QObject(parent)
{
    QSettings settings;
    m_enabled = settings.value(QStringLiteral("notifications/enabled"), false).toBool();
    m_language = settings.value(QStringLiteral("notifications/language"), QStringLiteral("en")).toString();
    if (qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive) synchronize();
        });
    }
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &NotificationManager::refreshStatus);
    timer->start(2000);
#ifdef Q_OS_WIN
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
        // Finish handing the latest snapshot to Windows before Qt destroys
        // QProcess. Scheduled reminders then need no app process at all.
        for (int attempt = 0; attempt < 3 && m_windowsProcess && m_windowsProcess->state() != QProcess::NotRunning; ++attempt)
            m_windowsProcess->waitForFinished(10000);
    });
#endif
}

QString NotificationManager::text(const char *english, const char *persian) const
{
    return QString::fromUtf8(m_language == QStringLiteral("fa") ? persian : english);
}
void NotificationManager::setStatus(const QString &status)
{
    if (m_status == status) return;
    m_status = status;
    emit changed();
}
void NotificationManager::setConnected(bool connected)
{
    if (m_connected == connected) return;
    m_connected = connected;
    emit changed();
}
bool NotificationManager::enabled() const
{
#ifdef __EMSCRIPTEN__
    return EM_ASM_INT({ return Boolean(window.MashghBanNotifications?.enabled()); });
#else
    return m_enabled;
#endif
}
bool NotificationManager::connected() const
{
#ifdef __EMSCRIPTEN__
    return EM_ASM_INT({ return Boolean(window.MashghBanNotifications?.connected?.()); });
#else
    return m_enabled && m_connected;
#endif
}
void NotificationManager::setLanguage(const QString &language)
{
    m_language = language == QStringLiteral("fa") ? QStringLiteral("fa") : QStringLiteral("en");
    QSettings().setValue(QStringLiteral("notifications/language"), m_language);
    synchronize();
}
void NotificationManager::update(const QJsonArray &assignments)
{
    m_assignments = assignments;
    synchronize();
}
void NotificationManager::enable()
{
#ifdef __EMSCRIPTEN__
    // This call stays on the user click stack for Safari permission requests.
    EM_ASM({ window.MashghBanNotifications?.enable(); });
#else
    m_enabled = true;
    QSettings().setValue(QStringLiteral("notifications/enabled"), true);
#ifdef Q_OS_ANDROID
    auto context = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>("org/qtproject/example/NotificationScheduler", "requestPermissions",
                                     "(Landroid/content/Context;)V", context.object<jobject>());
#endif
    synchronize();
#endif
    refreshStatus();
    emit changed();
}
void NotificationManager::disable()
{
    setConnected(false);
#ifdef __EMSCRIPTEN__
    EM_ASM({ window.MashghBanNotifications?.disable(); });
#else
    m_enabled = false;
    QSettings().setValue(QStringLiteral("notifications/enabled"), false);
    synchronize();
#endif
    refreshStatus();
    emit changed();
}
void NotificationManager::synchronize()
{
    const auto plan = NotificationPlan::build(m_assignments, m_language);
    const auto data = QJsonDocument(plan).toJson(QJsonDocument::Compact);
#ifdef __EMSCRIPTEN__
    EM_ASM({ window.MashghBanNotifications?.setSnapshot(JSON.parse(UTF8ToString($0))); }, data.constData());
#elif defined(Q_OS_ANDROID)
    const auto scheduled = QJniObject::fromString(QString::fromUtf8(QJsonDocument(m_enabled ? plan["reminders"].toArray() : QJsonArray()).toJson(QJsonDocument::Compact)));
    auto context = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>("org/qtproject/example/NotificationScheduler", "replace",
                    "(Landroid/content/Context;Ljava/lang/String;)V", context.object<jobject>(), scheduled.object<jstring>());
#elif defined(Q_OS_WIN)
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/notifications");
    if (!m_enabled && !QFile::exists(folder + QStringLiteral("/reminders.json"))) { refreshStatus(); return; }
    if (m_windowsProcess && m_windowsProcess->state() != QProcess::NotRunning) {
        m_windowsPending = true;
        return;
    }
    if (m_enabled) {
        QString error;
        if (!registerWindowsNotifications(&error)) { setConnected(false); setStatus(error); return; }
    }
    QDir().mkpath(folder);
    const QString helper = QCoreApplication::applicationDirPath() + QStringLiteral("/MashghBan.Reminders.exe");
    if (!QFile::exists(helper)) {
        setConnected(false);
        setStatus(text("The Windows reminder helper is missing from the app folder.", "ابزار یادآوری ویندوز توی پوشهٔ برنامه نیست.")); return;
    }
    QJsonObject queued = plan;
    if (!m_enabled) queued["reminders"] = QJsonArray();
    QSaveFile snapshot(folder + QStringLiteral("/reminders.json"));
    if (!snapshot.open(QIODevice::WriteOnly) || snapshot.write(QJsonDocument(queued).toJson()) < 0 || !snapshot.commit()) {
        setConnected(false);
        setStatus(text("Cannot save pending reminders.", "ذخیرهٔ یادآوری‌ها انجام نشد.")); return;
    }
    if (!m_windowsProcess) {
        m_windowsProcess = new QProcess(this);
        m_windowsProcess->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
            args->flags |= 0x08000000; // CREATE_NO_WINDOW
        });
        m_windowsProcess->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_windowsProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exitStatus) {
            const auto output = QString::fromUtf8(m_windowsProcess->readAll()).trimmed();
            const bool succeeded = exitStatus == QProcess::NormalExit && code == 0;
            setConnected(succeeded && m_enabled && m_windowsProcessEnabled);
            if (succeeded) setStatus(m_enabled ? text("Reminders are scheduled in Windows.", "یادآوری‌ها در ویندوز تنظیم شدن.") : text("Notifications are off.", "اعلان‌ها خاموشن."));
            else setStatus(text("Windows could not schedule reminders: ", "ویندوز نتونست یادآوری‌ها رو تنظیم کنه: ") + output.left(500));
            if (m_windowsPending) { m_windowsPending = false; synchronize(); }
        });
        connect(m_windowsProcess, &QProcess::errorOccurred, this, [this] {
            setConnected(false);
            setStatus(text("Cannot start the Windows reminder helper.", "ابزار یادآوری ویندوز اجرا نشد."));
        });
    }
    setStatus(text("Scheduling reminders…", "در حال تنظیم یادآوری‌ها…"));
    m_windowsProcessEnabled = m_enabled;
    m_windowsProcess->start(helper, {snapshot.fileName()});
#endif
    refreshStatus();
}
void NotificationManager::refreshStatus()
{
#ifdef __EMSCRIPTEN__
    const auto bytes = m_language.toUtf8();
    char *status = reinterpret_cast<char *>(EM_ASM_PTR({
        return stringToNewUTF8(window.MashghBanNotifications?.status(UTF8ToString($0)) || 'Notifications unavailable.');
    }, bytes.constData()));
    setStatus(QString::fromUtf8(status));
    free(status);
    emit changed();
#elif defined(Q_OS_ANDROID)
    if (!m_enabled) { setConnected(false); setStatus(text("Notifications are off.", "اعلان‌ها خاموشن.")); return; }
    auto context = QNativeInterface::QAndroidApplication::context();
    const int state = QJniObject::callStaticMethod<jint>("org/qtproject/example/NotificationScheduler", "permissionState",
        "(Landroid/content/Context;)I", context.object<jobject>());
    // Keep the setup action available until precise reminder timing is allowed.
    setConnected(state == 2);
    setStatus(state == 0 ? text("Allow notifications in Android Settings.", "اعلان‌ها رو توی تنظیمات اندروید فعال کن.") : state == 1
        ? text("Reminders are enabled; allow precise alarms for accurate timing.", "یادآوری‌ها روشنن؛ برای زمان دقیق، مجوز زنگ‌های دقیق رو فعال کن.")
        : text("Reminders are scheduled, including while the app is closed.", "یادآوری‌ها تنظیم شدن، حتی وقتی برنامه بسته‌ست."));
#elif !defined(Q_OS_WIN)
    setConnected(false);
    setStatus(text("Notifications are not available on this platform yet.", "اعلان‌ها هنوز روی این پلتفرم پشتیبانی نمی‌شن."));
#else
    if (!m_enabled && m_status.isEmpty()) setStatus(text("Notifications are off.", "اعلان‌ها خاموشن."));
#endif
}
