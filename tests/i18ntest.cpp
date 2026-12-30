// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// Languages (translations/maestro_*.ts, Preferences > General > Language) and the drag picture
// (Preferences > File Displays > Drag and Drop).
#include "TestResult.h"
#include "../src/CommandRegistry.h"
#include "../src/DisplayConfig.h"
#include "../src/DragImage.h"
#include "../src/Language.h"
#include "../src/Window.h"
#include "../src/PreferencesDialog.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDomDocument>
#include <QJsonObject>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QRegularExpression>
#include <QSlider>
#include <QStandardPaths>
#include <QTest>
#include <QToolBar>
#include <QToolButton>
#include <cstdio>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

// What must survive translation: placeholders, markup, line breaks and tabs.
static QStringList markers(const QString& s)
{
    QStringList out;
    static const QRegularExpression re(QStringLiteral(R"(%\d|%n|<[^>]+>|\{[a-z!?:0-9=,#]+\}|\n|\t)"));
    for (auto it = re.globalMatch(s); it.hasNext();) out << it.next().captured();
    out.sort();
    return out;
}

int main(int argc, char** argv)
{
    hideOffscreenNotes();   // the offscreen platform's notes (TestResult.h)
    QApplication app(argc, argv);
    QApplication::setApplicationName("dirmaestro-i18ntest");
    QStandardPaths::setTestModeEnabled(true);
    // Linux: the trash lives in the data folder, and moving to the trash fails while that folder is missing
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));

    // ------------------------------------------------------------ 1. the translation files
    {
        CHECK(Language::available().contains("en"));
        CHECK(Language::available().contains("de"));
        CHECK(Language::nativeName("de") == "Deutsch");
        CHECK(Language::nativeName("en") == "English");
        QFile f(QStringLiteral(DIRMAESTRO_SOURCE_DIR) + "/translations/maestro_de.ts");
        CHECK(f.open(QIODevice::ReadOnly));
        QDomDocument doc;
        CHECK(bool(doc.setContent(&f)));
        int total = 0, bad = 0;
        const QDomNodeList msgs = doc.elementsByTagName("message");
        for (int i = 0; i < msgs.size(); ++i) {
            const QDomElement m = msgs.at(i).toElement();
            const QString src = m.firstChildElement("source").text();
            const QDomElement tr = m.firstChildElement("translation");
            ++total;
            QStringList forms;
            if (m.attribute("numerus") == "yes") {
                for (QDomElement n = tr.firstChildElement("numerusform"); !n.isNull(); n = n.nextSiblingElement("numerusform")) forms << n.text();
            } else {
                forms << tr.text();
            }
            const bool unfinished = tr.attribute("type") == "unfinished" || tr.attribute("type") == "vanished" || tr.attribute("type") == "obsolete";
            bool ok = !unfinished && !forms.isEmpty();
            for (const QString& t : std::as_const(forms)) {
                if (t.isEmpty()) ok = false;
                QStringList a = markers(src), b = markers(t);
                if (m.attribute("numerus") == "yes") { a.removeAll("%n"); b.removeAll("%n"); }   // a form may leave out %n
                if (a != b) ok = false;
            }
            if (!ok) {
                ++bad;
                std::printf("  untranslated or broken: %s\n", qPrintable(src.left(80)));
            }
        }
        CHECK(total > 700);
        CHECK(bad == 0);
        std::printf("translation file: %d texts\n", total);
    }

    // ------------------------------------------------------------ 2. German at run time
    {
        CHECK(Language::install("de") == "de");
        CHECK(Language::current() == "de");
        CHECK(QCoreApplication::translate("Commands", "Quit") == "Beenden");
        CHECK(QCoreApplication::translate("Toolbars", "File") == "Datei");
        CHECK(QCoreApplication::translate("FileModel", "%n day(s) ago", nullptr, 1) == "vor 1 Tag");
        CHECK(QCoreApplication::translate("FileModel", "%n day(s) ago", nullptr, 3) == "vor 3 Tagen");
        CHECK(QCoreApplication::translate("Archive", "wrong password") == "falsches Passwort");
        CommandRegistry::instance().registerBuiltins();
        const Command* quit = CommandRegistry::instance().find("app.quit");
        CHECK(quit && quit->text == "Beenden");
        CHECK(CommandRegistry::instance().find("file.copy")->text == "In Ziel kopieren");
        Window* l = Window::openNew(QDir::homePath());
        QTest::qWait(200);
        QToolBar* menus = l->findChild<QToolBar*>("menus");
        QStringList titles;
        if (menus) for (QToolButton* b : menus->findChildren<QToolButton*>()) titles << b->text();
        CHECK(titles.contains("Datei") && titles.contains("Bearbeiten") && titles.contains("Ansicht"));
        CHECK(!titles.contains("File"));
        {
            PreferencesDialog dlg(l);
            CHECK(dlg.windowTitle() == "Einstellungen");
        }
        l->close();   // deletes itself
        QTest::qWait(50);
        // an unknown language falls back to English; "" is the system's language
        CHECK(Language::install("xx") == "en");
        CHECK(QCoreApplication::translate("Commands", "Quit") == "Quit");
        CHECK(Language::available().contains(Language::install("")));
        CHECK(Language::install("en") == "en");
        CommandRegistry::instance().registerBuiltins();
        CHECK(CommandRegistry::instance().find("app.quit")->text == "Quit");
        std::printf("German: ok\n");
    }

    // ------------------------------------------------------------ 3. config and Preferences
    {
        DisplayConfig c = DisplayConfig::defaults();
        CHECK(c.language.isEmpty() && c.dragImage == "rows" && c.dragOpacity == 100);
        c.language = "de";
        c.dragImage = "names";
        c.dragOpacity = 40;
        const DisplayConfig back = DisplayConfig::fromJson(c.toJson());
        CHECK(back == c);
        QJsonObject o = c.toJson();
        o["drag"] = QJsonObject{{"image", "weird"}, {"opacity", 3}};
        const DisplayConfig clamped = DisplayConfig::fromJson(o);
        CHECK(clamped.dragImage == "rows" && clamped.dragOpacity == 10);

        PreferencesDialog dlg;
        dlg.resize(900, 600);
        dlg.show();
        dlg.showPage("dragdrop");
        QTest::qWait(100);
        auto* image = dlg.findChild<QComboBox*>("dragImage");
        auto* opacity = dlg.findChild<QSlider*>("dragOpacity");
        auto* preview = dlg.findChild<QLabel*>("dragPreview");
        auto* lang = dlg.findChild<QComboBox*>("language");
        CHECK(image && opacity && preview && lang);
        CHECK(image->count() == 4);
        image->setCurrentIndex(image->findData("icon"));
        opacity->setValue(50);
        CHECK(!preview->pixmap().isNull());
        image->setCurrentIndex(image->findData("none"));
        CHECK(preview->pixmap().isNull());
        image->setCurrentIndex(image->findData("names"));
        CHECK(!preview->pixmap().isNull());
        // "rows": clicking in the sample again and again does not make the window wider each time
        {
            image->setCurrentIndex(image->findData("rows"));
            auto* sample = dlg.findChild<QListWidget*>("dragSample");
            CHECK(sample != nullptr);
            QTest::qWait(50);
            const int width = dlg.width(), sampleWidth = sample ? sample->width() : 0;
            for (int i = 0; sample && i < 12; ++i) {
                sample->setCurrentRow(i % 3, QItemSelectionModel::ClearAndSelect);
                QTest::qWait(20);
            }
            CHECK(!preview->pixmap().isNull());
            CHECK(dlg.width() == width && sample && sample->width() == sampleWidth);
            image->setCurrentIndex(image->findData("names"));
        }
        CHECK(lang->findData("de") >= 0 && lang->findData(QString()) == 0);
        lang->setCurrentIndex(lang->findData("de"));
        const DisplayConfig d = dlg.currentDisplay();
        CHECK(d.dragImage == "names" && d.dragOpacity == 50 && d.language == "de");
        dlg.hide();   // no restart question when not on screen
        CHECK(dlg.apply());
        CHECK(DragImage::mode() == "names" && DragImage::opacity() == 50);
        CHECK(DisplayConfig::load().language == "de");
        std::printf("preferences: ok\n");
    }

    // ------------------------------------------------------------ 4. the drag pictures
    {
        QListWidget list;
        list.resize(300, 200);
        for (const char* n : {"alpha.txt", "beta.txt", "gamma.txt"}) list.addItem(n);
        list.show();
        QTest::qWait(50);
        QModelIndexList items;
        for (int r = 0; r < 3; ++r) items << list.model()->index(r, 0);
        QPoint hot;
        DragImage::setStyle("bogus", 500);
        CHECK(DragImage::mode() == "rows" && DragImage::opacity() == 100);
        const QPixmap rows = DragImage::make(&list, items, QPoint(5, 5), &hot);
        CHECK(!rows.isNull());
        CHECK(rows.height() / rows.devicePixelRatio() >= 3 * list.visualRect(items[0]).height() - 1);
        DragImage::setStyle("names", 100);
        const QPixmap names = DragImage::make(&list, items, QPoint(5, 5), &hot);
        CHECK(!names.isNull() && hot.x() < 0);
        DragImage::setStyle("icon", 100);
        const QPixmap icon = DragImage::make(&list, items, QPoint(5, 5), &hot);
        CHECK(!icon.isNull());
        DragImage::setStyle("none", 100);
        CHECK(DragImage::make(&list, items, QPoint(5, 5), &hot).isNull());
        // opacity: the most opaque pixel of the picture is about half as opaque at 50 %
        auto maxAlpha = [](const QPixmap& p) {
            const QImage img = p.toImage().convertToFormat(QImage::Format_ARGB32);
            int a = 0;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x) a = qMax(a, qAlpha(img.pixel(x, y)));
            return a;
        };
        DragImage::setStyle("names", 100);
        const int solid = maxAlpha(DragImage::make(&list, items, QPoint(5, 5), &hot));
        DragImage::setStyle("names", 50);
        const int half = maxAlpha(DragImage::make(&list, items, QPoint(5, 5), &hot));
        CHECK(solid >= 220);
        CHECK(half >= solid / 2 - 10 && half <= solid / 2 + 10);
        // more than eight items: a "+ n more" line keeps the picture small
        for (int k = 0; k < 20; ++k) list.addItem(QStringLiteral("more%1").arg(k));
        QModelIndexList many;
        for (int r = 0; r < list.count(); ++r) many << list.model()->index(r, 0);
        const QPixmap big = DragImage::make(&list, many, QPoint(5, 5), &hot);
        CHECK(big.height() / big.devicePixelRatio() < 11 * (list.fontMetrics().height() + 6));
        DragImage::setStyle("rows", 100);
        std::printf("drag pictures: ok\n");
    }

    return testResult(failures, "all language and drag checks passed");
}
