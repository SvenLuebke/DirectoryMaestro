// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "PreviewPane.h"
#include "ButtonStyle.h"
#include "DisplayConfig.h"
#include "Archive.h"
#include "Async.h"
#include "FadingScrollBar.h"
#include "FilePane.h"
#include "FolderSize.h"
#include "IcoReader.h"
#include "Icons.h"
#include "SyntaxHighlighter.h"
#include "Sftp.h"
#include "Thumbnails.h"
#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImageReader>
#include <QLabel>
#include <QRegularExpression>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <atomic>
#include <QStringDecoder>
#include <QStringEncoder>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QToolButton>
#include <QTextDocument>
#include <QVBoxLayout>
#include <QCheckBox>
#include <QScrollBar>
#include <QStyleOptionSlider>
#include <QKeyEvent>
#include <algorithm>
#include <QLineEdit>
#include <QTextBlock>
#include <QMouseEvent>
#include <QWheelEvent>
#include <cmath>
#include <functional>

// The text's vertical scrollbar with the find matches marked on it (the lines that have one, and the
// selected one stronger), like an editor's overview ruler. Positions are fractions of the text (0..1).
// A FadingScrollBar like the file lists'; the marks stay fully visible when the bar fades.
class MarkScrollBar : public FadingScrollBar
{
public:
    using FadingScrollBar::FadingScrollBar;
    void setMarks(const QList<double>& marks, double current)
    {
        m_marks = marks;
        m_current = current;
        update();
    }
    QList<double> marks() const { return m_marks; }
    double current() const { return m_current; }
protected:
    void paintEvent(QPaintEvent* e) override
    {
        FadingScrollBar::paintEvent(e);
        if (m_marks.isEmpty() && m_current < 0) return;
        QStyleOptionSlider opt;
        initStyleOption(&opt);
        // the track between the arrow buttons: where the handle can go, plus its own length
        const QRect groove = style()->subControlRect(QStyle::CC_ScrollBar, &opt, QStyle::SC_ScrollBarGroove, this);
        const QRect handle = style()->subControlRect(QStyle::CC_ScrollBar, &opt, QStyle::SC_ScrollBarSlider, this);
        const int top = groove.top() + handle.height() / 2;
        const int span = qMax(1, groove.height() - handle.height());
        auto yOf = [&](double f) { return top + int(f * span); };
        QPainter p(this);
        const int x = groove.left() + 2, w = qMax(3, groove.width() - 4);
        int lastY = -10;
        for (double f : std::as_const(m_marks)) {
            const int y = yOf(f);
            if (y == lastY) continue;   // one mark per pixel row
            lastY = y;
            p.fillRect(QRect(x, y - 1, w, 3), QColor(230, 150, 0));
        }
        if (m_current >= 0) {
            const int y = yOf(m_current);
            p.fillRect(QRect(groove.left(), y - 2, groove.width(), 4), QColor(200, 40, 20));
        }
    }
private:
    QList<double> m_marks;
    double m_current = -1;
};

// A picture: fitted to the pane at first (scaled down, never up beyond twice its size, centred), or zoomed
// by the user: the mouse wheel zooms at the pointer, a drag moves a zoomed picture, a double-click switches
// between fitted and 100 %, Ctrl+Plus / Ctrl+Minus zoom at the middle. Zoom levels count in the file's own
// pixels (fullSize): the image held may be a smaller copy, and needDetail asks for a sharper one when a
// zoom needs it (see PreviewPane::readPicture).
class ImagePreview : public QWidget
{
public:
    explicit ImagePreview(QWidget* parent = nullptr) : QWidget(parent)
    {
        setObjectName("previewImage");
        setFocusPolicy(Qt::ClickFocus);   // for the zoom keys
        setMouseTracking(true);           // the hand pointer over a picture that can be moved
    }
    std::function<void()> needDetail;    // the picture held is too coarse for the zoom: load a sharper one
    std::function<void()> zoomChanged;   // the scale changed (the zoom button shows it)

    /// A new picture, fitted. `full`: its size in the file (the image may be a smaller copy).
    void setImage(const QImage& img, QSize full = {})
    {
        m_img = img;
        m_full = full.isValid() ? full : img.size();
        m_zoom = 0;
        m_detailAsked = false;
        changed();
    }
    /// A sharper copy of the same picture (from needDetail): the view stays as it is.
    void setDetail(const QImage& img)
    {
        if (img.isNull()) return;
        m_img = img;
        update();
    }
    QImage image() const { return m_img; }
    bool fitted() const { return m_zoom <= 0; }
    /// The scale on screen, in the file's pixels: 1 = 100 %.
    double scale() const { return m_zoom > 0 ? m_zoom : fitScale(); }
    /// Fitted (0) or a fixed scale, keeping the point `at` (widget coordinates; default the middle) in place.
    void setZoom(double z, QPointF at = QPointF(-1, -1))
    {
        if (m_img.isNull()) return;
        if (at.x() < 0) at = QRectF(rect()).center();
        const double s0 = scale();
        const QRectF r0 = shownRect();
        const QPointF p = (at - r0.topLeft()) / s0;   // the picture's point under `at`, in file pixels
        if (z > 0) {
            z = qBound(0.02, z, 32.0);
            if (z <= fitScale() && fitScale() < 1) z = 0;   // as small as fitted, or smaller: fitted
        }
        m_zoom = z;
        if (z > 0) m_center = (QRectF(rect()).center() - (at - p * z)) / z;
        changed();
    }
    /// Zooms by a factor at a point; passes exactly 100 % on the way.
    void zoomBy(double f, QPointF at = QPointF(-1, -1))
    {
        const double s0 = scale(), z = s0 * f;
        setZoom((s0 < 1 && z > 1) || (s0 > 1 && z < 1) ? 1.0 : z, at);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (m_img.isNull()) return;
        QPainter p(this);
        const QRectF r = shownRect();
        const QRect visible = r.toAlignedRect().intersected(rect());
        if (m_img.hasAlphaChannel()) {   // a checkerboard shows what is transparent
            const int c = 8;
            p.save();
            p.setClipRect(visible);
            for (int y = visible.top() - (visible.top() - int(r.top())) % c; y < visible.bottom(); y += c)
                for (int x = visible.left() - (visible.left() - int(r.left())) % c; x < visible.right(); x += c)
                    p.fillRect(x, y, c, c, ((x - int(r.left())) / c + (y - int(r.top())) / c) % 2 ? QColor(204, 204, 204) : Qt::white);
            p.restore();
        }
        // smooth while a pixel of the image covers less than 3 on screen; above, the pixels show as squares
        p.setRenderHint(QPainter::SmoothPixmapTransform, r.width() / m_img.width() < 3);
        p.drawImage(r, m_img);
    }
    void resizeEvent(QResizeEvent* e) override
    {
        QWidget::resizeEvent(e);
        changed();
    }
    void wheelEvent(QWheelEvent* e) override
    {
        if (m_img.isNull()) return QWidget::wheelEvent(e);
        const double steps = e->angleDelta().y() / 120.0;
        if (steps != 0) zoomBy(std::pow(1.25, steps), e->position());
        e->accept();
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && movable()) {
            m_dragFrom = e->position();
            m_dragCenter = m_center;
            m_dragging = true;
            setCursor(Qt::ClosedHandCursor);
            return;
        }
        QWidget::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (m_dragging) {
            m_center = m_dragCenter - (e->position() - m_dragFrom) / scale();
            changed();
            return;
        }
        setCursor(movable() ? Qt::OpenHandCursor : Qt::ArrowCursor);
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (m_dragging && e->button() == Qt::LeftButton) {
            m_dragging = false;
            setCursor(movable() ? Qt::OpenHandCursor : Qt::ArrowCursor);
            return;
        }
        QWidget::mouseReleaseEvent(e);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (m_img.isNull() || e->button() != Qt::LeftButton) return QWidget::mouseDoubleClickEvent(e);
        if (!fitted()) setZoom(0);
        else setZoom(fitScale() >= 1 ? 2.0 : 1.0, e->position());   // a small picture: twice its size
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->matches(QKeySequence::ZoomIn)) zoomBy(1.25);
        else if (e->matches(QKeySequence::ZoomOut)) zoomBy(1 / 1.25);
        else QWidget::keyPressEvent(e);
    }

