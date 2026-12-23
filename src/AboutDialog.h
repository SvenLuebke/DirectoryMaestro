// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDialog>
#include <QString>

// Help > About Directory Maestro: name, version with the git commit it was built from, Qt version,
// system and the settings folder, the licence notice. "Copy" puts the details on the clipboard (for bug
// reports); "Licences" shows the licences (showLicences).
class AboutDialog : public QDialog
{
    Q_OBJECT
public:
    explicit AboutDialog(QWidget* parent = nullptr);
    static QString version();       // "0.1.0 (a1b2c3d)", "0.1.0 (a1b2c3d, modified)" or "0.1.0"
    static QString gitHash();       // short hash, empty when not built from a git checkout
    static QString details();       // the plain-text block "Copy" puts on the clipboard
    static QDialog* showLicences(QWidget* parent);   // described at its definition in AboutDialog.cpp
};
