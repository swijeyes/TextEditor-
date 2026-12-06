#pragma once

#include "completion.h"
#include "theme.h"

#include <QFrame>

class QLabel;
class QListView;
class CompletionModel;

// The suggestion list shown under the cursor, VS Code style: an icon for
// each kind of suggestion (or a swatch for a colour), the label with the
// typed letters highlighted, details on the right, and the selected
// suggestion's description underneath.
//
// It is a child of the editor and never takes the keyboard focus: the
// editor forwards Up, Down, Enter, Tab and Escape to it.
class CompletionPopup : public QFrame
{
    Q_OBJECT

public:
    explicit CompletionPopup(QWidget *parent);

    void setTheme(const Theme &theme);
    void setEditorFont(const QFont &font);

    void setItems(const QList<Completion::Item> &items);
    const QList<Completion::Item> &items() const;
    QStringList labels() const;

    int currentRow() const;
    void setCurrentRow(int row);
    const Completion::Item *currentItem() const;
    // Up/Down wrap around at the ends; page steps stop at them.
    void moveSelection(int delta);
    int pageSize() const;

    // Shows the popup below anchor (a rectangle in the parent's
    // coordinates), or above it when there's no room below.
    void showAt(const QRect &anchor);

signals:
    void activated(int row);

private:
    void updateDocumentation();
    void updateSize();

    QListView *m_list;
    CompletionModel *m_model;
    QLabel *m_doc;
    Theme m_theme;
};
