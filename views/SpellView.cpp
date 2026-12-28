/*
 *  SpellView.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Sun Jun 19 2011.
 *  Copyright (c) 2011. All rights reserved.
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
#include "nuvieDefs.h"

#include "Screen.h"
#include "U6LList.h"
#include "U6misc.h"
#include "U6Bmp.h"
#include "GUI.h"
#include "GUI_button.h"
#include "DollWidget.h"
#include "InventoryWidget.h"
#include "SpellView.h"
#include "Party.h"
#include "Font.h"
#include "LangText.h"
#include "U6DrvBlock.h"
#include "Actor.h"
#include "Event.h"
#include "MapWindow.h"
#include "MsgScroll.h"
#include "UseCode.h"
#include "ViewManager.h"
#include "InventoryView.h"
#include "Script.h"
#include "U6ObjListBridge.h"
#include "U6objects.h"
#include "Magic.h"
#include "Keys.h"

static const char circle_num_tbl[][8] = {"1ST", "2ND", "3RD", "4TH", "5TH", "6TH", "7TH", "8TH"};
static const int obj_n_reagent[8]={OBJ_U6_MANDRAKE_ROOT, OBJ_U6_NIGHTSHADE, OBJ_U6_BLACK_PEARL, OBJ_U6_BLOOD_MOSS, OBJ_U6_SPIDER_SILK, OBJ_U6_GARLIC, OBJ_U6_GINSENG, OBJ_U6_SULFUROUS_ASH};

#define NEWMAGIC_BMP_W 144
#define NEWMAGIC_BMP_H 82

SpellView::SpellView(Configuration *cfg) : DraggableView(cfg)
{
	spell_container = NULL; spell_container2 = NULL; background = NULL;
	for(int i = 0; i < 8; i++) { u6_bits[i] = 0; u6_pbits[i] = 0; u6_ebb6[i] = 0; }
	u6_ebb1 = 0xFF; u6_ebaa = 0; u6_ebb3 = 0; u6_tgt[0] = u6_tgt[1] = u6_tgt[2] = u6_tgt[3] = 0xFF; u6_page_circle = -1; u6_row_spell = -1; u6_map_cast = false;
	level = 1; all_spells_mode = false;
	spell_num = 0; event_mode = false;
	num_spells_per_page = 8; caster = NULL;
}

SpellView::~SpellView()
{
	if(background)
	{
		delete background;
	}
}

bool SpellView::init(Screen *tmp_screen, void *view_manager, uint16 x, uint16 y, Font *f, Party *p, TileManager *tm, ObjManager *om)
{
 View::init(x,y,f,p,tm,om);

 SetRect(area.x, area.y, NEWMAGIC_BMP_W, NEWMAGIC_BMP_H+16);
 string filename;

 config_get_path(config,"newmagic.bmp",filename);
 background = new U6Bmp();
 if(background->load(filename) == false)
	 return false;

 add_command_icons(tmp_screen, view_manager);

 return true;
}


void SpellView::PlaceOnScreen(Screen *s, GUI_DragManager *dm, int x, int y)
{
 GUI_Widget::PlaceOnScreen(s,dm,x,y);
}

void SpellView::set_spell_caster(Actor *actor, Obj *s_container, bool eventMode, Obj *second_container)
{
	caster = actor;
	spell_container = s_container;
	spell_container2 = second_container;
	event_mode = eventMode;
	u6_kept = false;
	// [U6 orig] plan 109i-42 §186: 0x213E1 when the list opens (Cast 0x259E6, Enchant 0x2496E, Look 0x30795 - one book):
	// the two books' union, the wildcard 0xFF of either, 10 spells a circle, the quality-0 books given their first spell
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		Magic::u6_spell_bits(spell_container, spell_container2, u6_bits, true);

	for(int shift=0;shift<8;shift++)
	{
		caster_reagents[shift] = caster->inventory_count_object(obj_n_reagent[shift]);
	}

	level = (spell_container->quality/16)+1;
	spell_num = spell_container->quality - (16 * level);


	if(Game::get_game()->has_unlimited_casting() || (Game::get_game()->get_game_type() != NUVIE_GAME_U6
	   && spell_container->find_in_container(OBJ_U6_SPELL, MAGIC_ALL_SPELLS, OBJ_MATCH_QUALITY)))
		all_spells_mode = true;
	else
		all_spells_mode = false;

	fill_cur_spell_list();
	// [U6 orig] plan 109i-42 §187: the page from the cursor (0x213E1's end), then drawn (0x21833)
	u6_row_spell = -1;
	// [U6 orig] 0x141E1 keeps the idle focus, C sets 3 at 0x13D85.
	Event *event = Game::get_game()->get_event();
	const bool key_cast = event->u6_key_cmd && event->get_mode() == CAST_MODE;
	u6_list_focus = !event_mode && (event->u6_cast_icon || key_cast) ? event->u6_cast_0492 : -1;
	if(u6_classic())
	{
		for(int i = 0; i < 8; i++)
			u6_pbits[i] = Game::get_game()->has_unlimited_casting() ? 0x3FF : u6_bits[i];
		u6_page_from_cursor();
		u6_draw_page();
	}
	update_buttons();
	Game::get_game()->set_mouse_pointer(1); // crosshairs
}

bool SpellView::u6_classic()
{
	return Game::get_game()->get_game_type() == NUVIE_GAME_U6;
}

/* [U6 orig] 0x215DB-0x21668: EBB1 = FF; for circles 0..EBB3/16 and bits 0..15 set in the bitmap, counting them: in EBB3's
 * circle the first one gives EBB1 the count; at EBB3 itself, when EBB1 + 8 <= its count, EBB1 += 8. EBB3 missing: the
 * circle's first page; an empty circle: FF. */
void SpellView::u6_page_from_cursor()
{
	uint8 q = spell_container->quality;
	u6_ebb3 = q;
	int circ = q / 16, count = 0;
	u6_ebb1 = 0xFF;
	if(circ >= 8)
	{
		if(getenv("U6_OBJLIST_TRACE"))
			fprintf(stderr, "U6OBJLIST spell page: cursor %x past circle 8 (the original reads past ds:EB9A) - unsupported, none\n", q);
		return;
	}
	for(int c = 0; c <= circ; c++)
		for(int b = 0; b < 16; b++)
		{
			if(!((u6_pbits[c] >> b) & 1))
				continue;
			if(c == circ)
			{
				if(u6_ebb1 == 0xFF)
					u6_ebb1 = (uint8)count;
				if(c * 16 + b == q)
				{
					if(u6_ebb1 + 8 <= count)
						u6_ebb1 += 8;
					break;
				}
			}
			count++;
		}
}

/* [U6 orig] 0x21833: EBAD..EBB0 = FF; the bits counted in order; before EBB1 only counted (the first circle, di = the
 * circle, the bit); from EBB1 on, the first circle met is the page's; up to 8 of it are drawn into EBB6 (the first one
 * sets EBAE = 2 when the circle has earlier entries, EBAD = di - EBAE (or di) in bytes when an earlier circle has
 * entries, EBAE = 1 when EBAD is set but EBAE is not); every later entry sets EBAF (2: the page's circle again, else 1)
 * and EBB0 (the first later circle). EBAA = the rows drawn; cells past them keep their old spells. */
