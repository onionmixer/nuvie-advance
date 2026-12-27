/*
 *  Magic.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Mon Nov 15 2004.
 *  Copyright (c) 2004. All rights reserved.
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

#include <cassert>
#include <cstring>
#include <vector>
//#include <iostream>
#include "SDL.h"
#include "nuvieDefs.h"
#include "U6misc.h"
#include "Party.h"
#include "MsgScroll.h"
#include "Configuration.h"
#include "NuvieIOFile.h"

#include "UseCode.h"

#include "GUI.h"
#include "GUI_YesNoDialog.h"
#include "Console.h"
#include "Actor.h"
#include "ActorManager.h"
#include "ObjManager.h"
#include "ViewManager.h"
#include "SpellView.h"
#include "SoundManager.h"
#include "U6objects.h"
#include "Magic.h"
#include "Game.h"
#include "GameClock.h"
#include "misc/U6LList.h"
#include "Effect.h"
#include "Weather.h"
#include "Script.h"
#include "U6ObjListBridge.h"



/* Syllable            Meaning     Syllable            Meaning
 * An .......... Negate/Dispel     Nox ................ Poison
 * Bet ................. Small     Ort ................. Magic
 * Corp ................ Death     Por ......... Move/Movement
 * Des ............ Lower/Down     Quas ............. Illusion
 * Ex ................ Freedom     Rel ................ Change
 * Flam ................ Flame     Sanct .. Protect/Protection
 * Grav ......... Energy/Field     Tym .................. Time
 * Hur .................. Wind     Uus .............. Raise/Up
 * In ...... Make/Create/Cause     Vas ................. Great
 * Jux ...... Danger/Trap/Harm     Wis ........ Know/Knowledge
 * Kal ......... Summon/Invoke     Xen .............. Creature
 * Lor ................. Light     Ylem ............... Matter
 * Mani ......... Life/Healing     Zu .................. Sleep
 */

const char* syllable[26]={"An ", "Bet ", "Corp ", "Des ", "Ex ", "Flam ", "Grav ", "Hur ", "In ", "Jux ", "Kal ", "Lor ", "Mani ", "Nox ", "Ort ", "Por ", "Quas ", "Rel ", "Sanct ", "Tym ", "Uus ", "Vas ", "Wis ", "Xen ", "Ylem ", "Zu "};
const char* reagent[8]={"mandrake root", "nightshade", "black pearl", "blood moss", "spider silk", "garlic", "ginseng", "sulfurous ash"}; // check names
const int obj_n_reagent[8]={OBJ_U6_MANDRAKE_ROOT, OBJ_U6_NIGHTSHADE, OBJ_U6_BLACK_PEARL, OBJ_U6_BLOOD_MOSS, OBJ_U6_SPIDER_SILK, OBJ_U6_GARLIC, OBJ_U6_GINSENG, OBJ_U6_SULFUROUS_ASH};


Magic::Magic()
{
  event = NULL;
  target_object = NULL;
  magic_script = NULL;
  u6_script_timer = NULL;u6_refused=false;
  spellbook_obj = NULL;
  spellbook2_obj = NULL;
  state = 0;
  u6_staff_staged = u6_staff_cur = U6Staff(); // (value-initialised: a cast copies the staged struct whole - PB-4b-5a)

 for (uint16 index=0;index<256;index++) spell[index]=NULL;
 clear_cast_buffer();
}

Magic::~Magic()
{
 // Script (and its Lua state) is already closed in Nuvie's shutdown order.
 // Event queues are already destroyed as well; only delete the C++ wrapper here.
 if(Game::get_game()->get_game_type()==NUVIE_GAME_U6) delete magic_script;
 for (uint16 index=0;index<256;index++) delete(spell[index]);
}

bool Magic::init(Event *evt)
{
  event=evt;
  return read_spell_list();
}

bool Magic::read_spell_list()
{
	return Game::get_game()->get_script()->call_magic_get_spell_list(spell);
}

Obj *Magic::book_equipped()
{
  // book(s) equipped? Maybe should check all locations?
  Obj *obj = NULL;
  Actor *caster=event->player->get_actor();

  obj=caster->inventory_get_readied_object(ACTOR_ARM);
  if(obj && obj->obj_n == OBJ_U6_SPELLBOOK)
	  return obj;

  obj=caster->inventory_get_readied_object(ACTOR_ARM_2);

  if(obj && obj->obj_n == OBJ_U6_SPELLBOOK)
	 return obj;

  return NULL;
}

void Magic::u6_readied_books(Actor *actor, Obj *&b1, Obj *&b2)
{
  b1 = b2 = NULL;
  U6LList *inv = actor ? actor->get_inventory_list() : NULL;
  for(U6Link *link = inv ? inv->start() : NULL; link != NULL; link = link->next)
  {
    Obj *o = (Obj *)link->data;
    if(o->obj_n != OBJ_U6_SPELLBOOK || !o->is_readied()) // 0x25D19-0x25D35: (status & 0x18) == 0x18, type 0x39
      continue;
    if(b1 == NULL) b1 = o; else b2 = o;                 // 0x25D37-0x25D48: the first, then [bp-2] overwritten
  }
}

/* [U6 orig] 0x213E1: each book's direct children (0x19D00 / 0x19D59, chain order, any type) give their quality bytes q;
 * q = 0xFF marks the wildcard and ends that book's walk; otherwise a bit not yet set is set, and the first such q while
 * the book's "first" is still 0 becomes it (a zero sentinel: [0,5] gives 5). A book of quality 0 without a direct 0x3A of
 * quality 0 (0x19FA2) then gets that first (0x214B7 / 0x2157A). The second book starts its first at 0 again but shares
 * the bitmap. After both walks the wildcard sets all eight words, and every word keeps its low 10 bits (0x2157E-0x215AA).
 * Unsupported: a child quality 0x80..0xFE (the original reads / writes past ds:EB9A) is skipped. */
