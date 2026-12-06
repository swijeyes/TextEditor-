#pragma once

#include "completion.h"
#include "highlighter.h"
#include "theme.h"

#include <QPlainTextEdit>

#include <functional>

class CompletionPopup;
class QMenu;

// A plain-text editor with a line-number gutter, current-line highlight,
// auto-indent and spelling suggestions on right-click. For HTML and CSS it
// also offers code completion as you type (a VS Code style suggestion
// list), closes HTML tags, and pairs brackets and quotes.
class CodeEditor : public QPlainTextEdit
{
    Q_OBJECT

public:
    explicit CodeEditor(QWidget *parent = nullptr);

    void setTheme(const Theme &theme);
    void setEditorFont(const QFont &font);
    void setLineNumbersVisible(bool visible);
    bool lineNumbersVisible() const { return m_lineNumbers; }

    // The language decides which completions apply.
    void setLanguage(Language language);
    Language language() const { return m_language; }
    // Typing <p> adds </p>; typing </ finishes the innermost open tag.
    void setAutoCloseTags(bool on) { m_autoCloseTags = on; }
    // The suggestion list for HTML and CSS.
    void setSuggestionsEnabled(bool on);
    // ( [ { " ' get their closing partner; typing it steps over it.
    void setAutoPairs(bool on) { m_autoPairs = on; }

    // Shows suggestions for the cursor's position, as Cmd+I / Ctrl+I does.
    void showCompletions();
    void hideCompletions();
    CompletionPopup *completionPopup() const { return m_popup; }
    // Replaces the colour dialog behind "Pick colour..." (for tests).
    void setColorPicker(std::function<QColor()> picker) { m_colorPicker = std::move(picker); }

    int lineNumberAreaWidth() const;
    void lineNumberAreaPaintEvent(QPaintEvent *event);

signals:
    void zoomRequested(int steps);
    // Files and folders dropped on the editor (file:// or sftp:// URLs).
    void urlsDropped(const QList<QUrl> &urls);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool canInsertFromMimeData(const QMimeData *source) const override;
    void insertFromMimeData(const QMimeData *source) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    void updateLineNumberAreaWidth();
    void updateLineNumberArea(const QRect &rect, int dy);
    void highlightCurrentLine();
    // Adds suggestions for a misspelled word at pos to the top of menu.
    void addSpellingActions(QMenu *menu, const QPoint &pos);

    Completion::Syntax syntax() const;
    // Refreshes the suggestion list after typed was typed (null for a
    // deletion); explicitly when asked for or after accepting a
    // suggestion that leads to another.
    void updateCompletion(bool explicitly, QChar typed = QChar());
    void acceptCompletion();
    void positionPopup();
    void afterTyping(QChar typed);
    void insertNewLine();
    bool autoCloseTag();
    bool completeClosingTag();
    bool pairsApply() const;
    bool typePair(QChar typed);
    bool deletePair();

    QWidget *m_lineNumberArea;
    Theme m_theme;
    int m_wheelDelta = 0;
    bool m_lineNumbers = true;

    Language m_language = Language::PlainText;
    bool m_autoCloseTags = true;
    bool m_suggestions = true;
    bool m_autoPairs = true;
    CompletionPopup *m_popup;
    Completion::Context m_context;
    std::function<QColor()> m_colorPicker;
};