void SpellView::u6_draw_page()
{
	if(u6_overdraw == 1)
		u6_overdraw = 2; // [U6 orig] W6-1a-2b-4a: 0x21833 clears x 0xB0..0x12F, y 0x0E..0x4F only (21833.c 34)
	int di = -1, prevb = -1, firstc = -1, pagec = -1, shown = 0, count = 0;
	u6_tgt[0] = u6_tgt[1] = u6_tgt[2] = u6_tgt[3] = 0xFF;
	for(int c = 0; c < 8; c++)
		for(int b = 0; b < 16; b++)
		{
			if(!((u6_pbits[c] >> b) & 1))
				continue;
			if(u6_ebb1 > count)
			{
				count++;
				if(firstc == -1)
					firstc = c;
				di = c;
				prevb = b;
				continue;
			}
			if(pagec == -1)
				pagec = c;
			if(shown < 8 && c == pagec)
			{
				if(c == di && b > prevb && shown == 0)
					u6_tgt[1] = 2;
				if(c > firstc && shown == 0)
					u6_tgt[0] = (uint8)((uint8)di - (u6_tgt[1] == 0xFF ? 0 : u6_tgt[1]));
				if(u6_tgt[0] != 0xFF && u6_tgt[1] == 0xFF)
					u6_tgt[1] = 1;
				u6_ebb6[shown] = (uint8)(c * 16 + b);
				di = c;
				prevb = b;
				shown++;
			}
			else
			{
				if(u6_tgt[2] == 0xFF && c == di && b > prevb)
					u6_tgt[2] = 2;
				if(u6_tgt[2] == 0xFF)
					u6_tgt[2] = 1;
				if(u6_tgt[3] == 0xFF && c > di)
					u6_tgt[3] = (uint8)c;
			}
		}
	u6_ebaa = (uint8)shown;
	u6_page_circle = (sint8)pagec;
	if(pagec >= 0)
		level = pagec + 1; // nuvie's level follows the drawn page
	update_display = true;
}

// [U6 orig] 0x1720B / 0x172B0 / 0x17311: the count of the bitmap's entries in circles before the given one
uint8 SpellView::u6_circle_start(uint8 circle)
{
	int count = 0;
	if(circle >= 8 && getenv("U6_OBJLIST_TRACE"))
		fprintf(stderr, "U6OBJLIST spell page: circle %d past ds:EB9A - unsupported, 8 words\n", circle);
	for(int c = 0; c < circle && c < 8; c++)
		for(int b = 0; b < 16; b++)
			if((u6_pbits[c] >> b) & 1)
				count++;
	return (uint8)count;
}

/* [U6 orig] 0xA3 (0x17299): EBAE = 2 -> EBB1 -= 8; else EBB1 = the start of circle EBAD, + 8 when the old EBB1 is more
 * than 8 past it. 0xA4 (0x17303): EBAF = 2 -> EBB1 += 8; else the start of circle EBB0. Then 0x17056: drawn, and for the
 * keyboard (ds:0496) the cursor = EBB6[0] (0x15FD1, both books); a button leaves the cursor. */
void SpellView::u6_page_key(bool next, bool move)
{
	if(!next)
	{
		if(u6_tgt[1] == 2)
			u6_ebb1 -= 8;
		else
		{
			uint8 old = u6_ebb1;
			u6_ebb1 = u6_circle_start(u6_tgt[0]);
			if((int)old - (int)u6_ebb1 > 8)
				u6_ebb1 += 8;
		}
	}
	else
	{
		if(u6_tgt[2] == 2)
			u6_ebb1 += 8;
		else
			u6_ebb1 = u6_circle_start(u6_tgt[3]);
	}
	u6_draw_page();
	if(move)
		set_cursor(u6_ebb6[0]);
}

/* [U6 orig] plan 109 §513 W6-1b-5a: 0xA2 0x1720B / 0xA5 0x1724F - EBB1 = the bitmap ds:EB9A's spells before circle EBAD
 * (0xA2) / EBB0 (0xA5) (the loop's `cmp ax, si; jz` stops at that circle), then 0x21833. (A target FF: the original counts
 * past EB9A's 8 words - W6-1b-5b; u6_circle_start stops at 8.) */
void SpellView::u6_circle_key(bool next)
{
	u6_ebb1 = u6_circle_start(next ? u6_tgt[3] : u6_tgt[0]);
	u6_draw_page();
}

// [U6 orig] plan 109 §513 4b-3o1: 0xA2 reads EBAD, 0xA5 EBB0; 0xA3 EBAD unless EBAE = 2, 0xA4 EBB0 unless EBAF = 2. With FF the
// count runs over the 255 words from ds:EB9A (EBB1 itself among them) - not modelled
bool SpellView::u6_page_no_target(uint16 c) const
{
	if((c == 0xA3 && u6_tgt[1] == 2) || (c == 0xA4 && u6_tgt[2] == 2))
		return false;
	return u6_tgt[c == 0xA2 || c == 0xA3 ? 0 : 3] >= 8;
}

// [U6 orig] 0x2178A: the cursor's place in all 8 cells of EBB6 (stale ones too), -1 none
sint8 SpellView::u6_find(uint8 q)
{
	for(int i = 0; i < 8; i++)
		if(u6_ebb6[i] == q)
			return (sint8)i;
	return -1;
}

/* [U6 orig] 0x16016 (key 0x80, ds:B6D9): right with EBAF != FF -> 0xA4, left with EBAE != FF -> 0xA3 (the cursor to the
 * new page's first); up: the cursor's cell (none: 0), 0 stays, else EBB6[cell - 1]; down: EBB6[cell + 1] when
 * EBAA - 1 > cell and cell < 7; the diagonals (Home / PgUp / End / PgDn) nothing. Up / down never leave the page. */
void SpellView::u6_dir_key(int dir)
{
	if(dir == 2 || dir == 6)
	{
		if(dir == 2 && u6_tgt[2] != 0xFF)
			u6_page_key(true, true);
		else if(dir == 6 && u6_tgt[1] != 0xFF)
			u6_page_key(false, true);
		return;
	}
	sint8 si = u6_find(spell_container->quality);
	if(si < 0)
		si = 0;
	if(dir == 0 && si != 0)
		set_cursor(u6_ebb6[si - 1]);
	else if(dir == 4 && (int)u6_ebaa - 1 > si && si < 7)
		set_cursor(u6_ebb6[si + 1]);
	update_display = true;
}

/* [U6 orig] the list's Enter (0x16F8A-0x17023 / 0x16855-0x16940): q = EB96's quality (EB98's without it), into both books,
 * 0x213E1 again (the quality-0 init too) and 0x21833, then q - the saved value, not the rebuilt EBB3 - looked for in the 8
 * cells of EBB6: -1 makes 0x259E6 print "nothing" (Enchant: "none", Look: no description). */
