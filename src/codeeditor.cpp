#include "codeeditor.h"

#include "completionpopup.h"
#include "spellchecker.h"

#include <QColorDialog>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextLayout>

namespace {

class LineNumberArea : public QWidget
{
public:
    explicit LineNumberArea(CodeEditor *editor)
        : QWidget(editor), m_editor(editor) {}

    QSize sizeHint() const override { return QSize(m_editor->lineNumberAreaWidth(), 0); }

protected:
    void paintEvent(QPaintEvent *event) override { m_editor->lineNumberAreaPaintEvent(event); }

private:
    CodeEditor *m_editor;
};

// Most suggestions worth showing in the menu.
constexpr int MaxSuggestions = 6;

// Dropped files and folders, local or on a server. Other URLs (such as web
// links) are inserted as text as before.
QList<QUrl> openableUrls(const QMimeData *source)
{
    QList<QUrl> result;
    if (!source->hasUrls())
        return result;
    for (const QUrl &url : source->urls()) {
        if (url.isLocalFile() || url.scheme().compare(QLatin1String("sftp"), Qt::CaseInsensitive) == 0)
            result << url;
    }
    return result;
}

} // namespace

CodeEditor::CodeEditor(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_lineNumberArea(new LineNumberArea(this))
    , m_theme(Theme::dracula())
    , m_popup(new CompletionPopup(this))
{
    setFrameShape(QFrame::NoFrame);
    connect(m_popup, &CompletionPopup::activated, this, [this](int row) {
        m_popup->setCurrentRow(row);
        acceptCompletion();
    });
    // Scrolling keeps the list beside the word it completes.
    connect(this, &CodeEditor::updateRequest, this, [this](const QRect &, int dy) {
        if (dy && m_popup->isVisible())
            positionPopup();
    });
    connect(this, &CodeEditor::cursorPositionChanged, this, [this] {
        if (m_popup->isVisible() && textCursor().position() < m_context.start)
            hideCompletions();
    });

    connect(this, &CodeEditor::blockCountChanged, this, &CodeEditor::updateLineNumberAreaWidth);
    connect(this, &CodeEditor::updateRequest, this, &CodeEditor::updateLineNumberArea);
    connect(this, &CodeEditor::cursorPositionChanged, this, &CodeEditor::highlightCurrentLine);

    updateLineNumberAreaWidth();
    highlightCurrentLine();
}

void CodeEditor::setTheme(const Theme &theme)
{
    m_theme = theme;

    QPalette p = palette();
    p.setColor(QPalette::Base, theme.background);
    p.setColor(QPalette::Text, theme.foreground);
    p.setColor(QPalette::Highlight, theme.selection);
    p.setColor(QPalette::HighlightedText, theme.foreground);
    setPalette(p);
    // The scroll bars match the theme rather than the system's appearance.
    setProperty("classicDark", theme.dark);
    verticalScrollBar()->update();
    horizontalScrollBar()->update();
    m_popup->setTheme(theme);

    highlightCurrentLine();
}

void CodeEditor::setEditorFont(const QFont &font)
{
    setFont(font);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    updateLineNumberAreaWidth();
    m_lineNumberArea->update();
    m_popup->setEditorFont(font);
}

void CodeEditor::setLineNumbersVisible(bool visible)
{
    m_lineNumbers = visible;
    m_lineNumberArea->setVisible(visible);
    updateLineNumberAreaWidth();
}

int CodeEditor::lineNumberAreaWidth() const
{
    const int digits = qMax(3, int(QString::number(qMax(1, blockCount())).size()));
    return fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits + 20;
}

void CodeEditor::updateLineNumberAreaWidth()
{
    const int width = m_lineNumbers ? lineNumberAreaWidth() : 0;
    setViewportMargins(width, 0, 0, 0);
    const QRect cr = contentsRect();
    m_lineNumberArea->setGeometry(cr.left(), cr.top(), width, cr.height());
}

void CodeEditor::updateLineNumberArea(const QRect &rect, int dy)
{
    if (dy)
        m_lineNumberArea->scroll(0, dy);
    else
        m_lineNumberArea->update(0, rect.y(), m_lineNumberArea->width(), rect.height());

    if (rect.contains(viewport()->rect()))
        updateLineNumberAreaWidth();
}

void CodeEditor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    updateLineNumberAreaWidth();
}

void CodeEditor::highlightCurrentLine()
{
    QTextEdit::ExtraSelection selection;
    selection.format.setBackground(m_theme.currentLine);
    selection.format.setProperty(QTextFormat::FullWidthSelection, true);
    selection.cursor = textCursor();
    selection.cursor.clearSelection();
    setExtraSelections({selection});

    // The current line number is drawn in a brighter colour.
    m_lineNumberArea->update();
}