private:
    /// The scale that fits the picture into the pane (at most 1, tiny icons twice their size).
    double fitScale() const
    {
        if (m_full.isEmpty()) return 1;
        const QSize room = rect().adjusted(4, 4, -4, -4).size();
        const double s = qMin(double(room.width()) / m_full.width(), double(room.height()) / m_full.height());
        if (s < 1) return qMax(s, 0.001);
        return m_full.width() < 64 && s >= 2 ? 2.0 : 1.0;
    }
    /// Where the picture is drawn: centred when it fits; zoomed, around m_center without empty margins.
    QRectF shownRect() const
    {
        const double s = scale();
        const QSizeF size(m_full.width() * s, m_full.height() * s);
        const QPointF mid = QRectF(rect()).center();
        QPointF tl = mid - QPointF(size.width() / 2, size.height() / 2);
        if (!fitted()) {
            tl = mid - m_center * s;
            const auto place = [](double pos, double len, double room) {
                return len <= room ? (room - len) / 2 : qBound(room - len, pos, 0.0);
            };
            tl = QPointF(place(tl.x(), size.width(), width()), place(tl.y(), size.height(), height()));
        }
        return QRectF(tl, size);
    }
    bool movable() const
    {
        const QRectF r = shownRect();
        return !fitted() && (r.width() > width() + 0.5 || r.height() > height() + 0.5);
    }
    /// After a zoom, a move or a resize: the centre where the picture really is, repaint, tell, and ask
    /// for a sharper copy when the one held shows its pixels larger than the file's.
    void changed()
    {
        if (!m_img.isNull() && !fitted()) {
            const QRectF r = shownRect();
            m_center = (QRectF(rect()).center() - r.topLeft()) / scale();
        }
        if (!m_detailAsked && !m_img.isNull() && m_img.width() < m_full.width()
            && m_full.width() * scale() > m_img.width() * 1.05 && needDetail) {
            m_detailAsked = true;
            needDetail();
        }
        setCursor(movable() ? Qt::OpenHandCursor : Qt::ArrowCursor);
        update();
        if (zoomChanged) zoomChanged();
    }

    QImage m_img;
    QSize m_full;
    double m_zoom = 0;      // 0: fitted
    QPointF m_center;       // zoomed: the picture's point (file pixels) in the pane's middle
    QPointF m_dragFrom, m_dragCenter;
    bool m_dragging = false;
    bool m_detailAsked = false;
};

// "none": the pane with nothing to show (fields set by name: a brace list would have to name every one)
static PreviewPane::Content nothingSelected()
{
    PreviewPane::Content c;
    c.kind = QStringLiteral("none");
    c.text = PreviewPane::tr("Nothing selected");
    return c;
}

// The text field of the preview, with the line numbers at its left when they are on (as in Qt's "Code
// Editor" example). A wrapped line gets its number once, on its first row.
class NumberedText : public QPlainTextEdit
{
public:
    NumberedText() : m_area(new Area(this))
    {
        m_area->hide();
        connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { updateMargin(); });
        connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect& r, int dy) {
            if (!m_on) return;
            if (dy) m_area->scroll(0, dy);
            else m_area->update(0, r.y(), m_area->width(), r.height());
        });
    }
    /// Shows or hides the numbers.
    void setNumbers(bool on)
    {
        if (on == m_on) return;
        m_on = on;
        m_area->setVisible(on);
        updateMargin();
    }
    bool numbers() const { return m_on; }
    /// A tab is as wide as `chars` characters of the text's font, also after the font changed (Ctrl+wheel).
    void setTabChars(int chars)
    {
        m_tabChars = chars;
        fitTabs();
    }
    /// The width of the numbers' column: the digits of the last line, and a little room (0 when off).
    int numbersWidth() const
    {
        if (!m_on) return 0;
        const int digits = QString::number(qMax(1, blockCount())).size();
        return 10 + fontMetrics().horizontalAdvance(u'9') * digits;
    }

protected:
    void resizeEvent(QResizeEvent* e) override
    {
        QPlainTextEdit::resizeEvent(e);
        placeArea();
    }
    /// A new font (zoomed): the tabs keep their width in characters.
    void changeEvent(QEvent* e) override
    {
        QPlainTextEdit::changeEvent(e);
        if (e->type() == QEvent::FontChange) fitTabs();
    }

private:
    class Area : public QWidget
    {
    public:
        explicit Area(NumberedText* text) : QWidget(text), m_text(text) { setObjectName("previewLineNumbers"); }
    protected:
        void paintEvent(QPaintEvent* e) override { m_text->paintNumbers(e); }
    private:
        NumberedText* m_text;
    };

    void updateMargin()
    {
        setViewportMargins(numbersWidth(), 0, 0, 0);
        placeArea();
    }
    void placeArea()
    {
        const QRect cr = contentsRect();
        m_area->setGeometry(cr.left(), cr.top(), numbersWidth(), cr.height());
    }
    /// The numbers of the lines in view, right-aligned, grey on the window colour.
    void paintNumbers(QPaintEvent* e)
    {
        QPainter p(m_area);
        p.fillRect(e->rect(), palette().color(QPalette::Window));
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.setFont(font());
        QTextBlock block = firstVisibleBlock();
        int number = block.blockNumber();
        int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
        int bottom = top + qRound(blockBoundingRect(block).height());
        const int w = m_area->width() - 5, h = fontMetrics().height();
        while (block.isValid() && top <= e->rect().bottom()) {
            if (block.isVisible() && bottom >= e->rect().top())
                p.drawText(0, top, w, h, Qt::AlignRight, QString::number(number + 1));
            block = block.next();
            top = bottom;
            bottom = top + qRound(blockBoundingRect(block).height());
            ++number;
        }
    }

    /// Sets the tab distance from m_tabChars and the font's width of a space.
    void fitTabs() { setTabStopDistance(m_tabChars * QFontMetricsF(font()).horizontalAdvance(u' ')); }

    Area* m_area;
    bool m_on = false;
    int m_tabChars = 4;
};