sint16 SpellView::u6_enter(sint16 saved)
{
	uint8 q = saved >= 0 ? (uint8)saved : spell_container ? spell_container->quality : (spell_container2 ? spell_container2->quality : 0);
	set_cursor(q);
	Magic::u6_spell_bits(spell_container, spell_container2, u6_bits, true);
	for(int i = 0; i < 8; i++)
		u6_pbits[i] = Game::get_game()->has_unlimited_casting() ? 0x3FF : u6_bits[i];
	u6_page_from_cursor();
	u6_draw_page();
	sint8 i = u6_find(q);
	// [U6 orig] plan 109i-42 §255 (S14 step 7): the Enter (0x16399:194-206 Cast, 455-470 the A1 Look too) writes
	// B6B3 = 0x2178A(q) - the cell, -1 none - and B6AF / B6B1 = FFFF after redrawing the page
	Game::get_game()->get_event()->u6_pick_rec = i;
	if(getenv("U6_OBJLIST_TRACE"))
		fprintf(stderr, "U6OBJLIST spell list enter: quality %x cell %d page %d rows %d\n", q, i, u6_ebb1, u6_ebaa);
	return i < 0 ? -1 : u6_ebb6[i];
}

void SpellView::Display(bool full_redraw)
{
 U6DrvBlock::Panel as_printed(update_display); // plan 115a
 const bool u6_od = u6_overdraw != 0 && Game::get_game()->get_game_type() == NUVIE_GAME_U6;
 if(full_redraw || update_display)
   {
    Game::get_game()->get_view_manager()->u6_fill_panel_margin(0x137); // [U6 orig] plan 109 §513 N12: 0x21671's fill before the book (21671.c 12)
    screen->fill(bg_color, area.x, area.y + NEWMAGIC_BMP_H, area.w, area.h - NEWMAGIC_BMP_H);

    screen->blit(area.x, area.y, background->get_data(), 8,  NEWMAGIC_BMP_W, NEWMAGIC_BMP_H, NEWMAGIC_BMP_W, true);
   }

 display_level_text();
 display_spell_list_text();

 DisplayChildren(full_redraw);
#if 1 // FIXME: This shouldn't need to be in the loop
 update_buttons(); // It doesn't seem to hurt speed though
 if(u6_od)
 { // [U6 orig] plan 109 §513 W6-1a-2b-4a: 0x1DF45's parts over the list - whole, or only outside 0x21833's clearing
   InventoryView *iv = Game::get_game()->get_view_manager()->get_inventory_view();
   if(iv && iv->u6_placed()) // (placed by u6_redraw_1df45_ungated)
   {
     const SDL_Rect ia = iv->GetRect(); // the panel's origin (0xB0, 8)
     if(u6_overdraw == 2)
     {
       SDL_Rect r = { (Sint16)ia.x, (Sint16)(ia.y + (0x0E - 0x08)), 0x12F - 0xB0 + 1, 0x4F - 0x0E + 1 };
       unsigned char *kept = screen->copy_area(&r);
       iv->u6_draw_1df45_parts();
       screen->restore_area(kept, &r);
     }
     else
       iv->u6_draw_1df45_parts();
     screen->update(ia.x, ia.y, ia.w, ia.h);
   }
 }
 screen->update(area.x, area.y, area.w, area.h);
#else
 if(full_redraw || update_display)
   {
    update_display = false;
    screen->update(area.x, area.y, area.w, area.h);
   }
#endif
 return;
}

uint8 SpellView::fill_cur_spell_list()
{
	Magic *m = Game::get_game()->get_magic();
	int j=0;
	for(int i=0;i<16;i++)
	{
		cur_spells[i] = -1;

		bool in_book = Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? Magic::u6_spell_bit(u6_bits, (uint8)((level-1)*16+i))
		               : spell_container->find_in_container(OBJ_U6_SPELL, (level-1)*16+i, OBJ_MATCH_QUALITY) != NULL;
		if(m->get_spell((level-1)*16+i) != NULL && (all_spells_mode || in_book))
			cur_spells[j++] = (level-1)*16+i;
	}

	return j;
}

sint8 SpellView::get_selected_index()
{
	for(uint8 i=0;i<16;i++)
	{
		if(cur_spells[i] == spell_container->quality)
		{
			return (sint8)i;
		}
	}

	return -1;
}

void SpellView::set_cursor(sint16 spell)
{
	// [U6 orig] 0x15FD1(q): EBB3 = q, the quality byte of EB96 and of EB98 (when there) = q, in the shadow model too
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6)
	{
		spell_container->quality = spell;
		return;
	}
	u6_ebb3 = (uint8)spell;
	Magic::u6_book_quality(spell_container, (uint8)spell);
	Magic::u6_book_quality(spell_container2, (uint8)spell);
}

void SpellView::set_prev_level()
{
	if(level == 1)
		return;

	uint8 old_level = level;


	uint8 num_spells = 0;
	for(;num_spells == 0;)
	{
		level--;

		if(level == 0)
			break;

		num_spells = fill_cur_spell_list();
	}

	if(num_spells == 0)
	{
		level = old_level;
		fill_cur_spell_list();
	}

	if(num_spells > num_spells_per_page)
		set_cursor(cur_spells[num_spells_per_page]);
	else
	{
		set_cursor(cur_spells[0]);
	}
}

void SpellView::set_next_level()
{
	if(level == 8)
		return;

	uint8 old_level = level;


	uint8 num_spells = 0;
	for(;num_spells == 0;)
	{
		level++;

		if(level == 9)
			break;

		num_spells = fill_cur_spell_list();
	}

	if(num_spells == 0)
	{
		level = old_level;
		fill_cur_spell_list();
	}
	else
		set_cursor(cur_spells[0]);
}

void SpellView::move_left()
{
	if(u6_classic()) { u6_dir_key(6); return; } // [U6 orig] plan 109i-42 §187: 0x16016
	sint8 index = get_selected_index();
	if(index < 0)
		index = 0;

	if(index >= num_spells_per_page)
	{
		set_cursor(cur_spells[0]);
	}
	else
	{
		set_prev_level();
	}

	update_buttons();
	update_display = true;
}

void SpellView::move_right()
{
	if(u6_classic()) { u6_dir_key(2); return; }
	sint8 index = get_selected_index();
	if(index < 0)
		index = 0;

	if(index >= num_spells_per_page || cur_spells[num_spells_per_page] == -1)
	{
		set_next_level();
	}
	else
	{
		set_cursor(cur_spells[num_spells_per_page]);
	}

	update_buttons();
	update_display = true;
}

GUI_status SpellView::move_up()
{
	if(u6_classic()) { u6_dir_key(0); return GUI_YUM; }
	sint8 index = get_selected_index();

	if(index > 0 && index != num_spells_per_page)
	{
		set_cursor(cur_spells[index-1]);
		update_display = true;
	}
	else
		move_left();
	return GUI_YUM;
}

GUI_status SpellView::move_down()
{
	if(u6_classic()) { u6_dir_key(4); return GUI_YUM; }
	sint8 index = get_selected_index();

	if(index != -1 && index < 15 && index != (num_spells_per_page-1))
	{
		if(cur_spells[index+1] != -1)
		{
			set_cursor(cur_spells[index+1]);
			update_display = true;
		}
		else
			move_right();
	}
	else
		move_right();
	return GUI_YUM;
}

/* plan 137: in the language of the configuration (false: English) */
static bool lang_text(Screen *screen, Font *font, const std::string &english, const std::string &text, uint16 x, uint16 y)
{
 if(text == english)
   return false;
 font->drawUtf8(screen, LangText::valid(text), x, y, 0x48);
 return true;
}

