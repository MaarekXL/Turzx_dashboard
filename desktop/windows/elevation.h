#pragma once

#include <QCoreApplication>
#include <QDir>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

namespace win {
inline bool isElevated()
{
    return IsUserAnAdmin();
}

inline bool relaunchElevated(bool minimized = false, const QString &language = {})
{
    const auto executable = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QString arguments = QStringLiteral("--wait-for-instance");
    if (minimized)
        arguments += QStringLiteral(" --start-minimized");
    if (language == QStringLiteral("fr") || language == QStringLiteral("en"))
        arguments += QStringLiteral(" --language ") + language;
    const auto result = ShellExecuteW(nullptr, L"runas", reinterpret_cast<LPCWSTR>(executable.utf16()),
                                     reinterpret_cast<LPCWSTR>(arguments.utf16()), nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}
}
