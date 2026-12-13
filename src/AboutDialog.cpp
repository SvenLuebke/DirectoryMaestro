#include "AboutDialog.h"
#include "BuildInfo.h"   // generated at every build (cmake/git_version.cmake)
#include "ToolbarBuilder.h"
#include "Tray.h"

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSysInfo>
#include <QVBoxLayout>

QString AboutDialog::gitHash() { return QStringLiteral(DIRMAESTRO_GIT_HASH); }

QString AboutDialog::version()
{
    const QString v = QStringLiteral(DIRMAESTRO_VERSION);
    if (gitHash().isEmpty()) return v;
    return DIRMAESTRO_GIT_DIRTY ? QStringLiteral("%1 (%2, %3)").arg(v, gitHash(), tr("modified"))
                                : QStringLiteral("%1 (%2)").arg(v, gitHash());
}

QString AboutDialog::details()
{
    QStringList l;
    l << QStringLiteral("Directory Maestro %1").arg(version());
    if (!gitHash().isEmpty()) {
        l << tr("Commit: %1 of %2").arg(gitHash(), QStringLiteral(DIRMAESTRO_GIT_DATE));
        if (DIRMAESTRO_GIT_DIRTY) l << tr("Built with uncommitted changes");
    } else {
        l << tr("Commit: not built from a git checkout");
    }
    l << tr("Built: %1 %2").arg(QStringLiteral(__DATE__), QStringLiteral(__TIME__));
    l << tr("Qt: %1 (built with %2)").arg(QString::fromLatin1(qVersion()), QStringLiteral(QT_VERSION_STR));
    l << tr("System: %1 (%2)").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture());
    l << tr("Settings: %1").arg(QDir::toNativeSeparators(ToolbarBuilder::configDir()));
    return l.join('\n');
}

namespace {
// The conductor picture on top (images/directorymaestro-conductor.svg, 16:9, it carries the name and slogan),
// rendered at the screen's pixel size. Needs the Qt SVG plugin; without it the banner is hidden and the
// icon and name below stand in for it.
class ConductorBanner : public QWidget
{
public:
    explicit ConductorBanner(QWidget* parent) : QWidget(parent)
    {
        setObjectName("aboutBanner");
        QImageReader probe(kPath);
        const QSize s = probe.canRead() ? probe.size() : QSize();
        if (s.width() > 0) setFixedSize(kWidth, qRound(kWidth * qreal(s.height()) / s.width()));
        setVisible(s.width() > 0);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const qreal dpr = devicePixelRatioF();
        if (m_pixmap.isNull() || !qFuzzyCompare(m_pixmap.devicePixelRatio(), dpr)) {
            QImageReader r(kPath);
            r.setScaledSize(size() * dpr);
            m_pixmap = QPixmap::fromImage(r.read());
            m_pixmap.setDevicePixelRatio(dpr);
        }
        QPainter(this).drawPixmap(0, 0, m_pixmap);
    }

private:
    static constexpr int kWidth = 560;
    static inline const QString kPath = QStringLiteral(":/images/conductor.svg");
    QPixmap m_pixmap;
};
}

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent)
{
    setObjectName("aboutDialog");
    setWindowTitle(tr("About Directory Maestro"));
    auto* lay = new QVBoxLayout(this);
    lay->setSizeConstraint(QLayout::SetFixedSize);
    auto* banner = new ConductorBanner(this);
    lay->addWidget(banner, 0, Qt::AlignHCenter);
    auto* top = new QHBoxLayout;
    auto* text = new QVBoxLayout;
    if (banner->isHidden()) {   // no picture: icon and name instead
        auto* icon = new QLabel;
        icon->setPixmap(Tray::appIcon().pixmap(64, 64));
        icon->setAlignment(Qt::AlignTop);
        top->addWidget(icon);
        text->addWidget(new QLabel(QStringLiteral("<b style='font-size:16pt'>Directory Maestro</b>")));
    }
    auto* ver = new QLabel(tr("Version %1").arg(version().toHtmlEscaped()));
    ver->setObjectName("aboutVersion");
    ver->setTextInteractionFlags(Qt::TextSelectableByMouse);
    text->addWidget(ver);
    auto* info = new QLabel(tr("A dual-pane file manager for Linux and Windows."));
    text->addWidget(info);
    auto* more = new QLabel(details().section('\n', 1).toHtmlEscaped().replace('\n', QStringLiteral("<br>")));
    more->setObjectName("aboutDetails");
    more->setTextInteractionFlags(Qt::TextSelectableByMouse);
    more->setStyleSheet(QStringLiteral("color: palette(placeholder-text);"));
    text->addSpacing(8);
    text->addWidget(more);
    top->addLayout(text, 1);
    lay->addLayout(top);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    QPushButton* copy = buttons->addButton(tr("Copy"), QDialogButtonBox::ActionRole);
    copy->setObjectName("aboutCopy");
    copy->setToolTip(tr("Copies version and system details to the clipboard (for bug reports)"));
    connect(copy, &QPushButton::clicked, this, [] { QApplication::clipboard()->setText(details()); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(buttons);
}