void SpellView::draw_label(const char *english, uint16 x, uint16 y)
{
 if(U6DrvBlock::on() || !lang_text(screen, font, english, Game::get_game()->get_view_manager()->lang_panel_text(english, false), x, y))
   font->drawString(screen, english, x, y);
}

void SpellView::display_level_text()
{
 if(u6_classic()) // [U6 orig] plan 109i-42 §187: the drawn page's circle (0x21AB9: table 0xDC4; none: the empty ds:0)
   {
    if(u6_page_circle >= 0)
      draw_label(circle_num_tbl[u6_page_circle], area.x + 96 + 8, area.y+NEWMAGIC_BMP_H);
    draw_label("level", area.x + 96, area.y+NEWMAGIC_BMP_H+8);
    return;
   }
 draw_label(circle_num_tbl[level-1], area.x + 96 + 8, area.y+NEWMAGIC_BMP_H);
 draw_label("level", area.x + 96, area.y+NEWMAGIC_BMP_H+8);
 return;
}

void SpellView::display_spell_list_text()
{
	Magic *m = Game::get_game()->get_magic();
	if(u6_classic()) // [U6 orig] plan 109i-42 §187: EBB6[0..EBAA-1], the arrow at EBB3 (0x219C4)
	{
		for(uint8 i = 0; i < u6_ebaa; i++)
		{
			Spell *spell = m->get_spell(u6_ebb6[i]);
			if(spell)
				display_spell_text(spell, i, spell_container->quality);
		}
		return;
	}

	sint8 index = get_selected_index();

	if(index >= num_spells_per_page)
		index = num_spells_per_page;
	else
		index = 0;

	for(uint8 i=0;i<num_spells_per_page;i++)
	{
		sint16 spell_num = cur_spells[i+index];
		if(spell_num != -1)
		{
			Spell *spell = m->get_spell((uint8)spell_num);

			display_spell_text(spell, i, spell_container->quality);
		}
	}
}

void SpellView::display_spell_text(Spell *spell, uint16 line_num, uint8 selected_spell)
{
	char num_str[12];
	line_num++;

	const std::string name = U6ObjListBridge::get()->spell_text(spell->num, spell->name);
	if(name != spell->name || !lang_text(screen, font, name, Game::get_game()->get_view_manager()->lang_spell(name), area.x + 16, area.y+(line_num * 8)))
		font->drawString(screen, name.c_str(), area.x + 16, area.y+(line_num * 8));
	snprintf(num_str, sizeof(num_str), "%d", (int)(sint16)get_available_spell_count(spell));
	num_str[2] = '\0'; // (two characters have room)
	font->drawString(screen, num_str, area.x + NEWMAGIC_BMP_W-24, area.y+(line_num * 8));

	if(spell->num == selected_spell)
		font->drawChar(screen, 26, area.x + 8, area.y+(line_num * 8));

 return;
}

sint16 SpellView::u6_shown_count(uint8 n, Actor *who)
{
	Spell *sp = Game::get_game()->get_magic()->get_spell(n);
	if(!sp)
		return -32768;
	Actor *const own = caster;
	if(who)
		caster = who;
	const sint16 count = (sint16)get_available_spell_count(sp);
	caster = own;
	return count;
}

uint16 SpellView::get_available_spell_count(Spell *s)
{
	if(s->reagents == 0) // Help and Armageddon
		return 1;
	if(Game::get_game()->has_unlimited_casting())
		return 99;
	// [U6 orig] plan 109i-42 §263 (S7e C4): 0x216F9 - 99, lowered by each reagent's 0x2137E (quality 0, the low quantity
	// byte, the contained run after the actor without a parent test; signed compare), read when the page is drawn
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && caster && U6ObjListBridge::get()->active())
	{
		int lo = 99, q = 0;
		for(int shift = 0; shift < 8; shift++)
			if((1 << shift & s->reagents) && U6ObjListBridge::get()->q_reagent(caster->get_actor_num(), obj_n_reagent[shift], q) && q < lo)
				lo = q;
		return (uint16)(sint16)lo;
	}
	sint32 min_reagents = -1;
	for(int shift=0;shift<8;shift++)
	{
		if(1<<shift&s->reagents)
		{
			if(min_reagents == -1 || caster_reagents[shift] < min_reagents)
				min_reagents = caster_reagents[shift];
		}
	}

	if(min_reagents == -1)
		min_reagents = 0;

	return (uint16)min_reagents;
}

void SpellView::add_command_icons(Screen *tmp_screen, void *view_manager)
{
 Tile *tile;
 SDL_Surface *button_image;
 SDL_Surface *button_image2;

 tile = tile_manager->get_tile(412); //left arrow icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 left_button = new GUI_Button(this, 2*16, NEWMAGIC_BMP_H, button_image, button_image2, this);
 this->AddWidget(left_button);

 tile = tile_manager->get_tile(413); //right arrow icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 right_button = new GUI_Button(this, 3*16, NEWMAGIC_BMP_H, button_image, button_image2, this);
 this->AddWidget(right_button);

}

void SpellView::event_mode_select_spell()
{
	if(u6_classic()) // [U6 orig] plan 109i-42 §187: a clicked row's spell (0x249C6: EBB6[b6b3]), else the keyboard Enter
	{
		sint16 spell = u6_take_row_spell();
		if(spell < 0)
			spell = u6_enter();
		Game::get_game()->get_event()->select_spell_num(spell); // -1: Enchant's "none"
		release_focus();
		return;
	}
	sint16 spell_num = get_selected_spell();
	// [U6 orig] plan 109i-42 §186: the list's Enter (0x16F8A-0x17005, Enchant's list too) writes the chosen spell (EB96's
	// quality) into both books before it is handed back
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && spell_num >= 0)
		set_cursor(spell_num);
	Game::get_game()->get_event()->select_spell_num(spell_num);
	release_focus();
}

/* [U6 orig] PB-4b-5c-5c-2a: 0x16399 with 04C0 0xA1 and 0492 0 / 2 (0x16125 draws nothing there) - a direction: B6D9 (0x164F1), then
 * 0x16016 whatever 0492 (a diagonal: nothing); TAB: 0492 2 -> 1, the map cursor at 0493 / 0494 (0x169E3); 0492 0 -> returned raw
 * (0x16DC2, 0x17044) to 0x259E6's test; space / ESC with 0492 2: 0492 0, the key dropped (0x169FE). true: taken here */
