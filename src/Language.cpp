// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Language.h"

#include <QCoreApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>

namespace Language {

namespace {
QTranslator* g_app = nullptr;
QTranslator* g_qt = nullptr;
QString g_current = QStringLiteral("en");
}

QStringList available()
{
    QStringList out{QStringLiteral("en")};
    for (const QString& f : QDir(QStringLiteral(":/i18n")).entryList({QStringLiteral("maestro_*.qm")}, QDir::Files, QDir::Name)) {
        const QString code = f.mid(8, f.size() - 8 - 3);   // maestro_de.qm -> de
        if (!code.isEmpty() && !out.contains(code)) out << code;
    }
    return out;
}

QString nativeName(const QString& code)
{
    const QLocale l(code);
    QString n = l.nativeLanguageName();
    if (n.isEmpty() || l.language() == QLocale::C) return code;
    if (code == QLatin1String("en")) return QStringLiteral("English");
    n[0] = n[0].toUpper();
    return n;
}

QString systemLanguage()
{
    const QStringList have = available();
    for (const QString& ui : QLocale::system().uiLanguages()) {   // "de-DE", "de", "en-US", ...
        const QString code = QLocale(ui).name().section('_', 0, 0);
        if (have.contains(code)) return code;
    }
    return QStringLiteral("en");
}

QString install(const QString& wanted)
{
    QString code = wanted.isEmpty() ? systemLanguage() : wanted;
    if (!available().contains(code)) code = QStringLiteral("en");
    if (g_app) { QCoreApplication::removeTranslator(g_app); delete g_app; g_app = nullptr; }
    if (g_qt) { QCoreApplication::removeTranslator(g_qt); delete g_qt; g_qt = nullptr; }
    g_current = code;
    if (code == QLatin1String("en")) return code;
    g_app = new QTranslator;
    if (g_app->load(QStringLiteral(":/i18n/maestro_%1.qm").arg(code))) QCoreApplication::installTranslator(g_app);
    // Qt's own texts: from Qt's folder, or "translations" next to Directory Maestro (windeployqt puts them there)
    g_qt = new QTranslator;
    const QStringList dirs{QLibraryInfo::path(QLibraryInfo::TranslationsPath),
                           QCoreApplication::applicationDirPath() + QStringLiteral("/translations")};
    for (const QString& d : dirs) {
        if (g_qt->load(QStringLiteral("qtbase_%1").arg(code), d)) { QCoreApplication::installTranslator(g_qt); break; }
    }
    return code;
}

QString current() { return g_current; }

} // namespace Language
