// Task 030: the line of a transfer in the status bar and the panel as it is painted: the verb and the
// text are one run with one space, the columns on the right stay in their places. And the arrow of a
// submenu. Without a screen (Qt's "offscreen" platform).

#include <QApplication>
#include <QImage>
#include <QMenu>
#include <QPushButton>
#include <QStyleFactory>
#include <QTest>

#include <cstdlib>
#include <memory>

#include "menu_check_style.h"
#include "test_support.h"
#include "transfer_line.h"
#include "transfer_looks.h"

using namespace duo::app;

namespace {

constexpr int kLineAt780 = 780 - TransferLine::kLeftMargin - TransferLine::kRightMargin;

TransferTexts::Row rowOf(const QString &kind)
{
    const QString places = QStringLiteral("з «DUO-test» у «1-Фотограф»");
    TransferTexts::Row row;
    row.kind = kind;
    row.what = places + QStringLiteral(" · 176 папок, 554 файли");
    row.places = places.size();
    row.names = {QStringLiteral("«DUO-test»"), QStringLiteral("«1-Фотограф»")};
    row.bytes = QStringLiteral("1,2 ГБ з 3,4 ГБ");
    row.percent = QStringLiteral("35%");
    row.left = QStringLiteral("ще ~2 хв");
    return row;
}

std::unique_ptr<TransferLine> shownLine(const TransferTexts::Row &row, int width)
{
    auto line = std::make_unique<TransferLine>(28);
    line->resize(width, line->height());
    line->setAtWork(row);
    line->show();
    QCoreApplication::processEvents();
    return line;
}

// Which columns of pixels of the widget have something painted on the ground.
QList<bool> inkOf(QWidget *widget)
{
    const QImage image = widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
    const int ground = qGray(image.pixel(0, 0));
    QList<bool> ink(image.width(), false);
    for (int x = 0; x < image.width(); ++x) {
        for (int y = 0; y < image.height() && !ink[x]; ++y)
            ink[x] = std::abs(qGray(image.pixel(x, y)) - ground) > 40;
    }
    return ink;
}

} // namespace

class TestTransferLine : public QObject
{
    Q_OBJECT

private slots:
    void oneRun_data()
    {
        QTest::addColumn<QString>("kind");
        for (const char *kind : {"Копіювання", "Переміщення", "Видалення", "Скасування", "Відновлення", "Завантаження",
                                 "Не скопійовано", "Moving"})
            QTest::newRow(kind) << QString::fromUtf8(kind);
    }
    void oneRun()
    {
        QFETCH(QString, kind);
        const TransferTexts::Row row = rowOf(kind);
        const auto line = shownLine(row, TransferLine::kMaximumWidth);
        QCOMPARE(line->text()->text(), kind + QLatin1Char(' ') + row.what);
        QCOMPARE(line->text()->x(), 0);

        // On the picture: the verb ends, one space is free, the text begins.
        QFont bold = line->font();
        bold.setBold(true);
        const int verb = QFontMetrics(bold).horizontalAdvance(kind);
        const int space = QFontMetrics(line->font()).horizontalAdvance(QLatin1Char(' '));
        const QList<bool> ink = inkOf(line->text());
        const qsizetype verbEnd = ink.lastIndexOf(true, verb + space / 2);
        const qsizetype textStart = ink.indexOf(true, verb + space / 2 + 1);
        QVERIFY2(verbEnd >= verb - 4, qPrintable(QStringLiteral("%1 of %2").arg(verbEnd).arg(verb)));
        QVERIFY2(textStart >= 0 && textStart <= verb + space + 4,
                 qPrintable(QStringLiteral("%1, the verb %2, a space %3").arg(textStart).arg(verb).arg(space)));
    }

    void rightPartStays()
    {
        for (const int width : {kLineAt780, TransferLine::kMaximumWidth}) {
            const QList<int> first = shownLine(rowOf(QStringLiteral("Копіювання")), width)->columnEdges();
            QCOMPARE(first.size(), 5);
            QVERIFY(!first.contains(-1));
            for (const char *kind : {"Переміщення", "Видалення", "Скасування", "2 завдання"}) {
                TransferTexts::Row row = rowOf(QString::fromUtf8(kind));
                QCOMPARE(shownLine(row, width)->columnEdges(), first);
                row.what = QStringLiteral("«a»"); // a short text does not move them
                row.places = 0;
                row.names.clear();
                QCOMPARE(shownLine(row, width)->columnEdges(), first);
            }
        }
    }

    void cutAtTheEnd()
    {
        TransferTexts::Row row = rowOf(QStringLiteral("Копіювання"));
        const QString places = row.text().left(row.kind.size() + 1 + row.places);

        // The smallest window: the verb and the places come before the counts (024-fix-1).
        const auto small = shownLine(row, kLineAt780);
        QVERIFY2(small->text()->shownText().startsWith(places), qPrintable(small->text()->shownText()));

        row.what += QStringLiteral(", ще багато слів").repeated(20);
        const auto line = shownLine(row, kLineAt780);
        const QString shown = line->text()->shownText();
        QVERIFY(line->text()->isCut());
        QVERIFY2(shown.startsWith(places) && shown.endsWith(QChar(0x2026)), qPrintable(shown));
        QVERIFY(row.text().startsWith(shown.chopped(1)));
        // It takes all the room up to the gap before the numbers.
        const QList<int> edges = line->columnEdges();
        QCOMPARE(edges[0] + line->text()->width(), edges[1] - 12);
    }

    void submenuArrow()
    {
        // The style of the DUO window on Windows 11, where there is one.
        if (QStyleFactory::keys().contains(QLatin1String("windows11"), Qt::CaseInsensitive))
            QApplication::setStyle(QStringLiteral("windows11"));
        QMenu menu;
        useOwnMenuMarks(&menu);
        QMenu *more = menu.addMenu(QStringLiteral("More"));
        more->addAction(QStringLiteral("One"));
        QAction *plain = menu.addAction(QStringLiteral("More"));
        menu.addAction(QStringLiteral("A much longer text than that"));
        menu.popup({});
        QCoreApplication::processEvents();
        const QImage image = menu.grab().toImage();
        // The right end of the two items with the same text.
        const auto rightEnd = [&](QAction *action) {
            const QRect item = menu.actionGeometry(action);
            return image.copy(item.right() - 24, item.top() + 4, 20, item.height() - 8);
        };
        QVERIFY(rightEnd(more->menuAction()) != rightEnd(plain));

        // An item without a mark looks as in any other menu.
        QMenu usual;
        usual.addMenu(QStringLiteral("More"))->addAction(QStringLiteral("One"));
        QAction *same = usual.addAction(QStringLiteral("More"));
        usual.addAction(QStringLiteral("A much longer text than that"));
        usual.popup({});
        QCoreApplication::processEvents();
        // (its text: "offscreen" has another default style, so the menus differ in width)
        const auto textEnd = [](const QImage &picture, const QRect &item) {
            return picture.copy(item.left() + 6, item.top() + 4, 60, item.height() - 8);
        };
        QCOMPARE(textEnd(image, menu.actionGeometry(plain)),
                 textEnd(usual.grab().toImage(), usual.actionGeometry(same)));
    }
};

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // On Windows this platform looks for fonts in Qt's own folder, which has none.
    if (duo::tests::isWindows())
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR") + "/Fonts");
    QApplication app(argc, argv);
    TestTransferLine test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_transfer_line.moc"
