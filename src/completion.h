#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>

// Code completion for HTML and CSS, in the style of VS Code: works out what
// is being typed at the cursor (a CSS property or value, an HTML tag,
// attribute or attribute value, CSS inside <style> or style="..."), offers
// suggestions for it, and ranks them with fuzzy matching ("bgc" finds
// "background-color"). Also finds the tag to close for HTML auto-closing.
//
// Pure functions over plain text, so they can be tested without widgets.
namespace Completion {

enum class Syntax { None, Html, Css };

enum class Kind { Property, Value, Color, Function, Tag, Attribute, Keyword, Action };

struct Item
{
    QString label;
    // What is inserted (the label when empty). "$0" marks where the cursor
    // ends up; without it the cursor goes after the text.
    QString insertText;
    QString detail;        // shown on the right of the row, e.g. "#ff0000"
    QString documentation; // shown under the list for the selected row
    Kind kind = Kind::Value;
    QString color;         // the swatch for Kind::Color, as #rrggbb
    bool retrigger = false; // show suggestions again once accepted

    // Set by filter(): indexes of the label's characters that matched.
    QList<int> matches;
    int score = 0;
};

// Special insertText for the "Pick colour..." action.
inline constexpr char16_t PickColorAction[] = u"\x1b" "pick-color";

enum class ContextKind {
    None,
    CssProperty,        // margin-|
    CssValue,           // color: re|
    HtmlTag,            // <di|
    HtmlClosingTag,     // </|
    HtmlAttribute,      // <a hr|
    HtmlAttributeValue, // <a target="_b|
};

struct Context
{
    ContextKind kind = ContextKind::None;
    int start = 0;          // where the typed prefix starts
    QString prefix;         // what has been typed of the word so far
    QString property;       // CssValue: the property, lower case
    QString tag;            // the element (lower case); HtmlClosingTag: the tag to close
    QString attribute;      // HtmlAttributeValue: the attribute, lower case
    bool colonFollows = false;     // CssProperty: "name:" already there
    bool semicolonFollows = false; // CssProperty: a ';' follows the word
    bool equalsFollows = false;    // HtmlAttribute: "name=" already there
};

// What is being typed at position in text.
Context analyze(QStringView text, int position, Syntax syntax);

// Every suggestion for the context, unfiltered, in their natural order.
// documentColors are colours already used in the document (see colorsIn()),
// offered first for colour values.
QList<Item> items(const Context &context, const QStringList &documentColors = {});

// Fuzzy match of what was typed against a label, VS Code style: the
// characters must appear in order, case-insensitively, and the first must
// start a word. A higher score is a better match; positions gets the
// matched characters' indexes.
bool fuzzyMatch(QStringView pattern, QStringView label, int *score = nullptr,
                QList<int> *positions = nullptr);

// The items matching prefix, best first (shorter labels, then the natural
// order, break ties).
// An empty prefix keeps every item, in order.
QList<Item> filter(const QList<Item> &items, const QString &prefix);

// HTML auto-closing. Given that a '>' has just been typed at position - 1,
// the name of the element it opens, if it needs a closing tag (not a void
// element like <br>, not "<br/>", not inside a comment, script or style).
QString tagToClose(QStringView text, int position);

// The innermost element still open at position, for completing "</".
QString unclosedTag(QStringView text, int position);

bool isVoidElement(QStringView tag);

// Where position is in an HTML document.
enum class HtmlRegion { Text, Comment, Tag, Style, Script };
HtmlRegion htmlRegion(QStringView text, int position);

// Distinct #hex colours in text, lower case, in the order they first
// appear (at most 30).
QStringList colorsIn(QStringView text);

} // namespace Completion
