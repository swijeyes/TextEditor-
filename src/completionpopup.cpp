#include "completionpopup.h"

#include <QAbstractListModel>
#include <QConicalGradient>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace {

constexpr int MaxVisibleRows = 10;
constexpr int MinWidth = 300;
constexpr int MaxWidth = 640;

} // namespace

class CompletionModel : public QAbstractListModel
{
public:
    using QAbstractListModel::QAbstractListModel;

    void setItems(const QList<Completion::Item> &items)
    {
        beginResetModel();
        m_items = items;
        endResetModel();
    }
    const QList<Completion::Item> &items() const { return m_items; }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : int(m_items.size());
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= m_items.size())
            return {};
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole)
            return m_items[index.row()].label;
        return {};
    }

private:
    QList<Completion::Item> m_items;
};

namespace {

class CompletionDelegate : public QStyledItemDelegate
{
public:
    CompletionDelegate(const CompletionModel *model, const Theme *theme, QObject *parent)
        : QStyledItemDelegate(parent), m_model(model), m_theme(theme) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return QSize(option.rect.width(), option.fontMetrics.height() + 6);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const Completion::Item &item = m_model->items().at(index.row());
        const Theme &theme = *m_theme;
        const QRect r = option.rect;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);

        if (option.state & QStyle::State_Selected)
            painter->fillRect(r, theme.selection);
        else if (option.state & QStyle::State_MouseOver)
            painter->fillRect(r, theme.currentLine);

        // Icon.
        const int iconSize = qMin(r.height() - 6, 16);
        const QRect icon(r.left() + 6, r.top() + (r.height() - iconSize) / 2, iconSize, iconSize);
        paintIcon(painter, icon, item, option.font);

        // Label, with the typed letters highlighted.
        const QFontMetrics fm(option.font);
        QFont bold = option.font;
        bold.setBold(true);
        const QFontMetrics boldFm(bold);
        int x = icon.right() + 8;
        const int baseline = r.top() + (r.height() + fm.ascent() - fm.descent()) / 2;
        // A label too long for the row (a font stack) is cut short with "…".
        const int room = r.right() - 8 - x;
        QString label = item.label;
        if (boldFm.horizontalAdvance(label) > room) {
            label = fm.elidedText(label, Qt::ElideRight, room);
            if (label.endsWith(QChar(0x2026)))
                label.chop(1); // drawn separately below, unhighlighted
        }
        const bool elided = label.size() < item.label.size();
        int i = 0;
        while (i < label.size()) {
            const bool matched = item.matches.contains(i);
            int j = i + 1;
            while (j < label.size() && item.matches.contains(j) == matched)
                ++j;
            const QString run = label.mid(i, j - i);
            painter->setFont(matched ? bold : option.font);
            painter->setPen(matched ? matchColor() : theme.foreground);
            painter->drawText(x, baseline, run);
            x += (matched ? boldFm : fm).horizontalAdvance(run);
            i = j;
        }
        if (elided) {
            painter->setFont(option.font);
            painter->setPen(theme.foreground);
            painter->drawText(x, baseline, QString(QChar(0x2026)));
        }

        // Details on the right, if there's room left.
        if (!item.detail.isEmpty() && !elided) {
            painter->setFont(option.font);
            painter->setPen(theme.gutterForeground);
            const int left = x + 16;
            const int width = r.right() - 8 - left;
            if (width > 20) {
                const QString detail = fm.elidedText(item.detail, Qt::ElideRight, width);
                painter->drawText(QRect(left, r.top(), width, r.height()),
                                  Qt::AlignRight | Qt::AlignVCenter, detail);
            }
        }
        painter->restore();
    }