PreviewPane::PreviewPane(QWidget* parent) : QWidget(parent)
{
    setObjectName("previewPane");
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(2);
    // the item's name is not repeated here: the dock's title shows it (title(), titleChanged)
    m_info = new QLabel;
    m_info->setObjectName("previewInfo");
    m_info->setWordWrap(true);
    lay->addWidget(m_info);
    // Edit / Save / Cancel for text files
    m_editBar = new QWidget;
    m_editBar->setObjectName("previewEditBar");
    auto* bar = new QHBoxLayout(m_editBar);
    bar->setContentsMargins(0, 0, 0, 0);
    auto button = [](const QString& text) {
        auto* b = new QToolButton;
        b->setText(text);
        b->setAutoRaise(true);   // flat, small: fits into a dock title bar
        return b;
    };
    // the mode buttons: the item as text, as a hex dump, as a picture (the ones that apply are shown)
    // (16 x 16 pictures of the icon theme, see updateModeIcons; the word where the theme has none)
    const auto modeButton = [&](const QString& text, const char* name, const QString& tip, const QString& mode) {
        QToolButton* b = button(text);
        b->setObjectName(name);
        b->setToolTip(tip + QStringLiteral(" (") + text + ')');
        b->setIconSize(QSize(16, 16));
        b->setCheckable(true);
        connect(b, &QToolButton::clicked, this, [this, mode] { setMode(mode); });
        bar->addWidget(b);
        return b;
    };
    m_modeImage = modeButton(tr("Image"), "previewModeImage", tr("Show the file as a picture"), QStringLiteral("image"));
    m_modeText = modeButton(tr("Text"), "previewModeText", tr("Show the file as text"), QStringLiteral("text"));
    m_modeHex = modeButton(tr("Hex"), "previewModeHex", tr("Show the start of the file as a hex dump"), QStringLiteral("hex"));
    m_endButton = button(tr("End"));
    m_endButton->setObjectName("previewFromEnd");
    m_endButton->setToolTip(tr("Show the end of this long text instead of its start: the newest lines of a log (End)"));
    m_endButton->setIconSize(QSize(16, 16));
    m_endButton->setCheckable(true);
    connect(m_endButton, &QToolButton::clicked, this, [this] { setShowEnd(!m_end); });
    bar->addWidget(m_endButton);
    updateModeIcons();
    m_zoom = button(QString());
    m_zoom->setObjectName("previewZoom");
    m_zoom->setToolTip(tr("Zoom of the picture: the mouse wheel zooms, a drag moves it, a double-click or a click "
                          "here switches between fitted and 100 % (Ctrl+Plus, Ctrl+Minus)"));
    bar->addWidget(m_zoom);
    m_edit = button(tr("Edit"));
    m_edit->setObjectName("previewEdit");
    m_edit->setToolTip(tr("Change the text of this file here"));
    m_save = button(tr("Save"));
    m_save->setObjectName("previewSave");
    m_save->setToolTip(tr("Write the changes to the file (Ctrl+S)"));
    m_cancel = button(tr("Cancel"));
    m_cancel->setObjectName("previewCancel");
    m_cancel->setToolTip(tr("Forget the changes"));
    bar->addWidget(m_edit);
    bar->addWidget(m_save);
    bar->addWidget(m_cancel);
    lay->addWidget(m_editBar, 0, Qt::AlignLeft);
    connect(m_edit, &QToolButton::clicked, this, &PreviewPane::startEditing);
    connect(m_save, &QToolButton::clicked, this, &PreviewPane::save);
    connect(m_cancel, &QToolButton::clicked, this, &PreviewPane::cancelEditing);
    m_stack = new QStackedWidget;
    lay->addWidget(m_stack, 1);
    m_message = new QLabel;
    m_message->setAlignment(Qt::AlignCenter);
    m_message->setWordWrap(true);
    m_message->setEnabled(false);
    m_image = new ImagePreview;
    m_image->installEventFilter(this);   // the zoom keys (ownKeys)
    m_image->zoomChanged = [this] { updateZoomButton(); };
    m_image->needDetail = [this] {   // zoomed in beyond the copy held: a sharper one, if still on screen
        const QString path = m_shownPath;
        Async::run(this, [path] { return readPicture(path, 8192); }, [this, path](QImage img) {
            if (path == m_shownPath && m_kind == QLatin1String("image")) m_image->setDetail(img);
        });
    };
    connect(m_zoom, &QToolButton::clicked, this, [this] {
        m_image->setZoom(m_image->fitted() ? 1.0 : 0.0);
    });
    m_text = new NumberedText;
    m_text->setObjectName("previewText");
    m_text->setReadOnly(true);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    FadingScrollBar::install(m_text, new MarkScrollBar(Qt::Vertical, m_text));   // find matches marked on the vertical one
    // a text shown from its end stays at its last line while it is laid out (the range grows later, on some
    // systems after the text is on screen), until the person scrolls away
    QScrollBar* vbar = m_text->verticalScrollBar();
    connect(vbar, &QScrollBar::rangeChanged, this, [this, vbar](int, int max) { if (m_stickToEnd) vbar->setValue(max); });
    connect(vbar, &QScrollBar::valueChanged, this, [this, vbar](int v) { if (v < vbar->maximum()) m_stickToEnd = false; });
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_highlighter = new SyntaxHighlighter(m_text->document());
    connect(m_text->document(), &QTextDocument::modificationChanged, this, &PreviewPane::updateEditUi);
    auto* saveKey = new QShortcut(QKeySequence::Save, this);
    saveKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(saveKey, &QShortcut::activated, this, [this] { if (m_editing) save(); });
    m_stack->addWidget(m_message);
    m_stack->addWidget(m_image);
    m_stack->addWidget(m_text);

    // the find bar under the text (Ctrl+F, see openFind)
    m_findBar = new QWidget;
    m_findBar->setObjectName("previewFindBar");
    auto* fl = new QHBoxLayout(m_findBar);
    fl->setContentsMargins(0, 2, 0, 0);
    fl->setSpacing(2);
    m_findEdit = new QLineEdit;
    m_findEdit->setObjectName("previewFind");
    m_findEdit->setPlaceholderText(tr("Find in the preview"));
    m_findEdit->setClearButtonEnabled(true);
    auto* prev = new QToolButton;
    prev->setObjectName("previewFindPrev");
    prev->setArrowType(Qt::UpArrow);
    prev->setAutoRaise(true);
    prev->setToolTip(tr("Previous (Shift+Enter, Shift+F3)"));
    auto* next = new QToolButton;
    next->setObjectName("previewFindNext");
    next->setArrowType(Qt::DownArrow);
    next->setAutoRaise(true);
    next->setToolTip(tr("Next (Enter, F3)"));
    m_findCase = new QCheckBox(tr("Aa"));
    m_findCase->setObjectName("previewFindCase");
    m_findCase->setToolTip(tr("Match case"));
    m_findRegex = new QCheckBox(QStringLiteral(".*"));
    m_findRegex->setObjectName("previewFindRegex");
    m_findRegex->setToolTip(tr("Regular expression"));
    m_findCount = new QLabel;
    m_findCount->setObjectName("previewFindCount");
    auto* close = new QToolButton;
    close->setObjectName("previewFindClose");
    close->setText(QStringLiteral("\u2715"));
    close->setAutoRaise(true);
    close->setToolTip(tr("Close (Esc)"));
    fl->addWidget(m_findEdit, 1);
    fl->addWidget(prev);
    fl->addWidget(next);
    fl->addWidget(m_findCase);
    fl->addWidget(m_findRegex);
    fl->addWidget(m_findCount);
    fl->addWidget(close);
    m_findBar->hide();
    lay->addWidget(m_findBar);
    connect(m_findEdit, &QLineEdit::textChanged, this, [this] {
        highlightMatches();
        QTextCursor c = m_text->textCursor();   // as you type: from where the last match began
        c.setPosition(c.selectionStart());
        m_text->setTextCursor(c);
        findNext();
    });
    connect(m_findCase, &QCheckBox::toggled, this, [this] { highlightMatches(); showFindCount(); });
    connect(m_findRegex, &QCheckBox::toggled, this, [this] { highlightMatches(); showFindCount(); });
    connect(m_text->document(), &QTextDocument::contentsChanged, this, [this] {   // while editing
        if (findBarVisible()) { highlightMatches(); showFindCount(); }
    });
    connect(prev, &QToolButton::clicked, this, [this] { findNext(true); });
    connect(next, &QToolButton::clicked, this, [this] { findNext(false); });
    connect(close, &QToolButton::clicked, this, &PreviewPane::closeFind);
    m_findEdit->installEventFilter(this);
    m_text->installEventFilter(this);
    setMinimumWidth(160);

    m_delay.setSingleShot(true);
    m_delay.setInterval(150);
    connect(&m_delay, &QTimer::timeout, this, [this] { showNow(m_pending); });
    present(QString(), nothingSelected());
}

/// Shows path (after a short delay, so that moving through a list doesn't read every file). The item shown
/// already is not read again, unless again (its folder was read again: the file may have changed on disk or
/// on the server); text being edited stays (showNow).
void PreviewPane::showPath(const QString& path, bool again)
{
    if (path == m_path && !m_delay.isActive() && !again) return;
    m_pending = path;
    m_delay.start();
}

