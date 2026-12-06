// HTML and CSS completion: working out the context at the cursor, the
// suggestions, fuzzy ranking, and finding tags to close.

#include "completion.h"

#include <QTest>

using namespace Completion;

namespace {

// "|" marks the cursor.
Context at(const QString &marked, Syntax syntax)
{
    QString text = marked;
    const int position = int(text.indexOf(u'|'));
    text.remove(position, 1);
    return analyze(text, position, syntax);
}

QStringList labels(const QList<Item> &items)
{
    QStringList result;
    for (const Item &item : items)
        result << item.label;
    return result;
}

QStringList suggestions(const QString &marked, Syntax syntax)
{
    const Context context = at(marked, syntax);
    return labels(filter(items(context), context.prefix));
}

const Item *find(const QList<Item> &items, const QString &label)
{
    for (const Item &item : items) {
        if (item.label == label)
            return &item;
    }
    return nullptr;
}

} // namespace

class TestCompletion : public QObject
{
    Q_OBJECT

private slots:
    void cssContexts_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("prefix");
        QTest::addColumn<QString>("property");

        QTest::newRow("property") << "a { col|" << int(ContextKind::CssProperty) << "col" << "";
        QTest::newRow("empty property") << "a {\n  |" << int(ContextKind::CssProperty) << "" << "";
        QTest::newRow("after semicolon") << "a { color: red; ma|" << int(ContextKind::CssProperty) << "ma" << "";
        QTest::newRow("value") << "a { color: re|" << int(ContextKind::CssValue) << "re" << "color";
        QTest::newRow("value after colon") << "a { background-color:|" << int(ContextKind::CssValue) << "" << "background-color";
        QTest::newRow("second value word") << "a { border: 1px so|" << int(ContextKind::CssValue) << "so" << "border";
        QTest::newRow("hex value") << "a { color: #ab|" << int(ContextKind::CssValue) << "#ab" << "color";
        QTest::newRow("selector") << "a:ho|" << int(ContextKind::None) << "" << "";
        QTest::newRow("after block") << "a { color: red; }\nb|" << int(ContextKind::None) << "" << "";
        QTest::newRow("comment") << "a { /* col|" << int(ContextKind::None) << "" << "";
        QTest::newRow("after comment") << "a { /* x */ col|" << int(ContextKind::CssProperty) << "col" << "";
        QTest::newRow("string") << "a { content: \"col|" << int(ContextKind::None) << "" << "";
        QTest::newRow("nested media") << "@media print {\n a { dis|" << int(ContextKind::CssProperty) << "dis" << "";
    }

    void cssContexts()
    {
        QFETCH(QString, text);
        QFETCH(int, kind);
        QFETCH(QString, prefix);
        QFETCH(QString, property);
        const Context c = at(text, Syntax::Css);
        QCOMPARE(int(c.kind), kind);
        if (c.kind != ContextKind::None) {
            QCOMPARE(c.prefix, prefix);
            QCOMPARE(c.property, property);
        }
    }

    void htmlContexts_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("prefix");
        QTest::addColumn<QString>("tag");
        QTest::addColumn<QString>("attribute");

        QTest::newRow("tag") << "<di|" << int(ContextKind::HtmlTag) << "di" << "" << "";
        QTest::newRow("just <") << "<p>hi <|" << int(ContextKind::HtmlTag) << "" << "p" << "";
        QTest::newRow("closing") << "<div><p></p></|" << int(ContextKind::HtmlClosingTag) << "" << "div" << "";
        QTest::newRow("attribute") << "<a hr|" << int(ContextKind::HtmlAttribute) << "hr" << "a" << "";
        QTest::newRow("attribute after space") << "<input type=\"text\" |" << int(ContextKind::HtmlAttribute) << "" << "input" << "";
        QTest::newRow("value") << "<a target=\"_b|\">" << int(ContextKind::HtmlAttributeValue) << "_b" << "a" << "target";
        QTest::newRow("value single quote") << "<input type='ch|" << int(ContextKind::HtmlAttributeValue) << "ch" << "input" << "type";
        QTest::newRow("multi-line tag") << "<img\n  src=\"a.png\"\n  lo|" << int(ContextKind::HtmlAttribute) << "lo" << "img" << "";
        QTest::newRow("text") << "<p>hello wor|" << int(ContextKind::None) << "" << "" << "";
        QTest::newRow("comment") << "<!-- <di|" << int(ContextKind::None) << "" << "" << "";
        QTest::newRow("less-than in text") << "<p>1 < 2 an|" << int(ContextKind::None) << "" << "" << "";
        QTest::newRow("script") << "<script>if (a <b|" << int(ContextKind::None) << "" << "" << "";
        QTest::newRow("after quoted value") << "<a href=\"x\"|" << int(ContextKind::None) << "" << "" << "";
        QTest::newRow("> inside value") << "<a title=\"a>b\" hr|" << int(ContextKind::HtmlAttribute) << "hr" << "a" << "";
        QTest::newRow("doctype") << "<!DOC|" << int(ContextKind::HtmlTag) << "!DOC" << "" << "";
    }

    void htmlContexts()
    {
        QFETCH(QString, text);
        QFETCH(int, kind);
        QFETCH(QString, prefix);
        QFETCH(QString, tag);
        QFETCH(QString, attribute);
        const Context c = at(text, Syntax::Html);
        QCOMPARE(int(c.kind), kind);
        if (c.kind != ContextKind::None) {
            QCOMPARE(c.prefix, prefix);
            QCOMPARE(c.tag, tag);
            QCOMPARE(c.attribute, attribute);
        }
    }

    void cssInsideHtml()
    {
        Context c = at("<style>\nbody { background-co|", Syntax::Html);
        QCOMPARE(int(c.kind), int(ContextKind::CssProperty));
        QCOMPARE(c.prefix, QStringLiteral("background-co"));

        c = at("<style media=\"screen\">p { color: bl|", Syntax::Html);
        QCOMPARE(int(c.kind), int(ContextKind::CssValue));
        QCOMPARE(c.property, QStringLiteral("color"));

        // After </style>, it's HTML again.
        c = at("<style>p{}</style><di|", Syntax::Html);
        QCOMPARE(int(c.kind), int(ContextKind::HtmlTag));

        // An inline style attribute is a declaration list.
        c = at("<p style=\"marg|", Syntax::Html);
        QCOMPARE(int(c.kind), int(ContextKind::CssProperty));
        QCOMPARE(c.prefix, QStringLiteral("marg"));
        c = at("<p style=\"color: red; font-weight: b|\">", Syntax::Html);
        QCOMPARE(int(c.kind), int(ContextKind::CssValue));
        QCOMPARE(c.property, QStringLiteral("font-weight"));
        QCOMPARE(c.prefix, QStringLiteral("b"));
    }

    void cssPropertySuggestions()
    {
        // Typing "font" offers the font properties, "font" itself first.
        const QStringList font = suggestions("a { font|", Syntax::Css);
        QCOMPARE(font.value(0), QStringLiteral("font"));
        for (const char *p : {"font-family", "font-size", "font-weight", "font-style"})
            QVERIFY2(font.mid(0, 12).contains(QLatin1String(p)), p);

        // Fuzzy: "bgc" finds background-color.
        QVERIFY(suggestions("a { bgc|", Syntax::Css).mid(0, 2).contains("background-color"));

        // Accepting a property inserts "name: ;" with the cursor in between,
        // and opens the value list.
        const Context c = at("a { colo|", Syntax::Css);
        const QList<Item> list = items(c);
        const Item *color = find(list, QStringLiteral("color"));
        QVERIFY(color);
        QCOMPARE(color->insertText, QStringLiteral("color: $0;"));
        QVERIFY(color->retrigger);
        QVERIFY(!color->documentation.isEmpty());

        // Just the name when a colon is already there.
        const Context existing = at("a { colo|: red; }", Syntax::Css);
        QVERIFY(existing.colonFollows);
        // (Keep the list: find() points into it.)
        const QList<Item> existingList = items(existing);
        const Item *bare = find(existingList, QStringLiteral("color"));
        QVERIFY(bare && bare->insertText.isEmpty() && !bare->retrigger);
    }

    void cssColorValues()
    {
        const Context c = at("a { background-color: |", Syntax::Css);
        const QList<Item> list = items(c, {QStringLiteral("#3a7bd5")});
        // The colour picker first, then the file's own colours, then keywords and names.
        QCOMPARE(list.value(0).kind, Kind::Action);
        QCOMPARE(list.value(1).label, QStringLiteral("#3a7bd5"));
        const Item *steel = find(list, QStringLiteral("steelblue"));
        QVERIFY(steel);
        QCOMPARE(steel->kind, Kind::Color);
        QCOMPARE(steel->color, QStringLiteral("#4682b4"));
        QVERIFY(find(list, QStringLiteral("transparent")));
        QVERIFY(find(list, QStringLiteral("rgb()")));
        QCOMPARE(find(list, QStringLiteral("rgb()"))->insertText, QStringLiteral("rgb($0)"));
        QVERIFY(find(list, QStringLiteral("inherit")));

        QCOMPARE(suggestions("a { color: rebec|", Syntax::Css), QStringList{"rebeccapurple"});
        // Border offers styles and colours together.
        const QStringList border = suggestions("a { border: 1px |", Syntax::Css);
        QVERIFY(border.contains("solid") && border.contains("red") && border.contains("thin"));
    }

    void cssKeywordValues()
    {
        QCOMPARE(suggestions("a { display: fl|", Syntax::Css).value(0), QStringLiteral("flex"));
        QVERIFY(suggestions("a { font-family: |", Syntax::Css).contains("sans-serif"));
        QVERIFY(suggestions("a { position: |", Syntax::Css).contains("sticky"));
        // Vendor-prefixed properties complete like the standard one.
        QVERIFY(suggestions("a { -webkit-transition: ea|", Syntax::Css).contains("ease-in-out"));
        // "space-between" keeps its word: "first|baseline" becomes a space.
        QVERIFY(suggestions("a { align-items: |", Syntax::Css).contains("first baseline"));
    }

    void htmlSuggestions()
    {
        QCOMPARE(suggestions("<di|", Syntax::Html).value(0), QStringLiteral("div"));
        // An open element can be closed from the "<" list.
        QCOMPARE(suggestions("<ul><|", Syntax::Html).value(0), QStringLiteral("/ul"));

        // Attributes: the element's own first, then the global ones.
        const QStringList a = suggestions("<a |", Syntax::Html);
        QCOMPARE(a.value(0), QStringLiteral("href"));
        QVERIFY(a.contains("class") && a.contains("id"));
        QVERIFY(!a.contains("src"));

        const Context c = at("<a tar|", Syntax::Html);
        const QList<Item> list = items(c);
        const Item *target = find(list, QStringLiteral("target"));
        QVERIFY(target);
        QCOMPARE(target->insertText, QStringLiteral("target=\"$0\""));
        QVERIFY(target->retrigger); // it has values to choose from
        const Item *download = find(list, QStringLiteral("download"));
        QVERIFY(download && !download->retrigger);

        // Boolean attributes are just their name.
        const QList<Item> inputList = items(at("<input req|", Syntax::Html));
        const Item *required = find(inputList, QStringLiteral("required"));
        QVERIFY(required && required->insertText.isEmpty());

        // Values for the element's attribute.
        QCOMPARE(suggestions("<a target=\"|\"", Syntax::Html),
                 (QStringList{"_blank", "_self", "_parent", "_top"}));
        QVERIFY(suggestions("<input type=\"|\"", Syntax::Html).contains("checkbox"));
        QCOMPARE(suggestions("<button type=\"|\"", Syntax::Html),
                 (QStringList{"button", "submit", "reset"}));
        QVERIFY(suggestions("<p class=\"|\"", Syntax::Html).isEmpty());
    }

    void fuzzy()
    {
        int score = 0;
        QList<int> positions;
        QVERIFY(fuzzyMatch(u"bgc", u"background-color", &score, &positions));
        QCOMPARE(positions, (QList<int>{0, 4, 11}));
        QVERIFY(fuzzyMatch(u"FS", u"font-size"));
        QVERIFY(!fuzzyMatch(u"zz", u"font-size"));
        // The first letter must start a word.
        QVERIFY(!fuzzyMatch(u"ont", u"font"));
        QVERIFY(fuzzyMatch(u"size", u"font-size"));

        // Prefix matches beat scattered ones.
        int prefix = 0, scattered = 0;
        fuzzyMatch(u"col", u"color", &prefix);
        fuzzyMatch(u"col", u"border-collapse", &scattered);
        QVERIFY(prefix > scattered);
    }

    void closeTags_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("expected");

        QTest::newRow("p") << "<p>" << "p";
        QTest::newRow("attributes") << "<a href=\"x.html\" class=\"big\">" << "a";
        QTest::newRow("> in value") << "<a title=\"x>" << "";
        QTest::newRow("void") << "<br>" << "";
        QTest::newRow("void img") << "<img src=\"a.png\">" << "";
        QTest::newRow("self-closing") << "<my-thing/>" << "";
        QTest::newRow("closing tag") << "</div>" << "";
        QTest::newRow("comment") << "<!-- <p>" << "";
        QTest::newRow("doctype") << "<!DOCTYPE html>" << "";
        QTest::newRow("in script") << "<script>if (a <b && c>" << "";
        QTest::newRow("script itself") << "<script src=\"a.js\">" << "script";
        QTest::newRow("case kept") << "<DIV>" << "DIV";
        QTest::newRow("custom element") << "<my-card>" << "my-card";
        QTest::newRow("text") << "a > b" << "";
    }

    void closeTags()
    {
        QFETCH(QString, text);
        QFETCH(QString, expected);
        QCOMPARE(tagToClose(text, int(text.size())), expected);
    }

    void unclosed()
    {
        QCOMPARE(unclosedTag(u"<div><p>text", 12), QStringLiteral("p"));
        QCOMPARE(unclosedTag(u"<div><p>text</p>", 16), QStringLiteral("div"));
        QCOMPARE(unclosedTag(u"<div><br><img src=x>", 20), QStringLiteral("div"));
        QCOMPARE(unclosedTag(u"<div></div>", 11), QString());
        // Unclosed <li> inside a closed <ul> are closed with it.
        QCOMPARE(unclosedTag(u"<body><ul><li>a<li>b</ul>", 25), QStringLiteral("body"));
        QCOMPARE(unclosedTag(u"<p><!-- <div> --><span>", 23), QStringLiteral("span"));
        QCOMPARE(unclosedTag(u"<div><script>if (a<b) x()</script>", 34), QStringLiteral("div"));
        QCOMPARE(unclosedTag(u"<style>p > a {", 14), QStringLiteral("style"));
    }

    void documentColors()
    {
        const QStringList colors = colorsIn(u"a { color: #FFF; background: #3a7bd5; } b { color: #fff } "
                                            u"<a href=\"#top\"> #abcdefgh #12345678");
        QCOMPARE(colors, (QStringList{"#fff", "#3a7bd5", "#12345678"}));
    }
};

QTEST_APPLESS_MAIN(TestCompletion)
#include "tst_completion.moc"
