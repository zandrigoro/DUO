// Task 033 item 9: the rules of docs/TEXTS.md that a machine can see, checked in every
// translations/duo_*.ts. The English source texts and each translation are read; a failure names the
// context and the source text. A new language needs only a new row in kLanguages.

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QTest>
#include <QXmlStreamReader>

namespace {

// What differs per language. The source texts are English.
struct Language
{
    const char *code;          // the xx of duo_xx.ts
    QString open;              // the quotation marks around a name
    QString close;
    QStringList links;         // the words a "·" may stand before
    QStringList firstPerson;   // DUO never says "I": whole words, as a regular expression each
};

const QList<Language> &languages()
{
    static const QList<Language> list{
        {"en", QStringLiteral("“"), QStringLiteral("”"),
         {QStringLiteral("Details"), QStringLiteral("Retry"), QStringLiteral("Cancel")},
         {QStringLiteral("\\bI\\b"), QStringLiteral("\\bI'm\\b"), QStringLiteral("\\b[Ww]e\\b")}},
        {"uk", QStringLiteral("«"), QStringLiteral("»"),
         {QStringLiteral("Подробиці"), QStringLiteral("Повторити"), QStringLiteral("Скасувати")},
         {QStringLiteral("\\bвідкриваю\\b"), QStringLiteral("\\bрахую\\b"), QStringLiteral("\\bкопіюю\\b"),
          QStringLiteral("\\bпереміщую\\b"), QStringLiteral("\\bвидаляю\\b"), QStringLiteral("\\bне можу\\b"),
          QStringLiteral("\\bне знаю\\b")}},
    };
    return list;
}

const Language *languageOf(const QString &code)
{
    for (const Language &language : languages()) {
        if (code == QLatin1String(language.code))
            return &language;
    }
    return nullptr;
}

// One text the user may read, and where it comes from.
struct Text
{
    QString context;
    QString source;
    QString text;       // the source itself, or a translation (one plural form)
    bool finished = true;
    bool isSource = false; // English, under the English rules
};

QList<Text> readTs(const QString &path)
{
    QList<Text> texts;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return texts;
    QXmlStreamReader xml(&file);
    QString context;
    QString source;
    QString type;
    QStringList forms;
    QString translation;
    bool inMessage = false;
    bool inTranslation = false; // its text, not that of <comment>
    while (!xml.atEnd()) {
        xml.readNext();
        const QStringView name = xml.name();
        if (xml.isStartElement()) {
            if (name == QLatin1String("name") && !inMessage) {
                context = xml.readElementText();
            } else if (name == QLatin1String("message")) {
                inMessage = true;
                source.clear();
                forms.clear();
                translation.clear();
                type.clear();
            } else if (name == QLatin1String("source")) {
                source = xml.readElementText();
            } else if (name == QLatin1String("translation")) {
                type = xml.attributes().value(QLatin1String("type")).toString();
                inTranslation = true;
            } else if (name == QLatin1String("numerusform")) {
                forms << xml.readElementText();
            }
        } else if (xml.isCharacters() && inTranslation && !xml.isWhitespace()) {
            translation += xml.text();
        } else if (xml.isEndElement() && name == QLatin1String("translation")) {
            inTranslation = false;
        } else if (xml.isEndElement() && name == QLatin1String("message")) {
            inMessage = false;
            if (type == QLatin1String("vanished") || type == QLatin1String("obsolete"))
                continue;
            const bool finished = type != QLatin1String("unfinished");
            texts << Text{context, source, source, true, true};
            if (forms.isEmpty())
                forms << translation;
            for (const QString &form : std::as_const(forms))
                texts << Text{context, source, form, finished, false};
        }
    }
    if (xml.hasError())
        texts << Text{QStringLiteral("(file)"), path, QString(), false, false};
    return texts;
}

// What is wrong with `text` in `language`; empty: nothing.
QStringList problems(const QString &text, const Language &language)
{
    QStringList found;
    for (const QString &arrow : {QStringLiteral("→"), QStringLiteral("->"), QStringLiteral("⇒")}) {
        if (text.contains(arrow))
            found << QStringLiteral("an arrow");
    }
    for (const QString &word : language.firstPerson) {
        if (text.contains(QRegularExpression(word, QRegularExpression::UseUnicodePropertiesOption)))
            found << QStringLiteral("DUO says \"I\" (%1)").arg(word);
    }
    // A name in ASCII quotes, or in the marks of another language.
    static const QRegularExpression ascii(QStringLiteral("\"[^\"\\s][^\"]*\""));
    if (text.contains(ascii))
        found << QStringLiteral("ASCII quotes around a name");
    for (const Language &other : languages()) {
        if (other.open == language.open)
            continue;
        if (text.contains(other.open) || text.contains(other.close))
            found << QStringLiteral("quotation marks of \"%1\"").arg(QLatin1String(other.code));
    }
    if (text.contains(QLatin1String("  ")))
        found << QStringLiteral("a double space");
    // "·" only before a link.
    for (qsizetype at = text.indexOf(QChar(u'·')); at >= 0; at = text.indexOf(QChar(u'·'), at + 1)) {
        const QString after = text.mid(at + 1).trimmed();
        const bool link = std::any_of(language.links.cbegin(), language.links.cend(),
                                      [&after](const QString &word) { return after == word; });
        if (!link)
            found << QStringLiteral("\"·\" before something that is not a link");
    }
    return found;
}

} // namespace

