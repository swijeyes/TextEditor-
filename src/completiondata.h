#pragma once

// The tables behind Completion: CSS properties and their values, the named
// colours, and HTML elements and attributes. Internal to completion.cpp.
namespace Completion::Data {

struct CssProperty
{
    const char *name;
    // Keywords, space-separated, plus placeholders that expand to lists:
    // <color> <length> <font-family> <image> <line-style> <line-width>
    // <easing> <url>. Functions are written with "()": "calc()".
    const char *values;
    const char *doc;
};

struct NamedColor
{
    const char *name;
    const char *hex;
};

struct HtmlElement
{
    const char *name;
    const char *attributes; // its own attributes, space-separated
    const char *doc;
    bool isVoid;
};

struct HtmlAttribute
{
    const char *name; // "target", or "input.type" for one element's attribute
    const char *values; // space-separated; "|" separates values with spaces
    const char *doc;
    bool boolean; // written without a value: <input required>
};

struct FontStack
{
    const char *value;
    const char *doc;
};

extern const CssProperty cssProperties[];
extern const int cssPropertyCount;
extern const NamedColor namedColors[];
extern const int namedColorCount;
extern const HtmlElement htmlElements[];
extern const int htmlElementCount;
extern const HtmlAttribute htmlAttributes[];
extern const int htmlAttributeCount;
extern const FontStack fontStacks[];
extern const int fontStackCount;
// Attributes every element has, space-separated.
extern const char *const globalAttributes;

} // namespace Completion::Data
