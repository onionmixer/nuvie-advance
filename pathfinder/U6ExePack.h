#ifndef __U6ExePack_h__
#define __U6ExePack_h__
/* [U6 orig] plan 109 §410: the original GAME.EXE is packed with Microsoft EXEPACK. For the reference environment of
 * the F4e save (user decision 2026-11-22: dosbox-x, load segment 0x0824) nuvie needs the bytes the running program
 * holds at a given image offset: the unpacked load image with the relocations applied for that load segment.
 * unpack() is the EXEPACK algorithm (the stub's backward copy / fill commands 0xB2 / 0xB0, bit 0 = last; the packed
 * relocation table after the "Packed file is corrupt" text: 16 groups by segment). Checked against the unpacked
 * image and the 3328 relocations of reverse/bin/unpacked/game.exe (runtime/work/109i42/s410/exepack.py). */
#include <stdint.h>
#include <string.h>
#include <vector>

namespace U6ExePack
{
enum { GAME_EXE_SIZE = 205613, GAME_EXE_ADLER32 = 0x8F6393CB };

inline uint32_t adler32(const std::vector<uint8_t> &d)
{
    uint32_t a = 1, b = 0;
    for(size_t i = 0; i < d.size(); i++) { a = (a + d[i]) % 65521; b = (b + a) % 65521; }
    return (b << 16) | a;
}

inline uint16_t rw(const std::vector<uint8_t> &d, size_t o) { return (uint16_t)(d[o] | d[o + 1] << 8); }

// false: not an EXEPACK file of the expected shape (nothing is trusted from it beyond bounds-checked reads)
inline bool unpack(const std::vector<uint8_t> &file, std::vector<uint8_t> &image, std::vector<uint32_t> &relocs)
{
    image.clear(); relocs.clear();
    if(file.size() < 0x40 || rw(file, 0) != 0x5A4D) return false;
    const size_t last = rw(file, 2), pages = rw(file, 4), hsize = (size_t)rw(file, 8) * 16;
    const size_t ip = rw(file, 0x14), cs = rw(file, 0x16);
    size_t flen = pages * 512;
    if(last) { if(flen < 512 - last) return false; flen -= 512 - last; }
    if(flen > file.size() || hsize >= flen) return false;
    std::vector<uint8_t> body(file.begin() + hsize, file.begin() + flen);
    const size_t xo = cs * 16;                           // the EXEPACK header at CS:0000
    if(xo + 18 > body.size()) return false;
    const size_t xsize = rw(body, xo + 6), dest_len = rw(body, xo + 12);
    size_t skip_len, hdrlen;
    if(rw(body, xo + 14) == 0x4252) { skip_len = 1; hdrlen = 16; }
    else { skip_len = rw(body, xo + 14); if(rw(body, xo + 16) != 0x4252) return false; hdrlen = 18; }
    if(ip != hdrlen || skip_len < 1 || (skip_len - 1) * 16 > xo) return false;
    size_t src = xo - (skip_len - 1) * 16, dst = dest_len * 16;
    if(dst < src) return false;
    image.assign(dst, 0);
    memcpy(&image[0], &body[0], src);
    while(src > 0 && body[src - 1] == 0xFF) src--;       // padding
    for(;;)
    {
        if(src < 3) return false;
        const uint8_t cmd = body[src - 1];
        const size_t ln = body[src - 3] | body[src - 2] << 8;
        src -= 3;
        if((cmd & 0xFE) == 0xB0)
        {
            if(src < 1 || dst < ln) return false;
            const uint8_t v = body[--src];
            dst -= ln; memset(&image[dst], v, ln);
        }
        else if((cmd & 0xFE) == 0xB2)
        {
            if(src < ln || dst < ln) return false;
            src -= ln; dst -= ln; memmove(&image[dst], &body[src], ln);
        }
        else return false;
        if(cmd & 1) break;
    }
    static const char msg[] = "Packed file is corrupt";
    const size_t ml = sizeof(msg) - 1, stub_end = xo + xsize;
    if(stub_end > body.size()) return false;
    size_t p = 0; bool found = false;
    for(size_t i = xo; i + ml <= stub_end; i++)
        if(!memcmp(&body[i], msg, ml)) { p = i + ml; found = true; break; }
    if(!found) return false;
    for(int seg = 0; seg < 16; seg++)
    {
        if(p + 2 > stub_end) return false;
        const size_t n = rw(body, p); p += 2;
        if(p + 2 * n > stub_end) return false;
        for(size_t k = 0; k < n; k++, p += 2)
            relocs.push_back((uint32_t)(seg * 0x10000 + rw(body, p)));
    }
    return p == stub_end;
}

/* the n bytes at image offset io as the program loaded at load segment L holds them (relocation words + L); false when
 * the range is outside the image */
inline bool loaded_bytes(const std::vector<uint8_t> &image, const std::vector<uint32_t> &relocs, uint16_t L, size_t io, size_t n, uint8_t *out)
{
    if(io + n > image.size()) return false;
    memcpy(out, &image[io], n);
    for(size_t i = 0; i < relocs.size(); i++)
    {
        const size_t x = relocs[i];
        if(x + 1 >= image.size() || x + 2 <= io || x >= io + n) continue;
        const uint16_t v = (uint16_t)((image[x] | image[x + 1] << 8) + L);
        if(x >= io) out[x - io] = v & 0xFF;
        if(x + 1 >= io && x + 1 < io + n) out[x + 1 - io] = v >> 8;
    }
    return true;
}
}
#endif
