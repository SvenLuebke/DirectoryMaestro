// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <QStringList>

// The language of Directory Maestro's texts. Translations are compiled into Directory Maestro (translations/maestro_<code>.ts
// -> :/i18n/maestro_<code>.qm); Qt's own texts (standard buttons, file dialogs) come from Qt's
// translations (qtbase_<code>.qm in Qt's translations folder, or "translations" next to Directory Maestro).
// Chosen in Preferences > General > Language; it takes effect when Directory Maestro starts.
namespace Language {

QStringList available();                 // "en" and every compiled-in translation, e.g. "de"
QString nativeName(const QString& code); // "Deutsch", "English"
QString systemLanguage();                // the code the system asks for, if available, else "en"
// Loads the translation: "" = the system's language. Returns the code in use.
QString install(const QString& code);
QString current();

} // namespace Language