private:
    QColor matchColor() const { return m_theme->dark ? QColor(0x8b, 0xe9, 0xfd) : QColor(0x00, 0x5f, 0xb8); }

    QColor kindColor(Completion::Kind kind) const
    {
        const Theme &t = *m_theme;
        switch (kind) {
        case Completion::Kind::Property: return t.type;
        case Completion::Kind::Value: return t.number;
        case Completion::Kind::Color: return t.foreground;
        case Completion::Kind::Function: return t.function;
        case Completion::Kind::Tag: return t.tag;
        case Completion::Kind::Attribute: return t.attribute;
        case Completion::Kind::Keyword: return t.keyword;
        case Completion::Kind::Action: return t.string;
        }
        return t.foreground;
    }

    void paintIcon(QPainter *painter, const QRect &rect, const Completion::Item &item,
                   const QFont &font) const
    {
        if (item.kind == Completion::Kind::Color) {
            QColor color(item.color);
            if (!color.isValid())
                color = Qt::transparent;
            QPainterPath path;
            path.addRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
            // A chequerboard shows through transparent colours.
            if (color.alpha() < 255) {
                painter->fillPath(path, Qt::white);
                painter->save();
                painter->setClipPath(path);
                const int s = rect.width() / 2;
                painter->fillRect(rect.left(), rect.top(), s, s, Qt::lightGray);
                painter->fillRect(rect.left() + s, rect.top() + s, rect.width() - s, rect.height() - s,
                                  Qt::lightGray);
                painter->restore();
            }
            painter->fillPath(path, color);
            QColor edge = m_theme->foreground;
            edge.setAlpha(110);
            painter->setPen(QPen(edge, 1));
            painter->drawPath(path);
            return;
        }
        if (item.kind == Completion::Kind::Action) {
            QConicalGradient wheel(QRectF(rect).center(), 90);
            const QColor hues[] = {Qt::red, Qt::yellow, Qt::green, Qt::cyan, Qt::blue, Qt::magenta, Qt::red};
            for (int i = 0; i < 7; ++i)
                wheel.setColorAt(i / 6.0, hues[i]);
            painter->setPen(Qt::NoPen);
            painter->setBrush(wheel);
            painter->drawEllipse(QRectF(rect).adjusted(1, 1, -1, -1));
            return;
        }

        const QColor color = kindColor(item.kind);
        QColor fill = color;
        fill.setAlpha(m_theme->dark ? 45 : 35);
        QPainterPath path;
        path.addRoundedRect(QRectF(rect), 3, 3);
        painter->fillPath(path, fill);

        QString glyph;
        switch (item.kind) {
        case Completion::Kind::Property: glyph = QStringLiteral("P"); break;
        case Completion::Kind::Value: glyph = QStringLiteral("V"); break;
        case Completion::Kind::Function: glyph = QStringLiteral("f"); break;
        case Completion::Kind::Tag: glyph = QStringLiteral("<>"); break;
        case Completion::Kind::Attribute: glyph = QStringLiteral("A"); break;
        case Completion::Kind::Keyword: glyph = QStringLiteral("K"); break;
        default: break;
        }
        QFont small = font;
        small.setBold(true);
        small.setPixelSize(qMax(7, rect.height() - (glyph.size() > 1 ? 7 : 5)));
        painter->setFont(small);
        painter->setPen(color);
        painter->drawText(rect, Qt::AlignCenter, glyph);
    }

    const CompletionModel *m_model;
    const Theme *m_theme;
};

} // namespace

CompletionPopup::CompletionPopup(QWidget *parent)
    : QFrame(parent)
    , m_list(new QListView(this))
    , m_model(new CompletionModel(this))
    , m_doc(new QLabel(this))
    , m_theme(Theme::dracula())
{
    setFocusPolicy(Qt::NoFocus);
    setFrameShape(QFrame::NoFrame);
    setAutoFillBackground(true);

    m_list->setModel(m_model);
    m_list->setItemDelegate(new CompletionDelegate(m_model, &m_theme, this));
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setUniformItemSizes(true);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setMouseTracking(true);
    m_list->viewport()->setAutoFillBackground(true);
    m_list->setAttribute(Qt::WA_MacShowFocusRect, false);

    m_doc->setWordWrap(true);
    m_doc->setTextFormat(Qt::PlainText);
    m_doc->setMargin(6);
    m_doc->setFocusPolicy(Qt::NoFocus);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    layout->addWidget(m_list);
    layout->addWidget(m_doc);

    connect(m_list, &QListView::clicked, this, [this](const QModelIndex &index) {
        emit activated(index.row());
    });
    // Hovering only shades a row (as in VS Code): a list that opens under a
    // resting mouse pointer mustn't change what Enter accepts.

    hide();
}