bool Magic::u6_spell_bits(Obj *b1, Obj *b2, uint16 bits[8], bool init)
{
  bool wild = false;
  for(int i = 0; i < 8; i++)
    bits[i] = 0;
  Obj *books[2] = { b1, b2 };
  for(int k = 0; k < 2; k++)
  {
    Obj *b = books[k];
    if(b == NULL)
      continue;
    uint8 first = 0;
    bool spell0 = false;
    // the chain order is the model's; without the model nuvie's order (the chain order too since plan 109 §513 R2b-2c-5 S1a)
    std::vector<std::pair<uint8, bool> > kids;
    if(!U6ObjListBridge::get()->book_children(b, kids))
    {
      kids.clear();
      for(U6Link *link = b->container ? b->container->start() : NULL; link != NULL; link = link->next)
        kids.push_back(std::make_pair(((Obj *)link->data)->quality, ((Obj *)link->data)->obj_n == OBJ_U6_SPELL));
      if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST spell bits: book %d without the model - nuvie's child order\n", U6ObjListBridge::get()->obj_record(b));
    }
    for(size_t i = 0; i < kids.size(); i++)
      if(kids[i].second && kids[i].first == 0)                 // 0x19FA2(book, 0x3A, 0): a direct spell 0
        spell0 = true;
    for(size_t i = 0; i < kids.size(); i++)
    {
      uint8 q = kids[i].first;
      if(q == 0xFF)
      {
        wild = true;
        break;
      }
      if(q >= 0x80)
      {
        if(getenv("U6_OBJLIST_TRACE"))
          fprintf(stderr, "U6OBJLIST spell bits: a child quality %x skipped (the original reads past ds:EB9A) - unsupported\n", q);
        continue;
      }
      if(!((bits[q >> 4] >> (q & 15)) & 1))
      {
        if(first == 0)
          first = q;
        bits[q >> 4] |= (uint16)(1 << (q & 15));
      }
    }
    if(init && b->quality == 0 && !spell0)
      u6_book_quality(b, first);
  }
  bool any = false;
  for(int i = 0; i < 8; i++)
  {
    if(wild)
      bits[i] = 0xFFFF;
    bits[i] &= 0x3FF;
    any = any || bits[i] != 0;
  }
  if(getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST spell bits: books %d / %d quality %d / %d wild %d words %x %x %x %x %x %x %x %x\n",
            b1 ? U6ObjListBridge::get()->obj_record(b1) : -1, b2 ? U6ObjListBridge::get()->obj_record(b2) : -1,
            b1 ? b1->quality : -1, b2 ? b2->quality : -1, (int)wild, bits[0], bits[1], bits[2], bits[3], bits[4], bits[5], bits[6], bits[7]);
  return any;
}

void Magic::u6_book_quality(Obj *book, uint8 q)
{
  if(book == NULL)
    return;
  book->quality = q;
  U6ObjListBridge::get()->mirror_quality(-1, book, q);
}

bool Magic::start_new_spell() 
{
  const bool u6 = Game::get_game()->get_game_type()==NUVIE_GAME_U6;
  if(u6) u6_refused=false;
  // [U6 orig] plan 109i-42 §186: 0x25CEF - the controlled actor's first readied 0x39 in chain order and the last other one
  // (nuvie took the ARM book, else the ARM_2 book, and only that one)
  spellbook2_obj = NULL;
  if(u6)
    u6_readied_books(event->player->get_actor(), spellbook_obj, spellbook2_obj);
  else
    spellbook_obj = book_equipped();

  // [U6 orig] Cast command 0x25CEF -> 0x259E6: first the readied-spellbook search ("No spellbook is
  // [U6 orig] readied." ds:1701), then the no-magic timer (objlist 0x1C10, timer 13: "No magic at this
  // [U6 orig] time!" ds:166B), then the spell table ("No spells in the spellbook!" ds:1683).
  if (spellbook_obj == NULL)
    event->scroll->display_string("No spellbook is readied.\n");
  else if (Game::get_game()->get_clock()->get_timer(GAMECLOCK_TIMER_U6_STORM) > 0 && !Game::get_game()->has_unlimited_casting())
  {
	  event->scroll->display_string("No magic at this time!\n");
  }
  else
  {
    // [U6 orig] 0x259E6: 0x213E1 (the quality-0 books get their first spell even here), then all eight words 0 ->
    // "No spells in the spellbook!\n" (ds:1683) and no list (nuvie opened an empty list); nuvie's unlimited casting
    // (an extension) lists every spell
    uint16 bits[8];
    if(u6 && !u6_spell_bits(spellbook_obj, spellbook2_obj, bits, true) && !Game::get_game()->has_unlimited_casting())
    {
      event->scroll->display_string("No spells in the spellbook!\n");
      state=MAGIC_STATE_READY;
      return false;
    }
    state=MAGIC_STATE_SELECT_SPELL;
    clear_cast_buffer();
    event->close_gumps();
    if(u6 && !Game::get_game()->is_new_style())
    { // [U6 orig] plan 109 §513 W6-1a-2a: 0x259E6 - EBAB = 04C0, then 04C0 = 0xA1
      ViewManager *vm = Game::get_game()->get_view_manager();
      vm->u6_cast_ebab = vm->u6_logical_view();
      vm->u6_cast_list = true;
    }
    Game::get_game()->get_view_manager()->set_spell_mode(event->player->get_actor(), spellbook_obj, false, spellbook2_obj);
    Game::get_game()->get_view_manager()->get_spell_view()->grab_focus();
    return true;
  }

  state=MAGIC_STATE_READY;
  return false;
}

sint16 Magic::u6_typed_spell()
{
  /* [U6 orig] plan 109i-42 §188: the Cast prompt's Enter (0x16855-0x16896) ORs 1 << (letter - 'A') of the typed letters;
   * 0x15F18 takes the first spell 0..0x7F of the list's bitmap (ds:EB9A) whose letters (ds:0AF0) give the same mask -
   * any order, a letter twice the same; none -> "\nThat spell is not in thy spellbook!\n"; then "\n" (ds:05B4) either way,
   * and none ends in 0x259E6's "nothing\n". nuvie compared the invocation in order over all 256 spells. */
  uint32 mask = 0;
  for(uint8 i = 0; i < cast_buffer_len; i++)
	mask |= (uint32)1 << (cast_buffer_str[i] - SDLK_a);
  uint16 bits[8];
  Magic::u6_spell_bits(spellbook_obj, spellbook2_obj, bits, false);
  for(int i = 0; i < 8; i++)
	if(Game::get_game()->has_unlimited_casting())
		bits[i] = 0x3FF;
  sint16 found = -1;
  for(int s = 0; s < 0x80 && found < 0; s++)
  {
	if(!u6_spell_bit(bits, (uint8)s) || spell[s] == NULL)
		continue;
	uint32 m = 0;
	for(const char *c = spell[s]->invocation; *c; c++)
		m |= (uint32)1 << (*c - 'a');
	if(m == mask)
		found = s;
  }
  if(getenv("U6_OBJLIST_TRACE"))
	fprintf(stderr, "U6OBJLIST typed cast: '%s' mask %x spell %d\n", cast_buffer_str, mask, found);
  return found;
}

