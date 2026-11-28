#pragma once

// Версия АРМ-ШН для заголовка окна, журнала и --version.
// arm_shn_version.h генерируется при каждой сборке (cmake/version.cmake):
// версия проекта (CMakeLists.txt, project VERSION), коммит git и его дата.

#include <QString>

#if __has_include("arm_shn_version.h")
#include "arm_shn_version.h"
#else
#define ARM_SHN_VERSION "?"
#define ARM_SHN_GIT ""
#define ARM_SHN_GIT_DATE ""
#endif

// «1.1.0» — номер версии
inline QString armShnVersion() { return QStringLiteral(ARM_SHN_VERSION); }

// «1.1.0 (80da02e от 28.11.2026)» — версия со сборкой
inline QString armShnVersionFull()
{
    QString s = QStringLiteral(ARM_SHN_VERSION);
    const QString git = QStringLiteral(ARM_SHN_GIT);
    const QString date = QStringLiteral(ARM_SHN_GIT_DATE);
    if (!git.isEmpty())
        s += date.isEmpty() ? QStringLiteral(" (%1)").arg(git)
                            : QStringLiteral(" (%1 от %2)").arg(git, date);
    return s;
}
