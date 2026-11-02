#ifndef __Objlist_h__
#define __Objlist_h__

/*
 *  Objlist.h
 *  Nuvie
 *
 *  Created by Eric Fry on Sat Aug 05 2006.
 *  Copyright (c) 2006. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 *
 */

// [U6 orig] objlist file<->memory layout from game.exe u6_load_savegame (IDA sub_14A6A / Ghidra FUN_1464_042a):
// [U6 orig] 25 sequential dos_read_block() calls, total 0x1C73 bytes. Full table: reverse/notes/objlist.md,
// [U6 orig] reverse/export/game/objlist_layout.csv. Linear = 0x3D850 + ds:off (IDB base 0x10000).
// [U6 orig]   file 0x000 obj_flags -> ds:A0AB | 0x100 pos(3B) -> ds:6828 | 0x400 obj_n|frame -> ds:3548
// [U6 orig]   0x600 qty/quality word -> ds:4EE4 (silver-serpent segment byte0 = head actor idx) | 0x800 status -> ds:9FAB
// [U6 orig]   0x900 STR ds:8C4A | 0xA00 DEX ds:3316 | 0xB00 INT ds:3433 | 0xC00 EXP(2B) ds:9BF5 | 0xE00 HP ds:66E4
// [U6 orig]   0xFF1 level *ds:8E4C | 0x10F1 schedule-entry idx *ds:9491 | 0x11F1 worktype *ds:3544 | 0x12F1 combat mode *ds:9E35
// [U6 orig]   0x13F1 MP ds:9AF5 | 0x14F1 move pts ds:8D4A | 0x15F1 base obj_n|old frame *ds:8C30 | 0x17F1 talk flags ds:B2EB
// [U6 orig]   0x18F1 target actor / path slot idx *ds:342F | 0x19F1 move flags *ds:4D4C | 0x1AF1 8x32B movement paths *ds:8C42
// [U6 orig]   0x1BF1 misc block (0x82B) -> ds:2C4A..2CCB   (* = far pointer variable holding heap buffer)
#define OBJLIST_OFFSET_PARTY_NAMES     0xf00
#define OBJLIST_OFFSET_PARTY_ROSTER    0xfe0
#define OBJLIST_OFFSET_NUM_IN_PARTY    0xff0

//U6 specific offsets
#define OBJLIST_OFFSET_U6_MOVEMENT_POINTS 0x14f1
#define OBJLIST_OFFSET_U6_TALK_FLAGS   0x17f1
#define OBJLIST_OFFSET_U6_COMBAT_TARGET 0x18f1 // [U6 orig] per-actor byte: combat target actor idx (self = none) / path slot / party slot, context dependent
#define OBJLIST_OFFSET_U6_MOVEMENT_FLAGS 0x19f1
#define OBJLIST_OFFSET_U6_QUEST_FLAG   0x1bf1
#define OBJLIST_OFFSET_U6_REST_COUNTER 0x1bf2
// [U6 orig] misc block ds:2C4A+2 (0x1BF3). Original also keeps party leader x/y/z at ds:2C56/2C58/2C5A (file 0x1BFD/0x1BFF/0x1C01), written by u6_load_savegame from party_roster[0]
#define OBJLIST_OFFSET_U6_GAMETIME     0x1bf3
#define OBJLIST_OFFSET_U6_KARMA        0x1bf9

#define OBJLIST_OFFSET_U6_WIND_DIR     0x1bfa
#define OBJLIST_OFFSET_U6_TIMERS       0x1c03
#define OBJLIST_OFFSET_U6_ECLIPSE      0x1c12
#define OBJLIST_OFFSET_U6_ALCOHOL      0x1c17
#define OBJLIST_OFFSET_U6_MOONSTONES   0x1c1b
// [U6 orig] The conversation engine initialises talk variable 0x15 (GARGF) from the word at ds:2CA8
// [U6 orig] (0x404F8; sub_1EA97:33) and writes it back when the conversation ends (:52); the text
// [U6 orig] renderer tests the same word (0x17A13:10). ds:2CA8 = objlist misc block 0x1BF1 + 0xB7 =
// [U6 orig] 0x1C4F (a 16-bit word, 0x1C4F/0x1C50). nuvie historically used 0x1C5F, which in the original
// [U6 orig] is slot 6 of the per-path-slot cursor array ds:2CB2..2CB9 (FUN_25d7_387d:12) - not a flag.
// [U6 orig] nuvie keeps reading/writing one byte (the low byte); the original tests the word != 0.
// [U6 orig] See docs/gaps/player-flags.md item 1, docs/plan/17.
#define OBJLIST_OFFSET_U6_GARGISH_LANG 0x1c4f

#define OBJLIST_OFFSET_U6_COMBAT_MODE  0x1c69
#define OBJLIST_OFFSET_U6_SOLO_MODE    0x1c6a
// [U6 orig] ds:2CC4, the saved worktype of the designated member (2C4A..2CCB block, 0x14A6A / 0x14EDF; plan 109i-42 ds2CC4)
#define OBJLIST_OFFSET_U6_SAVED_WORKTYPE 0x1c6b
#define OBJLIST_OFFSET_U6_COMMAND_BAR  0x1c6c
#define OBJLIST_OFFSET_U6_GENDER       0x1c71

//MD specific offsets

#define OBJLIST_OFFSET_MD_MOVEMENT_POINTS    0x15f1
#define OBJLIST_OFFSET_MD_TALK_FLAGS         0x18f1
#define OBJLIST_OFFSET_MD_MOVEMENT_FLAGS     0x1af1
#define OBJLIST_OFFSET_MD_BLUE_BERRY_COUNTER 0x1d05
#define OBJLIST_OFFSET_MD_COMMAND_BAR        0x1d26
#define OBJLIST_OFFSET_MD_GENDER             0x1d27
#define OBJLIST_OFFSET_MD_BERRY_TIMERS       0x1d2f

//WOU specific offsets (MD and SE)

#define OBJLIST_OFFSET_WOU_GAMETIME     0x1cf3

#define OBJLIST_PARTY_MODE 0xff

//u6 wind direction
#define OBJLIST_U6_WIND_DIR_N  0
#define OBJLIST_U6_WIND_DIR_NE 1
#define OBJLIST_U6_WIND_DIR_E  2
#define OBJLIST_U6_WIND_DIR_SE 3
#define OBJLIST_U6_WIND_DIR_S  4
#define OBJLIST_U6_WIND_DIR_SW 5
#define OBJLIST_U6_WIND_DIR_W  6
#define OBJLIST_U6_WIND_DIR_NW 7
#define OBJLIST_U6_WIND_DIR_C  0xff

#define OBJLIST_OFFSET_SE_COMMAND_BAR  0x1d6c

#endif /* __Objlist_h__ */
