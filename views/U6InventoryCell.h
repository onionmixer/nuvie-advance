#ifndef __U6InventoryCell_h__
#define __U6InventoryCell_h__
/* [U6 orig] plan 109 §513: an occupied inventory cell as 0x15371 / 0x152BD / 0x15250 draw it - the background tile 0x19B,
 * the object's tile, then the quantity (stack class 4: the whole quantity word, 2: its low byte; 0x1B687 = the model's
 * U6ObjList::Mem::stack_class on the whole word) or a key's letter. Digits: signed 16-bit (CWD / IDIV) - 1 to 4 of them
 * below 10000, none from 10000 to 32767, one (a negative remainder) from 0x8000; x from ds:0517 (lowest digit first), the
 * 3 x 5 glyph word ds:04E3[2 d] (top bit first) at y + 11, set bits only, in [ds:2A56] (0x48). The tables are the
 * executable's (Python). */
#include <vector>
#include "nuvieDefs.h"
class Obj;
#include "Screen.h"
#include "U6DrvBlock.h"

namespace U6InvCell
{
// ds:04E3[0..25]: the digits 0-9, then the key letters (quality + 9)
static const uint16 GLYPH[26] = { 0xF6DE, 0x4924, 0xE7CE, 0xE59E, 0xB792, 0xF39E, 0xF3DE, 0xE4A4, 0xF7DE, 0xF79E, 0xF7DA, 0xD75C, 0xF24E, 0xD6DC, 0xF34E, 0xF348, 0xF2DE, 0xB7DA, 0xE92E, 0x24DE, 0xB75A, 0x924E, 0xBEDA, 0x03DA, 0x03DE, 0xF7C8 };
// ds:04D1..04E1 (the remainders -9..-1 of a quantity from 0x8000): the executable's words, but -9 / -8 hold the far pointer
// ds:04D0:04D2 relocated (the load segment of the reference environment, dosbox-x 0x0824 - plan 109 F4e) and ds:04D4 (5
// outside a key wait); -2 is the current text window ds:04DF (the caller's: 0xB6BE while 0x1DF45 draws the grid)
static const uint16 GLYPH_NEG[9] = { 0x8802, 0x050C, 0x0000, 0x2800, 0x0019, 0x0F00, 0x0000, 0x04D6, 0x0001 };
static const uint8 DIGIT_X[16] = { 7, 0, 0, 0, 9, 4, 0, 0, 11, 7, 3, 0, 13, 9, 5, 1 };

inline uint16 glyph(int i, uint16 window)
{
    if(i == -2) return window;
    if(i < 0) return i >= -9 ? GLYPH_NEG[i + 9] : 0;
    return i < 26 ? GLYPH[i] : 0;   // (an index past the table - a key quality above 16 - is not drawn: none in the data)
}

// a glyph at x (0..15) of the cell cx, cy, its rows from 11 on
inline void draw_glyph(Screen *s, uint16 cx, uint16 cy, uint16 x, uint16 w, uint8 colour)
{
    // [U6 orig] plan 115a: 0x15250 plots into the back buffer and copies the cell; with the block's pointer moved the points go to
    // the same place of the screen, which the map covers from x = 8 on
    const bool live = !U6DrvBlock::replay, loose = U6DrvBlock::shown();
    if(live) U6DrvBlock::flag(U6DrvBlock::BACK);
    for(int row = 0; row < 5; row++)
        for(int col = 0; col < 3; col++)
        {
            if((w & 0x8000) && !loose) s->put_pixel(colour, cx + x + col, cy + 11 + row);
            else if((w & 0x8000) && live && x + col < 8) U6DrvBlock::dot(x + col, 11 + row, colour);
            w <<= 1;
        }
}

// 0x15371's text over an occupied cell: a stack class's quantity or a key's letter (InventoryWidget.cpp); the quantity drawn
// goes to sink (test only) when set
void draw_text(Screen *s, uint16 cx, uint16 cy, Obj *obj, uint8 colour, uint16 window, std::vector<uint16> *sink);

inline void draw_qty(Screen *s, uint16 cx, uint16 cy, uint16 q, uint8 colour, uint16 window)
{
    sint16 v = (sint16)q;
    int n = v < 10 ? 1 : v < 100 ? 2 : v < 1000 ? 3 : v < 10000 ? 4 : 0;
    for(int k = 0; k < n; k++)
    {
        int d = v % 10;                   // (C++ truncates toward zero, as IDIV)
        draw_glyph(s, cx, cy, DIGIT_X[(n - 1) * 4 + k], glyph(d, window), colour);
        v = (sint16)(v / 10);
    }
}
}
#endif