void PreviewPane::showNow(const QString& path)
{
    m_delay.stop();
    if (m_editing) {
        if (path == m_path) return;              // the same file again (status updates): keep editing
        if (m_pinned) { m_followLater = path; return; }
        if (!maybeSave()) { m_pinned = true; m_followLater = path; return; }
    }
    if (path != m_path) {   // another item: as its content says, from the start unless its name says the end
        m_mode.clear();
        m_end = DisplayConfig::matchesPatterns(m_endPatterns, Vfs::fileName(path));
    }
    m_path = path;
    m_loading = true;   // no Edit for the text still on screen: it belongs to the previous item
    updateEditUi();
    const int gen = ++m_gen;
    if (path.isEmpty()) { present(path, nothingSelected()); return; }
    Async::run(this, [path, mode = m_mode, max = m_textBytes, end = m_end] { return load(path, max, mode, end); },
               [this, gen, path](Content c) {
        if (gen == m_gen && !m_editing) present(path, c);   // never over text being edited
    });
}

/// Reads a picture file, at most `maxSide` pixels wide and high (a larger one is read scaled down, turned
/// as its EXIF data says). `full` gets its size in the file (turned the same way). Also .ico without Qt's
/// plugin. Null if it cannot be read. Used by load (2048) and for a sharper copy when zoomed in (8192).
QImage PreviewPane::readPicture(const QString& path, int maxSide, QSize* full)
{
    QFile f(path);
    const QByteArray head = f.open(QIODevice::ReadOnly) ? f.peek(64) : QByteArray();
    f.close();
    QImageReader r(path);
    QSize size = IcoReader::isIco(head) ? QSize() : r.size();   // .ico: IcoReader knows its sizes
    QImage img;
    if (size.isValid() && (size.width() > maxSide || size.height() > maxSide)) {
        r.setAutoTransform(true);
        r.setScaledSize(size.scaled(maxSide, maxSide, Qt::KeepAspectRatio));
        img = r.read();
    } else {
        img = IcoReader::readImage(path);
    }
    if (!size.isValid() || img.isNull()) size = img.size();
    else if (size.width() != size.height() && (img.width() > img.height()) != (size.width() > size.height()))
        size.transpose();   // turned by its EXIF data
    if (full) *full = size;
    return img;
}

/// The largest file inside an archive that the preview unpacks (bigger ones would keep a worker busy for long).
static constexpr qint64 kMaxArchivePreview = 100 * 1024 * 1024;

/// load for an item inside an archive (Archive::isInside): a folder shows its counts from the archive's listing,
/// a file is unpacked into a temp folder (Archive::unpack), loaded from there like any file and the copy removed
/// again (text and pictures are held in memory). Files over kMaxArchivePreview are not unpacked. Runs on a worker.
static PreviewPane::Content loadFromArchive(const QString& path, int maxTextBytes, const QString& mode, bool fromEnd)
{
    PreviewPane::Content c;
    QString archive, inner, err;
    QList<Archive::Item> items;
    if (!Archive::split(path, &archive, &inner) || !Archive::items(archive, inner, &items, &err) || items.isEmpty()) {
        c.kind = "error";
        c.text = err.isEmpty() ? QCoreApplication::translate("PreviewPane", "Not found") : err;
        return c;
    }
    const Archive::Item& item = items.first();
    if (item.isDir) {
        QList<Remote::Entry> entries;
        if (!Archive::list(archive, inner, &entries, &err)) { c.kind = "error"; c.text = err; return c; }
        const int dirs = int(std::count_if(entries.cbegin(), entries.cend(), [](const Remote::Entry& e) { return e.isDir; }));
        c.kind = "folder";
        c.text = QCoreApplication::translate("PreviewPane", "%n folder(s)", nullptr, dirs) + QStringLiteral(", ")
                 + QCoreApplication::translate("PreviewPane", "%n file(s)", nullptr, int(entries.size()) - dirs);
        if (item.modified.isValid()) c.info = QLocale().toString(item.modified, QLocale::ShortFormat);
        return c;
    }
    if (item.size > kMaxArchivePreview) {
        c.kind = "none";
        c.text = QCoreApplication::translate("PreviewPane", "Too large to unpack for the preview");
        c.info = FolderSize::sizeText(item.size);
        return c;
    }
    QString folder;
    QStringList errors;
    const QString local = Archive::unpack({path}, &folder, &errors).value(0);
    if (local.isEmpty()) {
        c.kind = "error";
        c.text = errors.join(QStringLiteral("\n"));
    } else {
        c = PreviewPane::load(local, maxTextBytes, mode, fromEnd);
    }
    QDir(folder).removeRecursively();
    return c;
}

/// The size and time of a file as the preview's info line starts ("12 KB · 21.12.26 10:15"). Used by load and
/// loadFromServer (which puts the server's values in place of its copy's).
static QString sizeAndTime(qint64 size, const QDateTime& modified)
{
    return FolderSize::sizeText(size) + QStringLiteral(" · ") + QLocale().toString(modified, QLocale::ShortFormat);
}

/// The most the preview downloads of a file on a server, in MB (Preferences > Windows > Preview, "Files on
/// servers"; 0: none). Set by PreviewPane::applyDisplay, read by loadFromServer on its worker.
static std::atomic<int>& serverLimitMB()
{
    static std::atomic<int> mb{DisplayConfig().previewServerMB};
    return mb;
}

/// load for an item on an SFTP server: a folder shows its counts, a file is downloaded into a temp folder
/// (a picture whole; anything else only as much as the text view shows; never more than serverLimitMB, a
/// larger picture not at all), loaded from there like any file, and the copy removed again. Uses the connection the file display has open and never
/// connects itself (that may ask for a password). Runs on a worker.
static PreviewPane::Content loadFromServer(const QString& path, int maxTextBytes, const QString& mode, bool fromEnd)
{
    PreviewPane::Content c;
    const Remote::Location loc = Remote::Location::parse(path);
    const auto conn = Remote::Connection::existing(loc);
    if (!conn) {
        c.kind = "none";
        c.text = QCoreApplication::translate("PreviewPane", "Not connected to the server");
        return c;
    }
    QString err;
    const std::optional<Remote::Entry> e = conn->stat(loc.path, &err);
    if (!e) {
        c.kind = "error";
        c.text = err.isEmpty() ? QCoreApplication::translate("PreviewPane", "Not found") : err;
        return c;
    }
    if (e->isDir) {
        QList<Remote::Entry> entries;
        if (!conn->list(loc.path, &entries, &err)) { c.kind = "error"; c.text = err; return c; }
        const int dirs = int(std::count_if(entries.cbegin(), entries.cend(), [](const Remote::Entry& x) { return x.isDir; }));
        c.kind = "folder";
        c.text = QCoreApplication::translate("PreviewPane", "%n folder(s)", nullptr, dirs) + QStringLiteral(", ")
                 + QCoreApplication::translate("PreviewPane", "%n file(s)", nullptr, int(entries.size()) - dirs);
        if (e->modified.isValid()) c.info = QLocale().toString(e->modified, QLocale::ShortFormat);
        return c;
    }
    const qint64 limit = qint64(serverLimitMB()) * 1024 * 1024;
    const bool picture = Thumbnailer::isImageFile(path) && (mode.isEmpty() || mode == QLatin1String("image"));
    if (limit == 0 || (picture && e->size > limit)) {
        c.kind = "none";
        c.text = limit == 0 ? QCoreApplication::translate("PreviewPane", "No preview for files on servers (Preferences > Windows > Preview)")
                            : QCoreApplication::translate("PreviewPane", "Too large to download for the preview (Preferences > Windows > Preview)");
        c.info = sizeAndTime(e->size, e->modified);
        return c;
    }
    QTemporaryDir dir;
    const QString local = dir.path() + u'/' + Remote::fileName(path);
    // of a text only as much as is shown (a bit more, for the cut line): its start, or its end
    const bool end = fromEnd && !picture && mode != QLatin1String("hex");
    if (!dir.isValid() || !conn->download(loc.path, local, picture ? -1 : qMin(limit, qint64(maxTextBytes) + 8192), &err, end)) {
        c.kind = "error";
        c.text = err.isEmpty() ? dir.errorString() : err;
        return c;
    }
    const QFileInfo copy(local);
    const qint64 fetched = copy.size();
    c = PreviewPane::load(local, maxTextBytes, mode, end);
    c.info.replace(sizeAndTime(fetched, copy.lastModified()), sizeAndTime(e->size, e->modified));   // the server's file
    if (e->size > fetched) {
        c.truncated = true;
        c.fromEnd = end && c.kind == QLatin1String("text");
    }
    return c;
}

