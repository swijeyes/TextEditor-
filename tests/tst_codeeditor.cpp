// Code completion in the editor, without a screen (QT_QPA_PLATFORM=offscreen):
// typing brings up the suggestion list, keys drive it, HTML tags close
// themselves, and brackets and quotes pair up.

#include "codeeditor.h"
#include "completionpopup.h"

#include <QApplication>
#include <QListView>
#include <QTest>
#include <QTextBlock>

namespace {

// The editor's text with "|" at the cursor.
QString marked(const CodeEditor &editor)
{
    QString text = editor.toPlainText();
    text.insert(editor.textCursor().position(), u'|');
    return text;
}

} // namespace

class TestCodeEditor : public QObject
{
    Q_OBJECT

private:
    CodeEditor *m_editor = nullptr;

    void type(const QString &text) { QTest::keyClicks(m_editor, text); }
    void key(Qt::Key k) { QTest::keyClick(m_editor, k); }
    CompletionPopup *popup() const { return m_editor->completionPopup(); }

private slots:
    void init()
    {
        m_editor = new CodeEditor;
        m_editor->resize(700, 500);
        m_editor->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_editor));
        m_editor->setFocus();
    }

    void cleanup()
    {
        delete m_editor;
        m_editor = nullptr;
    }

    void cssPropertyThenValue()
    {
        m_editor->setLanguage(Language::Css);
        type("body {");
        key(Qt::Key_Return);
        QCOMPARE(marked(*m_editor), QStringLiteral("body {\n    |\n}"));
        type("background-co");
        QVERIFY(popup()->isVisible());
        QCOMPARE(popup()->labels().value(0), QStringLiteral("background-color"));
        QVERIFY(popup()->currentItem() && !popup()->currentItem()->documentation.isEmpty());

        // Accepting adds ": ;" and goes straight on to the colours.
        key(Qt::Key_Return);
        QCOMPARE(marked(*m_editor), QStringLiteral("body {\n    background-color: |;\n}"));
        QVERIFY(popup()->isVisible());
        QCOMPARE(popup()->currentItem()->kind, Completion::Kind::Action); // Pick colour…
        QVERIFY(popup()->labels().contains("rebeccapurple"));

        type("steelb");
        QCOMPARE(popup()->labels(), QStringList{"steelblue"});
        key(Qt::Key_Tab);
        QCOMPARE(marked(*m_editor), QStringLiteral("body {\n    background-color: steelblue|;\n}"));
        QVERIFY(!popup()->isVisible());
    }

    void fontFamilyChain()
    {
        m_editor->setLanguage(Language::Css);
        type("p { font");
        QVERIFY(popup()->isVisible());
        const QStringList labels = popup()->labels();
        QVERIFY(labels.contains("font-family") && labels.contains("font-size"));
        // Choose font-size with the arrow keys.
        const int row = int(labels.indexOf("font-size"));
        for (int i = 0; i < row; ++i)
            key(Qt::Key_Down);
        key(Qt::Key_Return);
        QVERIFY(popup()->isVisible());
        QVERIFY(popup()->labels().contains("x-large"));
        key(Qt::Key_Escape);
        QVERIFY(!popup()->isVisible());
        QCOMPARE(marked(*m_editor), QStringLiteral("p { font-size: |;}"));
    }

    void pickColour()
    {
        m_editor->setLanguage(Language::Css);
        m_editor->setColorPicker([] { return QColor(0x12, 0x34, 0x56); });
        type("a { color:");
        QVERIFY(popup()->isVisible());
        QCOMPARE(popup()->currentItem()->kind, Completion::Kind::Action);
        key(Qt::Key_Return);
        QCOMPARE(marked(*m_editor), QStringLiteral("a { color:#123456|}"));
    }

    void noListWhileWritingProse()
    {
        m_editor->setLanguage(Language::Html);
        type("<p>Hello world");
        QVERIFY(!popup()->isVisible());
        m_editor->setLanguage(Language::PlainText);
        type(" <di");
        QVERIFY(!popup()->isVisible());
    }

    void htmlTagAutoClose()
    {
        m_editor->setLanguage(Language::Html);
        type("<p>");
        QCOMPARE(marked(*m_editor), QStringLiteral("<p>|</p>"));
        type("Hi");
        QCOMPARE(marked(*m_editor), QStringLiteral("<p>Hi|</p>"));

        // Void elements aren't closed.
        m_editor->clear();
        type("<br>");
        QCOMPARE(marked(*m_editor), QStringLiteral("<br>|"));

        // One undo removes the added closing tag.
        m_editor->clear();
        type("<div>");
        m_editor->undo();
        QCOMPARE(m_editor->toPlainText(), QStringLiteral("<div>"));
    }

    void htmlTagSuggestions()
    {
        m_editor->setLanguage(Language::Html);
        type("<di");
        QVERIFY(popup()->isVisible());
        QCOMPARE(popup()->labels().value(0), QStringLiteral("div"));
        key(Qt::Key_Return);
        type(">");
        QCOMPARE(marked(*m_editor), QStringLiteral("<div>|</div>"));

        // Enter between the tags puts the cursor on an indented line.
        key(Qt::Key_Return);
        QCOMPARE(marked(*m_editor), QStringLiteral("<div>\n    |\n</div>"));
    }

    void htmlAttributes()
    {
        m_editor->setLanguage(Language::Html);
        type("<a ");
        QVERIFY(popup()->isVisible());
        QCOMPARE(popup()->labels().value(0), QStringLiteral("href"));
        type("tar");
        key(Qt::Key_Return);
        // target="" with its values offered straight away.
        QCOMPARE(marked(*m_editor), QStringLiteral("<a target=\"|\""));
        QVERIFY(popup()->isVisible());
        QCOMPARE(popup()->labels().value(0), QStringLiteral("_blank"));
        key(Qt::Key_Return);
        // Typing the quote steps over the one already there, and > closes.
        type("\">");
        QCOMPARE(marked(*m_editor), QStringLiteral("<a target=\"_blank\">|</a>"));
    }

    void inlineStyleAttribute()
    {
        m_editor->setLanguage(Language::Html);
        type("<p sty");
        key(Qt::Key_Return);
        QCOMPARE(marked(*m_editor), QStringLiteral("<p style=\"|\""));
        // style="" offers CSS properties.
        QVERIFY(popup()->isVisible());
        QVERIFY(popup()->labels().contains("color"));
        type("colo");
        key(Qt::Key_Return);
        QCOMPARE(marked(*m_editor), QStringLiteral("<p style=\"color: |;\""));
        QVERIFY(popup()->labels().contains("red"));
    }

    void styleElement()
    {
        m_editor->setLanguage(Language::Html);
        m_editor->setPlainText(QStringLiteral("<style>\nh1 {\n  \n}\n</style>"));
        QTextCursor cursor(m_editor->document()->findBlockByNumber(2));
        cursor.movePosition(QTextCursor::EndOfBlock);
        m_editor->setTextCursor(cursor);
        type("text-al");
        QVERIFY(popup()->isVisible());
        QCOMPARE(popup()->labels().value(0), QStringLiteral("text-align"));
    }

    void closingTagCompletion()
    {
        m_editor->setLanguage(Language::Html);
        m_editor->setAutoCloseTags(false);
        type("<ul><li>one");
        m_editor->setAutoCloseTags(true);
        type("</");
        QCOMPARE(marked(*m_editor), QStringLiteral("<ul><li>one</li>|"));
        type("</");
        QCOMPARE(marked(*m_editor), QStringLiteral("<ul><li>one</li></ul>|"));

        // Right before an added closing tag, "</" steps over it.
        m_editor->clear();
        type("<p>text</");
        QCOMPARE(marked(*m_editor), QStringLiteral("<p>text</p>|"));
    }

    void pairs()
    {
        m_editor->setLanguage(Language::JavaScript);
        type("f(");
        QCOMPARE(marked(*m_editor), QStringLiteral("f(|)"));
        type("x)");
        QCOMPARE(marked(*m_editor), QStringLiteral("f(x)|"));

        m_editor->clear();
        type("a = [");
        key(Qt::Key_Backspace);
        QCOMPARE(marked(*m_editor), QStringLiteral("a = |"));

        // No pair after a letter (an apostrophe) or before a word.
        m_editor->clear();
        type("don't");
        QCOMPARE(marked(*m_editor), QStringLiteral("don't|"));
        m_editor->setPlainText(QStringLiteral("word"));
        m_editor->moveCursor(QTextCursor::Start);
        type("(");
        QCOMPARE(marked(*m_editor), QStringLiteral("(|word"));

        // Braces open onto their own lines.
        m_editor->clear();
        type("if (x) {");
        key(Qt::Key_Return);
        QCOMPARE(marked(*m_editor), QStringLiteral("if (x) {\n    |\n}"));

        // A selection gets wrapped.
        m_editor->setPlainText(QStringLiteral("abc"));
        m_editor->selectAll();
        type("\"");
        QCOMPARE(m_editor->toPlainText(), QStringLiteral("\"abc\""));
    }

    void htmlProseIsntPaired()
    {
        m_editor->setLanguage(Language::Html);
        type("<p>I said (hello");
        QCOMPARE(marked(*m_editor), QStringLiteral("<p>I said (hello|</p>"));
    }

    void settingsTurnFeaturesOff()
    {
        m_editor->setLanguage(Language::Html);
        m_editor->setAutoCloseTags(false);
        m_editor->setSuggestionsEnabled(false);
        m_editor->setAutoPairs(false);
        type("<a href=\"");
        QVERIFY(!popup()->isVisible());
        type("x\">");
        QCOMPARE(marked(*m_editor), QStringLiteral("<a href=\"x\">|"));
    }

    void suggestKey()
    {
        m_editor->setLanguage(Language::Css);
        m_editor->setPlainText(QStringLiteral("a { display: }"));
        QTextCursor cursor = m_editor->textCursor();
        cursor.setPosition(13);
        m_editor->setTextCursor(cursor);
        QVERIFY(!popup()->isVisible());
        // Ctrl+Space no longer does it (macOS uses it for input sources)...
        QTest::keyClick(m_editor, Qt::Key_Space, Qt::ControlModifier);
        QVERIFY(!popup()->isVisible());
        QCOMPARE(m_editor->toPlainText(), QStringLiteral("a { display: }"));
        // ...Cmd+I / Ctrl+I does, without typing an "i".
        QTest::keyClick(m_editor, Qt::Key_I, Qt::ControlModifier);
        QVERIFY(popup()->isVisible());
        QVERIFY(popup()->labels().contains("flex"));
        // The list sits inside the editor, below the cursor.
        QVERIFY(m_editor->rect().contains(popup()->geometry().topLeft()));
        QVERIFY(popup()->geometry().top() >= m_editor->cursorRect().bottom());
    }

    // The mouse only shades the row under it; clicking a row accepts it.
    void mouse()
    {
        m_editor->setLanguage(Language::Css);
        type("a { display:");
        QVERIFY(popup()->isVisible());
        auto *list = popup()->findChild<QListView *>();
        QVERIFY(list);
        const QModelIndex third = list->model()->index(2, 0);
        const QString thirdLabel = popup()->labels().value(2);
        QTest::mouseMove(list->viewport(), list->visualRect(third).center());
        QCOMPARE(popup()->currentRow(), 0);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualRect(third).center());
        QVERIFY(!popup()->isVisible());
        QCOMPARE(marked(*m_editor), QStringLiteral("a { display:%1|}").arg(thirdLabel));
    }

    void fullyTypedWordHidesList()
    {
        m_editor->setLanguage(Language::Css);
        type("a { color: red");
        QVERIFY(!popup()->isVisible());
        key(Qt::Key_Return);
        QCOMPARE(marked(*m_editor), QStringLiteral("a { color: red\n|}"));
    }
};

QTEST_MAIN(TestCodeEditor)
#include "tst_codeeditor.moc"
