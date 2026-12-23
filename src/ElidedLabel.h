// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QLabel>

// A one-line label that shows as much of its text as fits, the rest replaced by "..." (at the end, or in the
// middle for file names), with the whole text as tooltip then. It never makes its parent wider.
// Each function is described at its definition in ElidedLabel.cpp.
class ElidedLabel : public QLabel
{
    Q_OBJECT
public:
    explicit ElidedLabel(const QString& text = QString(), Qt::TextElideMode mode = Qt::ElideRight, QWidget* parent = nullptr);
    void setFullText(const QString& text);
    QString fullText() const { return m_full; }
    int fullWidth() const;

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    void refit();
    QString m_full;
    Qt::TextElideMode m_mode;
};