void CodeEditor::lineNumberAreaPaintEvent(QPaintEvent *event)
{
    QPainter painter(m_lineNumberArea);
    painter.fillRect(event->rect(), m_theme.gutterBackground);
    painter.setFont(font());

    const int currentBlock = textCursor().blockNumber();
    const int textWidth = m_lineNumberArea->width() - 10;
    const int lineHeight = fontMetrics().height();

    QTextBlock block = firstVisibleBlock();
    int blockNumber = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());

    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            painter.setPen(blockNumber == currentBlock ? m_theme.gutterCurrent
                                                       : m_theme.gutterForeground);
            painter.drawText(0, top, textWidth, lineHeight, Qt::AlignRight,
                             QString::number(blockNumber + 1));
        }
        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
        ++blockNumber;
    }
}

void CodeEditor::keyPressEvent(QKeyEvent *event)
{
    const auto modifiers = event->modifiers() & ~Qt::KeypadModifier;
    const int key = event->key();

    // Cmd+I (Ctrl+I on Windows and Linux) asks for suggestions, as in
    // VS Code. Qt's ControlModifier is the Command key on macOS.
    if (key == Qt::Key_I && modifiers == Qt::ControlModifier) {
        showCompletions();
        event->accept();
        return;
    }

    if (m_popup->isVisible()) {
        switch (key) {
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
            if (modifiers == Qt::NoModifier) {
                const int step = (key == Qt::Key_PageUp || key == Qt::Key_PageDown) ? m_popup->pageSize() : 1;
                m_popup->moveSelection(key == Qt::Key_Up || key == Qt::Key_PageUp ? -step : step);
                return;
            }
            break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Tab:
            if (modifiers == Qt::NoModifier) {
                acceptCompletion();
                return;
            }
            break;
        case Qt::Key_Escape:
            hideCompletions();
            return;
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Home:
        case Qt::Key_End:
            hideCompletions();
            break;
        default:
            break;
        }
    }

    const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    if (enter && modifiers == Qt::NoModifier) {
        insertNewLine();
        return;
    }

    if (key == Qt::Key_Backspace && modifiers == Qt::NoModifier && deletePair()) {
        if (m_popup->isVisible())
            updateCompletion(false);
        return;
    }

    const QString typed = event->text();
    const bool printable = typed.size() == 1 && typed[0].isPrint()
                           && !(modifiers & (Qt::ControlModifier | Qt::MetaModifier));
    if (printable && typePair(typed[0])) {
        afterTyping(typed[0]);
        return;
    }

    QPlainTextEdit::keyPressEvent(event);

    if (printable)
        afterTyping(typed[0]);
    else if ((key == Qt::Key_Backspace || key == Qt::Key_Delete) && m_popup->isVisible())
        updateCompletion(false);
}

void CodeEditor::setLanguage(Language language)
{
    m_language = language;
    hideCompletions();
}

void CodeEditor::setSuggestionsEnabled(bool on)
{
    m_suggestions = on;
    if (!on)
        hideCompletions();
}

Completion::Syntax CodeEditor::syntax() const
{
    switch (m_language) {
    case Language::Html:
        return Completion::Syntax::Html;
    case Language::Css:
        return Completion::Syntax::Css;
    default:
        return Completion::Syntax::None;
    }
}

void CodeEditor::showCompletions()
{
    updateCompletion(true);
}

void CodeEditor::hideCompletions()
{
    m_popup->hide();
}

void CodeEditor::afterTyping(QChar typed)
{
    if (m_autoCloseTags && m_language == Language::Html) {
        if (typed == u'>' && autoCloseTag()) {
            hideCompletions();
            return;
        }
        if (typed == u'/' && completeClosingTag()) {
            hideCompletions();
            return;
        }
    }
    if (!m_suggestions || syntax() == Completion::Syntax::None)
        return;
    const bool trigger = typed.isLetter() || typed == u'-' || typed == u'#' || typed == u'!'
                         || typed == u'<' || typed == u':' || typed == u' ' || typed == u'"'
                         || typed == u'\'';
    if (m_popup->isVisible() || trigger)
        updateCompletion(false, typed);
}

