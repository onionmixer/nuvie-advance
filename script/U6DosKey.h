#ifndef __U6DosKey_h__
#define __U6DosKey_h__

/* [U6 orig] u.exe reads its keys with DOS INT 21h AH=07h (getch 0x20F95). The DOS console driver takes them from the
 * BIOS (INT 16h AH=10h on a VGA machine, as dosbox-x does), which built them in its INT 9 handler from the scan code
 * and the shift state. bios_key() gives that AX for an SDL key (by its physical position, the US layout): AL the
 * character, AH the scan code; false when the BIOS stores no key. Plan 83.
 * Rules (dosbox-x ints/bios_keyboard.cpp, read as data): Alt, then Ctrl, then Shift choose the column; CapsLock swaps
 * the case of letters only; the numeric keypad uses Shift XOR NumLock and gives no key with Alt (code entry); the gray
 * keys give AL 0xE0 (Alt: normal + 0x5000); gray Enter / slash have their own values; AH=10h clears an AL of 0xF0.
 * The table is printed by tools/compare/u6_doskey_table.py. */

#include "SDL.h"

namespace U6DosKey {

	static const Uint16 bios_table[0x59][4] = { // normal, shift, control, alt
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 00
		{ 0x011b, 0x011b, 0x011b, 0x01f0 }, // 01
		{ 0x0231, 0x0221, 0x0000, 0x7800 }, // 02
		{ 0x0332, 0x0340, 0x0300, 0x7900 }, // 03
		{ 0x0433, 0x0423, 0x0000, 0x7a00 }, // 04
		{ 0x0534, 0x0524, 0x0000, 0x7b00 }, // 05
		{ 0x0635, 0x0625, 0x0000, 0x7c00 }, // 06
		{ 0x0736, 0x075e, 0x071e, 0x7d00 }, // 07
		{ 0x0837, 0x0826, 0x0000, 0x7e00 }, // 08
		{ 0x0938, 0x092a, 0x0000, 0x7f00 }, // 09
		{ 0x0a39, 0x0a28, 0x0000, 0x8000 }, // 0a
		{ 0x0b30, 0x0b29, 0x0000, 0x8100 }, // 0b
		{ 0x0c2d, 0x0c5f, 0x0c1f, 0x8200 }, // 0c
		{ 0x0d3d, 0x0d2b, 0x0000, 0x8300 }, // 0d
		{ 0x0e08, 0x0e08, 0x0e7f, 0x0ef0 }, // 0e
		{ 0x0f09, 0x0f00, 0x9400, 0x0000 }, // 0f
		{ 0x1071, 0x1051, 0x1011, 0x1000 }, // 10
		{ 0x1177, 0x1157, 0x1117, 0x1100 }, // 11
		{ 0x1265, 0x1245, 0x1205, 0x1200 }, // 12
		{ 0x1372, 0x1352, 0x1312, 0x1300 }, // 13
		{ 0x1474, 0x1454, 0x1414, 0x1400 }, // 14
		{ 0x1579, 0x1559, 0x1519, 0x1500 }, // 15
		{ 0x1675, 0x1655, 0x1615, 0x1600 }, // 16
		{ 0x1769, 0x1749, 0x1709, 0x1700 }, // 17
		{ 0x186f, 0x184f, 0x180f, 0x1800 }, // 18
		{ 0x1970, 0x1950, 0x1910, 0x1900 }, // 19
		{ 0x1a5b, 0x1a7b, 0x1a1b, 0x1af0 }, // 1a
		{ 0x1b5d, 0x1b7d, 0x1b1d, 0x1bf0 }, // 1b
		{ 0x1c0d, 0x1c0d, 0x1c0a, 0x0000 }, // 1c
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 1d
		{ 0x1e61, 0x1e41, 0x1e01, 0x1e00 }, // 1e
		{ 0x1f73, 0x1f53, 0x1f13, 0x1f00 }, // 1f
		{ 0x2064, 0x2044, 0x2004, 0x2000 }, // 20
		{ 0x2166, 0x2146, 0x2106, 0x2100 }, // 21
		{ 0x2267, 0x2247, 0x2207, 0x2200 }, // 22
		{ 0x2368, 0x2348, 0x2308, 0x2300 }, // 23
		{ 0x246a, 0x244a, 0x240a, 0x2400 }, // 24
		{ 0x256b, 0x254b, 0x250b, 0x2500 }, // 25
		{ 0x266c, 0x264c, 0x260c, 0x2600 }, // 26
		{ 0x273b, 0x273a, 0x0000, 0x27f0 }, // 27
		{ 0x2827, 0x2822, 0x0000, 0x28f0 }, // 28
		{ 0x2960, 0x297e, 0x0000, 0x29f0 }, // 29
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 2a
		{ 0x2b5c, 0x2b7c, 0x2b1c, 0x2bf0 }, // 2b
		{ 0x2c7a, 0x2c5a, 0x2c1a, 0x2c00 }, // 2c
		{ 0x2d78, 0x2d58, 0x2d18, 0x2d00 }, // 2d
		{ 0x2e63, 0x2e43, 0x2e03, 0x2e00 }, // 2e
		{ 0x2f76, 0x2f56, 0x2f16, 0x2f00 }, // 2f
		{ 0x3062, 0x3042, 0x3002, 0x3000 }, // 30
		{ 0x316e, 0x314e, 0x310e, 0x3100 }, // 31
		{ 0x326d, 0x324d, 0x320d, 0x3200 }, // 32
		{ 0x332c, 0x333c, 0x0000, 0x33f0 }, // 33
		{ 0x342e, 0x343e, 0x0000, 0x34f0 }, // 34
		{ 0x352f, 0x353f, 0x0000, 0x35f0 }, // 35
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 36
		{ 0x372a, 0x372a, 0x9600, 0x37f0 }, // 37
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 38
		{ 0x3920, 0x3920, 0x3920, 0x3920 }, // 39
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 3a
		{ 0x3b00, 0x5400, 0x5e00, 0x6800 }, // 3b
		{ 0x3c00, 0x5500, 0x5f00, 0x6900 }, // 3c
		{ 0x3d00, 0x5600, 0x6000, 0x6a00 }, // 3d
		{ 0x3e00, 0x5700, 0x6100, 0x6b00 }, // 3e
		{ 0x3f00, 0x5800, 0x6200, 0x6c00 }, // 3f
		{ 0x4000, 0x5900, 0x6300, 0x6d00 }, // 40
		{ 0x4100, 0x5a00, 0x6400, 0x6e00 }, // 41
		{ 0x4200, 0x5b00, 0x6500, 0x6f00 }, // 42
		{ 0x4300, 0x5c00, 0x6600, 0x7000 }, // 43
		{ 0x4400, 0x5d00, 0x6700, 0x7100 }, // 44
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 45
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 46
		{ 0x4700, 0x4737, 0x7700, 0x0007 }, // 47
		{ 0x4800, 0x4838, 0x8d00, 0x0008 }, // 48
		{ 0x4900, 0x4939, 0x8400, 0x0009 }, // 49
		{ 0x4a2d, 0x4a2d, 0x8e00, 0x4af0 }, // 4a
		{ 0x4b00, 0x4b34, 0x7300, 0x0004 }, // 4b
		{ 0x4cf0, 0x4c35, 0x8f00, 0x0005 }, // 4c
		{ 0x4d00, 0x4d36, 0x7400, 0x0006 }, // 4d
		{ 0x4e2b, 0x4e2b, 0x9000, 0x4ef0 }, // 4e
		{ 0x4f00, 0x4f31, 0x7500, 0x0001 }, // 4f
		{ 0x5000, 0x5032, 0x9100, 0x0002 }, // 50
		{ 0x5100, 0x5133, 0x7600, 0x0003 }, // 51
		{ 0x5200, 0x5230, 0x9200, 0x0000 }, // 52
		{ 0x5300, 0x532e, 0x9300, 0x0000 }, // 53
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 54
		{ 0x0000, 0x0000, 0x0000, 0x0000 }, // 55
		{ 0x565c, 0x567c, 0x0000, 0x0000 }, // 56
		{ 0x8500, 0x8700, 0x8900, 0x8b00 }, // 57
		{ 0x8600, 0x8800, 0x8a00, 0x8c00 }, // 58
	};

struct ScanMap
{
	SDL_Scancode sdl;
	Uint8 pc;    // PC scan code (set 1)
	bool gray;   // sent with the E0 prefix
};

static const ScanMap scan_map[] = {
	{ SDL_SCANCODE_ESCAPE, 0x01, false },
	{ SDL_SCANCODE_1, 0x02, false }, { SDL_SCANCODE_2, 0x03, false }, { SDL_SCANCODE_3, 0x04, false },
	{ SDL_SCANCODE_4, 0x05, false }, { SDL_SCANCODE_5, 0x06, false }, { SDL_SCANCODE_6, 0x07, false },
	{ SDL_SCANCODE_7, 0x08, false }, { SDL_SCANCODE_8, 0x09, false }, { SDL_SCANCODE_9, 0x0a, false },
	{ SDL_SCANCODE_0, 0x0b, false },
	{ SDL_SCANCODE_MINUS, 0x0c, false }, { SDL_SCANCODE_EQUALS, 0x0d, false },
	{ SDL_SCANCODE_BACKSPACE, 0x0e, false }, { SDL_SCANCODE_TAB, 0x0f, false },
	{ SDL_SCANCODE_Q, 0x10, false }, { SDL_SCANCODE_W, 0x11, false }, { SDL_SCANCODE_E, 0x12, false },
	{ SDL_SCANCODE_R, 0x13, false }, { SDL_SCANCODE_T, 0x14, false }, { SDL_SCANCODE_Y, 0x15, false },
	{ SDL_SCANCODE_U, 0x16, false }, { SDL_SCANCODE_I, 0x17, false }, { SDL_SCANCODE_O, 0x18, false },
	{ SDL_SCANCODE_P, 0x19, false },
	{ SDL_SCANCODE_LEFTBRACKET, 0x1a, false }, { SDL_SCANCODE_RIGHTBRACKET, 0x1b, false },
	{ SDL_SCANCODE_RETURN, 0x1c, false },
	{ SDL_SCANCODE_A, 0x1e, false }, { SDL_SCANCODE_S, 0x1f, false }, { SDL_SCANCODE_D, 0x20, false },
	{ SDL_SCANCODE_F, 0x21, false }, { SDL_SCANCODE_G, 0x22, false }, { SDL_SCANCODE_H, 0x23, false },
	{ SDL_SCANCODE_J, 0x24, false }, { SDL_SCANCODE_K, 0x25, false }, { SDL_SCANCODE_L, 0x26, false },
	{ SDL_SCANCODE_SEMICOLON, 0x27, false }, { SDL_SCANCODE_APOSTROPHE, 0x28, false },
	{ SDL_SCANCODE_GRAVE, 0x29, false }, { SDL_SCANCODE_BACKSLASH, 0x2b, false },
	{ SDL_SCANCODE_Z, 0x2c, false }, { SDL_SCANCODE_X, 0x2d, false }, { SDL_SCANCODE_C, 0x2e, false },
	{ SDL_SCANCODE_V, 0x2f, false }, { SDL_SCANCODE_B, 0x30, false }, { SDL_SCANCODE_N, 0x31, false },
	{ SDL_SCANCODE_M, 0x32, false },
	{ SDL_SCANCODE_COMMA, 0x33, false }, { SDL_SCANCODE_PERIOD, 0x34, false }, { SDL_SCANCODE_SLASH, 0x35, false },
	{ SDL_SCANCODE_KP_MULTIPLY, 0x37, false }, { SDL_SCANCODE_SPACE, 0x39, false },
	{ SDL_SCANCODE_F1, 0x3b, false }, { SDL_SCANCODE_F2, 0x3c, false }, { SDL_SCANCODE_F3, 0x3d, false },
	{ SDL_SCANCODE_F4, 0x3e, false }, { SDL_SCANCODE_F5, 0x3f, false }, { SDL_SCANCODE_F6, 0x40, false },
	{ SDL_SCANCODE_F7, 0x41, false }, { SDL_SCANCODE_F8, 0x42, false }, { SDL_SCANCODE_F9, 0x43, false },
	{ SDL_SCANCODE_F10, 0x44, false },
	{ SDL_SCANCODE_KP_7, 0x47, false }, { SDL_SCANCODE_KP_8, 0x48, false }, { SDL_SCANCODE_KP_9, 0x49, false },
	{ SDL_SCANCODE_KP_MINUS, 0x4a, false },
	{ SDL_SCANCODE_KP_4, 0x4b, false }, { SDL_SCANCODE_KP_5, 0x4c, false }, { SDL_SCANCODE_KP_6, 0x4d, false },
	{ SDL_SCANCODE_KP_PLUS, 0x4e, false },
	{ SDL_SCANCODE_KP_1, 0x4f, false }, { SDL_SCANCODE_KP_2, 0x50, false }, { SDL_SCANCODE_KP_3, 0x51, false },
	{ SDL_SCANCODE_KP_0, 0x52, false }, { SDL_SCANCODE_KP_PERIOD, 0x53, false },
	{ SDL_SCANCODE_NONUSBACKSLASH, 0x56, false },
	{ SDL_SCANCODE_F11, 0x57, false }, { SDL_SCANCODE_F12, 0x58, false },
	{ SDL_SCANCODE_KP_ENTER, 0x1c, true }, { SDL_SCANCODE_KP_DIVIDE, 0x35, true },
	{ SDL_SCANCODE_HOME, 0x47, true }, { SDL_SCANCODE_UP, 0x48, true }, { SDL_SCANCODE_PAGEUP, 0x49, true },
	{ SDL_SCANCODE_LEFT, 0x4b, true }, { SDL_SCANCODE_RIGHT, 0x4d, true },
	{ SDL_SCANCODE_END, 0x4f, true }, { SDL_SCANCODE_DOWN, 0x50, true }, { SDL_SCANCODE_PAGEDOWN, 0x51, true },
	{ SDL_SCANCODE_INSERT, 0x52, true }, { SDL_SCANCODE_DELETE, 0x53, true },
};

inline bool pc_scan(SDL_Scancode sc, Uint8 *pc, bool *gray)
{
	for(size_t i = 0; i < sizeof(scan_map) / sizeof(scan_map[0]); i++)
	{
		if(scan_map[i].sdl == sc)
		{
			*pc = scan_map[i].pc;
			*gray = scan_map[i].gray;
			return true;
		}
	}
	return false;
}

inline bool bios_key(SDL_Scancode sc, Uint16 mod, Uint16 *ax)
{
	Uint8 pc;
	bool gray;
	if(!pc_scan(sc, &pc, &gray))
		return false;
	bool alt = (mod & KMOD_ALT) != 0;
	bool ctrl = (mod & KMOD_CTRL) != 0;
	bool shift = (mod & KMOD_SHIFT) != 0;
	bool caps = (mod & KMOD_CAPS) != 0;
	bool num = (mod & KMOD_NUM) != 0;
	const Uint16 *row = bios_table[pc];
	Uint16 k;

	if(pc == 0x53 && ctrl && alt)
		return false; // Ctrl-Alt-Del restarts the machine
	if(gray && pc == 0x1c) // keypad Enter
	{
		if(alt)
			k = 0xa600;
		else
			k = (row[ctrl ? 2 : (shift ? 1 : 0)] & 0xff) | 0xe000;
	}
	else if(gray && pc == 0x35) // keypad slash
	{
		if(alt)
			k = 0xa400;
		else if(ctrl)
			k = 0x9500;
		else
			k = 0xe02f;
	}
	else if(gray) // the keys above the arrows and the arrows
	{
		if(alt)
			k = row[0] + 0x5000;
		else if(ctrl)
			k = (row[2] & 0xff00) | 0xe0;
		else if(shift || num)
			k = (row[1] & 0xff00) | 0xe0;
		else
			k = (row[0] & 0xff00) | 0xe0;
	}
	else if((pc >= 0x47 && pc <= 0x53) && pc != 0x4a && pc != 0x4e) // numeric keypad
	{
		if(alt)
			return false; // Alt + digits types a code
		else if(ctrl)
			k = row[2];
		else if(shift != num)
			k = row[1];
		else
			k = row[0];
	}
	else
	{
		if(alt)
			k = row[3];
		else if(ctrl)
			k = row[2];
		else if(shift)
			k = row[1];
		else
			k = row[0];
		if(caps)
		{
			Uint8 al = k & 0xff;
			if(shift)
			{
				if(al > 0x40 && al < 0x5b)
					k = row[0];
			}
			else if(al > 0x60 && al < 0x7b)
				k = row[1];
		}
	}
	if(k == 0)
		return false; // the BIOS stores no key
	if((k & 0xff) == 0xf0 && (k >> 8) != 0)
		k &= 0xff00; // INT 16h AH=10h
	*ax = k;
	return true;
}

} // namespace U6DosKey

#endif /* __U6DosKey_h__ */