bool Magic::cast(uint16 *resolved_spell)
{
 U6ObjListBridge::get()->code_run(U6RefCode::H_CAST); // plan 112t
  if(magic_script != NULL)
    return false;
  
  // [U6 orig] plan 125: what Enter finds is settled while the list is still there; "nothing" (0x25A7F-0x25A98: 04C0 = EBAB,
  // 033A + 1) leaves the redraw 0x13A67 to the next read, as Esc does (Event::cancelAction)
  ViewManager *u6vm = Game::get_game()->get_view_manager();
  const bool u6typed = Game::get_game()->get_game_type()==NUVIE_GAME_U6 && cast_buffer_len != 0;
  // [U6 orig] plan 109i-42 §190: 0x259E6 with B6AF / B6B1 set by a map press (0x15747): [bp-8] = EBB3, the cursor's spell
  // (no typed search, no EBB6 search, no "nothing"), [bp-4] = 1 - 0x25B91-0x25C13 (both books' writes) skipped
  SpellView *u6sv = u6vm->get_spell_view();
  const bool u6classic = Game::get_game()->get_game_type()==NUVIE_GAME_U6 && u6sv && u6sv->u6_classic_view();
  const bool u6map = u6classic && u6sv->u6_take_map_cast();
  const sint16 row_spell = u6classic && !u6map ? u6sv->u6_take_row_spell() : -1;
  const bool u6_route_row = row_spell >= 0;
  const bool u6list = u6classic && !u6map && !u6_route_row && !u6typed; // the list's Enter
  const bool u6keep = u6list && u6sv->u6_take_row_keep(); // W6-1a-2a: a returned key's EBB6[B6B3] writes no pick word
  cast_buffer_str[cast_buffer_len]='\0';
  sint16 u6found = -1;
  if(u6typed && !u6map && !u6_route_row)
	  u6found = u6_typed_spell();
  else if(u6list)
	  u6found = u6sv->u6_enter(); // [U6 orig] plan 109i-42 §187: the search 0x16F8A; a miss ends Cast at 0x25A7F
  if(((u6typed && !u6map && !u6_route_row) || u6list) && u6found < 0)
  {
	  event->u6_cast_0492 = 1; // [U6 orig] PB-4b-5b: 15F18.c 37 / the list's Enter (16399.c 444-445)
	  if(u6typed)
	  {
		  event->u6_set_pick(-1, -1); // [U6 orig] §220o: the typed Enter writes B6AF / B6B1 = -1, found (0x16949) or not (0x1695F)
		  event->scroll->display_string("\nThat spell is not in thy spellbook!\n\n");
	  }
	  event->scroll->display_string("nothing\n");
	  u6vm->u6_ebab_later = u6vm->u6_cast_list;
	  u6vm->close_spell_mode();
	  u6vm->u6_ebab_later = false;
	  u6vm->u6_cast_ebab = NULL;
	  return false;
  }
  u6vm->close_spell_mode();
  // [U6 orig] plan 109 §513 W6-1a-2a: a Cast that runs no spell (any return below without a script) has only the first
  // restore - EBAB is dropped then, so no later script restores it
  struct U6EbabEnd { ScriptThread **ms; ~U6EbabEnd() { if(*ms == NULL) Game::get_game()->get_view_manager()->u6_cast_ebab = NULL; } } u6_ebab_end = { &magic_script };

  DEBUG(0,LEVEL_DEBUGGING,"Trying to cast '%s'\n",cast_buffer_str);
  /* decode the invocation */
  // FIXME? original allows random order of syllables, do we want that?
  // easy enough to sort invocations, but would somewhat limit custom spells  
  uint16 index;

  if(u6map)
  {
	  index = spellbook_obj ? spellbook_obj->quality : (spellbook2_obj ? spellbook2_obj->quality : 256);
	  if(index < 256 && spell[index] == NULL)
		  index = 256; // an undefined cursor spell (the original would index its tables) - nuvie's refusal, a boundary
	  if(getenv("U6_OBJLIST_TRACE"))
		  fprintf(stderr, "U6OBJLIST map cast: the cursor's spell %d (typed %d)\n", (int)index, (int)cast_buffer_len);
  }
  else if(u6_route_row)
  {
    // [U6 orig] 0x15C9F / 0x25ABC: a row press selects EBB6[B6B3] even with letters pending and keeps 0492.
    if(!u6sv->u6_take_row_keep()) // A returned key's EBB6[B6B3] keeps the pick words.
      event->u6_set_pick(-1, -1);
    index = row_spell < 256 ? (uint16)row_spell : 256;
  }
  else if(u6typed)
  {
	  event->u6_cast_0492 = 1; // [U6 orig] PB-4b-5b: 15F18.c 37 (the typed Enter with letters; without: 16399.c 183 - the list branch below)
	  event->u6_set_pick(-1, -1); // [U6 orig] §220o: the typed Enter writes B6AF / B6B1 = -1, found (0x16949) or not (0x1695F)
	  sint16 found = u6found;
	  event->scroll->display_string("\n"); // [U6 orig] ds:05B4
	  // 0x168E2-0x1694C: q into both books, 0x213E1, 0x21833, q looked for in EBB6 (the classic list; SpellViewGump: q)
	  if(u6classic)
		  found = u6sv->u6_enter(found);
	  if(found < 0)
	  {
		  event->scroll->display_string("nothing\n");
		  return false;
	  }
	  index = (uint16)found;
  }
  else if(cast_buffer_len != 0)
  {
	  for (index=0;index<256;index++)
	  {
	    	  if (spell[index]==NULL) {
		   	  continue;
		  }
		  if (!strcmp(spell[index]->invocation,cast_buffer_str)) {
			  break;
		  }
	  }
  }
  else
  {
	  sint16 view_spell = Game::get_game()->get_view_manager()->get_spell_view()->get_selected_spell();
	  if(u6list)
	  {
	    event->u6_cast_0492 = 1; // [U6 orig] PB-4b-5b: the list's Enter (16399.c 444-445)
	    view_spell = u6found;
	    if(!u6keep) // [U6 orig] §220o: the list's Enter (0x1702C) writes B6AF / B6B1 = -1
	      event->u6_set_pick(-1, -1);
	  }
	  if(view_spell < 256 && view_spell != -1)
		  index = (uint16)view_spell;
	  else
		  index = 256;
  }

  if (index>=256) {
    DEBUG(0,LEVEL_DEBUGGING,"didn't find spell in spell list\n");
    event->scroll->display_string("\nThat spell is not in thy spellbook!\n"); 
    return false;
  }
//20110701 Pieter Luteijn: add an assert(spell[index]) to be sure it's not NULL?
  if(u6typed)
  {
    // [U6 orig] 0x25AC9-0x25AED: pending letters print "(%s)"; only typed Enter added the 0x15F18 newline.
    event->scroll->display_string("(");
    event->scroll->display_string(U6ObjListBridge::get()->spell_text(index, spell[index]->name));
    event->scroll->display_string(")\n");
    if(u6_route_row)
      clear_cast_buffer();
  }
  else if(cast_buffer_len != 0)
  {
    event->scroll->display_string("\n(");
    event->scroll->display_string(U6ObjListBridge::get()->spell_text(index, spell[index]->name));
    event->scroll->display_string(")\n");;
  }
  else
  {
    event->scroll->display_string(U6ObjListBridge::get()->spell_text(index, spell[index]->name));
    event->scroll->display_string("\n\"");
    display_spell_incantation(index);
    event->scroll->display_string("\"\n");
  }

  // [U6 orig] plan 109i-42 §186 / §188: 0x25BDF-0x25C13 - the chosen spell (from the list or typed: both leave B6AF /
  // B6B1 = -1 so [bp-4] = 0, 0x16943) is written into both books (EB96 / EB98) before the level / magic / reagent tests
  const bool u6cast = Game::get_game()->get_game_type()==NUVIE_GAME_U6;
  // [U6 orig] PB-4b-5b: 0492 at 0x25495 (259E6.c 104) - 0 for an icon Cast from the idle focus 0 whose spell came by a row press,
  // a returned key or a map press, with no 0492 write in the list (24235.c 60-62: Pickpocket's object read then starts with no
  // cursor; the victim read in between restores 0492, 24235.c 26-31)
  const bool u6f0 = u6cast && event->u6_cast_icon && event->u6_cast_0492 == 0 && (u6map || u6_route_row);
  if(u6cast && !u6map) // §190: a map press ([bp-4] = 1) writes neither book
  {
    u6_book_quality(spellbook_obj, (uint8)index);
    u6_book_quality(spellbook2_obj, (uint8)index);
  }

  if(resolved_spell)
    *resolved_spell = index; // use only if cast succeeds, including unlimited casting
  if(Game::get_game()->has_unlimited_casting())
  {
    u6_cast_f0_staged = u6f0; u6_cast_read_staged = u6f0 && !u6map; u6_given_staged = u6map;
    return cast_spell_directly(index);
  }

  /* debug block */
  DEBUG(0,LEVEL_DEBUGGING,"matched spell #%d\n",index);
  DEBUG(0,LEVEL_DEBUGGING,"name: %s\n",spell[index]->name);
  DEBUG(0,LEVEL_DEBUGGING,"reagents: ");
  const char *comma="";
  for (uint8 shift=0;shift<8;shift++) 
  {
    if (1<<shift&spell[index]->reagents) {
      DEBUG(1,LEVEL_DEBUGGING,"%s%s",comma,reagent[shift]);
      comma=", ";
    }
  }
  DEBUG(1,LEVEL_DEBUGGING,"\n");
  //DEBUG(0,LEVEL_DEBUGGING,"script: %s\n",spell[index]->script);
  /* end debug block */


  if(Game::get_game()->user_paused())//event->mode == WAIT_MODE)
    return false;
  
  // book(s) equipped? Maybe should check all locations?
  Actor *caster=event->player->get_actor();
  // [U6 orig] plan 109i-42 §186: the original casts only what its list (0x213E1 of EB96 / EB98) holds; nuvie looked for any
  // nested 0x3A in the ARM / ARM_2 books. The list's books and bitmap here (no quality-0 init: the list was made)
  if(u6cast)
  {
    uint16 bits[8];
    if(spellbook_obj == NULL)
    {
      event->scroll->display_string("\nNo spellbook is readied.\n");
      return false;
    }
    if(!u6_spell_bits(spellbook_obj, spellbook2_obj, bits, false))
    {
      event->scroll->display_string("\nNo spells in the spellbook!\n"); // [U6 orig] ds:1683
      return false;
    }
    if(!u6_spell_bit(bits, (uint8)index))
    {
      event->scroll->display_string("\nThat spell is not in thy spellbook!\n");
      return false;
    }
  }
  else
  {
  Obj *right=caster->inventory_get_readied_object(ACTOR_ARM); 
  Obj *left=caster->inventory_get_readied_object(ACTOR_ARM_2); 
  uint8 books=0;
  if (right!=NULL && right->obj_n==OBJ_U6_SPELLBOOK) { books+=1; }; 
  if (left!=NULL && left->obj_n==OBJ_U6_SPELLBOOK) { books+=2; }; 
  
  if(right && right->obj_n != OBJ_U6_SPELLBOOK)
    right = NULL;
  if(left && left->obj_n !=  OBJ_U6_SPELLBOOK)
    left = NULL;
  
  if(right == NULL && left == NULL)
  { 
    event->scroll->display_string("\nNo spellbook is readied.\n"); 
    return false;
  }

  // any spells available?
  uint32 spells=0;
  if ((books&1) && right->container) // hmm, relying on shortcut logic here.
  {
    spells=right->container->count();
  }
  if ((books&2) && left->container) 
  {
    spells+=left->container->count();
  }
  if (!spells)
  {
    event->scroll->display_string("\nNo spells in the spellbook!\n"); // [U6 orig] ds:1683
    return false;
  }
  
  // spell (or catch all spell 255) in (one of the) book(s)? 
  if(spellbook_has_spell(right,index) == false && spellbook_has_spell(left,index) == false) 
  {
    event->scroll->display_string("\nThat spell is not in thy spellbook!\n"); 
    return false;
  }
  }

  // [U6 orig] 0x259E6: circle = spell/16 + 1; level (ds:8E4C) < circle -> failure sfx (0x0D) +
  // [U6 orig] "\n\nYour level is not high enough.\n" (ds:16B3); else magic (ds:9AF5) < circle -> sfx +
  // [U6 orig] "\n\nNot enough magic points.\n" (ds:16D5); else no castable reagent set -> sfx +
  // [U6 orig] "\n\nNo Reagents.\n" (ds:16F1); then reagents consumed, magic -= circle,
  // [U6 orig] mpts -= circle*3 + 10, spell routine 0x25495. Same order and arithmetic here.
  // level of caster sufficient
  uint8 spell_level=MIN(8,(index/16)+1);
  if (caster->get_level()<spell_level)
  {
    event->scroll->display_string("\nYour level is not high enough.\n");
    Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_FAILURE);
    return false;
  }

  // enough Magic Points available
  if (caster->get_magic()<spell_level)
  {
    event->scroll->display_string("\nNot enough magic points.\n");
    Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_FAILURE);
    return false;
  }

  
  // reagents available
  // [U6 orig] plan 109i-42 §263 (S7e C4): Cast 0x259E6:94 - (EBBE[cell] & 0x7f) == 0 -> "No Reagents"; the Enter redraws the
  // page first (16399:202), so EBBE is 0x216F9's value now: min(99, 0x2137E of each reagent) as a byte
  bool u6q = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active() && caster;
  if (u6q)
  {
    int lo = 99, q = 0;
    for (uint8 shift=0;shift<8;shift++)
      if ((1<<shift&spell[index]->reagents) && U6ObjListBridge::get()->q_reagent(caster->get_actor_num(), obj_n_reagent[shift], q) && q < lo)
        lo = q;
    if (spell[index]->reagents != 0 && (((uint8)lo) & 0x7f) == 0)
    {
      event->scroll->display_string("\nNo Reagents.\n");
      Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_FAILURE);
      return false;
    }
  }
  for (uint8 shift=0;shift<8 && !u6q;shift++) 
  {
    if (1<<shift&spell[index]->reagents) {
      if (!caster->inventory_has_object(obj_n_reagent[shift],0,false))
      {
	DEBUG(0,LEVEL_DEBUGGING,"Didn't have %s\n",reagent[shift]);
	event->scroll->display_string("\nNo Reagents.\n");
	Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_FAILURE);
	return false;
      }
      DEBUG(0,LEVEL_DEBUGGING,"Ok, has %s\n",reagent[shift]);
    }
  }
    
  // [U6 orig] no further prerequisites in the original Cast path (no luck roll); verified 2026-10-08.
  
  const bool u6=Game::get_game()->get_game_type()==NUVIE_GAME_U6;
  U6ObjListBridge *bridge=U6ObjListBridge::get();
  const unsigned generation=bridge->generation();const bool active=bridge->active();
  const auto cost_ok = [&]() -> bool {
    if(!u6) return true;
    if(bridge->effects_frame_refused() || generation!=bridge->generation() || (active && !bridge->active()))
    { bridge->effects_note_refused();u6_refused=true;return false; }
    return true;
  };
  // [U6 orig] 25C9E..25CCA: reagents -> mana -> movement points -> spell.
  // A refused nested effect preserves every cost already applied in that prefix.
  if(!u6) caster->set_magic(caster->get_magic()-spell_level);
  
  for (uint8 shift=0;shift<8;shift++) 
  {
    if (1<<shift&spell[index]->reagents)
    {
      // [U6 orig] plan 109 §513 PB-4b-5c-3b-2b-2r: 0x217AF -> 0x1B8B8 on the model (nuvie's own removal of a stack's last unit
      // stopped the shadow and lost the spell). -1: the model stopped there - nothing spent twice, cost_ok refuses
      if(u6 && bridge->cast_reagent(caster, obj_n_reagent[shift]) != 0)
      {
        if(!cost_ok()) return false;
        continue;
      }
      // FIXME Although we just checked, maybe something is messed up, so we
      // should probably check that we're not passing NULL to delete_obj
      caster->inventory_del_object(obj_n_reagent[shift],1,0);
      if(!cost_ok()) return false;
    }
  }
  
  if(u6)
  {
    // [U6 orig] plan 114c: 0x21827, but for spell 7: the target given in the list (B6B3 its record) - a row's own byte needs nothing
    const bool drv = u6map && index != 7 && active && bridge->ebbe_dec(event->u6_pick_rec);
    caster->set_magic(caster->get_magic()-spell_level);
    bool paid=Game::get_game()->get_script()->call_actor_subtract_movement_points(caster,spell_level * 3 + 10);
    if(!paid) { bridge->effects_note_refused();u6_refused=true;return false; }
    if(!cost_ok()) return false;
    if(drv) bridge->driver_dies(false);
  }
  u6_cast_f0_staged = u6f0; u6_cast_read_staged = u6f0 && !u6map; u6_given_staged = u6map;
  if(!cast_spell_directly(index)) return false;

  if(!u6) event->player->subtract_movement_points(spell_level * 3 + 10);

  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5d-3b: a number n naming no spell (Enchant's EBB6[B6B3], gaps/109i42): 0x249D0 / 0x32C12 print
 * the words ds:[BF0 + 2 * (c - 0x41)] of the bytes c at ds:AF0[n]. Below 0x80 the entry is the empty string: c = 0 is "", and
 * the loop from its second byte reads the next string, "WO". Past the table (129 entries): the syllables' own pointers and what
 * follows them as letters, the seven values the modelled list memory can give. All from the exe's constant data.
 * NULL: not known */
const char *Magic::u6_odd_words(uint8 n)
{
	if(U6ObjListBridge::get()->syllables_altered(n >= 0x80)) // plan 113s S3c-6: ds:[BF0 + ..] goes on into the spells' names at C24
	{
		U6ObjListBridge::get()->stop("the words of a number without a spell while a syllable or a spell's name is altered (not translated)");
		return NULL;
	}
	switch(n)
	{
		case 0x8A : return "Kal Heal Magic Arrow";
		case 0x91 : return "Rel  Magic Arrow";
		case 0xAA : return "In Reappear  Unlock Magic Heal   Untrap  Sleep Reappear";
		case 0xED : return "Flam Magic Arrow Heal Poison   Wis  Reappear Light";
		case 0xEE : return "Hur Heal  Magic Arrow  Sanct Vanish Sleep Unlock Magic Poison";
		case 0xFA : return "Corp  Heal  Reappear  Bet Sleep Magic Arrow Vanish";
		case 0xFE : return "Grav Heal Vanish   Tym Unlock Magic Heal   Magic Arrow";
	}
	return n < 0x80 ? " Wis Ort" : NULL;
}

/* [U6 orig] PB-4b-5c-5d-3b-2: Detect Magic 0x232B1 names a charge by the string near ds:[C24 + 2n], n unbounded: "" for every number
 * below 0x80 without a spell; past the spells' names the reagents' table and what follows as pointers. 0x8A: ds:0041, the C library's
 * message tail up to the int 0 vector it saved at ds:0074 (60 CA 00 F0 in the reference environment: 0x17A13 uses the '`' up on the
 * next character, CA = the rune glyph 'J'). 0x91: ds:6082, the quantity words from record 2255 on, live. As nuvie's scroll shows it
 * ('<' / '>': the runic font); false: not known */
bool Magic::u6_odd_name(uint8 n, std::string &name)
{
	name.clear();
	switch(n)
	{
		case 0x80 : name = "mandrake root"; return true;   // (nuvie has a spell of this number)
		case 0x8A : name = "nment\r\nDivide error\r\nAbnormal program termination\r\n<J>"; return true;
		case 0xAA :
		case 0xFA :
		case 0xFE : name = "est"; return true;
		case 0xED : name = "ast"; return true;
		case 0xEE : return true;
		case 0x91 :
		{
			U6ObjListBridge *bridge = U6ObjListBridge::get();
			const int first = 2255;
			for(int k = 0; bridge->active() && k < 2 * (U6ObjList::N - first); k++)
			{
				const int c = (bridge->model().qty[first + k / 2] >> (k & 1 ? 8 : 0)) & 0xFF, g = c & 0x7F;
				if(c == 0)
					return true;
				// the markers of 0x17A13 (c) or of nuvie's scroll (either), and what the runic font's own tokens cannot hold
				if(strchr("#$%&*/<>@\\^`\t", g) || (c != g && (g == '\n' || g == ' ')))
					break;                               // (strchr finds g == 0, the byte 0x80, too)
				if(c == g) name += (char)c;
				else { name += '<'; name += (char)g; name += '>'; }
			}
			name.clear();
			if(getenv("U6_OBJLIST_TRACE"))
				fprintf(stderr, "U6OBJLIST stop: Detect Magic's name at ds:6082 not known (PB-4b-5c-5d-3b-2, recorded)\n");
			return false;
		}
	}
	return n < 0x80 && Game::get_game()->get_magic()->get_spell(n) == NULL;
}

// [U6 orig] the word ds:[BF0 + 2k] as it is now (plan 113s S3c-6) and the space behind it
std::string Magic::u6_syllable(int k)
{
	const std::string s(syllable[k]);
	return U6ObjListBridge::get()->syllable_text(k, s.substr(0, s.length() - 1).c_str()) + " ";
}

void Magic::display_spell_incantation(uint8 index)
{
	if(spell[index] == NULL)
	{
		const char *odd = u6_odd_words(index);
		if(odd) event->scroll->display_string(odd);
		return;
	}
	string incantation_str;
	for(uint8 i=0; spell[index]->invocation[i] != '\0'; i++)
		incantation_str += u6_syllable(spell[index]->invocation[i] - SDLK_a);

	incantation_str.erase(incantation_str.size() - 1); // get rid of extra space at the end
	event->scroll->display_string(incantation_str);
}

void Magic::show_spell_description(uint8 index)
{
	if(event->scroll->u6_window_style())
		event->scroll->display_string("\n\n"); // [U6 orig] plan 128: 0x307D8, ds:1D7D before the name
	event->scroll->display_string(U6ObjListBridge::get()->spell_text(index, spell[index]->name));
	event->scroll->display_string("-");
	display_spell_incantation(index);
	display_ingredients(index);
}

void Magic::display_ingredients(uint8 index)
{
	const bool win = event->scroll->u6_window_style(); // [U6 orig] plan 128: ds:1E91 / 1EA1 / 1EA7, no blank line of its own at the end
	event->scroll->display_string(win ? "\nIngredients: \n" : "\nIngredients:\n");
	if(spell[index]->reagents == 0)
	{
		event->scroll->display_string(win ? "None\n" : "None\n\n");
		return;
	}
	string list;
	for (uint8 shift=0;shift<8;shift++) 
	{
		if (1<<shift&spell[index]->reagents) {
			list += " ";
			list += reagent[shift];
			list += "\n";
		}
	}
	if(!win)
		list += "\n";
	event->scroll->set_discard_whitespace(false);
	event->scroll->display_string(list);
	event->scroll->set_discard_whitespace(true);
}

void Magic::detach_u6_timer()
{
    if(u6_script_timer) { u6_script_timer->clear_target();u6_script_timer=NULL; }
}

bool Magic::check_u6_resume()
{
    const bool keeps = u6_read_keeps;
    u6_read_keeps = false;
    if(magic_script && !magic_script->check_u6_magic_guard())
        return process_script_return(NUVIE_SCRIPT_REFUSED);
    if(keeps)
    {
        Game::get_game()->get_map_window()->u6_cross = u6_cross_kept; // (the cell stays where the read left it)
    }
    return !u6_refused;
}

bool Magic::cast_spell_directly(uint8 spell_num)
{
    const bool u6=Game::get_game()->get_game_type()==NUVIE_GAME_U6;
    if(u6)
    {
        detach_u6_timer();
        event->u6_tk_reset(); // discard the replaced spell's target
        if(magic_script) { magic_script->discard_u6_magic();delete magic_script;magic_script=NULL; }
        u6_refused=false;
        // plan 109i-42 §180: the replaced script's staff charge is forgotten; this cast takes the one the Use staged
        u6_staff_cur=u6_staff_staged; u6_staff_staged.set=false;
        u6_cast_f0_cur=u6_cast_f0_staged; u6_cast_f0_staged=false; u6_given_cur=u6_given_staged; u6_given_staged=false; // PB-4b-5b (a staff's Use: false)
        // [U6 orig] PB-4b-5c-1: 223BC.c 32-37 / 24235.c 26-31 read the target through 0x17099 with no 0492 write - at 0492 0 no cursor
        // (a staff: 32BC7.c 27-31 0x25495(0, spell); a Cast's map route passes param_1 1 and reads nothing)
        u6_spell_read=(u6_cast_read_staged || (u6_staff_cur.set && u6_staff_cur.focus0)) ? 1 : 0; u6_cast_read_staged=false;
    }
	string lua = u6 ? "return run_magic_script(\"" : "run_magic_script(\"";
	if(spell[spell_num] != NULL)
	{
		lua += spell[spell_num]->invocation;
		lua += "\")";
	}
	else // [U6 orig] PB-4b-5c-5d-3b: 0x25495 sends a number without a spell straight to its common end 0x259D6 (magic_cast_spell's tail)
	{
		if(!u6) return false;
		lua = "return magic_cast_spell(" + std::to_string((int)spell_num) + ", nil, nil)";
	}

	magic_script = Game::get_game()->get_script()->new_thread_from_string(lua.c_str());

	if(magic_script)
    {
        if(u6)
        {
            magic_script->enable_u6_magic_guard();
            // [U6 orig] plan 128: the key C puts the cell to the centre (0x13E46), the icon keeps the last one
            MapWindow *map = Game::get_game()->get_map_window();
            // (a staff's Use: as its own read left it; a target given by a press in the list: the read's focus and cell)
            u6_read_keeps = false;
            if(!u6_staff_cur.set)
            {
                map->u6_cross = !Game::get_game()->is_new_style() && event->get_mode() == CAST_MODE && event->u6_cast_0492 == 1;
                map->u6_cross_cx = map->u6_cross_cy = 5;
                if(event->u6_cast_icon) map->u6_cursor_cell(map->u6_cross_cx, map->u6_cross_cy);
                if(u6_given_cur) { map->u6_cross_cx = event->u6_cast_cx; map->u6_cross_cy = event->u6_cast_cy; }
            }
        }
		bool good=process_script_return(magic_script->start());
        return u6 ? good : true;
    }
    u6_staff_cur.set=false; u6_cast_f0_cur=false; u6_given_cur=false; u6_spell_read=0;
    return false;
}

bool Magic::u6_location_spell(uint8 spell_num)
{
	return is_waiting_for_location() && !u6_refused && magic_script->u6_location_spell(spell_num);
}

bool Magic::u6_tk_current(lua_State *caller)
{
	return is_waiting_for_location() && !u6_refused && magic_script->u6_tk_current(caller);
}

bool Magic::resume(MapCoord location, int u6_tk_rec)
{
	if(!check_u6_resume()) return false;
	if(magic_script)
	{
		ScriptThread *owner = magic_script;
		uint8 ret = owner->resume_with_location(location, u6_tk_rec);
		if(u6_tk_rec != -2 && magic_script != owner) return false;
		bool good=process_script_return(ret);
		return Game::get_game()->get_game_type()==NUVIE_GAME_U6 ? good : true;
	}

	return true;
}

bool Magic::resume(uint8 dir)
{
	if(!check_u6_resume()) return false;
	if(magic_script)
	{
		bool good=process_script_return(magic_script->resume_with_direction(dir));
		return Game::get_game()->get_game_type()==NUVIE_GAME_U6 ? good : true;
	}

	return true;
}

bool Magic::resume_with_spell_num(uint8 spell_num)
{
	if(!check_u6_resume()) return false;
	if(magic_script)
	{
		bool good=process_script_return(magic_script->resume_with_spell_num(spell_num));
		return Game::get_game()->get_game_type()==NUVIE_GAME_U6 ? good : true;
	}

	return true;
}

bool Magic::resume(Obj *obj)
{
	if(!check_u6_resume()) return false;
	if(magic_script)
	{
		bool good=process_script_return(magic_script->resume_with_obj(obj));
		return Game::get_game()->get_game_type()==NUVIE_GAME_U6 ? good : true;
	}

	return true;
}

bool Magic::resume()
{
	if(!check_u6_resume()) return false;
	if(magic_script)
	{
		// [U6 orig] 0x23EB7: a missing coordinate ends only this Telekinesis.
		ScriptThread *owner = magic_script;
		const bool tk = u6_tk_current();
		uint8 ret = owner->resume_with_nil();
		if(tk && magic_script != owner) return false;
		bool good=process_script_return(ret);
		return Game::get_game()->get_game_type()==NUVIE_GAME_U6 ? good : true;
	}

	return true;
}

/* [U6 orig] plan 109i-42 §180: 0x32C89-0x32C9A - after 0x25495 returned, 0x1B8B8(spell << 8 | 1, 0x150, staff) on the
 * record the Use found (U6ObjListBridge::staff_charge_use). A Use started without the shadow takes nuvie's first charge of
 * that quality, once the staff is still in its holder's inventory (a conservative check, the original keeps the index). */
void Magic::u6_staff_finish(const U6Staff &s)
{
  U6ObjListBridge *bridge=U6ObjListBridge::get();
  if(s.rec >= 0)
  {
    if(bridge->active()) bridge->staff_charge_use(s.staff,s.rec,s.spell);
    return;
  }
  if(s.spell >= 0x80) return; // [U6 orig] 0x1B8D6 sar: the number is negative there, no stored quality equals it - the charge stays
  if(!s.holder) return;
  U6LList *inv=s.holder->get_inventory_list();
  bool held=false;
  for(U6Link *l=inv ? inv->start() : NULL; l && !held; l=l->next) held = l->data == s.staff;
  if(!held) return;
  Obj *charge=s.staff->find_in_container(OBJ_U6_CHARGE,s.spell,OBJ_MATCH_QUALITY);
  if(!charge) return;
  Game::get_game()->get_obj_manager()->unlink_from_engine(charge);
  delete_obj(charge);
}

bool Magic::spellbook_has_spell(Obj *book, uint8 spell_index)
{
  if(!book)
    return false;
  
  if(book->find_in_container(OBJ_U6_SPELL, MAGIC_ALL_SPELLS, OBJ_MATCH_QUALITY) ||
     book->find_in_container(OBJ_U6_SPELL, spell_index, OBJ_MATCH_QUALITY))
  {
    return true;
  }
  
  return false;
}

/* [U6 orig] plan 109 §513 W6-1a-2a: after the spell (0x25495) 0x259E6 restores EBAB again (259E6.c 108-112) */
void Magic::u6_cast_end()
{
  ViewManager *vm = Game::get_game()->get_view_manager();
  if(vm->u6_cast_ebab == NULL)
    return;
  if(U6ObjListBridge::get()->take_033a()) // [U6 orig] plan 125: 0x25CDE + 1, 0x13A67 takes it all (Help's 0x18B26)
    vm->u6_set_033a();
  vm->u6_restore_ebab();
  vm->u6_cast_ebab = NULL;
}

bool Magic::process_script_return(uint8 ret)
{
  if(Game::get_game()->get_game_type()==NUVIE_GAME_U6 && ret!=NUVIE_SCRIPT_ADVANCE_GAME_TIME && ret!=NUVIE_SCRIPT_TALK_TO_ACTOR)
  {
    MapWindow *map = Game::get_game()->get_map_window();
    u6_cross_kept = map->u6_cross;
    map->u6_cross = false;
  }
  if(ret==NUVIE_SCRIPT_REFUSED)
  {
    event->u6_tk_reset();
    { // (PB-4b-5c-5d-3d: Enchant's list left on screen - away with it, as before)
      ViewManager *vm = Game::get_game()->get_view_manager();
      if(vm->get_spell_view() && vm->get_spell_view()->u6_is_kept() && vm->get_current_view() == (View *)vm->get_spell_view())
        vm->set_inventory_mode();
      vm->u6_cast_ebab = NULL; // (W6-1a-2a: nuvie's refusal stop - no restore, recorded)
    }
    u6_staff_cur.set=false; u6_cast_f0_cur=false; u6_given_cur=false; u6_spell_read=0; // a refused spell's suffix does not run (plan 109i-42 §180)
    detach_u6_timer();delete magic_script;magic_script=NULL;
    state=MAGIC_STATE_READY;u6_refused=true;return false;
  }
  if(Game::get_game()->get_game_type()==NUVIE_GAME_U6 && ret!=NUVIE_SCRIPT_ADVANCE_GAME_TIME)
    detach_u6_timer();
  Game::get_game()->get_view_manager()->close_all_gumps();
  if(ret == NUVIE_SCRIPT_ERROR)
  {
    u6_staff_cur.set=false; u6_cast_f0_cur=false; u6_given_cur=false; u6_spell_read=0;
    delete magic_script; magic_script = NULL;
    u6_cast_end();
    return false;
  }
  
  uint32 nturns; uint8 *cb_msgid;
  switch(ret)
  {
    case NUVIE_SCRIPT_FINISHED : delete magic_script; magic_script = NULL; state = MAGIC_STATE_READY;
      u6_cast_f0_cur=false; u6_given_cur=false; u6_spell_read=0;
      if(u6_staff_cur.set) { U6Staff s=u6_staff_cur; u6_staff_cur.set=false; u6_staff_finish(s); }
      u6_cast_end();
      break;
    case NUVIE_SCRIPT_GET_TARGET : state = MAGIC_STATE_ACQUIRE_TARGET;  break;
    case NUVIE_SCRIPT_GET_DIRECTION : state = MAGIC_STATE_ACQUIRE_DIRECTION;  break;
    case NUVIE_SCRIPT_GET_INV_OBJ : state = MAGIC_STATE_ACQUIRE_INV_OBJ;  break;
    case NUVIE_SCRIPT_GET_OBJ : state = MAGIC_STATE_ACQUIRE_OBJ;  break;
    case NUVIE_SCRIPT_GET_SPELL : state = MAGIC_STATE_ACQUIRE_SPELL;  break;

    case NUVIE_SCRIPT_ADVANCE_GAME_TIME : nturns = magic_script->get_data();
      DEBUG(0,LEVEL_DEBUGGING,"Magic: Advance %d turns\n",nturns);
      if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
      {
        detach_u6_timer();u6_script_timer=new GameTimedCallback(this,NULL,nturns);
      }
      else
      {
        cb_msgid = new uint8;
        *cb_msgid = NUVIE_SCRIPT_CB_ADV_GAME_TIME;
        new GameTimedCallback((CallBack *)this, cb_msgid, nturns);
      }
      break;

    case NUVIE_SCRIPT_TALK_TO_ACTOR : state = MAGIC_STATE_TALK_TO_ACTOR; break;

    default : DEBUG(0,LEVEL_WARNING,"Unknown ScriptThread return code!\n"); break;
  }
  
  return true;
}

Actor *Magic::get_actor_from_script()
{
	if(magic_script && (state == MAGIC_STATE_ACQUIRE_INV_OBJ || state == MAGIC_STATE_TALK_TO_ACTOR))
		return Game::get_game()->get_actor_manager()->get_actor((uint8)magic_script->get_data());

	return NULL;
}

uint16 Magic::callback(uint16 msg, CallBack *caller, void *data)
{
    // Timer callbacks can cause nested casts; forget the current timer before dispatch.
    if(caller==u6_script_timer) u6_script_timer=NULL;
    if(!check_u6_resume()) return 0;
    if(msg == CB_DATA_READY)
    {
        if(event->input.type != EVENTINPUT_KEY)
            return 0;
        SDL_Keycode sym = event->input.key;

        if(state == MAGIC_STATE_SELECT_SPELL) {
            if(sym>=SDLK_a && sym<=SDLK_z)
            {
                if(cast_buffer_len<4)
                { 
                	cast_mark[cast_buffer_len] = event->scroll->u6_mark();
                	cast_buffer_str[cast_buffer_len++]=sym;
                	event->scroll->display_string(u6_syllable(sym - SDLK_a));
                	return 1; // handled the event
                }
                return 1; // handled the event
            }
            else if(sym==SDLK_BACKSPACE)
            {
                if(cast_buffer_len>0)
                { 
                  	cast_buffer_len--; // back up a syllable FIXME, doesn't handle automatically inserted newlines, so we need to keep track more. (THAT SHOULD BE DONE BY MSGSCROLL)
                    // [U6 orig] plan 125: 0x16399 keeps the cell each syllable began at and goes back to it (a wrapped one too)
                    size_t len=u6_syllable(cast_buffer_str[cast_buffer_len]-SDLK_a).length();
                    if(event->scroll->u6_erase_to(cast_mark[cast_buffer_len]))
                    	len = 0;
                	while(len--) event->scroll->remove_char();
                    	event->scroll->Display(true);
                	return 1; // handled the event
                }
                return 1; // handled the event
            }
        } // MAGIC_STATE_SELECT_SPELL
        if(state == MAGIC_STATE_ACQUIRE_TARGET) {
            if(sym>=SDLK_1 && sym<=SDLK_9)
            {
                cast();//event->player->get_party()->get_actor(sym - 48-1));
                event->cancel_key_redirect();
                return 1; // handled the event
            } 
        }

        // We must handle all keys even those we may not want or else
        // we'll lose input focus, except for these three which end
        // Casting. (besides, not handling all keys means they go back
        // to global which could start another action)
        if(event->input.action_key_type != DO_ACTION_KEY && event->input.action_key_type != CANCEL_ACTION_KEY)
            return 1;

        return 0;
    }
    else if(magic_script)
    {
        switch(msg)
        {
            case NUVIE_SCRIPT_GET_TARGET : process_script_return(magic_script->resume_with_location(MapCoord(200,200,0))); //FIXME need to get real loc.
                break;
            case NUVIE_SCRIPT_GET_DIRECTION : process_script_return(magic_script->resume_with_direction(NUVIE_DIR_N)); //FIXME need to get real dir.
                break;
        }
    }
  
  return 1;
}
