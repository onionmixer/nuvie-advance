#ifndef __U6PartyPanel_h__
#define __U6PartyPanel_h__

/* [U6 orig] plan 113n: the right panel as 0x13A67 -> 0x1D25C (the party list, ds:04C0 0x91) leaves it on the screen: x 168..312,
 * y 6..103 in colour 0x31 (ds:2A54), the sky strip 0x39255, the scroll arrows (window 0xB6B5, column 0x15), and per listed member the
 * tile (0x1520E over tile 0x19B), the hit points and the name (window 0xB6BE, from column 22, row 1). It is drawn again only there;
 * the strip also by 0x18668 / 0x186DE / a changed hour, three digits also by the hit 0x2C2E5. So the state is what was drawn
 * last, not what the party is now. */

#include <stdint.h>
#include <string.h>
#include <vector>
#include "U6BackBuffer.h"

namespace U6PartyPanel
{

enum { X = 168, Y = 6, W = 145, H = 98, COLS = 17, ROWS = 12, SKY_X = 176, SKY_W = 136, SKY_Y = 6, SKY_H = 16 };

struct Sky
{
    int hour, level;                                     // ds:2C4D, ds:2C5A
    bool dark;                                           // the eclipse: day 1 of a month divisible by 3, or its timer ds:2C6B
    uint8_t moon[4];                                     // ds:2CC6..2CC9: phase, position, phase, position
};

struct State
{
    bool ok;
    uint8_t ch[ROWS][COLS], col[ROWS][COLS];             // window 0xB6BE's cells (0: the ground)
    bool up, down;                                       // characters 0x18 at (3, 0x15), 0x19 at (0xC, 0x15)
    int tile[5];                                         // -1: no member on that place
    Sky sky;
    State() : ok(false), up(false), down(false) { memset(ch, 0, sizeof(ch)); memset(col, 0x48, sizeof(col)); for(int i = 0; i < 5; i++) tile[i] = -1; memset(&sky, 0, sizeof(sky)); }
};

inline bool in(int x, int y) { return x >= X && x < X + W && y >= Y && y < Y + H; }

// 0x39255's strip in the back buffer (rows 4..19 from column 0)
inline bool sky(const U6BackBuffer::Tiles &t, const Sky &s, uint8_t *b)
{
    static const uint8_t top[15] = { 10, 7, 5, 3, 2, 1, 0, 0, 0, 1, 2, 3, 5, 7, 10 };   // ds:2BFA
    bool ok = true;
    for(int i = 0; i < 9; i++) ok = U6BackBuffer::blit(t, b, 4, i * 16, 0x19B) && ok;
    if(s.level == 0 || s.level == 5)
    {
        if(s.hour > 4 && s.hour < 0x14)
            ok = U6BackBuffer::blit(t, b, top[0x13 - s.hour], (0x13 - s.hour) * 8, s.dark ? 0x16B : s.hour == 5 || s.hour == 0x13 ? 0x169 : 0x16A) && ok;
        for(int k = 0; k < 4 && !s.dark; k += 2)
            if(s.moon[k + 1] < 15)
                ok = U6BackBuffer::blit(t, b, top[s.moon[k + 1]], s.moon[k + 1] * 8, (uint16_t)(t.basetile[0x49] + s.moon[k])) && ok;
        for(int i = 0; i < 9; i++) ok = U6BackBuffer::blit(t, b, 4, i * 16, (uint16_t)(0x160 + i)) && ok;
    }
    else
        for(int i = 0; i < 9; i++) ok = U6BackBuffer::blit(t, b, 4, i * 16, i == 0 ? 0x174 : i == 8 ? 0x176 : 0x175) && ok;
    return ok;
}

// the panel's pixels (W x H); font: the driver's 128 characters of 8 bytes
inline bool render(const U6BackBuffer::Tiles &t, const uint8_t *font, const State &s, std::vector<uint8_t> &out)
{
    if(!s.ok || !t.ok()) return false;
    out.assign(W * H, 0x31);
    std::vector<uint8_t> b(U6BackBuffer::SIZE, 0x31);
    bool ok = sky(t, s.sky, &b[0]);
    for(int r = 0; r < SKY_H; r++) memcpy(&out[(SKY_Y - Y + r) * W + SKY_X - X], &b[(4 + r) * U6BackBuffer::W], SKY_W);
    struct Glyph
    {
        static void draw(std::vector<uint8_t> &o, const uint8_t *f, int x, int y, int c, uint8_t fg)
        {
            for(int r = 0; r < 8; r++) for(int k = 0; k < 8; k++)
                if(in(x + k, y + r)) o[(y + r - Y) * W + x + k - X] = (f[8 * (c & 0x7F) + r] >> (7 - k) & 1) ? fg : 0x31;
        }
    };
    if(s.up) Glyph::draw(out, font, 0x15 * 8, 3 * 8, 0x18, 0x48);
    if(s.down) Glyph::draw(out, font, 0x15 * 8, 0xC * 8, 0x19, 0x48);
    for(int i = 0; i < 5; i++)
        if(s.tile[i] >= 0)
        {
            ok = U6BackBuffer::blit(t, &b[0], 0, 0, 0x19B) && U6BackBuffer::blit(t, &b[0], 0, 0, (uint16_t)s.tile[i]) && ok;
            for(int r = 0; r < 16; r++) memcpy(&out[(24 + 16 * i + r - Y) * W + 176 - X], &b[r * U6BackBuffer::W], 16);
        }
    for(int r = 0; r < ROWS; r++) for(int c = 0; c < COLS; c++)
        if(s.ch[r][c]) Glyph::draw(out, font, 176 + 8 * c, 8 + 8 * r, s.ch[r][c], s.col[r][c]);
    return ok;
}

}

#endif /* __U6PartyPanel_h__ */
