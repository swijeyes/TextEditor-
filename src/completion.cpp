#include "completion.h"

#include "completiondata.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <vector>

namespace Completion {

namespace {

bool isCssWordChar(QChar c)
{
    return c.isLetterOrNumber() || c == u'-' || c == u'_';
}

bool isNameChar(QChar c)
{
    return c.isLetterOrNumber() || c == u'-' || c == u'_' || c == u':' || c == u'.';
}

bool isSpace(QChar c)
{
    return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == QChar::ParagraphSeparator;
}

QString latin(const char *s)
{
    return QString::fromLatin1(s);
}

// Space-separated words; '|' inside a word stands for a space.
QStringList words(const char *s)
{
    QStringList result = latin(s).split(u' ', Qt::SkipEmptyParts);
    for (QString &w : result)
        w.replace(u'|', u' ');
    return result;
}

// The '>' ending the tag whose body starts at from, skipping quoted
// attribute values, or -1 if it doesn't end before limit.
int tagEnd(QStringView text, int from, int limit)
{
    QChar quote;
    for (int i = from; i < limit; ++i) {
        const QChar c = text[i];
        if (!quote.isNull()) {
            if (c == quote)
                quote = QChar();
        } else if (c == u'"' || c == u'\'') {
            // Only a quote starting an attribute value (after '=') opens
            // a string; a stray apostrophe doesn't swallow the tag.
            int k = i - 1;
            while (k >= from && isSpace(text[k]))
                --k;
            if (k >= from && text[k] == u'=')
                quote = c;
        } else if (c == u'>') {
            return i;
        }
    }
    return -1;
}

// The last "<name" at or before the end of text that is a real tag start
// (followed by space, '>' or '/'), case-insensitively.
int lastTagOpen(QStringView text, QStringView open)
{
    int from = int(text.size());
    while (from >= 0) {
        const int i = int(text.lastIndexOf(open, from, Qt::CaseInsensitive));
        if (i < 0)
            return -1;
        const int after = i + int(open.size());
        if (after >= text.size() || isSpace(text[after]) || text[after] == u'>' || text[after] == u'/')
            return i;
        from = i - 1;
    }
    return -1;
}

HtmlRegion regionAt(QStringView text, int position, int *regionStart)
{
    const QStringView before = text.left(position);
    *regionStart = 0;

    const int commentOpen = int(before.lastIndexOf(u"<!--"));
    if (commentOpen >= 0 && before.indexOf(u"-->", commentOpen + 4) < 0)
        return HtmlRegion::Comment;

    // Inside <style> or <script>: everything up to their closing tag.
    struct Raw { const char16_t *open; const char16_t *close; HtmlRegion region; };
    const Raw raws[] = {{u"<style", u"</style", HtmlRegion::Style},
                        {u"<script", u"</script", HtmlRegion::Script}};
    int bestOpen = -1;
    const Raw *best = nullptr;
    for (const Raw &raw : raws) {
        const int open = lastTagOpen(before, raw.open);
        const int close = int(before.lastIndexOf(QStringView(raw.close), Qt::CaseInsensitive));
        if (open >= 0 && open > close && open > bestOpen) {
            bestOpen = open;
            best = &raw;
        }
    }
    if (best) {
        const int end = tagEnd(text, bestOpen + 1, position);
        if (end >= 0) {
            *regionStart = end + 1;
            return best->region;
        }
        *regionStart = bestOpen;
        return HtmlRegion::Tag;
    }

    const int lt = int(before.lastIndexOf(u'<'));
    if (lt >= 0) {
        const bool tagStart = lt + 1 == position || text[lt + 1].isLetter() || text[lt + 1] == u'/'
                              || text[lt + 1] == u'!';
        if (tagStart && tagEnd(text, lt + 1, position) < 0) {
            *regionStart = lt;
            return HtmlRegion::Tag;
        }
    }
    return HtmlRegion::Text;
}

Context analyzeCss(QStringView text, int from, int position, bool inlineStyle)
{
    Context none;
    const QStringView region = text.mid(from, position - from);

    const int commentOpen = int(region.lastIndexOf(u"/*"));
    const int commentClose = int(region.lastIndexOf(u"*/"));
    if (commentOpen >= 0 && commentOpen > commentClose)
        return none; // in a comment

    int blockStart = 0;
    if (!inlineStyle) {
        const int open = int(region.lastIndexOf(u'{'));
        const int close = int(region.lastIndexOf(u'}'));
        if (open < 0 || open < close)
            return none; // in a selector, not a declaration block
        blockStart = open + 1;
    }
    int segStart = qMax(blockStart, int(region.lastIndexOf(u';')) + 1);
    if (commentClose >= segStart)
        segStart = commentClose + 2;
    const QStringView seg = region.mid(segStart);
    if (seg.count(u'"') % 2 || seg.count(u'\'') % 2)
        return none; // in a string

    Context c;
    const int colon = int(seg.indexOf(u':'));
    if (colon < 0) {
        int start = position;
        while (start > from && isCssWordChar(text[start - 1]))
            --start;
        if (!text.mid(from + segStart, start - from - segStart).trimmed().isEmpty())
            return none;
        c.kind = ContextKind::CssProperty;
        c.start = start;
        c.prefix = text.mid(start, position - start).toString();
        int k = position;
        while (k < text.size() && isCssWordChar(text[k]))
            ++k;
        while (k < text.size() && (text[k] == u' ' || text[k] == u'\t'))
            ++k;
        c.colonFollows = k < text.size() && text[k] == u':';
        c.semicolonFollows = k < text.size() && text[k] == u';';
        return c;
    }

    const QString property = seg.left(colon).trimmed().toString().toLower();
    static const QRegularExpression ident(QStringLiteral("^-*[a-z_][a-z0-9_-]*$"));
    if (!ident.match(property).hasMatch())
        return none;
    int start = position;
    while (start > from + segStart + colon + 1 && (isCssWordChar(text[start - 1]) || text[start - 1] == u'#'))
        --start;
    c.kind = ContextKind::CssValue;
    c.property = property;
    c.start = start;
    c.prefix = text.mid(start, position - start).toString();
    return c;
}

Context analyzeTag(QStringView text, int lt, int position)
{
    Context none;
    const QStringView body = text.mid(lt + 1, position - lt - 1);
    const auto allNameChars = [](QStringView s) {
        return std::all_of(s.begin(), s.end(), isNameChar);
    };

    if (body.isEmpty() || (body[0].isLetter() && allNameChars(body))
        || (body[0] == u'!' && allNameChars(body.mid(1)))) {
        Context c;
        c.kind = ContextKind::HtmlTag;
        c.start = lt + 1;
        c.prefix = body.toString();
        c.tag = unclosedTag(text, lt);
        return c;
    }
    if (body[0] == u'/' && allNameChars(body.mid(1))) {
        Context c;
        c.kind = ContextKind::HtmlClosingTag;
        c.start = lt + 2;
        c.prefix = body.mid(1).toString();
        c.tag = unclosedTag(text, lt);
        if (c.tag.isEmpty())
            return none;
        return c;
    }
    if (!body[0].isLetter())
        return none;

    int i = lt + 1;
    while (i < position && isNameChar(text[i]))
        ++i;
    const QString tag = text.mid(lt + 1, i - lt - 1).toString().toLower();

    enum { Between, Name, AfterName, AfterEquals, Quoted, Unquoted } state = Between;
    QChar quote;
    int nameStart = -1;
    int valueStart = -1;
    QString attribute;
    for (; i < position; ++i) {
        const QChar ch = text[i];
        switch (state) {
        case Between:
            if (!isSpace(ch) && ch != u'/') {
                state = Name;
                nameStart = i;
            }
            break;
        case Name:
            if (isSpace(ch)) {
                attribute = text.mid(nameStart, i - nameStart).toString().toLower();
                state = AfterName;
            } else if (ch == u'=') {
                attribute = text.mid(nameStart, i - nameStart).toString().toLower();
                state = AfterEquals;
            }
            break;
        case AfterName:
            if (ch == u'=') {
                state = AfterEquals;
            } else if (!isSpace(ch)) {
                state = Name;
                nameStart = i;
            }
            break;
        case AfterEquals:
            if (ch == u'"' || ch == u'\'') {
                quote = ch;
                state = Quoted;
                valueStart = i + 1;
            } else if (!isSpace(ch)) {
                state = Unquoted;
                valueStart = i;
            }
            break;
        case Quoted:
            if (ch == quote)
                state = Between;
            break;
        case Unquoted:
            if (isSpace(ch))
                state = Between;
            break;
        }
    }

    Context c;
    c.tag = tag;
    if ((state == Between || state == AfterName) && isSpace(text[position - 1])) {
        c.kind = ContextKind::HtmlAttribute;
        c.start = position;
    } else if (state == Name) {
        c.kind = ContextKind::HtmlAttribute;
        c.start = nameStart;
        c.prefix = text.mid(nameStart, position - nameStart).toString();
        int k = position;
        while (k < text.size() && isNameChar(text[k]))
            ++k;
        while (k < text.size() && isSpace(text[k]))
            ++k;
        c.equalsFollows = k < text.size() && text[k] == u'=';
    } else if (state == Quoted) {
        if (attribute == u"style")
            return analyzeCss(text, valueStart, position, true);
        int start = position;
        while (start > valueStart && !isSpace(text[start - 1]))
            --start;
        c.kind = ContextKind::HtmlAttributeValue;
        c.attribute = attribute;
        c.start = start;
        c.prefix = text.mid(start, position - start).toString();
    } else {
        return none;
    }
    return c;
}

const Data::HtmlAttribute *findAttribute(const QString &tag, const QString &attribute)
{
    static const QHash<QString, const Data::HtmlAttribute *> table = [] {
        QHash<QString, const Data::HtmlAttribute *> t;
        for (int i = 0; i < Data::htmlAttributeCount; ++i)
            t.insert(latin(Data::htmlAttributes[i].name), &Data::htmlAttributes[i]);
        return t;
    }();
    if (const auto *a = table.value(tag + u'.' + attribute))
        return a;
    return table.value(attribute);
}

const Data::CssProperty *findProperty(const QString &name)
{
    static const QHash<QString, const Data::CssProperty *> table = [] {
        QHash<QString, const Data::CssProperty *> t;
        for (int i = 0; i < Data::cssPropertyCount; ++i)
            t.insert(latin(Data::cssProperties[i].name), &Data::cssProperties[i]);
        return t;
    }();
    // Vendor prefixes: -webkit-transition completes like transition.
    QString key = name;
    static const QRegularExpression vendor(QStringLiteral("^-(webkit|moz|ms|o)-"));
    key.remove(vendor);
    return table.value(key);
}

Item functionItem(const QString &name, const QString &doc = QString())
{
    Item item;
    item.label = name + QStringLiteral("()");
    item.insertText = name + QStringLiteral("($0)");
    item.kind = Kind::Function;
    item.documentation = doc;
    return item;
}

Item keywordItem(const QString &word, Kind kind = Kind::Value)
{
    Item item;
    item.label = word;
    item.kind = kind;
    return item;
}

void addColorValues(QList<Item> &out, const QStringList &documentColors)
{
    Item pick;
    pick.label = QStringLiteral("Pick colour…");
    pick.insertText = QString::fromUtf16(PickColorAction);
    pick.kind = Kind::Action;
    pick.documentation = QStringLiteral("Choose any colour with the colour picker.");
    out << pick;
    for (const QString &color : documentColors) {
        Item item;
        item.label = color;
        item.kind = Kind::Color;
        item.color = color;
        item.detail = QStringLiteral("in this file");
        out << item;
    }
    Item current = keywordItem(QStringLiteral("currentcolor"), Kind::Keyword);
    current.documentation = QStringLiteral("The element's text colour.");
    Item transparent = keywordItem(QStringLiteral("transparent"), Kind::Keyword);
    transparent.documentation = QStringLiteral("Fully transparent.");
    out << current << transparent;
    for (int i = 0; i < Data::namedColorCount; ++i) {
        Item item;
        item.label = latin(Data::namedColors[i].name);
        item.detail = latin(Data::namedColors[i].hex);
        item.color = item.detail;
        item.kind = Kind::Color;
        out << item;
    }
    out << functionItem(QStringLiteral("rgb"), QStringLiteral("rgb(red green blue / alpha), each 0–255 or a percentage."))
        << functionItem(QStringLiteral("hsl"), QStringLiteral("hsl(hue saturation lightness / alpha)."))
        << functionItem(QStringLiteral("oklch"), QStringLiteral("oklch(lightness chroma hue / alpha), perceptually uniform."))
        << functionItem(QStringLiteral("color-mix"), QStringLiteral("color-mix(in srgb, colour1, colour2 50%)."));
}

void addPlaceholder(QList<Item> &out, const QString &token, const QStringList &documentColors)
{
    if (token == u"<color>") {
        addColorValues(out, documentColors);
    } else if (token == u"<length>") {
        out << functionItem(QStringLiteral("calc"), QStringLiteral("A calculation, e.g. calc(100% - 2rem)."))
            << functionItem(QStringLiteral("clamp"), QStringLiteral("clamp(minimum, preferred, maximum)."))
            << functionItem(QStringLiteral("min")) << functionItem(QStringLiteral("max"));
    } else if (token == u"<font-family>") {
        for (int i = 0; i < Data::fontStackCount; ++i) {
            Item item = keywordItem(latin(Data::fontStacks[i].value));
            item.detail = latin(Data::fontStacks[i].doc);
            out << item;
        }
    } else if (token == u"<image>") {
        out << functionItem(QStringLiteral("url"))
            << functionItem(QStringLiteral("linear-gradient"), QStringLiteral("linear-gradient(direction, colour1, colour2, ...)."))
            << functionItem(QStringLiteral("radial-gradient"))
            << functionItem(QStringLiteral("conic-gradient"))
            << functionItem(QStringLiteral("repeating-linear-gradient"));
    } else if (token == u"<line-style>") {
        for (const char *s : {"none", "solid", "dashed", "dotted", "double", "groove", "ridge", "inset", "outset", "hidden"})
            out << keywordItem(latin(s));
    } else if (token == u"<line-width>") {
        for (const char *s : {"thin", "medium", "thick"})
            out << keywordItem(latin(s));
    } else if (token == u"<easing>") {
        for (const char *s : {"ease", "linear", "ease-in", "ease-out", "ease-in-out", "step-start", "step-end"})
            out << keywordItem(latin(s));
        out << functionItem(QStringLiteral("cubic-bezier")) << functionItem(QStringLiteral("steps"));
    } else if (token == u"<url>") {
        out << functionItem(QStringLiteral("url"));
    }
}

QList<Item> cssValueItems(const QString &property, const QStringList &documentColors)
{
    QList<Item> out;
    if (const Data::CssProperty *p = findProperty(property)) {
        for (const QString &token : words(p->values)) {
            if (token.startsWith(u'<'))
                addPlaceholder(out, token, documentColors);
            else if (token.endsWith(QStringLiteral("()")))
                out << functionItem(token.chopped(2));
            else
                out << keywordItem(token);
        }
    }
    for (const char *s : {"inherit", "initial", "unset", "revert"})
        out << keywordItem(latin(s), Kind::Keyword);
    out << functionItem(QStringLiteral("var"), QStringLiteral("The value of a custom property, e.g. var(--main-color)."));

    // The same value can come from two placeholders; keep the first.
    QSet<QString> seen;
    QList<Item> unique;
    for (const Item &item : std::as_const(out)) {
        if (!seen.contains(item.label)) {
            seen.insert(item.label);
            unique << item;
        }
    }
    return unique;
}

QList<Item> cssPropertyItems(const Context &context)
{
    QList<Item> out;
    for (int i = 0; i < Data::cssPropertyCount; ++i) {
        Item item;
        item.label = latin(Data::cssProperties[i].name);
        item.kind = Kind::Property;
        item.documentation = latin(Data::cssProperties[i].doc);
        if (!context.colonFollows) {
            item.insertText = item.label + (context.semicolonFollows ? QStringLiteral(": $0")
                                                                     : QStringLiteral(": $0;"));
            item.retrigger = true;
        }
        out << item;
    }
    return out;
}

QList<Item> htmlTagItems(const Context &context)
{
    QList<Item> out;
    if (!context.tag.isEmpty()) {
        Item close;
        close.label = u'/' + context.tag;
        close.insertText = close.label + u'>';
        close.kind = Kind::Tag;
        close.detail = QStringLiteral("close <%1>").arg(context.tag);
        out << close;
    }
    for (int i = 0; i < Data::htmlElementCount; ++i) {
        const Data::HtmlElement &e = Data::htmlElements[i];
        Item item;
        item.label = latin(e.name);
        item.kind = Kind::Tag;
        item.documentation = latin(e.doc);
        item.detail = QStringLiteral("<%1>").arg(item.label);
        out << item;
    }
    Item doctype;
    doctype.label = QStringLiteral("!DOCTYPE html");
    doctype.insertText = QStringLiteral("!DOCTYPE html>");
    doctype.kind = Kind::Keyword;
    doctype.documentation = QStringLiteral("The HTML5 document type declaration.");
    out << doctype;
    return out;
}

QList<Item> htmlAttributeItems(const Context &context)
{
    QStringList names;
    for (int i = 0; i < Data::htmlElementCount; ++i) {
        if (context.tag == QLatin1String(Data::htmlElements[i].name)) {
            names = words(Data::htmlElements[i].attributes);
            break;
        }
    }
    for (const QString &g : words(Data::globalAttributes)) {
        if (!names.contains(g))
            names << g;
    }

    QList<Item> out;
    for (const QString &name : std::as_const(names)) {
        Item item;
        item.label = name;
        item.kind = Kind::Attribute;
        const Data::HtmlAttribute *info = findAttribute(context.tag, name);
        if (info)
            item.documentation = latin(info->doc);
        else if (name.startsWith(QStringLiteral("on")))
            item.documentation = QStringLiteral("A script run on the %1 event.").arg(name.mid(2));
        else if (name == u"data-")
            item.documentation = QStringLiteral("Custom data for scripts: data-name=\"value\".");
        if (context.equalsFollows || (info && info->boolean)) {
            // Just the name.
        } else if (name == u"data-") {
            item.insertText = QStringLiteral("data-$0");
        } else {
            item.insertText = name + QStringLiteral("=\"$0\"");
            item.retrigger = name == u"style" || (info && *info->values);
        }
        out << item;
    }
    return out;
}

QList<Item> htmlAttributeValueItems(const Context &context)
{
    QList<Item> out;
    const Data::HtmlAttribute *info = findAttribute(context.tag, context.attribute);
    if (!info)
        return out;
    for (const QString &value : words(info->values))
        out << keywordItem(value);
    return out;
}

} // namespace

HtmlRegion htmlRegion(QStringView text, int position)
{
    int start;
    return regionAt(text, qBound(0, position, int(text.size())), &start);
}

Context analyze(QStringView text, int position, Syntax syntax)
{
    position = qBound(0, position, int(text.size()));
    if (syntax == Syntax::Css)
        return analyzeCss(text, 0, position, false);
    if (syntax != Syntax::Html)
        return {};
    int start;
    switch (regionAt(text, position, &start)) {
    case HtmlRegion::Style:
        return analyzeCss(text, start, position, false);
    case HtmlRegion::Tag:
        return analyzeTag(text, start, position);
    default:
        return {};
    }
}

QList<Item> items(const Context &context, const QStringList &documentColors)
{
    switch (context.kind) {
    case ContextKind::None:
        return {};
    case ContextKind::CssProperty:
        return cssPropertyItems(context);
    case ContextKind::CssValue:
        return cssValueItems(context.property, documentColors);
    case ContextKind::HtmlTag:
        return htmlTagItems(context);
    case ContextKind::HtmlClosingTag: {
        Item item;
        item.label = context.tag;
        item.insertText = context.tag + u'>';
        item.kind = Kind::Tag;
        item.detail = QStringLiteral("close <%1>").arg(context.tag);
        return {item};
    }
    case ContextKind::HtmlAttribute:
        return htmlAttributeItems(context);
    case ContextKind::HtmlAttributeValue:
        return htmlAttributeValueItems(context);
    }
    return {};
}

bool fuzzyMatch(QStringView pattern, QStringView label, int *score, QList<int> *positions)
{
    const int n = int(pattern.size());
    const int m = int(label.size());
    if (positions)
        positions->clear();
    if (n == 0) {
        if (score)
            *score = 0;
        return true;
    }
    if (n > m)
        return false;

    const auto wordStart = [&](int j) {
        if (j == 0)
            return true;
        const QChar prev = label[j - 1];
        return !prev.isLetterOrNumber() || (prev.isLower() && label[j].isUpper());
    };
    const auto same = [&](int i, int j) { return pattern[i].toLower() == label[j].toLower(); };

    // dp[i*m + j]: the best score with pattern[i] matched at label[j].
    std::vector<int> dp(size_t(n) * m, -1);
    std::vector<int> back(size_t(n) * m, -1);
    for (int j = 0; j < m; ++j) {
        if (same(0, j) && wordStart(j))
            dp[j] = 1 + (j == 0 ? 8 : 4) + (pattern[0] == label[j] ? 1 : 0);
    }
    for (int i = 1; i < n; ++i) {
        int bestPrev = -1;
        int bestPrevAt = -1;
        for (int j = i; j < m; ++j) {
            // Best match of pattern[i - 1] at or before j - 2 (a gap).
            if (j >= 2 && dp[size_t(i - 1) * m + j - 2] > bestPrev) {
                bestPrev = dp[size_t(i - 1) * m + j - 2];
                bestPrevAt = j - 2;
            }
            if (!same(i, j))
                continue;
            const int bonus = 1 + (wordStart(j) ? 3 : 0) + (pattern[i] == label[j] ? 1 : 0);
            const int adjacent = dp[size_t(i - 1) * m + j - 1];
            int best = -1, from = -1;
            if (adjacent >= 0) {
                best = adjacent + bonus + 5;
                from = j - 1;
            }
            if (bestPrev >= 0 && bestPrev + bonus > best) {
                best = bestPrev + bonus;
                from = bestPrevAt;
            }
            dp[size_t(i) * m + j] = best;
            back[size_t(i) * m + j] = from;
        }
    }

    int best = -1, at = -1;
    for (int j = n - 1; j < m; ++j) {
        if (dp[size_t(n - 1) * m + j] > best) {
            best = dp[size_t(n - 1) * m + j];
            at = j;
        }
    }
    if (best < 0)
        return false;
    if (score)
        *score = best;
    if (positions) {
        QList<int> result(n);
        for (int i = n - 1; i >= 0; --i) {
            result[i] = at;
            at = back[size_t(i) * m + at];
        }
        *positions = result;
    }
    return true;
}

QList<Item> filter(const QList<Item> &items, const QString &prefix)
{
    QList<Item> result;
    for (const Item &item : items) {
        Item matched = item;
        if (fuzzyMatch(prefix, item.label, &matched.score, &matched.matches))
            result << matched;
    }
    if (prefix.isEmpty())
        return result;
    // Best first; among equals the shorter, so "<di" offers div before dialog.
    std::stable_sort(result.begin(), result.end(), [](const Item &a, const Item &b) {
        if (a.score != b.score)
            return a.score > b.score;
        return a.label.size() < b.label.size();
    });
    return result;
}

bool isVoidElement(QStringView tag)
{
    static const QSet<QString> voids = [] {
        QSet<QString> s;
        for (int i = 0; i < Data::htmlElementCount; ++i) {
            if (Data::htmlElements[i].isVoid)
                s.insert(latin(Data::htmlElements[i].name));
        }
        // Obsolete void elements that still appear in old pages.
        s << QStringLiteral("param") << QStringLiteral("keygen") << QStringLiteral("command")
          << QStringLiteral("basefont") << QStringLiteral("frame") << QStringLiteral("isindex");
        return s;
    }();
    return voids.contains(tag.toString().toLower());
}

QString tagToClose(QStringView text, int position)
{
    if (position < 2 || position > text.size() || text[position - 1] != u'>')
        return {};
    int lt;
    if (regionAt(text, position - 1, &lt) != HtmlRegion::Tag)
        return {};
    if (lt + 1 >= position - 1 || !text[lt + 1].isLetter() || text[position - 2] == u'/')
        return {};
    // The '>' must really end the tag, not sit in an attribute value.
    if (tagEnd(text, lt + 1, position) != position - 1)
        return {};
    int i = lt + 1;
    while (i < position && isNameChar(text[i]))
        ++i;
    const QString name = text.mid(lt + 1, i - lt - 1).toString();
    if (isVoidElement(name))
        return {};
    return name;
}

QString unclosedTag(QStringView text, int position)
{
    position = qBound(0, position, int(text.size()));
    QStringList stack;
    int i = 0;
    while (true) {
        i = int(text.indexOf(u'<', i));
        if (i < 0 || i >= position)
            break;
        if (text.mid(i, 4) == u"<!--") {
            const int end = int(text.indexOf(u"-->", i + 4));
            if (end < 0 || end >= position)
                break;
            i = end + 3;
            continue;
        }
        if (i + 1 < position && (text[i + 1] == u'!' || text[i + 1] == u'?')) {
            const int end = int(text.indexOf(u'>', i));
            if (end < 0 || end >= position)
                break;
            i = end + 1;
            continue;
        }
        const bool closing = i + 1 < position && text[i + 1] == u'/';
        const int nameStart = i + 1 + (closing ? 1 : 0);
        if (nameStart >= position || !text[nameStart].isLetter()) {
            ++i;
            continue;
        }
        int nameEnd = nameStart;
        while (nameEnd < position && isNameChar(text[nameEnd]))
            ++nameEnd;
        const QString name = text.mid(nameStart, nameEnd - nameStart).toString();
        const int end = tagEnd(text, nameEnd, position);
        if (end < 0)
            break; // an unfinished tag at the cursor
        if (closing) {
            for (int k = int(stack.size()) - 1; k >= 0; --k) {
                if (stack[k].compare(name, Qt::CaseInsensitive) == 0) {
                    stack.erase(stack.begin() + k, stack.end());
                    break;
                }
            }
        } else if (text[end - 1] != u'/' && !isVoidElement(name)) {
            stack << name;
            const QString lower = name.toLower();
            if (lower == u"script" || lower == u"style") {
                // Their content isn't markup.
                const int close = int(text.indexOf(QString(QStringLiteral("</") + lower), end,
                                                   Qt::CaseInsensitive));
                if (close < 0 || close >= position)
                    break;
                i = close;
                continue;
            }
        }
        i = end + 1;
    }
    return stack.isEmpty() ? QString() : stack.last();
}

QStringList colorsIn(QStringView text)
{
    static const QRegularExpression hex(
        QStringLiteral("#(?:[0-9a-fA-F]{8}|[0-9a-fA-F]{6}|[0-9a-fA-F]{3,4})(?![0-9a-zA-Z_-])"));
    QStringList result;
    QSet<QString> seen;
    auto it = hex.globalMatchView(text);
    while (it.hasNext() && result.size() < 30) {
        const QString color = it.next().captured(0).toLower();
        if (!seen.contains(color)) {
            seen.insert(color);
            result << color;
        }
    }
    return result;
}

} // namespace Completion