class TestTexts : public QObject
{
    Q_OBJECT

private slots:
    // The checks themselves, on made-up lines.
    void rules()
    {
        const Language &en = *languageOf(QStringLiteral("en"));
        const Language &uk = *languageOf(QStringLiteral("uk"));
        QVERIFY(problems(QStringLiteral("Copied from “A” to “B”: 4 files · Details"), en).isEmpty());
        QVERIFY(problems(QStringLiteral("Скопійовано з «A» у «B»: 4 файли · Подробиці"), uk).isEmpty());
        QVERIFY(problems(QStringLiteral("Could not open “%1”: no program opens .%2 files"), en).isEmpty());
        QVERIFY(problems(QStringLiteral("Image files"), en).isEmpty()); // "I" inside a word
        QCOMPARE(problems(QStringLiteral("Renamed “a” → “b”"), en).size(), 1);
        QCOMPARE(problems(QStringLiteral("a -> b"), en).size(), 1);
        QCOMPARE(problems(QStringLiteral("I don't open more than 10"), en).size(), 1);
        QCOMPARE(problems(QStringLiteral("We cannot"), en).size(), 1);
        QCOMPARE(problems(QStringLiteral("рахую…"), uk).size(), 1);
        QCOMPARE(problems(QStringLiteral("Copied \"a.txt\""), en).size(), 1);
        QCOMPARE(problems(QStringLiteral("Скопійовано “a.txt”"), uk).size(), 1);
        QCOMPARE(problems(QStringLiteral("Copied «a.txt»"), en).size(), 1);
        QCOMPARE(problems(QStringLiteral("Copied  twice"), en).size(), 1);
        QCOMPARE(problems(QStringLiteral("Copied · 4 files"), en).size(), 1);
        QCOMPARE(problems(QStringLiteral("Copied · Подробиці"), en).size(), 1);
        QVERIFY(problems(QStringLiteral("Path in quotes: \"C:\\a b\""), en).size() == 1);
    }

    void everyFile_data()
    {
        QTest::addColumn<QString>("path");
        const QDir dir(QStringLiteral(DUO_TRANSLATIONS_DIR));
        const QStringList files = dir.entryList({QStringLiteral("duo_*.ts")}, QDir::Files, QDir::Name);
        QVERIFY2(files.contains(QStringLiteral("duo_uk.ts")), qPrintable(dir.path()));
        for (const QString &file : files)
            QTest::newRow(qPrintable(file)) << dir.filePath(file);
    }

    void everyFile()
    {
        QFETCH(QString, path);
        const QString code = QFileInfo(path).completeBaseName().mid(4);
        const Language *language = languageOf(code);
        QVERIFY2(language, qPrintable(QStringLiteral("no row in kLanguages for \"%1\"").arg(code)));
        const Language &english = *languageOf(QStringLiteral("en"));
        const QList<Text> texts = readTs(path);
        QVERIFY2(!texts.isEmpty(), qPrintable(path));
        QStringList failures;
        for (const Text &text : texts) {
            const QString where = text.context + QStringLiteral(" | ") + text.source;
            if (!text.finished || text.text.isEmpty()) {
                failures << QStringLiteral("unfinished or empty translation: ") + where;
                continue;
            }
            // The source is English; a translation follows its own language.
            const Language &rules = text.isSource ? english : *language;
            for (const QString &problem : problems(text.text, rules))
                failures << problem + QStringLiteral(": ") + where + QStringLiteral(" | ") + text.text;
        }
        failures.removeDuplicates();
        QVERIFY2(failures.isEmpty(), qUtf8Printable(QLatin1Char('\n') + failures.join(QLatin1Char('\n'))));
    }
};

QTEST_GUILESS_MAIN(TestTexts)
#include "tst_texts.moc"
