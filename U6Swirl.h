#ifndef __U6Swirl_h__
#define __U6Swirl_h__
/* [U6 orig] 'The Codex has vanished' swirl: video driver U6MCGA.DRV function 0x4E (driver offset
 * 0x2D80-0x2F13, LZW-compressed driver file; listing in reverse/notes/u6mcga_fn4e_swirl.asm), called by
 * game.exe 0x3945E from the vortex cube routine 0x3563C. Header-only, engine-free; shared by
 * U6SwirlEffect (Effect.cpp) and tests/engine/u6_swirl_harness.cpp (compared with
 * tools/compare/u6_swirl_model.py). docs/plan/22.
 * Buffers are 8-bit palette images in the original screen coordinates of the 176x176 map window
 * (centre 0x58,0x58): 'live' = screen (read inside 16..159, written), 'back' = back buffer (read). */
#include <stdint.h>

namespace U6Swirl {

static const int16_t PHASE[8] = {0, 61, 129, 191, 260, 322, 382, 451}; // cs:2D70

class State
{
public:
    uint8_t *live; const uint8_t *back; int stride; // stride >= 176
    int16_t phase, R;
    State(uint8_t *l, const uint8_t *b, int s) : live(l), back(b), stride(s), phase(0), R(0x58) {}
    bool done() const { return R == 0; }

    static int16_t tri(int16_t v) { int16_t t = v & 0x1FF; return (t >= 0x100) ? (int16_t)(t - 0x180) : (int16_t)(0x80 - t); }
    static int16_t scale(int16_t t, int16_t r) { int16_t lo = (int16_t)(t * r); return (int16_t)(lo >> 6); } // imul (low word), sar 6

    /* One outer radius step (2D94 .. 2F08): 12 passes. Returns false when the effect has finished. */
    bool step()
    {
        if(R == 0) return false;
        int16_t rmax = (R > 0x4C) ? 0x4C : R;
        int16_t lo = (int16_t)(0x58 - rmax), hi = (int16_t)(rmax + 0x58);
        for(int pass = 0; pass < 12; pass++)
        {
            int w6 = 0, w4 = 1;
            int16_t ang[8];
            int32_t rec[8][8];
            for(int k = 0; k < 8; k++) ang[k] = (int16_t)(PHASE[k] - phase);
            for(int a = 0; a < 8; a++) for(int k = 0; k < 8; k++) rec[a][k] = -1;
            for(uint16_t r = 0; r < (uint16_t)rmax; r++)
            {
                for(int k = 7; k >= 0; k--)
                {
                    int16_t a = ang[k]; ang[k] = (int16_t)(ang[k] + 1);
                    int16_t y = (int16_t)(scale(tri((int16_t)(a - 0x80)), (int16_t)r) + 0x58);
                    int16_t x = (int16_t)(scale(tri(a), (int16_t)r) + 0x58);
                    uint8_t v0 = 0, v1 = 0;
                    if(!(x < lo || x >= hi || y < lo || y >= hi))
                    {
                        int32_t off = ((int32_t)y * stride + x) & ~1;
                        rec[w6][k] = off;
                        bool x_in = (x >= 0x10 && x < 0xA0);
                        if(x_in && y >= 0x10 && y < 0xA0) { v0 = live[off]; v1 = live[off + 1]; }
                        else
                        {
                            int16_t row = x_in ? y : lo; // cx still holds 0x58-rmax when x is outside (2E82)
                            int32_t b = (int32_t)row * stride + x;
                            v0 = back[b]; v1 = back[b + 1];
                        }
                    }
                    if(rec[w4][k] >= 0) { live[rec[w4][k]] = v0; live[rec[w4][k] + 1] = v1; }
                }
                w4 = (w4 + 1) & 7; w6 = (w6 + 1) & 7;
            }
            phase = (int16_t)(phase + 8);
        }
        R = (int16_t)(R - 4);
        return R != 0;
    }
};

} // namespace U6Swirl
#endif
