#include "moodlecredentials.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#elif defined(Q_OS_ANDROID)
#include <QCoreApplication>
#include <QJniObject>
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif

#ifdef Q_OS_WIN
static QString sessionPath()
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(directory);
    return QDir(directory).filePath(QStringLiteral("moodle-session.dat"));
}
#endif

QByteArray MoodleCredentials::read()
{
#ifdef Q_OS_WIN
    QFile file(sessionPath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QByteArray encrypted = file.readAll();
    DATA_BLOB input{static_cast<DWORD>(encrypted.size()),
                    reinterpret_cast<BYTE *>(encrypted.data())};
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &output))
        return {};
    const QByteArray session(reinterpret_cast<const char *>(output.pbData), output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return session;
#elif defined(Q_OS_ANDROID)
    const auto context = QNativeInterface::QAndroidApplication::context();
    return QJniObject::callStaticObjectMethod(
        "org/qtproject/example/MoodleSessionStore", "read",
        "(Landroid/content/Context;)Ljava/lang/String;",
        context.object<jobject>()).toString().toUtf8();
#elif defined(__EMSCRIPTEN__)
    const int length = EM_ASM_INT({
        try { return new TextEncoder().encode(sessionStorage.getItem('mashghban_moodle_session') || String()).length; }
        catch (e) { return 0; }
    });
    if (length <= 0 || length > 65536)
        return {};
    QByteArray value(length, char(0));
    const bool copied = EM_ASM_INT({
        try {
            const bytes = new TextEncoder().encode(sessionStorage.getItem('mashghban_moodle_session') || String());
            if (bytes.length !== $1) return 0;
            HEAPU8.set(bytes, $0);
            return 1;
        } catch (e) { return 0; }
    }, value.data(), length);
    return copied ? value : QByteArray();
#else
    return {};
#endif
}

bool MoodleCredentials::write(const QByteArray &session)
{
#ifdef Q_OS_WIN
    DATA_BLOB input{static_cast<DWORD>(session.size()),
                    reinterpret_cast<BYTE *>(const_cast<char *>(session.constData()))};
    DATA_BLOB output{};
    if (!CryptProtectData(&input, L"MashghBan Moodle session", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &output))
        return false;
    QSaveFile file(sessionPath());
    const bool opened = file.open(QIODevice::WriteOnly);
    const bool written = opened && file.write(reinterpret_cast<const char *>(output.pbData),
                                              output.cbData) == output.cbData;
    LocalFree(output.pbData);
    return written && file.commit();
#elif defined(Q_OS_ANDROID)
    const auto context = QNativeInterface::QAndroidApplication::context();
    const auto value = QJniObject::fromString(QString::fromUtf8(session));
    return QJniObject::callStaticMethod<jboolean>(
        "org/qtproject/example/MoodleSessionStore", "write",
        "(Landroid/content/Context;Ljava/lang/String;)Z",
        context.object<jobject>(), value.object<jstring>());
#elif defined(__EMSCRIPTEN__)
    return EM_ASM_INT({
        try {
            sessionStorage.setItem('mashghban_moodle_session', UTF8ToString($0));
            return 1;
        } catch (e) { return 0; }
    }, session.constData());
#else
    Q_UNUSED(session);
    return false;
#endif
}

bool MoodleCredentials::clear()
{
#ifdef Q_OS_WIN
    return !QFile::exists(sessionPath()) || QFile::remove(sessionPath());
#elif defined(Q_OS_ANDROID)
    const auto context = QNativeInterface::QAndroidApplication::context();
    return QJniObject::callStaticMethod<jboolean>(
        "org/qtproject/example/MoodleSessionStore", "clear",
        "(Landroid/content/Context;)Z", context.object<jobject>());
#elif defined(__EMSCRIPTEN__)
    return EM_ASM_INT({
        try { sessionStorage.removeItem('mashghban_moodle_session'); return 1; }
        catch (e) { return 0; }
    });
#else
    return true;
#endif
}