/// What the preview shows for path (a file, folder, item inside an archive or on an SFTP server), read on a worker thread.
/// maxTextBytes limits the text read: of a longer text its start, or with fromEnd its end (from the first whole
/// line); mode is "" (as its content says), "image", "text" or "hex".
/// Example: load("C:/a/b.txt").kind == "text"; load("C:/logs/app.log", 64 * 1024, {}, true).fromEnd
PreviewPane::Content PreviewPane::load(const QString& path, int maxTextBytes, const QString& mode, bool fromEnd)
{
    Content c;
    if (Vfs::isVirtual(path) && !QFileInfo::exists(path)) {
        if (Archive::isInside(path)) return loadFromArchive(path, maxTextBytes, mode, fromEnd);
        if (Remote::isRemote(path)) return loadFromServer(path, maxTextBytes, mode, fromEnd);
        c.kind = "none";
        c.text = QCoreApplication::translate("PreviewPane", "No preview for this item");
        return c;
    }
    const QFileInfo fi(path);
    if (fi.isDir()) {
        c.kind = "folder";
        const QDir d(path);
        const int dirs = int(d.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).size());
        const int files = int(d.entryList(QDir::Files | QDir::Hidden | QDir::System).size());
        c.text = QCoreApplication::translate("PreviewPane", "%n folder(s)", nullptr, dirs) + QStringLiteral(", ")
                 + QCoreApplication::translate("PreviewPane", "%n file(s)", nullptr, files);
        c.info = QLocale().toString(fi.lastModified(), QLocale::ShortFormat);
        return c;
    }
    if (!fi.isFile()) {
        c.kind = "error";
        c.text = QCoreApplication::translate("PreviewPane", "Not found");
        return c;
    }
    c.info = sizeAndTime(fi.size(), fi.lastModified());

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        c.kind = "error";
        c.text = QCoreApplication::translate("PreviewPane", "Cannot be read: %1").arg(f.errorString());
        return c;
    }
    const QByteArray head = f.peek(8192);
    // every file can be shown as text and as a hex dump; pictures also as a picture (the mode buttons)
    const bool picture = Thumbnailer::isImageFile(path) || IcoReader::isIco(head);
    c.modes = picture ? QStringList{"image", "text", "hex"} : QStringList{"text", "hex"};

    // pictures (also .ico without Qt's plugin), but not SVG/XML text when no reader takes it
    if (picture && (mode.isEmpty() || mode == QLatin1String("image"))) {
        f.close();
        QSize full;
        const QImage img = readPicture(path, 2048, &full);
        if (!img.isNull()) {
            c.kind = "image";
            c.image = img;
            c.fullSize = full;
            c.info = QStringLiteral("%1 x %2 · ").arg(full.width()).arg(full.height()) + c.info;
            return c;
        }
        c.modes.removeFirst();   // no picture after all
        if (!f.open(QIODevice::ReadOnly)) return c;
    }

    // text or binary: a NUL byte in the first 8 KB (outside UTF-16) means binary (unless text is asked for)
    const bool utf16 = head.startsWith("\xFF\xFE") || head.startsWith("\xFE\xFF");
    const bool binary = !utf16 && head.contains('\0');
    if (mode == QLatin1String("hex") || (binary && mode != QLatin1String("text"))) {
        c.kind = "binary";
        const QByteArray data = f.read(4096);
        QString hex;
        for (int off = 0; off < data.size(); off += 16) {
            const QByteArray row = data.mid(off, 16);
            QString line = QStringLiteral("%1  ").arg(off, 8, 16, QLatin1Char('0'));
            for (int i = 0; i < 16; ++i) {
                line += i < row.size() ? QStringLiteral("%1 ").arg(uchar(row[i]), 2, 16, QLatin1Char('0')) : QStringLiteral("   ");
                if (i == 7) line += ' ';
            }
            line += ' ';
            for (char ch : row) line += (uchar(ch) >= 32 && uchar(ch) < 127) ? QChar(ch) : QChar('.');
            hex += line + '\n';
        }
        c.text = hex;
        c.truncated = fi.size() > data.size();
        return c;
    }
    // fromEnd: the last maxTextBytes, without the line cut at their start
    qint64 start = fromEnd && fi.size() > maxTextBytes ? fi.size() - maxTextBytes : 0;
    if (utf16) start &= ~qint64(1);   // whole characters
    if (start > 0) f.seek(start);
    QByteArray data = f.read(start > 0 ? fi.size() - start : maxTextBytes);   // from the end: to the end
    c.truncated = start > 0 || !f.atEnd();
    c.fromEnd = start > 0;
    if (start > 0 && !utf16) data.remove(0, data.indexOf('\n') + 1);   // UTF-8 and 8-bit: '\n' is never inside a character
    c.modified = fi.lastModified();
    QString enc;
    if (utf16) {
        const bool le = head.startsWith("\xFF\xFE");
        auto dec = QStringDecoder(le ? QStringConverter::Utf16LE : QStringConverter::Utf16BE);
        c.text = dec.decode(start > 0 ? data : data.mid(2));
        if (start > 0) c.text.remove(0, c.text.indexOf('\n') + 1);
        enc = QStringLiteral("UTF-16");
        c.encoding = le ? QStringLiteral("UTF-16LE") : QStringLiteral("UTF-16BE");
    } else {
        const bool bom = data.startsWith("\xEF\xBB\xBF");
        QStringDecoder utf8(QStringConverter::Utf8);
        c.text = utf8.decode(bom ? data.mid(3) : data);
        enc = QStringLiteral("UTF-8");
        c.encoding = bom ? QStringLiteral("UTF-8 BOM") : QStringLiteral("UTF-8");
        // not UTF-8 (a cut at the end of a long file is fine): the local 8-bit encoding
        if (utf8.hasError() && !(c.truncated && !c.fromEnd && data.size() - data.lastIndexOf('\n') < 8)) {
            c.text = QString::fromLocal8Bit(data);
            enc = QStringLiteral("8-bit");
            c.encoding = enc;
        }
    }
    if (binary) {   // a binary file as text, asked for: NULs shown as dots, never editable (no encoding)
        c.text.replace(QChar(0), QChar(0x00B7));
        c.encoding.clear();
    }
    c.crlf = c.text.contains(QStringLiteral("\r\n"));
    if (c.crlf) c.text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));   // written back as CRLF
    c.kind = "text";
    c.language = SyntaxHighlighter::languageFor(path);
    const int lines = int(c.text.count('\n')) + (c.text.endsWith('\n') || c.text.isEmpty() ? 0 : 1);
    c.info += QStringLiteral(" · ") + enc + QStringLiteral(" · ")
              + QCoreApplication::translate("PreviewPane", "%n line(s)", nullptr, lines);
    if (!c.language.isEmpty()) c.info += QStringLiteral(" · ") + c.language;
    return c;
}