void CodeEditor::updateCompletion(bool explicitly, QChar typed)
{
    using namespace Completion;
    const bool wasVisible = m_popup->isVisible();
    if (!m_suggestions || syntax() == Syntax::None || textCursor().hasSelection()) {
        hideCompletions();
        return;
    }
    const QString text = toPlainText();
    const int position = textCursor().position();
    const Context context = analyze(text, position, syntax());
    if (context.kind == ContextKind::None) {
        hideCompletions();
        return;
    }

    // With nothing typed of the word yet, only the characters that start
    // a new one bring the list up: "<" for a tag, a space for an
    // attribute, ":" for a value, a quote for an attribute's value.
    if (!explicitly && context.prefix.isEmpty()) {
        bool allowed = false;
        if (typed.isNull())
            allowed = wasVisible && context.start == m_context.start && context.kind == m_context.kind;
        else if (typed == u'<')
            allowed = context.kind == ContextKind::HtmlTag;
        else if (typed == u' ')
            allowed = context.kind == ContextKind::HtmlAttribute;
        else if (typed == u':')
            allowed = context.kind == ContextKind::CssValue;
        else if (typed == u'"' || typed == u'\'')
            allowed = context.kind == ContextKind::HtmlAttributeValue
                      || context.kind == ContextKind::CssProperty;
        if (!allowed) {
            hideCompletions();
            return;
        }
    }

    QStringList colors;
    if (context.kind == ContextKind::CssValue)
        colors = colorsIn(QString(text.left(context.start) + text.mid(position)));
    const QList<Item> list = filter(items(context, colors), context.prefix);
    // A word typed out in full needs no list (and Enter should make a new line).
    if (list.isEmpty()
        || (!explicitly && list.size() == 1
            && list.first().label.compare(context.prefix, Qt::CaseInsensitive) == 0)) {
        hideCompletions();
        return;
    }
    m_context = context;
    m_popup->setItems(list);
    positionPopup();
}

void CodeEditor::positionPopup()
{
    QTextCursor cursor = textCursor();
    cursor.setPosition(qMin(m_context.start, document()->characterCount() - 1));
    QRect anchor = cursorRect(cursor);
    anchor.translate(viewport()->geometry().topLeft());
    m_popup->showAt(anchor);
}

void CodeEditor::acceptCompletion()
{
    const Completion::Item *current = m_popup->currentItem();
    if (!current) {
        hideCompletions();
        return;
    }
    Completion::Item item = *current;
    hideCompletions();

    QString insert = item.insertText.isEmpty() ? item.label : item.insertText;
    if (item.kind == Completion::Kind::Action && insert == QString::fromUtf16(Completion::PickColorAction)) {
        const QColor color = m_colorPicker ? m_colorPicker()
                                           : QColorDialog::getColor(Qt::white, this, tr("Pick Colour"));
        if (!color.isValid())
            return;
        insert = color.name();
    }
    const int caret = insert.indexOf(QLatin1String("$0"));
    insert.remove(QLatin1String("$0"));

    QTextCursor cursor = textCursor();
    const int position = cursor.position();
    const int start = qMin(m_context.start, position);
    cursor.beginEditBlock();
    cursor.setPosition(start);
    cursor.setPosition(position, QTextCursor::KeepAnchor);
    cursor.insertText(insert);
    if (caret >= 0)
        cursor.setPosition(start + caret);
    cursor.endEditBlock();
    setTextCursor(cursor);
    ensureCursorVisible();

    if (item.retrigger)
        updateCompletion(true);
}

bool CodeEditor::autoCloseTag()
{
    const int position = textCursor().position();
    const QString name = Completion::tagToClose(toPlainText(), position);
    if (name.isEmpty())
        return false;
    // Its own undo step, so Undo takes away just the added tag.
    QTextCursor cursor = textCursor();
    cursor.beginEditBlock();
    cursor.insertText(QStringLiteral("</%1>").arg(name));
    cursor.endEditBlock();
    cursor.setPosition(position);
    setTextCursor(cursor);
    return true;
}

