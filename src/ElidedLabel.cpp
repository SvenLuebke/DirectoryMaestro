// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ElidedLabel.h"

/// A label for `text`, shortened by `mode` when it is wider than the label. Its width comes from the layout
/// (horizontal policy Ignored), not from the text. Used for the dock titles (Window) and the jobs' lines (JobRow).
/// Example: new ElidedLabel(path, Qt::ElideMiddle, this)
ElidedLabel::ElidedLabel(const QString& text, Qt::TextElideMode mode, QWidget* parent)
    : QLabel(parent), m_mode(mode)
{
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setFullText(text);
}

/// The text to show (shortened when it does not fit). Example: title->setFullText("holiday.jpg")
void ElidedLabel::setFullText(const QString& text)
{
    m_full = text;
    refit();
}

/// The width the whole text needs, for a parent that shares out its room (JobRow's action and file).
int ElidedLabel::fullWidth() const
{
    const QMargins m = contentsMargins();
    return fontMetrics().horizontalAdvance(m_full) + m.left() + m.right() + 2 * margin() + 1;
}

/// Shortens the text again for the new width.
void ElidedLabel::resizeEvent(QResizeEvent* e)
{
    QLabel::resizeEvent(e);
    refit();
}

/// Shows the full text, shortened with "..." when it is wider than the label; the tooltip has it whole then.
void ElidedLabel::refit()
{
    const QString shown = fontMetrics().elidedText(m_full, m_mode, qMax(0, contentsRect().width() - 2 * margin()));
    if (shown != text()) setText(shown);
    setToolTip(shown == m_full ? QString() : m_full);
}