bool SpellView::u6_own_list_key(ActionKeyType k, SDL_Keycode sym)
{
	Event *event = Game::get_game()->get_event();
	static const ActionKeyType dirs[8] = { NORTH_KEY, NORTH_EAST_KEY, EAST_KEY, SOUTH_EAST_KEY, SOUTH_KEY, SOUTH_WEST_KEY, WEST_KEY, NORTH_WEST_KEY };
	static const SDL_Keycode diag[8] = { 0, SDLK_PAGEUP, 0, SDLK_PAGEDOWN, 0, SDLK_END, 0, SDLK_HOME }; // (0x164EC: scan codes, nuvie's scroll keys)
	for(int d = 0; d < 8; d++)
		if(k == dirs[d] || (diag[d] && sym == diag[d]))
		{
			event->u6_b6d9 = d;
			if((d & 1) == 0)
				u6_dir_key(d);
			return true;
		}
	if(k == TOGGLE_CURSOR_KEY)
	{
		if(u6_list_focus == 0)
			event->u6_cast_list_return(9);
		else if(event->u6_cell_known)
		{
			u6_list_focus = 1;
			event->u6_cast_0492 = 1;
			event->u6_cmd_focus2 = false; // (0x14306: no panel cell left to commit)
			event->u6_cast_map_open();
		}
		else
			return false;
		return true;
	}
	if(k == CANCEL_ACTION_KEY && u6_list_focus == 2)
	{
		u6_list_focus = 0;
		event->u6_cast_0492 = 0;
		event->u6_cmd_focus2 = false;
		return true;
	}
	return false;
}

// [U6 orig] 0x307B8–0x307CF: Look consumes the read's result and the displayed page.
void SpellView::u6_look_result(uint8 code, int rec)
{
	Game *game = Game::get_game();
	if(code == 0x8E && rec >= 0 && rec < u6_ebaa && game->get_magic()->get_spell(u6_ebb6[rec]))
		game->get_magic()->show_spell_description(u6_ebb6[rec]);
	else
	{
		if(code == 0x8E && rec >= u6_ebaa && getenv("U6_OBJLIST_TRACE"))
			fprintf(stderr, "U6OBJLIST stop: Look spell list index %d outside %d displayed rows\n", rec, u6_ebaa);
		game->get_scroll()->display_string(".\n");
	}
	close_look();
}

// [U6 orig] A1 uses the live 0492 before the list's own keys or raw return.
bool SpellView::u6_look_key(const SDL_Keysym &key)
{
	Event *ev = Game::get_game()->get_event();
	const SDL_Keycode sym = key.sym;
	const uint8 focus = ev->u6_look_list_0492;
	const bool switched = ev->u6_look_panel_shown();
	const bool enter = sym == SDLK_RETURN || sym == SDLK_KP_ENTER;
	if(Event::u6_modifier_only(sym))
		return true;
	if(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE))
		return false;

	if(sym == SDLK_ESCAPE || sym == SDLK_SPACE)
	{
		if(focus)
			ev->u6_look_list_focus(0);
		else
		{
			if(!switched)
				ev->u6_set_pick(-1, -1);
			u6_look_result(switched ? 0 : 0x8F, -1);
		}
		return true;
	}
	if(sym == SDLK_TAB && !(key.mod & KMOD_SHIFT) && ev->u6_look_list_tab(caster))
		return true;
	if(switched && ev->u6_look_panel_shortcut(key))
		return true;
	int dx, dy;
	const int dir = ev->u6_spell_dir_key(sym, dx, dy);
	if(dir >= 0)
	{
		ev->u6_b6d9 = dir;
		if(focus == 1)
		{
			if(ev->u6_shared_range() == -1 && getenv("U6_OBJLIST_TRACE"))
				fprintf(stderr, "U6OBJLIST stop: Look spell list range FF adjacent pick (recorded)\n");
			ev->u6_spell_step_cell(dx, dy);
		}
		else if(switched && focus == 2)
			ev->u6_look_panel_move(dir);
		else if(!switched && !(dir & 1))
			u6_dir_key(dir);
		else if(switched)
			u6_look_result(0, -1);
		return true;
	}
	if(switched && focus == 2 && (enter || sym == SDLK_l))
	{
		ev->u6_look_panel_enter(this);
		return true;
	}
	if(switched && enter && !focus)
	{
		u6_look_result(0, -1);
		return true;
	}
	if(enter || (focus && sym == SDLK_l))
	{
		if(focus != 1)
		{
			u6_enter();
			ev->u6_set_pick(-1, -1);
		}
		else if(!ev->u6_look_list_map_pick())
		{
			if(getenv("U6_OBJLIST_TRACE"))
				fprintf(stderr, "U6OBJLIST stop: Look spell list map pick query failed (HEAD fallback)\n");
			if(enter)
				show_spell_description();
			else
				close_look();
			return true;
		}
		u6_look_result(0x8E, ev->u6_pick_rec);
		return true;
	}
	if(focus == 1 && !(key.mod & KMOD_SHIFT) && sym >= SDLK_1 && sym <= SDLK_9
	   && ev->u6_look_list_party_pick(sym - SDLK_1))
	{
		u6_look_result(0x8E, ev->u6_pick_rec);
		return true;
	}
	if(Event::u6_list_raw_key(sym) || sym == SDLK_TAB || sym == SDLK_INSERT
	   || (sym >= SDLK_F1 && sym <= SDLK_F10) || (sym >= SDLK_KP_DIVIDE && sym <= SDLK_KP_PERIOD))
	{
		u6_look_result(0, -1);
		return true;
	}
	return false;
}

/* Move the cursor around
 */