void CompletionPopup::setTheme(const Theme &theme)
{
    m_theme = theme;
    const QColor background = theme.dark ? theme.background.darker(118) : QColor(0xf6, 0xf6, 0xf6);
    const QColor border = theme.dark ? theme.selection.lighter(115) : QColor(0xc8, 0xc8, 0xc8);
    QPalette p = palette();
    p.setColor(QPalette::Window, border); // shows as the 1px frame
    p.setColor(QPalette::Base, background);
    p.setColor(QPalette::Text, theme.foreground);
    p.setColor(QPalette::WindowText, theme.foreground);
    setPalette(p);

    QPalette listPalette = p;
    listPalette.setColor(QPalette::Window, background);
    m_list->setPalette(listPalette);
    // The scroll bar follows the theme, like the editor's.
    QScrollBar *bar = m_list->verticalScrollBar();
    bar->setProperty("classicDark", theme.dark);
    bar->style()->unpolish(bar);
    bar->style()->polish(bar);
    bar->update();

    QPalette docPalette = p;
    docPalette.setColor(QPalette::Window, background);
    QColor dim = theme.foreground;
    dim.setAlpha(200);
    docPalette.setColor(QPalette::WindowText, dim);
    m_doc->setPalette(docPalette);
    m_doc->setAutoFillBackground(true);
    m_list->viewport()->update();
}

void CompletionPopup::setEditorFont(const QFont &font)
{
    setFont(font);
    QFont docFont = font;
    docFont.setPointSizeF(qMax(8.0, font.pointSizeF() * 0.9));
    m_doc->setFont(docFont);
    if (isVisible())
        updateSize();
}

void CompletionPopup::setItems(const QList<Completion::Item> &items)
{
    m_model->setItems(items);
    setCurrentRow(items.isEmpty() ? -1 : 0);
}

const QList<Completion::Item> &CompletionPopup::items() const
{
    return m_model->items();
}

QStringList CompletionPopup::labels() const
{
    QStringList result;
    for (const Completion::Item &item : m_model->items())
        result << item.label;
    return result;
}

int CompletionPopup::currentRow() const
{
    return m_list->currentIndex().isValid() ? m_list->currentIndex().row() : -1;
}

void CompletionPopup::setCurrentRow(int row)
{
    if (row < 0 || row >= m_model->rowCount()) {
        m_list->setCurrentIndex(QModelIndex());
    } else {
        const QModelIndex index = m_model->index(row);
        m_list->setCurrentIndex(index);
        m_list->scrollTo(index);
    }
    updateDocumentation();
}

const Completion::Item *CompletionPopup::currentItem() const
{
    const int row = currentRow();
    return row >= 0 ? &m_model->items().at(row) : nullptr;
}

void CompletionPopup::moveSelection(int delta)
{
    const int count = m_model->rowCount();
    if (count == 0)
        return;
    int row = currentRow() + delta;
    if (qAbs(delta) == 1)
        row = (row + count) % count;
    else
        row = qBound(0, row, count - 1);
    setCurrentRow(row);
}

int CompletionPopup::pageSize() const
{
    return MaxVisibleRows - 1;
}

void CompletionPopup::updateDocumentation()
{
    const Completion::Item *item = currentItem();
    const QString doc = item ? item->documentation : QString();
    m_doc->setText(doc);
    m_doc->setVisible(!doc.isEmpty());
    if (isVisible())
        updateSize();
}

void CompletionPopup::updateSize()
{
    const QFontMetrics fm(font());
    QFont bold = font();
    bold.setBold(true);
    const QFontMetrics boldFm(bold);
    int widest = 0;
    for (const Completion::Item &item : m_model->items()) {
        int w = boldFm.horizontalAdvance(item.label);
        if (!item.detail.isEmpty())
            w += 16 + fm.horizontalAdvance(item.detail);
        widest = qMax(widest, w);
    }
    const int iconArea = 6 + qMin(fm.height(), 16) + 8;
    const int scrollBar = m_model->rowCount() > MaxVisibleRows ? m_list->verticalScrollBar()->sizeHint().width() : 0;
    const int width = qBound(MinWidth, iconArea + widest + 12 + scrollBar, MaxWidth);
    const int rowHeight = fm.height() + 6;
    const int rows = qMin(int(m_model->rowCount()), MaxVisibleRows);
    int height = rows * rowHeight + 2;
    if (m_doc->isVisibleTo(this))
        height += m_doc->heightForWidth(width - 2);
    resize(width, height);
}

void CompletionPopup::showAt(const QRect &anchor)
{
    updateDocumentation();
    updateSize();
    const QRect bounds = parentWidget()->rect();
    int x = qMin(anchor.left(), bounds.right() - width());
    x = qMax(bounds.left(), x);
    int y = anchor.bottom() + 2;
    if (y + height() > bounds.bottom() && anchor.top() - height() - 2 >= bounds.top())
        y = anchor.top() - height() - 2;
    move(x, y);
    raise();
    show();
}
