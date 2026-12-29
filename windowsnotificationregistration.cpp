#include "windowsnotificationregistration.h"
#ifdef Q_OS_WIN
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <propvarutil.h>

bool registerWindowsNotifications(QString *error, const QString &appId)
{
    const auto result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW *link = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&link));
    const QString executable = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    if (SUCCEEDED(hr)) {
        link->SetPath(reinterpret_cast<LPCWSTR>(executable.utf16()));
        link->SetWorkingDirectory(reinterpret_cast<LPCWSTR>(QCoreApplication::applicationDirPath().utf16()));
        link->SetIconLocation(reinterpret_cast<LPCWSTR>(executable.utf16()), 0);
        IPropertyStore *properties = nullptr;
        hr = link->QueryInterface(IID_IPropertyStore, reinterpret_cast<void **>(&properties));
        if (SUCCEEDED(hr)) {
            const PROPERTYKEY appIdKey = {{0x9f4c2855, 0x9f79, 0x4b39, {0xa8,0xd0,0xe1,0xd4,0x2d,0xe1,0xd5,0xf3}}, 5};
            const PROPERTYKEY activatorKey = {appIdKey.fmtid, 26};
            // Protocol activation needs no running COM server; the stub CLSID
            // identifies this unpackaged desktop application to Windows.
            CLSID activator = {0x68ebdc45,0x1462,0x4889,{0xa9,0x35,0x50,0x2f,0xe7,0xd4,0x62,0x31}};
            PROPVARIANT value{};
            value.vt = VT_LPWSTR;
            value.pwszVal = reinterpret_cast<LPWSTR>(const_cast<ushort *>(appId.utf16()));
            hr = properties->SetValue(appIdKey, value);
            value.vt = VT_CLSID;
            value.puuid = &activator;
            if (SUCCEEDED(hr)) hr = properties->SetValue(activatorKey, value);
            if (SUCCEEDED(hr)) hr = properties->Commit();
            properties->Release();
        }
        if (SUCCEEDED(hr)) {
            IPersistFile *file = nullptr;
            hr = link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&file));
            if (SUCCEEDED(hr)) {
                const QString programs = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
                QDir().mkpath(programs);
                const QString shortcut = QDir::toNativeSeparators(programs + QLatin1Char('/') +
                    (appId == QStringLiteral("MashghBan.Desktop") ? QStringLiteral("MashghBan") : appId) + QStringLiteral(".lnk"));
                hr = file->Save(reinterpret_cast<LPCOLESTR>(shortcut.utf16()), TRUE);
                if (SUCCEEDED(hr)) SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSH, shortcut.utf16(), nullptr);
                file->Release();
            }
        }
        link->Release();
    }
    if (SUCCEEDED(result)) CoUninitialize();
    if (FAILED(hr)) {
        *error = QStringLiteral("Windows notification registration failed (0x%1).").arg(quint32(hr), 8, 16, QLatin1Char('0'));
        return false;
    }
    QSettings identity(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\AppUserModelId\\") + appId, QSettings::NativeFormat);
    identity.setValue(QStringLiteral("DisplayName"), QStringLiteral("MashghBan"));
    identity.setValue(QStringLiteral("ShowInSettings"), 1);
    identity.setValue(QStringLiteral("CustomActivator"), QStringLiteral("{68EBDC45-1462-4889-A935-502FE7D46231}"));
    identity.sync();
    if (identity.status() != QSettings::NoError) {
        *error = QStringLiteral("Could not register the Windows notification identity.");
        return false;
    }
    if (appId != QStringLiteral("MashghBan.Desktop")) return true;
    QSettings protocol(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\mashghban"), QSettings::NativeFormat);
    protocol.setValue(QStringLiteral("."), QStringLiteral("URL:MashghBan"));
    protocol.setValue(QStringLiteral("URL Protocol"), QString());
    protocol.setValue(QStringLiteral("shell/open/command/."), QStringLiteral("\"%1\" \"%2\"").arg(executable, QStringLiteral("%1")));
    protocol.sync();
    if (protocol.status() != QSettings::NoError) {
        *error = QStringLiteral("Could not register notification click handling.");
        return false;
    }
    return true;
}
#endif