void PreviewPane::present(const QString& path, const Content& c)
{
    m_kind = c.kind;
    const bool wasEnd = m_shown.fromEnd;
    m_shown = c;
    m_editing = false;
    m_loading = false;
    m_pinned = false;
    m_text->setReadOnly(true);
    setTitle(path.isEmpty() ? QString() : Vfs::fileName(path));
    QString info = c.info;
    if (c.truncated) info += QStringLiteral(" · ") + (c.fromEnd ? tr("only the end is shown") : tr("only the start is shown"));
    m_info->setText(info);
    m_info->setVisible(!info.isEmpty());
    if (c.kind == "image") {
        m_image->setImage(c.image, c.fullSize);
        m_stack->setCurrentWidget(m_image);
    } else if (c.kind == "text" || c.kind == "binary") {
        m_image->setImage({});
        m_highlighter->setLanguage(c.kind == "text" ? c.language : QString());
        m_text->setLineWrapMode(m_wrap && c.kind == "text" ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
        static_cast<NumberedText*>(m_text)->setNumbers(m_lineNumbers && c.kind == "text");
        // the same file again (after Save or Cancel, or changed on disk): stay where it was, cursor included
        const bool same = !path.isEmpty() && path == m_shownPath && m_stack->currentWidget() == m_text && c.fromEnd == wasEnd;
        const int v = m_text->verticalScrollBar()->value(), h = m_text->horizontalScrollBar()->value();
        const bool atBottom = v >= m_text->verticalScrollBar()->maximum();
        const int anchor = m_text->textCursor().anchor(), pos = m_text->textCursor().position();
        m_text->setPlainText(c.text);
        if (same) {
            const int end = qMax(0, int(m_text->document()->characterCount()) - 1);
            QTextCursor cur(m_text->document());
            cur.setPosition(qMin(anchor, end));
            cur.setPosition(qMin(pos, end), QTextCursor::KeepAnchor);
            m_text->setTextCursor(cur);
            m_text->verticalScrollBar()->setValue(v);
            m_text->horizontalScrollBar()->setValue(h);
        }
        // from the end: at the last line, and there again when read again while it was there (like tail -f)
        m_stickToEnd = false;
        if (c.fromEnd && (!same || atBottom)) {
            m_text->moveCursor(QTextCursor::End);
            m_text->verticalScrollBar()->setValue(m_text->verticalScrollBar()->maximum());
            m_stickToEnd = true;
        }
        m_stack->setCurrentWidget(m_text);
    } else {
        m_image->setImage({});
        m_text->clear();
        m_message->setText(c.text);
        m_stack->setCurrentWidget(m_message);
    }
    m_text->document()->setModified(false);
    updateEditUi();
    if (m_findBar && !m_findBar->isHidden()) {   // the next file: its matches (the bar stays open)
        if (canFind()) {
            highlightMatches();
            findFirst();
        } else {
            hideFind();
        }
    } else if (m_autoFind && canFind() && !m_findEdit->text().isEmpty()) {   // the text File Find looked for
        m_findBar->show();
        highlightMatches();
        findFirst();
    }
    m_shownPath = path;
    emit loaded(path);
}

// ------------------------------------------------------------------ find in the preview

bool PreviewPane::canFind() const
{
    return m_kind == QLatin1String("text") || m_kind == QLatin1String("binary");
}

bool PreviewPane::findBarVisible() const { return m_findBar && !m_findBar->isHidden(); }

bool PreviewPane::openFind()
{
    if (!canFind()) return false;
    // the selected text (one line) is what to look for
    const QString sel = m_text->textCursor().selectedText();
    if (!sel.isEmpty() && !sel.contains(QChar::ParagraphSeparator) && sel.size() < 200) {
        QSignalBlocker block(m_findEdit);
        m_findEdit->setText(sel);
    }
    m_findBar->show();
    m_findEdit->setFocus();
    m_findEdit->selectAll();
    highlightMatches();
    showFindCount();
    return true;
}

void PreviewPane::closeFind()
{
    m_autoFind = false;
    hideFind();
}

void PreviewPane::hideFind()
{
    m_findBar->hide();
    m_matchStarts.clear();
    m_text->setExtraSelections({});
    updateScrollMarks();
    if (m_stack->currentWidget() == m_text) m_text->setFocus();
}

static QTextDocument::FindFlags findFlags(bool caseSensitive, bool backward)
{
    QTextDocument::FindFlags f;
    if (caseSensitive) f |= QTextDocument::FindCaseSensitively;
    if (backward) f |= QTextDocument::FindBackward;
    return f;
}

QRegularExpression PreviewPane::findRegex() const
{
    return QRegularExpression(m_findEdit->text(), m_findCase->isChecked() ? QRegularExpression::NoPatternOption
                                                                          : QRegularExpression::CaseInsensitiveOption);
}

bool PreviewPane::findIsRegex() const { return m_findRegex->isChecked(); }

// File Find hands over what it looks for (Containing): the bar opens with it now, if text is shown, and
// with every text shown later, until it is closed.
void PreviewPane::takeSearch(const QString& text, bool regex, bool caseSensitive)
{
    {
        QSignalBlocker b1(m_findEdit), b2(m_findCase), b3(m_findRegex);
        m_findEdit->setText(text);
        m_findCase->setChecked(caseSensitive);
        m_findRegex->setChecked(regex);
    }
    m_autoFind = !text.isEmpty();
    if (!m_autoFind || !canFind()) return;
    m_findBar->show();
    highlightMatches();
    QTextCursor c = m_text->textCursor();
    c.movePosition(QTextCursor::Start);
    m_text->setTextCursor(c);
    findFirst();
}

void PreviewPane::highlightMatches()
{
    m_matchStarts.clear();
    QList<QTextEdit::ExtraSelection> marks;
    const QString what = m_findEdit->text();
    if (!what.isEmpty() && canFind()) {
        QTextCharFormat fmt;
        fmt.setBackground(QColor(255, 220, 80, 150));
        QTextDocument* doc = m_text->document();
        QTextCursor c(doc);
        const QRegularExpression re = findRegex();
        if (m_findRegex->isChecked() && !re.isValid()) { m_text->setExtraSelections({}); return; }
        while (m_matchStarts.size() < 20000) {
            c = m_findRegex->isChecked() ? doc->find(re, c) : doc->find(what, c, findFlags(m_findCase->isChecked(), false));
            if (c.isNull()) break;
            if (!c.hasSelection()) {   // an empty match (e.g. "x*"): go on after it
                if (!c.movePosition(QTextCursor::NextCharacter)) break;
                continue;
            }
            m_matchStarts << c.selectionStart();
            marks << QTextEdit::ExtraSelection{c, fmt};
        }
    }
    m_text->setExtraSelections(marks);
}

int PreviewPane::findCurrent() const
{
    const QTextCursor c = m_text->textCursor();
    if (!c.hasSelection()) return 0;
    const int i = int(m_matchStarts.indexOf(c.selectionStart()));
    return i < 0 ? 0 : i + 1;
}

void PreviewPane::showFindCount()
{
    updateScrollMarks();
    const bool none = !m_findEdit->text().isEmpty() && m_matchStarts.isEmpty();
    if (m_findEdit->text().isEmpty()) m_findCount->clear();
    else if (m_findRegex->isChecked() && !findRegex().isValid()) m_findCount->setText(tr("Invalid expression"));
    else if (none) m_findCount->setText(tr("Not found"));
    else if (const int cur = findCurrent()) m_findCount->setText(tr("%1 of %2").arg(cur).arg(m_matchStarts.size()));
    else m_findCount->setText(tr("%n match(es)", nullptr, int(m_matchStarts.size())));
    // a red tint for "not found", dark red on a dark palette (the text stays the palette's)
    m_findEdit->setStyleSheet(!none ? QString() : ButtonStyle::isDark() ? QStringLiteral("background:#5c2b29;")
                                                                         : QStringLiteral("background:#f6d5d1;"));
}

bool PreviewPane::findNext(bool backward)
{
    const QString what = m_findEdit->text();
    bool found = false;
    if (!what.isEmpty() && canFind()) {
        const auto flags = findFlags(m_findCase->isChecked(), backward);
        const QRegularExpression re = findRegex();
        const auto findOnce = [&] {
            if (!m_findRegex->isChecked()) return m_text->find(what, flags);
            return re.isValid() && m_text->find(re, backward ? QTextDocument::FindBackward : QTextDocument::FindFlags());
        };
        found = findOnce();
        if (!found) {   // round: from the other end
            QTextCursor c = m_text->textCursor();
            c.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
            m_text->setTextCursor(c);
            found = findOnce();
        }
    }
    if (!found && !what.isEmpty()) {   // nothing selected then
        QTextCursor c = m_text->textCursor();
        c.clearSelection();
        m_text->setTextCursor(c);
    }
    showFindCount();
    return found;
}

/// The first match of a text just shown (a new file with the find bar open, File Find's text handed over):
/// selected (findNext) and scrolled to the top of the preview, two lines below its upper edge, so what follows
/// it can be read; a match that is near the end stays where the text can scroll to. Used by present and
/// takeSearch; going on with F3 / Enter scrolls only as far as needed (findNext).
void PreviewPane::findFirst()
{
    if (!findNext()) return;
    QScrollBar* bar = m_text->verticalScrollBar();   // a QPlainTextEdit scrolls by lines
    const int line = qMax(1, m_text->fontMetrics().lineSpacing());
    bar->setValue(bar->value() + m_text->cursorRect().top() / line - 2);
}

QList<QKeySequence::StandardKey> PreviewPane::ownKeys()
{
    return {QKeySequence::Copy,        // the selected text (Ctrl+C, Ctrl+Insert)
            QKeySequence::SelectAll,   // all of the text (Ctrl+A)
            QKeySequence::ZoomIn,      // the picture (or the text) larger (Ctrl+Plus)
            QKeySequence::ZoomOut};    // and smaller (Ctrl+Minus)
}

bool PreviewPane::eventFilter(QObject* obj, QEvent* e)
{
    if (e->type() == QEvent::ShortcutOverride && (obj == m_text || obj == m_image)) {   // asked before a window shortcut runs
        auto* ke = static_cast<QKeyEvent*>(e);
        const bool zoom = ke->matches(QKeySequence::ZoomIn) || ke->matches(QKeySequence::ZoomOut);
        for (QKeySequence::StandardKey k : ownKeys())   // the picture keeps only the zoom keys (Ctrl+C: the files)
            if (ke->matches(k) && (obj == m_text || zoom)) { ke->accept(); return true; }   // read-only text too
    }
    if (e->type() == QEvent::KeyPress && obj == m_text) {   // the text's font larger or smaller
        auto* ke = static_cast<QKeyEvent*>(e);
        if (ke->matches(QKeySequence::ZoomIn)) { m_text->zoomIn(1); return true; }
        if (ke->matches(QKeySequence::ZoomOut)) { m_text->zoomOut(1); return true; }
    }
    if (e->type() == QEvent::KeyPress && (obj == m_findEdit || (obj == m_text && findBarVisible()))) {
        auto* ke = static_cast<QKeyEvent*>(e);
        const bool shift = ke->modifiers() & Qt::ShiftModifier;
        if (ke->key() == Qt::Key_F3) { findNext(shift); return true; }
        if (obj == m_findEdit && (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)) { findNext(shift); return true; }
        if (ke->key() == Qt::Key_Escape) { closeFind(); return true; }
    }
    return QWidget::eventFilter(obj, e);
}

// ------------------------------------------------------------------ editing

bool PreviewPane::canEdit() const
{
    return !m_loading && m_kind == QLatin1String("text") && !m_shown.truncated && !m_shown.encoding.isEmpty() && !m_path.isEmpty()
        && !Vfs::isVirtual(m_path) && QFileInfo(m_path).isWritable();
}

bool PreviewPane::isModified() const { return m_editing && m_text->document()->isModified(); }

/// How the item is shown now, as the mode buttons name it: "image", "text", "hex"; "" for folders and messages.
QString PreviewPane::mode() const
{
    if (m_kind == QLatin1String("image")) return QStringLiteral("image");
    if (m_kind == QLatin1String("text")) return QStringLiteral("text");
    if (m_kind == QLatin1String("binary")) return QStringLiteral("hex");
    return {};
}

/// Shows the item another way ("image", "text", "hex"; one of modes()), until another item is shown.
/// Not while its text is being edited. Used by the mode buttons.
void PreviewPane::setMode(const QString& mode)
{
    if (m_editing || m_path.isEmpty() || !m_shown.modes.contains(mode)) { updateEditUi(); return; }
    m_mode = mode;
    showNow(m_path);
}

/// Shows a long text from its end (on) or its start: the "End" button. Kept while this file is shown.
void PreviewPane::setShowEnd(bool on)
{
    if (m_editing || m_path.isEmpty() || on == m_end) { updateEditUi(); return; }
    m_end = on;
    showNow(m_path);
}

/// A picture's scale on screen in its own pixels (1 = 100 %); 0 when no picture is shown.
double PreviewPane::imageScale() const { return m_kind == QLatin1String("image") ? m_image->scale() : 0.0; }

/// The zoom button: the picture's scale in per cent ("Fit" first when it is fitted).
void PreviewPane::updateZoomButton()
{
    const int percent = qRound(m_image->scale() * 100);
    m_zoom->setText(m_image->fitted() ? tr("Fit (%1 %)").arg(percent) : tr("%1 %").arg(percent));
}

/// The title-bar row: the mode buttons that apply (the one in use checked; not while editing), the zoom
/// of a picture, and Edit / Save / Cancel for a text file that can be edited.
void PreviewPane::updateEditUi()
{
    const bool can = canEdit();
    const QString now = mode();
    const bool modal = !now.isEmpty() && m_shown.modes.size() > 1;
    const QList<QPair<QToolButton*, QString>> buttons{{m_modeImage, "image"}, {m_modeText, "text"}, {m_modeHex, "hex"}};
    for (const auto& [b, m] : buttons) {
        b->setVisible(modal && m_shown.modes.contains(m));
        b->setChecked(now == m);
        b->setEnabled(!m_editing);
    }
    m_zoom->setVisible(now == QLatin1String("image"));
    // End: for a text that is not shown whole
    const bool part = m_kind == QLatin1String("text") && (m_shown.truncated || m_shown.fromEnd);
    m_endButton->setVisible(part && !m_editing);
    m_endButton->setChecked(m_shown.fromEnd);
    m_editBar->setVisible(can || m_editing || modal || part || now == QLatin1String("image"));
    m_edit->setVisible(can && !m_editing);
    m_save->setVisible(m_editing);
    m_cancel->setVisible(m_editing);
    m_save->setEnabled(isModified());
    const QString name = m_path.isEmpty() ? QString() : Vfs::fileName(m_path);
    setTitle(isModified() ? name + QStringLiteral(" *") : name);
}

/// The title for the dock: the item's name, with " *" while its text is changed and not saved ("" = nothing
/// shown). Tells the window when it changes (titleChanged). Used by present and updateEditUi.
void PreviewPane::setTitle(const QString& text)
{
    if (text == m_titleText) return;
    m_titleText = text;
    emit titleChanged(text);
}

void PreviewPane::startEditing()
{
    if (m_editing || !canEdit()) return;
    m_editing = true;
    m_text->setReadOnly(false);
    m_text->document()->setModified(false);
    m_text->setFocus();
    updateEditUi();
}

bool PreviewPane::writeText(const QString& path, const QString& text, const QString& encoding, bool crlf, QString* error)
{
    QString t = text;
    t.replace(QChar(QChar::ParagraphSeparator), QLatin1Char('\n')).replace(QChar(QChar::LineSeparator), QLatin1Char('\n'));
    t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    if (crlf) t.replace(QStringLiteral("\n"), QStringLiteral("\r\n"));
    QByteArray bytes;
    if (encoding == QLatin1String("UTF-16LE") || encoding == QLatin1String("UTF-16BE")) {
        const bool le = encoding == QLatin1String("UTF-16LE");
        bytes = le ? QByteArray("\xFF\xFE", 2) : QByteArray("\xFE\xFF", 2);
        QStringEncoder enc(le ? QStringConverter::Utf16LE : QStringConverter::Utf16BE);
        bytes += QByteArray(enc.encode(t));
    } else if (encoding == QLatin1String("8-bit")) {
        bytes = t.toLocal8Bit();
    } else {
        if (encoding == QLatin1String("UTF-8 BOM")) bytes = QByteArray("\xEF\xBB\xBF");
        bytes += t.toUtf8();
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

bool PreviewPane::writeCurrent()
{
    // changed on disk since it was shown: overwriting those changes is asked first
    const QDateTime now = QFileInfo(m_path).lastModified();
    if (m_shown.modified.isValid() && now.isValid() && now != m_shown.modified) {
        QMessageBox box(QMessageBox::Warning, tr("Save"),
                        tr("\"%1\" was changed by another program after it was shown here.").arg(Vfs::fileName(m_path)),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setObjectName("previewChangedOnDisk");
        box.setInformativeText(tr("Overwrite it with the text from the preview?"));
        box.setDefaultButton(QMessageBox::No);
        if (box.exec() != QMessageBox::Yes) return false;
    }
    // the raw text: toPlainText() would turn non-breaking spaces into plain ones
    QString err;
    if (!writeText(m_path, m_text->document()->toRawText(), m_shown.encoding, m_shown.crlf, &err)) {
        QMessageBox box(QMessageBox::Warning, tr("Save"), tr("\"%1\" could not be saved: %2").arg(Vfs::fileName(m_path), err),
                        QMessageBox::Ok, this);
        box.setObjectName("previewSaveFailed");
        box.exec();
        return false;
    }
    m_editing = false;
    m_text->document()->setModified(false);
    return true;
}

bool PreviewPane::save()
{
    if (!m_editing) return false;
    if (!writeCurrent()) return false;
    // shown again from the file; then the item that was chosen meanwhile, if any
    const QString next = m_followLater.isEmpty() ? m_path : m_followLater;
    m_followLater.clear();
    m_pinned = false;
    m_path.clear();   // so that the same file is really loaded again
    showNow(next);
    return true;
}

void PreviewPane::cancelEditing()
{
    if (!m_editing) return;
    m_editing = false;
    const QString next = m_followLater;
    m_followLater.clear();
    present(m_path, m_shown);   // the text as it was loaded
    if (!next.isEmpty() && next != m_path) showNow(next);
}

bool PreviewPane::maybeSave()
{
    if (!m_editing) return true;
    if (!isModified()) { cancelEditing(); return true; }
    QMessageBox box(QMessageBox::Question, tr("Unsaved changes"),
                    tr("\"%1\" was changed in the preview.").arg(Vfs::fileName(m_path)),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.setObjectName("previewUnsaved");
    box.setInformativeText(tr("Save the changes?"));
    box.button(QMessageBox::Cancel)->setText(tr("Keep Editing"));
    box.setDefaultButton(QMessageBox::Save);
    const int r = box.exec();
    if (r == QMessageBox::Save) return writeCurrent();
    if (r == QMessageBox::Discard) { m_editing = false; m_text->document()->setModified(false); return true; }
    return false;
}

QString PreviewPane::shownLanguage() const { return m_highlighter->language(); }
QString PreviewPane::shownText() const
{
    return m_stack->currentWidget() == m_text ? m_text->toPlainText() : m_message->text();
}

/// Long lines of a text file wrap at the pane's width (Preferences > Windows > Preview).
void PreviewPane::setWordWrap(bool on)
{
    m_wrap = on;
    if (m_kind == "text") m_text->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
}

/// The line numbers at the left of a text file (Preferences > Windows > Preview).
void PreviewPane::setLineNumbers(bool on)
{
    m_lineNumbers = on;
    static_cast<NumberedText*>(m_text)->setNumbers(on && m_kind == "text");
}

/// The pictures of the mode buttons and of End from the icon theme in use ("image-x-generic", "text-x-generic",
/// "application-octet-stream", "go-bottom"), 16 x 16; a button whose picture the theme lacks shows its word.
/// Called at the start and by applyDisplay (after a change of the icon theme).
void PreviewPane::updateModeIcons()
{
    const QList<QPair<QToolButton*, const char*>> buttons{
        {m_modeImage, "image-x-generic"}, {m_modeText, "text-x-generic"}, {m_modeHex, "application-octet-stream"},
        {m_endButton, "go-bottom"}};
    for (const auto& [b, name] : buttons) {
        const QIcon icon = Icons::get(QLatin1String(name));
        b->setIcon(icon);
        b->setToolButtonStyle(icon.isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
    }
}

/// Takes the preview settings: wrapping, line numbers, the width of a tab, how much of a text is read, which
/// files start at their end and how much of a file on a server is downloaded. At the window's start and when
/// Preferences are applied (Window::applyDisplayToAll).
void PreviewPane::applyDisplay(const DisplayConfig& cfg)
{
    updateModeIcons();   // the icon theme may have changed
    setWordWrap(cfg.previewWrap);
    setLineNumbers(cfg.previewLineNumbers);
    static_cast<NumberedText*>(m_text)->setTabChars(cfg.previewTabWidth);
    serverLimitMB() = cfg.previewServerMB;
    m_textBytes = cfg.previewTextKB * 1024;
    m_endPatterns = cfg.previewEndPatterns;
}

/// The preview's own menu switched wrapping (wrap) or the line numbers (else) to on: saved as the setting
/// of Preferences > Windows > Preview, and every open preview follows.
void PreviewPane::storeOption(bool wrap, bool on)
{
    DisplayConfig cfg = DisplayConfig::load();
    (wrap ? cfg.previewWrap : cfg.previewLineNumbers) = on;
    DisplayConfig::save(cfg);
    for (QWidget* w : QApplication::allWidgets())
        if (auto* p = qobject_cast<PreviewPane*>(w)) p->applyDisplay(cfg);
}

void PreviewPane::contextMenuEvent(QContextMenuEvent* e)
{
    QMenu m(this);
    if (m_stack->currentWidget() == m_text) {
        m.addAction(tr("Copy"), m_text, &QPlainTextEdit::copy)->setEnabled(m_text->textCursor().hasSelection());
        m.addAction(tr("Select All"), m_text, &QPlainTextEdit::selectAll);
        m.addSeparator();
        QAction* wrap = m.addAction(tr("Wrap Long Lines"));
        wrap->setCheckable(true);
        wrap->setChecked(m_wrap);
        connect(wrap, &QAction::toggled, this, [](bool on) { storeOption(true, on); });
        QAction* numbers = m.addAction(tr("Line Numbers"));
        numbers->setCheckable(true);
        numbers->setChecked(m_lineNumbers);
        numbers->setEnabled(m_kind == "text");
        connect(numbers, &QAction::toggled, this, [](bool on) { storeOption(false, on); });
        QMenu* langs = m.addMenu(tr("Colour As"));
        QAction* plain = langs->addAction(tr("Plain Text"));
        plain->setCheckable(true);
        plain->setChecked(m_highlighter->language().isEmpty());
        connect(plain, &QAction::triggered, this, [this] { m_highlighter->setLanguage(QString()); });
        for (const QString& l : SyntaxHighlighter::languages()) {
            QAction* a = langs->addAction(l);
            a->setCheckable(true);
            a->setChecked(m_highlighter->language() == l);
            connect(a, &QAction::triggered, this, [this, l] { m_highlighter->setLanguage(l); });
        }
    }
    if (m.isEmpty()) return;
    m.exec(e->globalPos());
}

// the matches on the scrollbar: where their lines are in the text, and the selected one
void PreviewPane::updateScrollMarks()
{
    auto* bar = static_cast<MarkScrollBar*>(m_text->verticalScrollBar());
    QTextDocument* doc = m_text->document();
    const double lines = qMax(1, doc->blockCount() - 1);
    QList<double> marks;
    marks.reserve(m_matchStarts.size());
    for (int pos : std::as_const(m_matchStarts)) marks << doc->findBlock(pos).blockNumber() / lines;
    const int cur = findBarVisible() ? findCurrent() : 0;
    bar->setMarks(findBarVisible() ? marks : QList<double>(), cur > 0 ? marks.value(cur - 1, -1) : -1);
}

QList<double> PreviewPane::scrollMarks() const
{
    return static_cast<MarkScrollBar*>(m_text->verticalScrollBar())->marks();
}

double PreviewPane::currentScrollMark() const
{
    return static_cast<MarkScrollBar*>(m_text->verticalScrollBar())->current();
}
