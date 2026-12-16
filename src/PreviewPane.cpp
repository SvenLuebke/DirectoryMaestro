#include "PreviewPane.h"
#include "DisplayConfig.h"
#include "Archive.h"
#include "Async.h"
#include "FilePane.h"
#include "FolderSize.h"
#include "IcoReader.h"
#include "SyntaxHighlighter.h"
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
#include <QLineEdit>
#include <QTextBlock>

// The text's vertical scrollbar with the find matches marked on it (the lines that have one, and the
// selected one stronger), like an editor's overview ruler. Positions are fractions of the text (0..1).
class MarkScrollBar : public QScrollBar
{
public:
    using QScrollBar::QScrollBar;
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
        QScrollBar::paintEvent(e);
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

// A picture, scaled down to fit (never up beyond twice its size), centred.
class ImagePreview : public QWidget
{
public:
    using QWidget::QWidget;
    void setImage(const QImage& img) { m_img = img; update(); }
    QImage image() const { return m_img; }
protected:
    void paintEvent(QPaintEvent*) override
    {
        if (m_img.isNull()) return;
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        QSize s = m_img.size();
        const QSize room = rect().adjusted(4, 4, -4, -4).size();
        if (s.width() > room.width() || s.height() > room.height()) s.scale(room, Qt::KeepAspectRatio);
        else if (s.width() * 2 <= room.width() && s.height() * 2 <= room.height() && s.width() < 64) s *= 2;   // tiny icons
        const QRect r(QPoint((width() - s.width()) / 2, (height() - s.height()) / 2), s);
        if (m_img.hasAlphaChannel()) {   // a checkerboard shows what is transparent
            const int c = 8;
            p.save();
            p.setClipRect(r);
            for (int y = r.top(); y < r.bottom(); y += c)
                for (int x = r.left(); x < r.right(); x += c)
                    p.fillRect(x, y, c, c, ((x - r.left()) / c + (y - r.top()) / c) % 2 ? QColor(204, 204, 204) : Qt::white);
            p.restore();
        }
        p.drawImage(r, m_img);
    }
private:
    QImage m_img;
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