GUI_status SpellView::KeyDown(SDL_Keysym key)
{
    if(u6_kept)
        return GUI_PASS;
    if(!event_mode && Game::get_game()->get_event()->u6_cast_extended_key(key))
        return GUI_YUM;
    KeyBinder *keybinder = Game::get_game()->get_keybinder();
    ActionType a = keybinder->get_ActionType(key);
    Event *ev = Game::get_game()->get_event();
    // [U6 orig] plan 125: 0x164EC.. - an arrow writes B6D9 whatever it does then (Wind Change's last direction)
    static const uint8 u6_arrow[8] = { 6, 2, 0, 4, 1, 3, 7, 5 }; // WEST_KEY..SOUTH_WEST_KEY
    const ActionKeyType u6_key = keybinder->GetActionKeyType(a);
    if(u6_classic() && u6_key <= SOUTH_WEST_KEY && !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
        ev->u6_b6d9 = u6_arrow[u6_key];
    if(u6_classic() && ev->u6_cursor_active() && ev->is_looking_at_spellbook()
       && Game::get_game()->get_view_manager()->get_current_view() == this
       && u6_look_key(key))
        return GUI_YUM;

    // [U6 orig] PB-4b-5c-5d-4a: Enchant's list (0x2498C, 04C0 0xA1) with 0492 0 - 16399.c 438-470: space / ESC 0x8F with B6AF = B6B1 = FFFF
    // ("none"); Enter 0492 = 1, the first book's quality as the cursor, B6B3 its cell, B6AF = B6B1 = FFFF, 0x8E; a direction the list's
    // cursor (0x19D6); every other BIOS key (the table 0x164A4 holds only Alt letters and the directions) returned raw: "none" (0x249AA)
    if(event_mode && u6_classic() && !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) && !Event::u6_modifier_only(key.sym))
    {
        Event *ev = Game::get_game()->get_event();
        const int f = ev->u6_ench_0492();
        int f2 = f;
        // [U6 orig] A1 at 0492 2: TAB restores the retained map cell, cancel sets 0492 to 0,
        // and Enter falls through to the list's own Enter.
        if(f == 2 && ev->u6_cursor_active() && (ev->u6_ench_own_read() || ev->u6_cell_known))
        {
            if(key.sym == SDLK_TAB && !(key.mod & KMOD_SHIFT))
            {
                ev->u6_ench_focus2_tab();
                return GUI_YUM;
            }
            if(key.sym == SDLK_SPACE || key.sym == SDLK_ESCAPE)
            {
                ev->u6_ench_set0492(0);
                return GUI_YUM;
            }
            f2 = 0;
        }
        if(f == 1 && ev->u6_cursor_active())   // (PB-4b-5c-5d-4c-1: the map cursor's keys)
        {
            SDL_Event e;
            e.type = SDL_KEYDOWN;
            e.key.keysym = key;
            if(ev->u6_ench_focus1_key(&e))
                return GUI_YUM;
        }
        if(f2 != 0 && ev->u6_ench_read() && ev->u6_cursor_active() && !ev->u6_ench_keys_traced)
        {
            ev->u6_ench_keys_traced = true;
            if(getenv("U6_OBJLIST_TRACE"))   // (nuvie's keys as before - a record, not a refusal)
                fprintf(stderr, "U6OBJLIST enchant list keys: 0492 %d not modelled (PB-4b-5c-5d-4a, recorded)\n", f);
        }
        if(f2 == 0 && ev->u6_cursor_active())   // (original_plus: nuvie's keys)
        {
            const ActionKeyType k = keybinder->GetActionKeyType(a);
            if(key.sym == SDLK_SPACE || key.sym == SDLK_ESCAPE)
            {
                ev->u6_set_pick(-1, -1);
                return cancel_spell();
            }
            if(key.sym == SDLK_RETURN || key.sym == SDLK_KP_ENTER)
            {
                ev->u6_ench_set0492(1);
                sint16 spell = u6_enter();               // (B6B3 the cell)
                ev->u6_set_pick(-1, -1);
                ev->select_spell_num(spell);
                release_focus();
                return GUI_YUM;
            }
            if(k != TOGGLE_CURSOR_KEY && u6_own_list_key(k, key.sym))   // (TAB: returned raw below)
                return GUI_YUM;
            const bool bios = (key.sym >= 0x08 && key.sym <= 0x7E) || (key.sym >= SDLK_F1 && key.sym <= SDLK_F10)
                              || (key.sym >= SDLK_KP_DIVIDE && key.sym <= SDLK_KP_PERIOD) || key.sym == SDLK_INSERT || key.sym == SDLK_DELETE;
            if(bios)
            {
                ev->u6_ench_return(0);
                return GUI_YUM;
            }
            return GUI_PASS;
        }
    }

    // [U6 orig] PB-4b-5c-5c: 0492 1 in the Cast's list - 0x16399 gives the key to the map cursor (Event::u6_cast_foreign_key)
    if(Game::get_game()->get_event()->u6_cast_focus == 1 && !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
        return GUI_PASS;

    // [U6 orig] PB-4b-5c-5c-2a: the Cast icon's own list (04C0 0xA1) with 0492 0 / 2, the original layout
    if(!event_mode && u6_classic() && ev->u6_cast_icon && ev->u6_cursor_active() && Game::get_game()->get_view_manager()->u6_cast_list
       && !ev->u6_cast_foreign && (u6_list_focus == 0 || u6_list_focus == 2) && !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
       && u6_own_list_key(keybinder->GetActionKeyType(a), key.sym))
        return GUI_YUM;
    // [U6 orig] PB-4b-5c-5c-2b: 0x17044 - the other keys go back to 0x259E6 ('+' / '-' too), 0492 and its cell as they stand
    if(!event_mode && u6_classic() && ev->u6_cast_icon && ev->u6_cursor_active() && Game::get_game()->get_view_manager()->u6_cast_list
       && !ev->u6_cast_foreign && !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
       && (Event::u6_list_raw_key(key.sym) || key.sym == SDLK_KP_PLUS || key.sym == SDLK_KP_MINUS || key.sym == SDLK_KP_MULTIPLY || key.sym == SDLK_KP_DIVIDE))
    {
        ev->u6_cast_list_return(0);
        return GUI_YUM;
    }

    // [U6 orig] 0x16A1B / 0x16AC0: focus 1 picks or moves on the map. The ordinary list
    // handles these keys differently: without the map cursor (its cell unknown) only a clean mouse row is supported.
    // From focus 2 or 3 only ordinary list Enter is verified here (0x16F8A / 0x16855).
    if((u6_list_focus == 1 || (u6_list_focus >= 2 && key.sym != SDLK_RETURN && key.sym != SDLK_KP_ENTER))
       && !Event::u6_modifier_only(key.sym))
    {
        // [U6 orig] 0x1682C: typing and cancelling a keyboard Cast keep its seeded cell.
        const bool keyboard_cast = u6_list_focus == 3 && !event_mode && !ev->u6_cast_icon
            && !ev->is_looking_at_spellbook() && ev->u6_cursor_active()
            && ((key.sym >= SDLK_a && key.sym <= SDLK_z) || key.sym == SDLK_ESCAPE || key.sym == SDLK_SPACE
                || keybinder->GetActionKeyType(a) == CANCEL_ACTION_KEY);
        u6_list_focus = -1;
        if(!keyboard_cast)
            ev->u6_cell_known = false;
    }

    switch(keybinder->GetActionKeyType(a))
    {
        case NORTH_KEY:
            return move_up();
        case SOUTH_KEY:
            return move_down();
        case WEST_KEY:
        case PREVIOUS_PARTY_MEMBER_KEY:
        	move_left();
            break;
        case EAST_KEY:
        case NEXT_PARTY_MEMBER_KEY:
            move_right();
            break;
        case HOME_KEY:
// TODO - add going to first viable page
            break;
        case END_KEY:
// TODO - add going to last viable page
            break;
        case DO_ACTION_KEY:
        	if(Game::get_game()->get_event()->is_looking_at_spellbook())
        	{
        		show_spell_description();
        		return GUI_YUM;
        	}
        	if(event_mode)
        	{
        		event_mode_select_spell();
        		return GUI_YUM;
        	}

        	return GUI_PASS;
        case CANCEL_ACTION_KEY:
            // [U6 orig] plan 109 §513 W6-1b-6b-3b: space / ESC in the Look's spell list (0x302F7's 0x17099 read, 04BE = 1 from
            // 0x1421B): with ds:0492 != 0 0x169F7 runs 0x16125(0), 0492 = 0 and swallows the key (the list read goes on);
            // with 0492 = 0 the key is 0x8F (16399.c 438-441) - not 0x8E: ".\n" (ds:1DBF + 7), then the list closes
            if(Game::get_game()->get_event()->is_looking_at_spellbook() && u6_classic())
            {
                Event *ev = Game::get_game()->get_event();
                if(ev->u6_look_list_0492 != 0)
                {
                    if(ev->u6_look_list_0492 == 2)
                        ev->u6_focus2_erase(0);
                    ev->u6_look_list_0492 = 0;
                    return GUI_YUM;
                }
                Game::get_game()->get_scroll()->display_string(".\n");
                close_look();
                return GUI_YUM;
            }
            return cancel_spell();
        case TOGGLE_CURSOR_KEY :
            // [U6 orig] 0x16399: TAB at 0492 0 on 0xA1 can return to 0x259E6. Don't infer focus after a swallowed key.
            u6_list_focus = -1;
        	break;

        default:
            if(!Event::u6_modifier_only(key.sym))
                u6_list_focus = -1;
            return GUI_PASS;
    }
    return(GUI_YUM);
}

GUI_status SpellView::cancel_spell()
{
	Event *event = Game::get_game()->get_event();
	if(event->is_looking_at_spellbook()) {
		close_look();
		return GUI_YUM;
	} else if(event_mode) {
		event->select_spell_num(-1);
		release_focus();
		return GUI_YUM;
	}
	event->set_mode(CAST_MODE);
	event->cancelAction();
	return GUI_YUM;
}

GUI_status SpellView::MouseWheel(sint32 x, sint32 y)
{
	if(u6_kept)
		return GUI_YUM;
	if(y>0)
		return move_up();
	if(y<0)
		return move_down();

	return GUI_YUM;
}

void SpellView::u6_row_press(int row)
{
	Event *event = Game::get_game()->get_event();
	if(row >= 0 && row < 8)
		event->u6_pick_rec = row;
	if(row >= 0 && row < u6_ebaa)
	{
		u6_row_spell = u6_ebb6[row];
		update_display = true;
		if(event->is_looking_at_spellbook())
			show_spell_description();
		else if(event_mode)
			event_mode_select_spell();
		else
			event->target_spell();
	}
}

/* [U6 orig] PB-4b-5c-5d-1: 0x15C2B - a press on the spell list's panel (04C0 0xA1), either button: y 0x58-0x67, x 0xB0-0xEF the circle / page
 * buttons 0xA2 + n (EBAD[n] FF: no code), x > 0xB8, y 0x10-0x4F the row (past EBAA: no code); B6AF = B6B1 = -1 in both. Else nothing */
uint8 SpellView::u6_press_panel(sint16 x, sint16 y, bool look)
{
	Event *event = Game::get_game()->get_event();
	if(y >= 0x58 && y < 0x68 && x >= 0xB0 && x < 0xF0)
	{
		const int n = (x - 0xB0) >> 4;
		event->u6_set_pick(-1, -1);
		if(u6_tgt[n] != 0xFF)
		{
			if(look)
				return (uint8)(0xA2 + n);
			event->u6_raw_spell_page((uint16)(0xA2 + n));
		}
	}
	else if(x > 0xB8 && y >= 0x10 && y < 0x50)
	{
		event->u6_set_pick(-1, -1);
		const int row = (y - 0x10) >> 3;
		if(look)
		{
			event->u6_pick_rec = row;
			return row < u6_ebaa ? 0x8E : 0;
		}
		u6_row_press(row);
	}
	return 0;
}

GUI_status SpellView::MouseDown(int x, int y, int button)
{
	if(u6_kept)
		return GUI_YUM;
	y -= area.y;
	x -= area.x;
	Event *event = Game::get_game()->get_event();
	bool selecting_spell_target, canceling_spell, doing_nothing;
	if(Game::get_game()->is_original_plus()) {
		if(Game::get_game()->is_original_plus_full_map())
			selecting_spell_target = (x < -7 || y > 194);
		else
			selecting_spell_target = (x < -7);
		canceling_spell = (x > 1 && (y > 101 || x > 137));
		doing_nothing = ((x > -8 && x < 16) || (x > -8 && (y < 8 || (y > 71 && y < 195))));
	} else {
		selecting_spell_target = (x < 0 && y > 0 && y < 162);
		canceling_spell = (x > 1 && (y > 101 || x > 137));
		doing_nothing = (y < 8 || y > 71 || x < 16 || x > 134);
	}

	if(button == SDL_BUTTON_RIGHT)
		return cancel_spell();

	if(selecting_spell_target) // cast selected spell on the map
	{
		if(event->is_looking_at_spellbook())
		{
			close_look();
			return GUI_YUM;
		}

		// [U6 orig] plan 109i-42 §190: a press on the map during Cast (0x15DC6 -> 0x15E37: 0x8E whatever 0x15747 found) casts
		// the cursor's spell as it is ([bp-4] = 1); the target is the pressed square (select_target below)
		u6_map_cast = u6_classic() && !event_mode;
		if(u6_map_cast)
		{
			// [U6 orig] §220o: 0x15747 writes B6AF / B6B1 = the pressed square before the cast (kept by it)
			int wx, wy;
			MapWindow *mw = Game::get_game()->get_map_window();
			mw->mouseToWorldCoords(x + area.x, y + area.y, wx, wy);
			event->u6_set_pick(wx, wy);
			// [U6 orig] plan 109 §513 PB-4b-5c-5a: 0x1641C the press's pixel, 0x15747 the square's record or -1 (B6B3) and B6DF too
			SDL_Rect mr = mw->GetRect();
			event->u6_note_cursor((sint16)(x + area.x - mr.x), (sint16)(y + area.y - mr.y));
			uint8 map_level;
			mw->get_level(&map_level);
			event->u6_map_pick_rec(wx, wy, map_level);
			u6_map_press = event->u6_cursor_active(); // (the original layout; original_plus keeps nuvie's one press)
		}
		const bool wait_press = u6_map_press;
		event->target_spell();
		u6_map_cast = u6_map_press = false;
		if(wait_press && event->u6_tk_supplied()) // [U6 orig] PB-4b-5c-5c: 0x23EA6
			return GUI_YUM;
		// [U6 orig] PB-4b-5c-5a: Wind Change (0x2541B) has no test of 0x25495's argument: its direction read waits for a new press.
		// The held one is not fresh (0x16416), its 0x80 is not the choosing press's 0x8E (B64F, 0x1643D)
		if(event->get_mode() == INPUT_MODE && !(wait_press && Game::get_game()->get_magic()->is_waiting_for_direction()))
		{
			y += area.y;
			x += area.x;
			Game::get_game()->get_map_window()->select_target(x, y);
		}
		return GUI_YUM;
	}
	if(canceling_spell) // cancel spell
		return cancel_spell();
	if(doing_nothing) // do nothing
		return GUI_YUM;
// selecting spell index

	sint8 index = get_selected_index();

	if(index >= num_spells_per_page)
		index = num_spells_per_page;
	else
		index = 0;
	y = (y / num_spells_per_page) - 1;
	//printf("x = %d, y = %d index=%d\n", x, y, index);

	if(u6_classic())
	{
		// [U6 orig] plan 109i-42 §187: 0x15C80-0x15C9D - a row below EBAA chooses EBB6[row] at once (no cursor write, no
		// new page; a cast writes both books in 0x25BDF), a row past it nothing
		// [U6 orig] plan 109i-42 §255: 0x15C8F writes B6B3 = the row (0-7) before the EBAA test (the pixel edges of the
		// original's x > 0xB8 / 16 <= y < 0x50 against doing_nothing above are recorded, not matched)
		u6_row_press(y);
		return GUI_YUM;
	}
	if(cur_spells[index+y] != -1)
	{
		set_cursor(cur_spells[index+y]);
		update_display = true;
		if(event->is_looking_at_spellbook())
			show_spell_description();
    	else if(event_mode)
    		event_mode_select_spell();
    	else
			Game::get_game()->get_event()->target_spell();
	}

	return GUI_YUM;
}

std::string SpellView::u6_selftest_state()
{
	std::string s;
	char b[32];
	uint8 old_level = level;
	for(uint8 l = 1; l <= 8; l++)
	{
		level = l;
		fill_cur_spell_list();
		snprintf(b, sizeof(b), "%s%d:", l == 1 ? "" : "|", l);
		s += b;
		for(int i = 0; i < 16 && cur_spells[i] != -1; i++)
		{
			snprintf(b, sizeof(b), "%s%x", i ? "," : "", cur_spells[i]);
			s += b;
		}
	}
	level = old_level;
	fill_cur_spell_list();
	snprintf(b, sizeof(b), " level %d sel %d idx %d", level, (int)get_selected_spell(), (int)get_selected_index());
	return s + b;
}

std::string SpellView::u6_selftest_page()
{
	update_buttons(); // as Display() does each frame
	if(u6_classic())
	{
		std::string s = std::string("label ") + (u6_page_circle >= 0 ? circle_num_tbl[u6_page_circle] : "-") + " rows ";
		char b[96];
		int arrow = -1;
		for(int i = 0; i < u6_ebaa; i++)
		{
			snprintf(b, sizeof(b), "%s%x", i ? "," : "", u6_ebb6[i]);
			s += b;
			if(u6_ebb6[i] == spell_container->quality)
				arrow = i;
		}
		snprintf(b, sizeof(b), " arrow %d left %d right %d ebb1 %d ebb6 %x,%x,%x,%x,%x,%x,%x,%x tgt %x,%x,%x,%x", arrow,
		         left_button && left_button->Status() == WIDGET_VISIBLE, right_button && right_button->Status() == WIDGET_VISIBLE,
		         u6_ebb1, u6_ebb6[0], u6_ebb6[1], u6_ebb6[2], u6_ebb6[3], u6_ebb6[4], u6_ebb6[5], u6_ebb6[6], u6_ebb6[7],
		         u6_tgt[0], u6_tgt[1], u6_tgt[2], u6_tgt[3]);
		return s + b;
	}
	sint8 index = get_selected_index();
	int off = index >= num_spells_per_page ? num_spells_per_page : 0;
	std::string s = std::string("label ") + circle_num_tbl[level-1] + " rows ";
	char b[64];
	int arrow = -1;
	for(int i = 0; i < num_spells_per_page && off + i < 16 && cur_spells[off+i] != -1; i++)
	{
		snprintf(b, sizeof(b), "%s%x", i ? "," : "", cur_spells[off+i]);
		s += b;
		if(cur_spells[off+i] == spell_container->quality)
			arrow = i;
	}
	snprintf(b, sizeof(b), " arrow %d left %d right %d", arrow, left_button && left_button->Status() == WIDGET_VISIBLE,
	         right_button && right_button->Status() == WIDGET_VISIBLE);
	return s + b;
}

void SpellView::u6_selftest_click(int row)
{
	MouseDown(area.x + 60, area.y + (row + 1) * 8 + 3, SDL_BUTTON_LEFT);
}

void SpellView::u6_selftest_button(int right)
{
	callback(0, right ? (GUI_CallBack *)right_button : (GUI_CallBack *)left_button, NULL);
}

void SpellView::u6_selftest_move(int dir)
{
	if(dir == 0) move_up();
	else if(dir == 1) move_down();
	else if(dir == 2) move_left();
	else move_right();
}

GUI_status SpellView::u6_selftest_action()
{
	if(Game::get_game()->get_event()->is_looking_at_spellbook())
	{
		show_spell_description();
		return GUI_YUM;
	}
	if(event_mode)
	{
		event_mode_select_spell();
		return GUI_YUM;
	}
	return GUI_PASS;
}

void SpellView::hide_buttons()
{
	if(left_button) left_button->Hide();
	if(right_button) right_button->Hide();
}

void SpellView::show_buttons()
{
	if(left_button) left_button->Show();
	if(right_button) right_button->Show();
}

void SpellView::update_buttons()
{
	show_buttons();
	if(u6_classic()) // [U6 orig] plan 109i-42 §187: 0x21A56-0x21AA6 draws < for EBAE and > for EBAF, a blank tile for FF
	{
		if(left_button && u6_tgt[1] == 0xFF) left_button->Hide();
		if(right_button && u6_tgt[2] == 0xFF) right_button->Hide();
		return;
	}
	sint8 index = get_selected_index();

	if(level == 1 && index <= (num_spells_per_page-1) && left_button)
		left_button->Hide();

	uint8 old_level = level;
	uint8 num_spells = 0;
	for(;num_spells == 0;)
	{
		level++;
		if(level == 9)
			break;
		num_spells = fill_cur_spell_list();
	}
	level = old_level;
	fill_cur_spell_list();

	if(right_button && ((level < 8 && num_spells == 0) || level == 8)
	   && cur_spells[num_spells_per_page*(1+index/num_spells_per_page)] == -1)
		right_button->Hide();
}

void SpellView::close_look()
{
	Game::get_game()->get_event()->set_looking_at_spellbook(false);
	if(Game::get_game()->get_scroll()->u6_window_style())
		Game::get_game()->get_scroll()->command_prompt(); // [U6 orig] plan 128: 0x145FD - the others' turns, then the prompt
	else
		Game::get_game()->get_scroll()->display_prompt();
	if(!Game::get_game()->get_event()->u6_spellbook_look_end()) // [U6 orig] plan 109 §513 3e: 0x302F7:172-175
		Game::get_game()->get_view_manager()->close_spell_mode();
	Game::get_game()->get_event()->endAction();
}

void SpellView::show_spell_description()
{
	if(u6_classic()) // [U6 orig] plan 109i-42 §187: Look 0x307CB describes EBB6[b6b3] (a clicked row, else the Enter's)
	{
		sint16 spell = u6_take_row_spell();
		if(spell < 0)
			spell = u6_enter();
		if(spell >= 0 && Game::get_game()->get_magic()->get_spell((uint8)spell))
			Game::get_game()->get_magic()->show_spell_description((uint8)spell);
		close_look();
		return;
	}
	if(get_selected_index() != -1)
	{
		// [U6 orig] plan 109i-42 §186: Look 0x307CB describes EBB6[b6b3], the chosen spell (nuvie took the list position as
		// the spell's place in its circle: a sparse list described another spell)
		uint8 index = (uint8)cur_spells[get_selected_index()];
		Game::get_game()->get_magic()->show_spell_description(index);
	}
	close_look();
}

GUI_status SpellView::callback(uint16 msg, GUI_CallBack *caller, void *data)
{
	if(u6_kept)
		return GUI_YUM;
	if(u6_classic() && (caller == left_button || caller == right_button))
	{
		// [U6 orig] plan 109i-42 §187: the drawn < / > (mouse 0x15C2B -> keys 0xA3 / 0xA4): the page only, the cursor stays
		if(caller == left_button && u6_tgt[1] != 0xFF) u6_page_key(false, false);
		if(caller == right_button && u6_tgt[2] != 0xFF) u6_page_key(true, false);
		return GUI_YUM;
	}
	if(caller == left_button)
	{
		move_left();
		return GUI_YUM;
	}
	else if(caller == right_button)
	{
		move_right();
		return GUI_YUM;
	}

    return GUI_PASS;
}
