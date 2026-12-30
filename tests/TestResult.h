// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// The last line every test program prints: its result and the platform it ran on, so a result copied out of a
// build log (GitHub Actions: Linux, Windows, macOS) says where it came from.
// Also shared by every test program: the filter for the offscreen platform's notes (hideOffscreenNotes).
#pragma once

#include <QPoint>
#include <QPointF>
#include <QMessageLogContext>
#include <QString>
#include <QSysInfo>
#include <QtGlobal>
#include <cstdio>
#include <cstdlib>

/// Prints "N FAILURE(S)" or passedText, then the platform (system, processor, Qt version), and returns the
/// program's exit code: 1 when a check failed, else 0. Used at the end of every test's main.
/// Example: return testResult(failures, "all job tests passed");
inline int testResult(int failures, const char* passedText)
{
    if (failures) std::printf("%d FAILURE(S)\n", failures);
    else std::printf("%s\n", passedText);
    std::printf("platform: %s, %s, Qt %s\n", qPrintable(QSysInfo::prettyProductName()),
                qPrintable(QSysInfo::currentCpuArchitecture()), qVersion());
    std::fflush(stdout);
    return failures ? 1 : 0;
}

/// The position for a QDragEnterEvent / QDragMoveEvent made by a test. Qt 6.16 has a constructor taking
/// QPointF and deprecates the one taking QPoint; older Qt has only the QPoint one.
/// Example: QDragMoveEvent move(dragPos(at), Qt::CopyAction, &mime, Qt::LeftButton, {});
#if QT_VERSION >= QT_VERSION_CHECK(6, 16, 0)
inline QPointF dragPos(const QPoint& p) { return QPointF(p); }
#else
inline QPoint dragPos(const QPoint& p) { return p; }
#endif

/// The message handler before hideOffscreenNotes (null: Qt's own).
inline QtMessageHandler& previousTestMessageHandler()
{
    static QtMessageHandler handler = nullptr;
    return handler;
}

/// hideOffscreenNotes' message handler: drops the offscreen platform's "This plugin does not support ..." (raise(),
/// propagateSizeHints(), grabbing the keyboard), hands everything else on unchanged.
inline void dropOffscreenNote(QtMsgType type, const QMessageLogContext& context, const QString& text)
{
    if (text.startsWith(QLatin1String("This plugin does not support"))) return;
    if (QtMessageHandler previous = previousTestMessageHandler()) {
        previous(type, context, text);
        return;
    }
    std::fprintf(stderr, "%s\n", qPrintable(qFormatLogMessage(type, context, text)));
    if (type == QtFatalMsg) std::abort();
}

/// Keeps the test output readable: the tests run on the offscreen platform (no screen), which writes a note each
/// time a window asks for something it cannot do. Every other message still comes through. Called first in every
/// test's main. Example: hideOffscreenNotes();
inline void hideOffscreenNotes()
{
    previousTestMessageHandler() = qInstallMessageHandler(dropOffscreenNote);
}