bool CodeEditor::completeClosingTag()
{
    const int position = textCursor().position();
    if (position < 2)
        return false;
    const QString text = toPlainText();
    if (text.mid(position - 2, 2) != QLatin1String("</"))
        return false;
    const Completion::HtmlRegion region = Completion::htmlRegion(text, position - 2);
    if (region == Completion::HtmlRegion::Comment || region == Completion::HtmlRegion::Tag)
        return false;
    const QString name = Completion::unclosedTag(text, position - 2);
    if (name.isEmpty())
        return false;

    QTextCursor cursor = textCursor();
    const QString close = QStringLiteral("</%1>").arg(name);
    if (QStringView(text).mid(position).startsWith(close, Qt::CaseInsensitive)) {
        // Right before the closing tag that was added with the opening
        // one: step over it rather than closing the element twice.
        cursor.beginEditBlock();
        cursor.setPosition(position - 2);
        cursor.setPosition(position, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        cursor.setPosition(position - 2 + int(close.size()));
        cursor.endEditBlock();
    } else {
        cursor.insertText(name + QLatin1Char('>'));
    }
    setTextCursor(cursor);
    return true;
}

void CodeEditor::insertNewLine()
{
    // Auto-indent: a new line starts with the previous line's indentation.
    QTextCursor cursor = textCursor();
    const QString line = cursor.block().text();
    const int column = cursor.positionInBlock();
    int indentLength = 0;
    while (indentLength < line.size() && (line.at(indentLength) == u' ' || line.at(indentLength) == u'\t'))
        ++indentLength;
    const QString indent = line.left(qMin(indentLength, column));

    // Between <div> and </div>, or { and }, the closing part goes on a
    // line of its own and the cursor on an indented line between.
    const QStringView before = QStringView(line).left(column);
    const QStringView after = QStringView(line).mid(column);
    bool expand = false;
    if (!cursor.hasSelection()) {
        if (m_autoCloseTags && m_language == Language::Html && before.endsWith(u'>')
            && !before.endsWith(u"/>") && after.startsWith(u"</")) {
            const int lt = int(before.lastIndexOf(u'<'));
            expand = lt >= 0 && lt + 1 < before.size() && before[lt + 1] != u'/';
        } else if (m_autoPairs && pairsApply() && before.endsWith(u'{') && after.startsWith(u'}')) {
            expand = true;
        }
    }

    cursor.beginEditBlock();
    cursor.insertText(QLatin1Char('\n') + indent);
    if (expand) {
        cursor.insertText(indent.contains(u'\t') ? QStringLiteral("\t") : QStringLiteral("    "));
        const int middle = cursor.position();
        cursor.insertText(QLatin1Char('\n') + indent);
        cursor.setPosition(middle);
    }
    cursor.endEditBlock();
    setTextCursor(cursor);
    ensureCursorVisible();
}

bool CodeEditor::pairsApply() const
{
    return m_autoPairs
           && (m_language == Language::Html || m_language == Language::Css
               || m_language == Language::JavaScript);
}

namespace {
const QString Openers = QStringLiteral("([{\"'`");
const QString Closers = QStringLiteral(")]}\"'`");
}

bool CodeEditor::typePair(QChar typed)
{
    if (!pairsApply())
        return false;
    const int open = int(Openers.indexOf(typed));
    const int close = int(Closers.indexOf(typed));
    if (open < 0 && close < 0)
        return false;

    QTextCursor cursor = textCursor();
    const bool quote = typed == u'"' || typed == u'\'' || typed == u'`';
    bool inTag = false;
    if (m_language == Language::Html) {
        // In HTML, only in tags (for attribute values) and in <style> and
        // <script>; prose is full of apostrophes and brackets.
        switch (Completion::htmlRegion(toPlainText(), cursor.selectionStart())) {
        case Completion::HtmlRegion::Text:
        case Completion::HtmlRegion::Comment:
            return false;
        case Completion::HtmlRegion::Tag:
            if (!quote || typed == u'`')
                return false;
            inTag = true;
            break;
        default:
            break;
        }
    }
    if (typed == u'`' && m_language != Language::JavaScript && m_language != Language::Html)
        return false;

    // Wrap a selection.
    if (cursor.hasSelection()) {
        if (open < 0)
            return false;
        QString selected = cursor.selectedText();
        selected.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
        const int start = cursor.selectionStart();
        cursor.beginEditBlock();
        cursor.insertText(typed + selected + Closers[open]);
        cursor.endEditBlock();
        cursor.setPosition(start + 1);
        cursor.setPosition(start + 1 + int(selected.size()), QTextCursor::KeepAnchor);
        setTextCursor(cursor);
        return true;
    }

    const int position = cursor.position();
    const QChar next = document()->characterAt(position);
    const QChar prev = position > 0 ? document()->characterAt(position - 1) : QChar();

    // Typing the closing character steps over the one already there.
    if (close >= 0 && next == typed) {
        cursor.movePosition(QTextCursor::NextCharacter);
        setTextCursor(cursor);
        return true;
    }
    if (open < 0)
        return false;
    // Only before a space, the end of the line or a closing character.
    const bool roomAfter = next.isNull() || next.isSpace() || next == QChar::ParagraphSeparator
                           || QStringLiteral(")]};,>/").contains(next);
    if (!roomAfter)
        return false;
    if (quote && (prev.isLetterOrNumber() || prev == typed || prev == u'\\'))
        return false;
    if (inTag && prev != u'=')
        return false;

    cursor.insertText(QString(typed) + Closers[open]);
    cursor.movePosition(QTextCursor::PreviousCharacter);
    setTextCursor(cursor);
    return true;
}

bool CodeEditor::deletePair()
{
    if (!pairsApply())
        return false;
    QTextCursor cursor = textCursor();
    if (cursor.hasSelection() || cursor.position() == 0)
        return false;
    const int position = cursor.position();
    const int open = int(Openers.indexOf(document()->characterAt(position - 1)));
    if (open < 0 || document()->characterAt(position) != Closers[open])
        return false;
    cursor.setPosition(position - 1);
    cursor.setPosition(position + 1, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    setTextCursor(cursor);
    return true;
}

void CodeEditor::focusOutEvent(QFocusEvent *event)
{
    hideCompletions();
    QPlainTextEdit::focusOutEvent(event);
}

void CodeEditor::mousePressEvent(QMouseEvent *event)
{
    hideCompletions();
    QPlainTextEdit::mousePressEvent(event);
}

void CodeEditor::wheelEvent(QWheelEvent *event)
{
    // Ctrl/Cmd + wheel zooms through the main window so the size is saved.
    if (event->modifiers() & Qt::ControlModifier) {
        m_wheelDelta += event->angleDelta().y();
        while (qAbs(m_wheelDelta) >= 120) {
            const int step = m_wheelDelta > 0 ? 1 : -1;
            m_wheelDelta -= step * 120;
            emit zoomRequested(step);
        }
        event->accept();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

bool CodeEditor::canInsertFromMimeData(const QMimeData *source) const
{
    return !openableUrls(source).isEmpty() || QPlainTextEdit::canInsertFromMimeData(source);
}

void CodeEditor::insertFromMimeData(const QMimeData *source)
{
    // Dropping a file opens it (and a folder shows it in the sidebar)
    // rather than inserting its path.
    const QList<QUrl> urls = openableUrls(source);
    if (!urls.isEmpty()) {
        emit urlsDropped(urls);
        return;
    }
    QPlainTextEdit::insertFromMimeData(source);
}

void CodeEditor::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu *menu = createStandardContextMenu(event->pos());
    addSpellingActions(menu, event->pos());
    menu->exec(event->globalPos());
    delete menu;
}

void CodeEditor::addSpellingActions(QMenu *menu, const QPoint &pos)
{
    // Only words the highlighter underlined: they are prose and misspelled.
    const QTextCursor clicked = cursorForPosition(pos);
    const QTextBlock block = clicked.block();
    const int column = clicked.positionInBlock();
    int start, end;
    if (!SpellChecker::wordAt(block.text(), column, &start, &end))
        return;
    bool underlined = false;
    for (const QTextLayout::FormatRange &range : block.layout()->formats()) {
        if (start >= range.start && start < range.start + range.length
            && range.format.underlineStyle() == QTextCharFormat::SpellCheckUnderline)
            underlined = true;
    }
    if (!underlined)
        return;

    const QString word = block.text().mid(start, end - start);
    QTextCursor cursor(block);
    cursor.setPosition(block.position() + start);
    cursor.setPosition(block.position() + end, QTextCursor::KeepAnchor);

    QAction *first = menu->actions().value(0);
    QList<QAction *> actions;
    const QStringList suggestions = SpellChecker::instance()->suggestions(word).mid(0, MaxSuggestions);
    for (const QString &suggestion : suggestions) {
        auto *action = new QAction(suggestion, menu);
        QFont font = action->font();
        font.setBold(true);
        action->setFont(font);
        connect(action, &QAction::triggered, this, [this, cursor, suggestion]() mutable {
            cursor.insertText(suggestion);
            setTextCursor(cursor);
        });
        actions << action;
    }
    if (suggestions.isEmpty()) {
        auto *none = new QAction(tr("No Guesses Found"), menu);
        none->setEnabled(false);
        actions << none;
    }
    auto *separator = new QAction(menu);
    separator->setSeparator(true);
    actions << separator;
    auto *ignore = new QAction(tr("Ignore Spelling"), menu);
    connect(ignore, &QAction::triggered, this, [word] { SpellChecker::instance()->ignore(word); });
    auto *learn = new QAction(tr("Add to Dictionary"), menu);
    connect(learn, &QAction::triggered, this, [word] { SpellChecker::instance()->learn(word); });
    auto *separator2 = new QAction(menu);
    separator2->setSeparator(true);
    actions << ignore << learn << separator2;
    menu->insertActions(first, actions);
}