    Area* m_area;
    bool m_on = false;
};

PreviewPane::PreviewPane(QWidget* parent) : QWidget(parent)
{
    setObjectName("previewPane");
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(2);
    m_title = new QLabel;
    m_title->setObjectName("previewTitle");
    m_title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont bold = m_title->font();
    bold.setBold(true);
    m_title->setFont(bold);
    m_info = new QLabel;
    m_info->setObjectName("previewInfo");
    m_info->setWordWrap(true);
    lay->addWidget(m_title);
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
    m_text = new NumberedText;
    m_text->setObjectName("previewText");
    m_text->setReadOnly(true);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setVerticalScrollBar(new MarkScrollBar(Qt::Vertical, m_text));   // find matches marked on it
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

void PreviewPane::showPath(const QString& path)
{
    if (path == m_path && !m_delay.isActive()) return;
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
    m_path = path;
    m_loading = true;   // no Edit for the text still on screen: it belongs to the previous item
    updateEditUi();
    const int gen = ++m_gen;
    if (path.isEmpty()) { present(path, nothingSelected()); return; }
    Async::run(this, [path] { return load(path); }, [this, gen, path](Content c) {
        if (gen == m_gen && !m_editing) present(path, c);   // never over text being edited
    });
}

PreviewPane::Content PreviewPane::load(const QString& path, int maxTextBytes)
{
    Content c;
    if (Vfs::isVirtual(path) && !(Archive::isInside(path) && QFileInfo(path).isFile())) {
        c.kind = "none";
        c.text = QCoreApplication::translate("PreviewPane", "No preview for items inside archives or on servers");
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
    const QString size = FolderSize::sizeText(fi.size());
    const QString when = QLocale().toString(fi.lastModified(), QLocale::ShortFormat);
    c.info = size + QStringLiteral(" · ") + when;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        c.kind = "error";
        c.text = QCoreApplication::translate("PreviewPane", "Cannot be read: %1").arg(f.errorString());
        return c;
    }
    const QByteArray head = f.peek(8192);

    // pictures (also .ico without Qt's plugin), but not SVG/XML text when no reader takes it
    if (Thumbnailer::isImageFile(path) || IcoReader::isIco(head)) {
        f.close();
        QImageReader r(path);
        const QSize full = IcoReader::isIco(head) ? QSize() : r.size();
        QImage img;
        if (full.isValid() && (full.width() > 2048 || full.height() > 2048)) {
            r.setAutoTransform(true);
            r.setScaledSize(full.scaled(2048, 2048, Qt::KeepAspectRatio));
            img = r.read();
        } else {
            img = IcoReader::readImage(path);
        }
        if (!img.isNull()) {
            c.kind = "image";
            c.image = img;
            const QSize shown = full.isValid() ? full : img.size();
            c.info = QStringLiteral("%1 x %2 · ").arg(shown.width()).arg(shown.height()) + c.info;
            return c;
        }
        if (!f.open(QIODevice::ReadOnly)) return c;
    }

    // text or binary: a NUL byte in the first 8 KB (outside UTF-16) means binary
    const bool utf16 = head.startsWith("\xFF\xFE") || head.startsWith("\xFE\xFF");
    if (!utf16 && head.contains('\0')) {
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
    QByteArray data = f.read(maxTextBytes);
    c.truncated = !f.atEnd();
    c.modified = fi.lastModified();
    QString enc;
    if (utf16) {
        const bool le = head.startsWith("\xFF\xFE");
        auto dec = QStringDecoder(le ? QStringConverter::Utf16LE : QStringConverter::Utf16BE);
        c.text = dec.decode(data.mid(2));
        enc = QStringLiteral("UTF-16");
        c.encoding = le ? QStringLiteral("UTF-16LE") : QStringLiteral("UTF-16BE");
    } else {
        const bool bom = data.startsWith("\xEF\xBB\xBF");
        QStringDecoder utf8(QStringConverter::Utf8);
        c.text = utf8.decode(bom ? data.mid(3) : data);
        enc = QStringLiteral("UTF-8");
        c.encoding = bom ? QStringLiteral("UTF-8 BOM") : QStringLiteral("UTF-8");
        // not UTF-8 (a cut at the end of a long file is fine): the local 8-bit encoding
        if (utf8.hasError() && !(c.truncated && data.size() - data.lastIndexOf('\n') < 8)) {
            c.text = QString::fromLocal8Bit(data);
            enc = QStringLiteral("8-bit");
            c.encoding = enc;
        }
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
    m_shown = c;
    m_editing = false;
    m_loading = false;
    m_pinned = false;
    m_text->setReadOnly(true);
    m_title->setText(path.isEmpty() ? QString() : Vfs::fileName(path));
    m_title->setToolTip(FilePane::displayPath(path));
    QString info = c.info;
    if (c.truncated) info += QStringLiteral(" · ") + tr("only the start is shown");
    m_info->setText(info);
    m_info->setVisible(!info.isEmpty());
    if (c.kind == "image") {
        m_image->setImage(c.image);
        m_stack->setCurrentWidget(m_image);
    } else if (c.kind == "text" || c.kind == "binary") {
        m_image->setImage({});
        m_highlighter->setLanguage(c.kind == "text" ? c.language : QString());
        m_text->setLineWrapMode(m_wrap && c.kind == "text" ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
        static_cast<NumberedText*>(m_text)->setNumbers(m_lineNumbers && c.kind == "text");
        // the same file again (after Save or Cancel, or changed on disk): stay where it was, cursor included
        const bool same = !path.isEmpty() && path == m_shownPath && m_stack->currentWidget() == m_text;
        const int v = m_text->verticalScrollBar()->value(), h = m_text->horizontalScrollBar()->value();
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
            findNext();
        } else {
            hideFind();
        }
    } else if (m_autoFind && canFind() && !m_findEdit->text().isEmpty()) {   // the text File Find looked for
        m_findBar->show();
        highlightMatches();
        findNext();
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
    findNext();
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
    m_findEdit->setStyleSheet(none ? QStringLiteral("background:#f6d5d1;") : QString());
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

QList<QKeySequence::StandardKey> PreviewPane::ownKeys()
{
    return {QKeySequence::Copy,        // the selected text (Ctrl+C, Ctrl+Insert)
            QKeySequence::SelectAll};  // all of the text (Ctrl+A)
}

bool PreviewPane::eventFilter(QObject* obj, QEvent* e)
{
    if (e->type() == QEvent::ShortcutOverride && obj == m_text) {   // asked before a window shortcut runs
        auto* ke = static_cast<QKeyEvent*>(e);
        for (QKeySequence::StandardKey k : ownKeys())
            if (ke->matches(k)) { ke->accept(); return true; }   // the text gets the key (read-only too)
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

void PreviewPane::updateEditUi()
{
    const bool can = canEdit();
    m_editBar->setVisible(can || m_editing);
    m_edit->setVisible(!m_editing);
    m_save->setVisible(m_editing);
    m_cancel->setVisible(m_editing);
    m_save->setEnabled(isModified());
    const QString name = m_path.isEmpty() ? QString() : Vfs::fileName(m_path);
    m_title->setText(isModified() ? name + QStringLiteral(" *") : name);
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

/// Takes the preview settings: wrapping and line numbers. At the window's start and when Preferences are
/// applied (Window::applyDisplayToAll).
void PreviewPane::applyDisplay(const DisplayConfig& cfg)
{
    setWordWrap(cfg.previewWrap);
    setLineNumbers(cfg.previewLineNumbers);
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
