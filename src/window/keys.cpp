#include "keys.h"

#include <QHash>

KeyInfo keyInfo(const QKeyEvent& e) {
    const int k = e.key();
    if (e.modifiers() & Qt::KeypadModifier) {
        if (k >= Qt::Key_0 && k <= Qt::Key_9)
            return {QStringLiteral("numpad_%1").arg(k - Qt::Key_0), uint(k)};
        static const QHash<int, const char*> pad{
            {Qt::Key_Enter, "numpad_enter"},      {Qt::Key_Plus, "numpad_add"},
            {Qt::Key_Minus, "numpad_subtract"},   {Qt::Key_Asterisk, "numpad_multiply"},
            {Qt::Key_Slash, "numpad_divide"},     {Qt::Key_Period, "numpad_decimal"},
            {Qt::Key_Equal, "numpad_equal"},      {Qt::Key_Up, "numpad_up"},
            {Qt::Key_Down, "numpad_down"},        {Qt::Key_Left, "numpad_left"},
            {Qt::Key_Right, "numpad_right"},      {Qt::Key_Home, "numpad_home"},
            {Qt::Key_End, "numpad_end"},          {Qt::Key_PageUp, "numpad_page_up"},
            {Qt::Key_PageDown, "numpad_page_down"}, {Qt::Key_Insert, "numpad_insert"},
            {Qt::Key_Delete, "numpad_delete"},    {Qt::Key_Clear, "numpad_begin"}};
        if (const auto it = pad.constFind(k); it != pad.constEnd())
            return {QString::fromLatin1(*it), k < 0x80 ? uint(k) : 0};
    }
    if (k >= Qt::Key_A && k <= Qt::Key_Z) {
        const QChar c = QChar(k).toLower();
        return {QString(c), c.unicode()};
    }
    if (k >= Qt::Key_0 && k <= Qt::Key_9) return {QStringLiteral("digit_%1").arg(k - Qt::Key_0), uint(k)};
    if (k >= Qt::Key_F1 && k <= Qt::Key_F25) return {QStringLiteral("f%1").arg(k - Qt::Key_F1 + 1), 0};

    static const QHash<int, const char*> special{
        {Qt::Key_Return, "enter"},        {Qt::Key_Enter, "enter"},
        {Qt::Key_Escape, "escape"},       {Qt::Key_Backspace, "backspace"},
        {Qt::Key_Tab, "tab"},             {Qt::Key_Backtab, "tab"},
        {Qt::Key_Up, "arrow_up"},         {Qt::Key_Down, "arrow_down"},
        {Qt::Key_Left, "arrow_left"},     {Qt::Key_Right, "arrow_right"},
        {Qt::Key_Home, "home"},           {Qt::Key_End, "end"},
        {Qt::Key_PageUp, "page_up"},      {Qt::Key_PageDown, "page_down"},
        {Qt::Key_Insert, "insert"},       {Qt::Key_Delete, "delete"},
        {Qt::Key_Shift, "shift_left"},    {Qt::Key_Control, "control_left"},
        {Qt::Key_Alt, "alt_left"},        {Qt::Key_AltGr, "alt_right"},
        {Qt::Key_Meta, "meta_left"},      {Qt::Key_CapsLock, "caps_lock"},
        {Qt::Key_NumLock, "num_lock"},    {Qt::Key_ScrollLock, "scroll_lock"},
        {Qt::Key_Pause, "pause"},         {Qt::Key_Print, "print_screen"},
        {Qt::Key_Menu, "context_menu"}};
    if (const auto it = special.constFind(k); it != special.constEnd())
        return {QString::fromLatin1(*it), 0};

    // 符号键。Qt 给出的是按下 Shift 之后的字符，按美式键盘还原
    struct Symbol { const char* name; char base; };
    static const QHash<int, Symbol> symbols{
        {' ', {"space", ' '}},          {'-', {"minus", '-'}},        {'_', {"minus", '-'}},
        {'=', {"equal", '='}},          {'+', {"equal", '='}},        {'[', {"bracket_left", '['}},
        {'{', {"bracket_left", '['}},   {']', {"bracket_right", ']'}}, {'}', {"bracket_right", ']'}},
        {'\\', {"backslash", '\\'}},    {'|', {"backslash", '\\'}},   {';', {"semicolon", ';'}},
        {':', {"semicolon", ';'}},      {'\'', {"quote", '\''}},      {'"', {"quote", '\''}},
        {'`', {"backquote", '`'}},      {'~', {"backquote", '`'}},    {',', {"comma", ','}},
        {'<', {"comma", ','}},          {'.', {"period", '.'}},       {'>', {"period", '.'}},
        {'/', {"slash", '/'}},          {'?', {"slash", '/'}},        {'!', {"digit_1", '1'}},
        {'@', {"digit_2", '2'}},        {'#', {"digit_3", '3'}},      {'$', {"digit_4", '4'}},
        {'%', {"digit_5", '5'}},        {'^', {"digit_6", '6'}},      {'&', {"digit_7", '7'}},
        {'*', {"digit_8", '8'}},        {'(', {"digit_9", '9'}},      {')', {"digit_0", '0'}}};
    if (const auto it = symbols.constFind(k); it != symbols.constEnd())
        return {QString::fromLatin1(it->name), uint(it->base)};
    return {};
}
