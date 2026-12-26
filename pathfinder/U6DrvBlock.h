#ifndef __U6DrvBlock_h__
#define __U6DrvBlock_h__

/* [U6 orig] plan 115a: the picture driver's parameter block. The far pointer ds:ECC4 leads to it (45AA:0052, set at the start only);
 * the program writes [ECC4] + n, the driver (U6MCGA.DRV) reads its own cs:0052 + n:
 *   +6..+9 the font's far pointer (cs:58)   +A / +B a character's / its cell's colour (cs:5C / 5D)   +C points by XOR (cs:5E)
 *   +E not read   +F points into the back buffer, not on the screen (cs:61)
 * A cast aimed at the object record 262 / 263 / 265 takes 1 from ECC4 / ECC5 / ECC7: the program's writes then land one byte lower
 * (262), in the shared buffer ds:4D50 (263: a song's, a talk's, a book's bytes 100..105) or in unused memory (265: ds:F06C..F071),
 * for the life of the program. Measured in the original, docs/plan/115. */

#include <map>
#include <stdint.h>
#include "U6PastDS.h"

class Screen;

namespace U6DrvBlock {

enum { AT = 0x52, FONT = 0x6, FG = 0xA, BG = 0xB, XOR = 0xC, STOPPED = 0xE, BACK = 0xF, SIZE = 0x30 };

struct State
{
	uint16_t off, seg;          // ds:ECC4
	uint8_t cs[SIZE];           // cs:52..81
	bool moved() const { return off != 0x52 || seg != 0x45AA; }
	bool operator==(const State &o) const;
};

/* a character as the driver draws it: the glyphs' linear address, the colours */
struct Glyph { long font; uint8_t fg, bg; };

State now();                                 // the block as it is
bool on();                                   // the pointer is moved, and the screen is the original's
bool dec(uint16_t addr);                     // 1 off ds:ECC4 / ECC5 / ECC7; false: not followed
void put(int n, uint8_t v);                  // the program's byte [ECC4] + n (nothing while the pointer is as it was)
inline void flag(int n) { put(n, 1); put(n, 0); }
void text(uint8_t colour);                   // a character's or a window's two colours: the cell's first
Glyph glyph(const State &s, uint8_t colour); // ... and what that character then looks like

/* the scroll draws its text again and again; a character keeps the look it was printed with */
extern const State *replay;
struct Replay { const State *was; explicit Replay(const State *s) : was(replay) { replay = s; } ~Replay() { replay = was; } };
const State &as_set();                       // the block as the program sets it
inline bool shown() { return replay ? replay->moved() : on(); }

/* the looks printed characters have, by number (0: the plain one); a panel is drawn again by nuvie where the original does not, so
 * its characters keep the look of the last redraw the original does too (what 0: the panel, 1: 0x1DF45's parts over another) */
int look_now();
const State &look(int id);
int printed(uint8_t colour);                 // a character is printed: its puts, its look (inside a repeated drawing: that one's look)
void panel_due(bool panel, bool parts);      // the original redraws it: the next drawing is a new one
void panel_again();                          // the next drawing is only nuvie's (the original's came earlier)
struct Panel { const State *was; int kind; explicit Panel(bool fresh, int what = 0); ~Panel(); };

/* points that reached the screen instead of the back buffer, where no later drawing covers them (320 x 200) */
void dot(int x, int y, uint8_t colour);
void erase(int x0, int y0, int x1, int y1);
void strip();                                // the date and the wind (16..159 x 168..175) are printed again: once a turn
void draw(Screen *s);
}

#endif /* __U6DrvBlock_h__ */
