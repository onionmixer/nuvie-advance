/*
 *  ScriptCutscene.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Tue Sep 20 2011.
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
#include <math.h>
#include <map>
#include <vector>
#include "nuvieDefs.h"
#include "U6misc.h"
#include "U6Lib_n.h"
#include "NuvieIO.h"
#include "NuvieIOFile.h"
#include "U6Lzw.h"
#include "U6LineWalker.h"
#include "GamePalette.h"

#include "SoundManager.h"
#include "U6AmbientPcm.h"
#include "Font.h"
#include "WOUFont.h"
#include "LangCatalog.h"
#include "LangFont.h"
#include "LangText.h"
#include "Cursor.h"
#include "Keys.h"

#include "ScriptCutscene.h"
#include "SaveManager.h"
#include "U6DosKey.h"

#define DELUXE_PAINT_MAGIC 0x4d524f46 // "FORM"

#define INPUT_KEY_RIGHT 79 | (1<<30)
#define INPUT_KEY_LEFT 80 | (1<<30)
#define INPUT_KEY_DOWN  81 | (1<<30)
#define INPUT_KEY_UP  82 | (1<<30)

static ScriptCutscene *cutScene = NULL;
ScriptCutscene *get_cutscene() { return cutScene; }

static int nscript_image_set(lua_State *L);
static int nscript_image_get(lua_State *L);

bool nscript_new_image_var(lua_State *L, CSImage *image);
static int nscript_image_gc(lua_State *L);

static sint32 nscript_dec_image_ref_count(CSImage *image);

static int nscript_image_new(lua_State *L);
static int nscript_image_new_starfield(lua_State *L);
static int nscript_image_copy(lua_State *L);
static int nscript_image_load(lua_State *L);
static int nscript_image_load_all(lua_State *L);
static int nscript_lang_text(lua_State *L);
static int nscript_image_print(lua_State *L);
static int nscript_image_print_u6(lua_State *L);
static int nscript_image_draw_line(lua_State *L);
static int nscript_image_blit(lua_State *L);
static int nscript_image_update_effect(lua_State *L);
static int nscript_image_static(lua_State *L);
static int nscript_image_static_u6(lua_State *L);
static int nscript_image_bubbles_u6(lua_State *L);
static int nscript_image_set_transparency_colour(lua_State *L);
static int nscript_image_bubble_effect_add_color(lua_State *L);
static int nscript_image_bubble_effect(lua_State *L);
static int nscript_image_used_colours(lua_State *L);
static int nscript_image_copy_pixel(lua_State *L);
static int nscript_image_get_pixel(lua_State *L);

static const struct luaL_Reg nscript_imagelib_m[] =
{
   { "__index", nscript_image_get },
   { "__newindex", nscript_image_set },
   { "__gc", nscript_image_gc },
   { NULL, NULL }
};

static int nscript_sprite_set(lua_State *L);
static int nscript_sprite_get(lua_State *L);

bool nscript_new_sprite_var(lua_State *L, CSSprite *image);
static int nscript_sprite_gc(lua_State *L);

static const struct luaL_Reg nscript_spritelib_m[] =
{
   { "__index", nscript_sprite_get },
   { "__newindex", nscript_sprite_set },
   { "__gc", nscript_sprite_gc },
   { NULL, NULL }
};

static int nscript_sprite_new(lua_State *L);
static int nscript_sprite_move_to_front(lua_State *L);

static int nscript_text_load(lua_State *L);
static int nscript_midgame_load(lua_State *L);

static int nscript_canvas_set_bg_color(lua_State *L);
static int nscript_canvas_set_palette(lua_State *L);
static int nscript_canvas_set_palette_entry(lua_State *L);
static int nscript_canvas_rotate_palette(lua_State *L);
static int nscript_canvas_get_palette_entry(lua_State *L);
static int nscript_canvas_used_colours(lua_State *L);
static int nscript_canvas_snapshot(lua_State *L);
static int nscript_canvas_hold_frame(lua_State *L);
static int nscript_canvas_timer_rotate_palette(lua_State *L);
static int nscript_canvas_stars_start(lua_State *L);
static int nscript_canvas_stars_stop(lua_State *L);
static int nscript_canvas_stars_flush(lua_State *L);
static int nscript_canvas_set_update_interval(lua_State *L);
static int nscript_canvas_set_opacity(lua_State *L);
static int nscript_canvas_set_solid_bg(lua_State *L);
static int nscript_canvas_update(lua_State *L);
static int nscript_canvas_show(lua_State *L);
static int nscript_canvas_hide(lua_State *L);
static int nscript_canvas_hide_all_sprites(lua_State *L);
static int nscript_canvas_string_length(lua_State *L);
static int nscript_canvas_rotate_game_palette(lua_State *L);

static int nscript_music_play(lua_State *L);
static int nscript_music_stop(lua_State *L);
static int nscript_get_mouse_x(lua_State *L);
static int nscript_get_mouse_y(lua_State *L);
static int nscript_input_poll(lua_State *L);
static int nscript_input_getch(lua_State *L);
static int nscript_input_mouse_held(lua_State *L);
static int nscript_input_flush_keys(lua_State *L);
static int nscript_input_pump(lua_State *L);

static int nscript_config_set(lua_State *L);
static int nscript_config_write(lua_State *L);
static int nscript_u6_transfer_read(lua_State *L);
static int nscript_u6_bell(lua_State *L);
static int nscript_u6_game_in_progress(lua_State *L);

void nscript_init_cutscene(lua_State *L, Configuration *cfg, GUI *gui, SoundManager *sm)
{
   cutScene = new ScriptCutscene(gui, cfg, sm);

   luaL_newmetatable(L, "nuvie.Image");
   luaL_register(L, NULL, nscript_imagelib_m);

   luaL_newmetatable(L, "nuvie.Sprite");
   luaL_register(L, NULL, nscript_spritelib_m);

   lua_pushcfunction(L, nscript_image_new);
   lua_setglobal(L, "image_new");

   lua_pushcfunction(L, nscript_image_new_starfield);
   lua_setglobal(L, "image_new_starfield");

   lua_pushcfunction(L, nscript_image_copy);
   lua_setglobal(L, "image_copy");

   lua_pushcfunction(L, nscript_image_load);
   lua_setglobal(L, "image_load");

   lua_pushcfunction(L, nscript_image_load_all);
   lua_setglobal(L, "image_load_all");

   lua_pushcfunction(L, nscript_lang_text);
   lua_setglobal(L, "lang_text");

   lua_pushcfunction(L, nscript_image_print);
   lua_setglobal(L, "image_print");

   lua_pushcfunction(L, nscript_image_print_u6);
   lua_setglobal(L, "image_print_u6");

   lua_pushcfunction(L, nscript_image_static);
   lua_setglobal(L, "image_static");

   lua_pushcfunction(L, nscript_image_static_u6);
   lua_setglobal(L, "image_static_u6");

   lua_pushcfunction(L, nscript_image_bubbles_u6);
   lua_setglobal(L, "image_bubbles_u6");

   lua_pushcfunction(L, nscript_image_set_transparency_colour);
   lua_setglobal(L, "image_set_transparency_colour");

   lua_pushcfunction(L, nscript_image_update_effect);
   lua_setglobal(L, "image_update_effect");

   lua_pushcfunction(L, nscript_sprite_new);
   lua_setglobal(L, "sprite_new");

   lua_pushcfunction(L, nscript_sprite_move_to_front);
   lua_setglobal(L, "sprite_move_to_front");

   lua_pushcfunction(L, nscript_image_bubble_effect_add_color);
   lua_setglobal(L, "image_bubble_effect_add_color");

   lua_pushcfunction(L, nscript_image_bubble_effect);
   lua_setglobal(L, "image_bubble_effect");

   lua_pushcfunction(L, nscript_image_used_colours);
   lua_setglobal(L, "image_used_colours");

   lua_pushcfunction(L, nscript_image_copy_pixel);
   lua_setglobal(L, "image_copy_pixel");

   lua_pushcfunction(L, nscript_image_get_pixel);
   lua_setglobal(L, "image_get_pixel");

   lua_pushcfunction(L, nscript_image_draw_line);
   lua_setglobal(L, "image_draw_line");

   lua_pushcfunction(L, nscript_image_blit);
   lua_setglobal(L, "image_blit");

   lua_pushcfunction(L, nscript_text_load);
   lua_setglobal(L, "text_load");

   lua_pushcfunction(L, nscript_midgame_load);
   lua_setglobal(L, "midgame_load");

   lua_pushcfunction(L, nscript_canvas_set_bg_color);
   lua_setglobal(L, "canvas_set_bg_color");

   lua_pushcfunction(L, nscript_canvas_set_palette);
   lua_setglobal(L, "canvas_set_palette");

   lua_pushcfunction(L, nscript_canvas_set_palette_entry);
   lua_setglobal(L, "canvas_set_palette_entry");

   lua_pushcfunction(L, nscript_canvas_rotate_palette);
   lua_setglobal(L, "canvas_rotate_palette");

   lua_pushcfunction(L, nscript_canvas_get_palette_entry);
   lua_setglobal(L, "canvas_get_palette_entry");

   lua_pushcfunction(L, nscript_canvas_used_colours);
   lua_setglobal(L, "canvas_used_colours");

   lua_pushcfunction(L, nscript_canvas_snapshot);
   lua_setglobal(L, "canvas_snapshot");

   lua_pushcfunction(L, nscript_canvas_hold_frame);
   lua_setglobal(L, "canvas_hold_frame");

   lua_pushcfunction(L, nscript_canvas_timer_rotate_palette);
   lua_setglobal(L, "canvas_timer_rotate_palette");

   lua_pushcfunction(L, nscript_canvas_stars_start);
   lua_setglobal(L, "canvas_stars_start");

   lua_pushcfunction(L, nscript_canvas_stars_stop);
   lua_setglobal(L, "canvas_stars_stop");

   lua_pushcfunction(L, nscript_canvas_stars_flush);
   lua_setglobal(L, "canvas_stars_flush");

   lua_pushcfunction(L, nscript_canvas_set_update_interval);
   lua_setglobal(L, "canvas_set_update_interval");

   lua_pushcfunction(L, nscript_canvas_set_solid_bg);
   lua_setglobal(L, "canvas_set_solid_bg");

   lua_pushcfunction(L, nscript_canvas_set_opacity);
   lua_setglobal(L, "canvas_set_opacity");

   lua_pushcfunction(L, nscript_canvas_update);
   lua_setglobal(L, "canvas_update");

   lua_pushcfunction(L, nscript_canvas_show);
   lua_setglobal(L, "canvas_show");

   lua_pushcfunction(L, nscript_canvas_hide);
   lua_setglobal(L, "canvas_hide");

   lua_pushcfunction(L, nscript_canvas_hide_all_sprites);
   lua_setglobal(L, "canvas_hide_all_sprites");

   lua_pushcfunction(L, nscript_canvas_string_length);
   lua_setglobal(L, "canvas_string_length");

   lua_pushcfunction(L, nscript_canvas_rotate_game_palette);
   lua_setglobal(L, "canvas_rotate_game_palette");

   lua_pushcfunction(L, nscript_music_play);
   lua_setglobal(L, "music_play");

   lua_pushcfunction(L, nscript_music_stop);
   lua_setglobal(L, "music_stop");

   lua_pushcfunction(L, nscript_get_mouse_x);
   lua_setglobal(L, "get_mouse_x");

   lua_pushcfunction(L, nscript_get_mouse_y);
   lua_setglobal(L, "get_mouse_y");

   lua_pushcfunction(L, nscript_input_poll);
   lua_setglobal(L, "input_poll");

   lua_pushcfunction(L, nscript_input_getch);
   lua_setglobal(L, "input_getch");

   lua_pushcfunction(L, nscript_input_mouse_held);
   lua_setglobal(L, "input_mouse_held");

   lua_pushcfunction(L, nscript_input_flush_keys);
   lua_setglobal(L, "input_flush_keys");

   lua_pushcfunction(L, nscript_input_pump);
   lua_setglobal(L, "input_pump");

   lua_pushcfunction(L, nscript_config_set);
   lua_setglobal(L, "config_set");

   lua_pushcfunction(L, nscript_config_write);
   lua_setglobal(L, "config_write");

   lua_pushcfunction(L, nscript_u6_transfer_read);
   lua_setglobal(L, "u6_transfer_read");

   lua_pushcfunction(L, nscript_u6_bell);
   lua_setglobal(L, "u6_bell");

   lua_pushcfunction(L, nscript_u6_game_in_progress);
   lua_setglobal(L, "u6_game_in_progress");
}

bool nscript_new_image_var(lua_State *L, CSImage *image)
{
   CSImage **userdata;

   userdata = (CSImage **)lua_newuserdata(L, sizeof(CSImage *));

   luaL_getmetatable(L, "nuvie.Image");
   lua_setmetatable(L, -2);

   *userdata = image;

   if(image)
	   image->refcount++;

   return true;
}

CSImage *nscript_get_image_from_args(lua_State *L, int lua_stack_offset)
{
	   CSImage **s_image = (CSImage **)luaL_checkudata(L, lua_stack_offset, "nuvie.Image");
	   if(s_image == NULL)
		   return NULL;

	   return *s_image;
}

static int nscript_image_set(lua_State *L)
{
	CSImage **s_image;
	CSImage *image;
	const char *key;

	s_image = (CSImage **)lua_touserdata(L, 1);
	if(s_image == NULL)
		return 0;

	image = *s_image;
	if(image == NULL)
		return 0;

	key = lua_tostring(L, 2);

	if(!strcmp(key, "scale"))
	{
		image->setScale((uint16)lua_tointeger(L, 3));
		return 0;
	}

   return 0;
}


static int nscript_image_get(lua_State *L)
{
	CSImage **s_image;
	CSImage *image;
	const char *key;

	s_image = (CSImage **)lua_touserdata(L, 1);
	if(s_image == NULL)
		return 0;

	image = *s_image;
	if(image == NULL)
		return 0;

	key = lua_tostring(L, 2);

	if(!strcmp(key, "w"))
	{
		uint16 w, h;
		image->shp->get_size(&w, &h);
		lua_pushinteger(L, w);
		return 1;
	}

	if(!strcmp(key, "h"))
	{
		uint16 w, h;
		image->shp->get_size(&w, &h);
		lua_pushinteger(L, h);
		return 1;
	}

	if(!strcmp(key, "scale"))
	{
		lua_pushinteger(L, image->getScale());
		return 1;
	}

return 0;
}

static sint32 nscript_dec_image_ref_count(CSImage *image)
{
	if(image == NULL)
		return -1;

	image->refcount--;

	return image->refcount;
}

static int nscript_image_gc(lua_State *L)
{
   //DEBUG(0, LEVEL_INFORMATIONAL, "\nImage garbage Collection!\n");

   CSImage **p_image = (CSImage **)lua_touserdata(L, 1);
   CSImage *image;

   if(p_image == NULL)
      return false;

   image = *p_image;

   if(nscript_dec_image_ref_count(image) == 0)
   {
	   if(image->shp)
		   delete image->shp;
	   delete image;
   }

   return 0;
}

static int nscript_image_new(lua_State *L)
{
	uint16 width = lua_tointeger(L, 1);
	uint16 height = lua_tointeger(L, 2);

	U6Shape *shp = new U6Shape();
	if(shp->init(width, height) == false)
		return 0;

	if(lua_gettop(L) >= 3)
		shp->fill((uint8)lua_tointeger(L, 3));

	CSImage *image = new CSImage(shp);

	nscript_new_image_var(L, image);
	return 1;
}

static int nscript_image_new_starfield(lua_State *L)
{
	uint16 width = lua_tointeger(L, 1);
	uint16 height = lua_tointeger(L, 2);

	U6Shape *shp = new U6Shape();
	if(shp->init(width, height) == false)
		return 0;

	CSStarFieldImage *image = new CSStarFieldImage(shp);

	nscript_new_image_var(L, image);
	return 1;
}

static int nscript_image_copy(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	uint16 w, h;

	U6Shape *shp = new U6Shape();
	img->shp->get_size(&w, &h);
	if(shp->init(w, h) == false)
	{
		return 0;
	}
	shp->blit(img->shp, 0, 0);

	CSImage *image = new CSImage(shp);

	nscript_new_image_var(L, image);
	return 1;
}

static int nscript_image_load(lua_State *L)
{
	const char *filename = lua_tostring(L, 1);
	int idx = -1;
	int sub_idx = 0;

	if(lua_gettop(L) >= 2)
		idx = lua_tointeger(L, 2);

  if(lua_gettop(L) >= 3)
    sub_idx = lua_tointeger(L, 3);

	CSImage *image = cutScene->load_image(filename, idx, sub_idx);

	if(image)
	{
		if(sub_idx == 0)
			cutScene->lang_picture(image, filename, idx);
		nscript_new_image_var(L, image);
		return 1;
	}

	return 0;
}

static int nscript_image_load_all(lua_State *L)
{
	const char *filename = lua_tostring(L, 1);
	std::vector<std::vector<CSImage *> > images = cutScene->load_all_images(filename);

	if(images.empty())
	{
		return 0;
	}

	lua_newtable(L);

	for(uint16 i=0;i<images.size();i++)
	{
		if(images[i].size() == 1)
			cutScene->lang_picture(images[i][0], filename, i);
		lua_pushinteger(L, i);
		if(images[i].size() > 1)
		{
			lua_newtable(L);
			for(uint16 j=0;j<images[i].size();j++)
				{
					lua_pushinteger(L, j);
					nscript_new_image_var(L, images[i][j]);
					lua_settable(L, -3);
				}
		}
		else
		{
			nscript_new_image_var(L, images[i][0]);
		}
		lua_settable(L, -3);
	}

	return 1;
}

/* plan 137: the argument behind those of image_print and image_print_u6 - none: the text is looked up in the language of the
 * configuration; true: a name or a typed text, never looked up; "utf8": translated already. true: draw `translated' */
static bool nscript_lang_arg(lua_State *L, int n, const char *text, std::string &translated)
{
	if(lua_type(L, n) == LUA_TSTRING)
	{
		translated = text ? text : "";
		return cutScene->has_lang();
	}
	return !lua_toboolean(L, n) && text && cutScene->lang_text(text, NULL, translated);
}

/* lang_text(english[, put]): the text in the language of the configuration, put in the place of its {s} or {n}; nil: none */
static int nscript_lang_text(lua_State *L)
{
	const char *english = luaL_checkstring(L, 1);
	std::string put, text;

	if(!lua_isnoneornil(L, 2))
		put = luaL_checkstring(L, 2);
	if(!cutScene->lang_text(english, lua_isnoneornil(L, 2) ? NULL : &put, text))
		return 0;
	lua_pushstring(L, text.c_str());
	return 1;
}

static int nscript_image_print(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	const char *text = lua_tostring(L, 2);
	uint16 startx = lua_tointeger(L, 3);
	uint16 width = lua_tointeger(L, 4);
	uint16 x = lua_tointeger(L, 5);
	uint16 y = lua_tointeger(L, 6);
	uint8 color = lua_tointeger(L, 7);
	std::string translated;
	bool utf8 = nscript_lang_arg(L, 8, text, translated);

	if(utf8 && lua_isnoneornil(L, 8) && x > startx) // a line put in the middle by hand: the middle stays
	{
		const int at = x + ((int)cutScene->get_font()->getStringWidth(text) - cutScene->lang_width(translated)) / 2;
		x = at < 0 ? 0 : at;
	}
	cutScene->print_text(img, utf8 ? translated.c_str() : text, &x, &y, startx, width, color, utf8);

	lua_pushinteger(L, x);
	lua_pushinteger(L, y);

	return 2;
}

/* image_print_u6(img, text, ox, oy, xmax, ymax, align, color): u.exe's text box layout (see
 * ScriptCutscene::print_text_u6); returns the cursor (x, y) in the text window. Plan 70. */
static int nscript_image_print_u6(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	const char *text = lua_tostring(L, 2);
	uint16 ox = lua_tointeger(L, 3);
	uint16 oy = lua_tointeger(L, 4);
	uint16 xmax = lua_tointeger(L, 5);
	uint16 ymax = lua_tointeger(L, 6);
	uint8 align = lua_tointeger(L, 7);
	uint8 color = lua_tointeger(L, 8);
	uint16 x = 0;
	uint16 y = 0;

	if(img && text)
	{
		std::string translated;
		bool utf8 = nscript_lang_arg(L, 9, text, translated);
		cutScene->print_text_u6(img, utf8 ? translated.c_str() : text, ox, oy, xmax, ymax, align, color, &x, &y, utf8);
	}

	lua_pushinteger(L, x);
	lua_pushinteger(L, y);

	return 2;
}

static int nscript_image_draw_line(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	uint16 sx = lua_tointeger(L, 2);
	uint16 sy = lua_tointeger(L, 3);
	uint16 ex = lua_tointeger(L, 4);
	uint16 ey = lua_tointeger(L, 5);
	uint8 color = lua_tointeger(L, 6);

	if(img)
	{
		img->shp->draw_line(sx, sy, ex, ey, color);
	}

	return 0;
}

/* image_used_colours(img): a table of the colour indices found in the image data, without 0xFF (the pixels a shape
 * leaves uncovered). [U6 orig] the fades 0x2381D/0x23A16 take every colour in the window. Plan 52. */
static int nscript_image_used_colours(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	bool used[256];
	memset(used, 0, sizeof(used));

	if(img)
	{
		uint16 w, h;
		img->shp->get_size(&w, &h);
		unsigned char *data = img->shp->get_data();
		for(uint32 i = 0; i < (uint32)w * h; i++)
			used[data[i]] = true;
	}

	lua_newtable(L);
	int n = 1;
	for(int i = 0; i < 0xff; i++)
	{
		if(used[i])
		{
			lua_pushinteger(L, n++);
			lua_pushinteger(L, i);
			lua_settable(L, -3);
		}
	}

	return 1;
}

static int nscript_image_blit(lua_State *L)
{
	CSImage *dest_img = nscript_get_image_from_args(L, 1);
	CSImage *src_img = nscript_get_image_from_args(L, 2);
	uint16 x = lua_tointeger(L, 3);
	uint16 y = lua_tointeger(L, 4);

	if(dest_img && src_img)
	{
		dest_img->shp->blit(src_img->shp, x, y);
	}

	return 0;
}
static int nscript_image_update_effect(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	if(img)
	{
		img->updateEffect();
	}

	return 0;
}

static uint8 u6_flask_num_colors = 0;
static uint8 u6_flask_liquid_colors[8];

static int nscript_image_bubble_effect_add_color(lua_State *L)
{
	if(u6_flask_num_colors != 8)
	{
		u6_flask_liquid_colors[u6_flask_num_colors++] = lua_tointeger(L, 1);
	}

	return 0;
}

static int nscript_image_bubble_effect(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);

	if(img && u6_flask_num_colors > 0)
	{
		unsigned char *data = img->shp->get_data();
		uint16 w, h;
		img->shp->get_size(&w, &h);

		for(int i=0;i<w*h;i++)
		{
			if(*data != 0xff)
			{
				*data = u6_flask_liquid_colors[NUVIE_RAND()%u6_flask_num_colors];
			}

			data++;
		}

	}
	return 0;
}

static int nscript_image_set_transparency_colour(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	uint8 pal_index = lua_tointeger(L, 2);
	if(img)
	{
		unsigned char *data = img->shp->get_data();
		uint16 w, h;
		img->shp->get_size(&w, &h);
		for(int i=0;i<w * h;i++)
		{
			if(data[i] == pal_index)
				data[i] = 0xff;
		}
	}
	return 0;
}

static int nscript_image_static(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);

	if(img)
	{
		unsigned char *data = img->shp->get_data();
		uint16 w, h;
		img->shp->get_size(&w, &h);
		memset(data, 16, w * h);
		for(int i=0;i<1000;i++)
		{
			data[NUVIE_RAND()%(w*h)] = 0;
		}
	}
	return 0;
}

/* image_static_u6(img, start): u.exe's TV static (0x1708D-0x170E4): every pixel of the image, row by row, takes the
 * next byte of u.exe's code segment 0x6E9 from cs:start (start is rand & 0xE00) and is colour 15 when its low bit is
 * set, else 0. cs:0 is u.exe file offset 0x8890. Without u.exe the bits are random. Plan 61. */
static int nscript_image_static_u6(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	uint16 start = lua_tointeger(L, 2);

	if(img)
	{
		unsigned char *data = img->shp->get_data();
		uint16 w, h;
		img->shp->get_size(&w, &h);
		uint32 n = (uint32)w * h;

		std::vector<uint8> bytes(n, 0);
		bool read = false;
		std::string path;
		NuvieIOFileRead file;
		config_get_path(cutScene->get_config(), "u.exe", path);
		if(file.open(path.c_str()) && file.get_size() >= 0x8890 + (uint32)start + n)
		{
			file.seek(0x8890 + start);
			read = file.readToBuf(&bytes[0], n);
			file.close();
		}

		for(uint32 i = 0; i < n; i++)
		{
			uint8 bit = read ? (bytes[i] & 1) : (NUVIE_RAND() & 1);
			data[i] = bit ? 15 : 0;
		}
	}
	return 0;
}

/* image_bubbles_u6(img, start, first_row, cells): the gypsy jar's liquid, u.exe 0x143EC (VGA 0x145E2): the rows before
 * first_row (0-based) are cleared to 0xFF (see through); every pixel of the others, row by row, takes the next byte of
 * the helpers' code segment 0x406 from cs:start (start is rand % 0x800; cs:0 is u.exe file offset 0x5A60) and becomes
 * cells[(byte & 0xF) + 1] (cells: a table of 16 colours). Without u.exe the bytes are random. Plan 76. */
static int nscript_image_bubbles_u6(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	uint16 start = lua_tointeger(L, 2);
	int first_row = lua_tointeger(L, 3);
	uint8 cells[16];
	int i;

	if(img == NULL || !lua_istable(L, 4))
		return 0;
	for(i = 0; i < 16; i++)
	{
		lua_rawgeti(L, 4, i + 1);
		cells[i] = (uint8)lua_tointeger(L, -1);
		lua_pop(L, 1);
	}

	unsigned char *data = img->shp->get_data();
	uint16 w, h;
	img->shp->get_size(&w, &h);
	if(first_row < 0)
		first_row = 0;
	if(first_row > h)
		first_row = h;
	uint32 clear = (uint32)first_row * w;
	uint32 n = (uint32)(h - first_row) * w;
	memset(data, 0xff, clear);

	std::vector<uint8> bytes(n + 1, 0);
	bool read = false;
	std::string path;
	NuvieIOFileRead file;
	config_get_path(cutScene->get_config(), "u.exe", path);
	if(n > 0 && file.open(path.c_str()) && file.get_size() >= 0x5A60 + (uint32)start + n)
	{
		file.seek(0x5A60 + start);
		read = file.readToBuf(&bytes[0], n);
		file.close();
	}

	for(uint32 k = 0; k < n; k++)
	{
		uint8 b = read ? bytes[k] : (uint8)NUVIE_RAND();
		data[clear + k] = cells[b & 0xf];
	}
	return 0;
}

CSSprite *nscript_get_sprite_from_args(lua_State *L, int lua_stack_offset)
{
	CSSprite **s_sprite;
	CSSprite *sprite;

	s_sprite = (CSSprite **)lua_touserdata(L, 1);
	if(s_sprite == NULL)
		return NULL;

	sprite = *s_sprite;
	return sprite;
}

bool nscript_new_sprite_var(lua_State *L, CSSprite *sprite)
{
   CSSprite **userdata;

   userdata = (CSSprite **)lua_newuserdata(L, sizeof(CSSprite *));

   luaL_getmetatable(L, "nuvie.Sprite");
   lua_setmetatable(L, -2);

   *userdata = sprite;

   return true;
}

static int nscript_sprite_set(lua_State *L)
{
	CSSprite **s_sprite;
	CSSprite *sprite;
	const char *key;

	s_sprite = (CSSprite **)lua_touserdata(L, 1);
	if(s_sprite == NULL)
		return 0;

	sprite = *s_sprite;
	if(sprite == NULL)
		return 0;

	key = lua_tostring(L, 2);

	if(!strcmp(key, "x"))
	{
		sprite->x = lua_tointeger(L, 3);
		return 0;
	}

	if(!strcmp(key, "y"))
	{
		sprite->y = lua_tointeger(L, 3);
		return 0;
	}

	if(!strcmp(key, "opacity"))
	{
		int opacity = lua_tointeger(L, 3);
		sprite->opacity = (uint8)clamp(opacity, 0, 255);
		return 0;
	}

	if(!strcmp(key, "visible"))
	{
		sprite->visible = lua_toboolean(L, 3);
		return 0;
	}

	if(!strcmp(key, "image"))
	{
		if(sprite->image)
		{
			sprite->image->refcount--;
			if(sprite->image->refcount == 0)
				delete sprite->image;
		}

		sprite->image = nscript_get_image_from_args(L, 3);
		if(sprite->image)
			sprite->image->refcount++;

		return 0;
	}

	if(!strcmp(key, "clip_x"))
	{
		sprite->clip_rect.x = lua_tointeger(L, 3) + cutScene->get_x_off();
		return 0;
	}

	if(!strcmp(key, "clip_y"))
	{
		sprite->clip_rect.y = lua_tointeger(L, 3) + cutScene->get_y_off();
		return 0;
	}

	if(!strcmp(key, "clip_w"))
	{
		sprite->clip_rect.w = lua_tointeger(L, 3);
		return 0;
	}

	if(!strcmp(key, "clip_h"))
	{
		sprite->clip_rect.h = lua_tointeger(L, 3);
		return 0;
	}
	if(!strcmp(key, "text"))
	{
		const char *text = lua_tostring(L, 3);
		sprite->text = std::string(text);
	}
	if(!strcmp(key, "text_color"))
	{
		sprite->text_color = lua_tointeger(L, 3);
		return 0;
	}
  if(!strcmp(key, "text_align"))
  {
    int align_val = lua_tointeger(L, 3);
    sprite->text_align = (uint8) align_val;
    return 0;
  }
   return 0;
}


static int nscript_sprite_get(lua_State *L)
{
	CSSprite **s_sprite;
	CSSprite *sprite;
	const char *key;

	s_sprite = (CSSprite **)lua_touserdata(L, 1);
	if(s_sprite == NULL)
		return 0;

	sprite = *s_sprite;
	if(sprite == NULL)
		return 0;

	key = lua_tostring(L, 2);

	if(!strcmp(key, "x"))
	{
		lua_pushinteger(L, sprite->x);
		return 1;
	}

	if(!strcmp(key, "y"))
	{
		lua_pushinteger(L, sprite->y);
		return 1;
	}

	if(!strcmp(key, "opacity"))
	{
		lua_pushinteger(L, sprite->opacity);
		return 1;
	}

	if(!strcmp(key, "visible"))
	{
		lua_pushboolean(L, sprite->visible);
		return 1;
	}

	if(!strcmp(key, "image"))
	{
		if(sprite->image)
		{
			nscript_new_image_var(L, sprite->image);
			return 1;
		}
	}

	if(!strcmp(key, "text"))
	{
		lua_pushstring(L, sprite->text.c_str());
		return 1;
	}

	if(!strcmp(key, "text_color"))
	{
		lua_pushinteger(L, sprite->text_color);
		return 1;
	}

  if(!strcmp(key, "text_width"))
  {
    lua_pushinteger(L, cutScene->get_text_width(sprite->text.c_str()));
    return 1;
  }

return 0;
}

static int nscript_sprite_gc(lua_State *L)
{
   //DEBUG(0, LEVEL_INFORMATIONAL, "\nSprite garbage Collection!\n");

   CSSprite **p_sprite = (CSSprite **)lua_touserdata(L, 1);
   CSSprite *sprite;

   if(p_sprite == NULL)
      return false;

   sprite = *p_sprite;

   if(sprite)
   {
	   if(sprite->image)
	   {
		   if(nscript_dec_image_ref_count(sprite->image) == 0)
			   delete sprite->image;
	   }
	   cutScene->remove_sprite(sprite);
	   delete sprite;
   }

   return 0;
}

static int nscript_sprite_new(lua_State *L)
{
	CSSprite *sprite = new CSSprite();

	if(lua_gettop(L) >= 1 && !lua_isnil(L, 1))
	{
		sprite->image = nscript_get_image_from_args(L, 1);
		if(sprite->image)
			sprite->image->refcount++;
	}

	if(lua_gettop(L) >= 2 && !lua_isnil(L, 2))
	{
		sprite->x = lua_tointeger(L, 2);
	}

	if(lua_gettop(L) >= 3 && !lua_isnil(L, 3))
	{
		sprite->y = lua_tointeger(L, 3);
	}

	if(lua_gettop(L) >= 4 && !lua_isnil(L, 4))
	{
		sprite->visible = lua_toboolean(L, 4);
	}

	cutScene->add_sprite(sprite);

	nscript_new_sprite_var(L, sprite);
	return 1;
}

static int nscript_sprite_move_to_front(lua_State *L)
{
	CSSprite *sprite = nscript_get_sprite_from_args(L, 1);
	if(sprite)
	{
		cutScene->remove_sprite(sprite);
		cutScene->add_sprite(sprite);
	}

	return 0;
}

static int nscript_text_load(lua_State *L)
{
  const char *filename = lua_tostring(L, 1);
  uint8 idx = lua_tointeger(L, 2);

  std::vector<std::string> text = cutScene->load_text(filename, idx);

  if(text.empty())
  {
    return 0;
  }

  lua_newtable(L);

  for(uint16 i=0;i<text.size();i++)
  {
    lua_pushinteger(L, i);
    lua_pushstring(L,text[i].c_str());
    lua_settable(L, -3);
  }

  return 1;
}

static int nscript_midgame_load(lua_State *L)
{
  const char *filename = lua_tostring(L, 1);
  std::vector<CSMidGameData> v = cutScene->load_midgame_file(filename);

  if(v.empty())
  {
    return 0;
  }

  lua_newtable(L);

  for(uint16 i=0;i<v.size();i++)
  {
    lua_pushinteger(L, i);

    lua_newtable(L);

    lua_pushstring(L,"text");
    lua_newtable(L);
    for(uint16 j=0;j<v[i].text.size();j++)
      {
        lua_pushinteger(L, j);
        lua_pushstring(L,v[i].text[j].c_str());
        lua_settable(L, -3);
      }
    lua_settable(L, -3);

    lua_pushstring(L,"images");
    lua_newtable(L);
    for(uint16 j=0;j<v[i].images.size();j++)
      {
        lua_pushinteger(L, j);
        nscript_new_image_var(L, v[i].images[j]);
        lua_settable(L, -3);
      }
    lua_settable(L, -3);

    lua_settable(L, -3);
  }

  return 1;
}

static int nscript_canvas_set_bg_color(lua_State *L)
{
	uint8 color = lua_tointeger(L, 1);
	cutScene->set_bg_color(color);

	return 0;
}

static int nscript_canvas_set_palette(lua_State *L)
{
	const char *filename = lua_tostring(L, 1);
	uint8 idx = lua_tointeger(L, 2);

	cutScene->load_palette(filename, idx);

	return 0;
}

static int nscript_canvas_set_palette_entry(lua_State *L)
{
	uint8 idx = lua_tointeger(L, 1);
	uint8 r = lua_tointeger(L, 2);
	uint8 g = lua_tointeger(L, 3);
	uint8 b = lua_tointeger(L, 4);

	cutScene->set_palette_entry(idx, r, g, b);

	return 0;
}

static int nscript_canvas_rotate_palette(lua_State *L)
{
	uint8 idx = lua_tointeger(L, 1);
	uint8 len = lua_tointeger(L, 2);

	cutScene->rotate_palette(idx, len);

	return 0;
}

/* canvas_get_palette_entry(idx) -> r, g, b (8 bit, the 6 bit DAC value << 2) as last set through the cutscene.
 * [U6 orig] the fades read the DAC (0x24808). Plan 52. */
static int nscript_canvas_get_palette_entry(lua_State *L)
{
	uint8 idx = lua_tointeger(L, 1);
	uint8 r, g, b;

	cutScene->get_palette_entry(idx, &r, &g, &b);
	lua_pushinteger(L, r);
	lua_pushinteger(L, g);
	lua_pushinteger(L, b);

	return 3;
}

/* image_copy_pixel(dst, src, x, y): copies one pixel between two images of the same size (u.exe's dissolve 0x23F2C
 * moves single pixels). Out of range or different sizes: nothing. Plan 58. */
static int nscript_image_copy_pixel(lua_State *L)
{
	CSImage *dst = nscript_get_image_from_args(L, 1);
	CSImage *src = nscript_get_image_from_args(L, 2);
	int x = lua_tointeger(L, 3);
	int y = lua_tointeger(L, 4);

	if(dst && src)
	{
		uint16 dw, dh, sw, sh;
		dst->shp->get_size(&dw, &dh);
		src->shp->get_size(&sw, &sh);
		if(dw == sw && dh == sh && x >= 0 && y >= 0 && x < dw && y < dh)
			dst->shp->get_data()[y * dw + x] = src->shp->get_data()[y * sw + x];
	}

	return 0;
}

/* image_get_pixel(img, x, y): the colour index of one pixel (nil out of range). Plan 58. */
static int nscript_image_get_pixel(lua_State *L)
{
	CSImage *img = nscript_get_image_from_args(L, 1);
	int x = lua_tointeger(L, 2);
	int y = lua_tointeger(L, 3);

	if(img)
	{
		uint16 w, h;
		img->shp->get_size(&w, &h);
		if(x >= 0 && y >= 0 && x < w && y < h)
		{
			lua_pushinteger(L, img->shp->get_data()[y * w + x]);
			return 1;
		}
	}

	return 0;
}

/* canvas_snapshot(): a new 320x200 image of the colour indices the canvas shows from its sprite images (see
 * ScriptCutscene::compose_indices); u.exe keeps its screens as such buffers (the dissolve 0x23F2C reads them). Plan 58. */
static int nscript_canvas_snapshot(lua_State *L)
{
	U6Shape *shp = new U6Shape();
	if(shp->init(320, 200) == false)
		return 0;

	// canvas_snapshot(true): the sprites of the frame shown last (see canvas_hold_frame) instead (plan 72)
	if(lua_toboolean(L, 1))
		cutScene->get_shown_frame(shp->get_data());
	else
	{
		cutScene->compose_indices(shp->get_data());
		cutScene->lang_snapshot(shp);
	}

	CSImage *image = new CSImage(shp);
	nscript_new_image_var(L, image);
	return 1;
}

/* canvas_hold_frame(on): [U6 orig] while a mouse button is held, 0x171E1 waits (0x171FC-0x1720D) without drawing or
 * copying anything; the screen keeps the frame shown last and only the INT 1Ch work (the stars, the palette turns) goes
 * on. While on, canvas_update shows that frame again (its sprites as they were, the stars over it) whatever the sprites
 * are now; off, the sprites are drawn again. Plan 72. */
static int nscript_canvas_hold_frame(lua_State *L)
{
	cutScene->set_hold_frame(lua_toboolean(L, 1));
	return 0;
}

/* canvas_timer_rotate_palette(idx, len): turns entries idx..idx+len-1 (the last one to the front) on every second
 * BIOS tick from now on, as u.exe's INT 1Ch callback 0x1744C does for 0x90-0x9F in the stones scene; len 0 stops it.
 * Plan 56. */
static int nscript_canvas_timer_rotate_palette(lua_State *L)
{
	uint8 idx = lua_tointeger(L, 1);
	uint8 len = lua_tointeger(L, 2);

	cutScene->set_timer_palette_rotation(idx, len);

	return 0;
}

/* canvas_stars_start(file, count): the gargoyle intro's star callback 0x1C1E2 from now on (see star_tick); count is
 * the shuffle modulus ds:60B0. false when the file cannot be read. canvas_stars_stop(): no more ticks, the twinkling
 * stars stay on screen. canvas_stars_flush(): the twinkling stars go (the original copied or cleared the screen).
 * Plan 62. */
static int nscript_canvas_stars_start(lua_State *L)
{
	const char *filename = lua_tostring(L, 1);
	uint16 count = lua_tointeger(L, 2);

	lua_pushboolean(L, filename != NULL && cutScene->start_stars(filename, count));
	return 1;
}

static int nscript_canvas_stars_stop(lua_State *L)
{
	cutScene->stop_stars();
	return 0;
}

static int nscript_canvas_stars_flush(lua_State *L)
{
	cutScene->flush_stars();
	return 0;
}

/* canvas_used_colours(): a table of the colour indices the 320x200 canvas shows from its sprite images (see
 * ScriptCutscene::get_used_colours). [U6 orig] the fades 0x2381D/0x23A16 take every colour in the window. Plan 53. */
static int nscript_canvas_used_colours(lua_State *L)
{
	bool used[256];

	// canvas_used_colours(x0, y0, x1, y1): only that inclusive rectangle ([U6 orig] the fades scan their window) (plan 59)
	if(lua_gettop(L) >= 4)
		cutScene->get_used_colours(used, lua_tointeger(L, 1), lua_tointeger(L, 2), lua_tointeger(L, 3), lua_tointeger(L, 4));
	else
		cutScene->get_used_colours(used);

	lua_newtable(L);
	int n = 1;
	for(int i = 0; i < 256; i++)
	{
		if(used[i])
		{
			lua_pushinteger(L, n++);
			lua_pushinteger(L, i);
			lua_settable(L, -3);
		}
	}

	return 1;
}

static int nscript_canvas_set_update_interval(lua_State *L)
{
	uint16 loop_interval = lua_tointeger(L, 1);

	cutScene->set_update_interval(loop_interval);
	return 0;
}

static int nscript_canvas_set_solid_bg(lua_State *L)
{
  bool solid_bg = lua_toboolean(L, 1);
  cutScene->set_solid_bg(solid_bg);
  return 0;
}

static int nscript_canvas_set_opacity(lua_State *L)
{
	uint8 opacity = lua_tointeger(L, 1);

	cutScene->set_screen_opacity(opacity);
	return 0;
}

/* The window's close request (SDL_QUIT) while a cutscene draws or reads the input ends the scene's script with this Lua error; the
 * callers then end the program (Nuvie::playIntro false, Game::quit after the ending). Script::call_function prints
 * nothing for it. The original has no window to close. Plan 113e. */
bool nscript_window_closed = false;

// Only where the program ends with the scene: before the game (no Event yet) and U6's end sequence - Martian Dreams also
// draws with the canvas in the middle of the game (an obelisk, the hatch).
static bool cutscene_can_close()
{
	return Game::get_game()->get_event() == NULL || Game::get_game()->get_game_type() == NUVIE_GAME_U6;
}

static int cutscene_window_closed(lua_State *L)
{
	nscript_window_closed = true;
	return luaL_error(L, "window closed");
}

static int nscript_canvas_update(lua_State *L)
{
	cutScene->update();
	if(!cutscene_can_close())
		return 0;
	SDL_Event event;
	SDL_PumpEvents();
	if(SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_QUIT, SDL_QUIT) > 0)
		return cutscene_window_closed(L);
	return 0;
}

static int nscript_canvas_show(lua_State *L)
{
  cutScene->moveToFront();
  return 0;
}

static int nscript_canvas_hide(lua_State *L)
{
	cutScene->Hide();
	return 0;
}

static int nscript_canvas_hide_all_sprites(lua_State *L)
{
	cutScene->hide_sprites();
	return 0;
}

static int nscript_canvas_string_length(lua_State *L)
{
	Font *font = cutScene->get_font();
	const char *str = lua_tostring(L, 1);

	if(lua_type(L, 2) == LUA_TSTRING && cutScene->has_lang()) // (plan 137: "utf8")
		lua_pushinteger(L, cutScene->lang_width(str));
	else
		lua_pushinteger(L, font->getStringWidth(str));
	return 1;
}

static int nscript_canvas_rotate_game_palette(lua_State *L)
{
  bool val = lua_toboolean(L, 1);
  cutScene->enable_game_palette_rotation(val);
  return 0;
}

static int nscript_music_play(lua_State *L)
{
	uint16 song_num = 0;
	const char *filename = lua_tostring(L, 1);

	if(lua_gettop(L) >= 2 && !lua_isnil(L, 2))
	{
		song_num = lua_tointeger(L, 2);
	}

	cutScene->get_sound_manager()->musicPlay(filename, song_num);

	return 0;
}

static int nscript_music_stop(lua_State *L)
{
  cutScene->get_sound_manager()->musicStop();

  return 0;
}

static int nscript_get_mouse_x(lua_State *L)
{
	int x, y;
	cutScene->get_screen()->get_mouse_location(&x, &y);
	x -= cutScene->get_x_off();
	lua_pushinteger(L, x);
	return 1;
}

static int nscript_get_mouse_y(lua_State *L)
{
	int x, y;
	cutScene->get_screen()->get_mouse_location(&x, &y);
	y -= cutScene->get_y_off();
	lua_pushinteger(L, y);
	return 1;
}

static int nscript_input_poll(lua_State *L)
{
	SDL_Event event;
	bool poll_mouse_motion;
	if(lua_isnil(L, 1))
		poll_mouse_motion = false;
	else
		poll_mouse_motion = lua_toboolean(L, 1);
	while(SDL_PollEvent(&event))
	{
		if(GUI::get_gui())
			GUI::get_gui()->right_event_discarded(&event); // not dispatched to the widgets (plan 46)
		if(event.type == SDL_QUIT && cutscene_can_close())
			return cutscene_window_closed(L);
		//FIXME do something here.
		KeyBinder *keybinder = Game::get_game()->get_keybinder();
#ifdef HAVE_JOYSTICK_SUPPORT
		if(event.type >= SDL_JOYAXISMOTION && event.type <= SDL_JOYBUTTONUP)
		{
			event.key.keysym.sym = keybinder->get_key_from_joy_events(&event);
			if(event.key.keysym.sym == SDLK_UNKNOWN) // make sure button isn't mapped or is in deadzone
				return 0; // pretend nothing happened
			event.type = SDL_KEYDOWN;
			event.key.keysym.mod = KMOD_NONE;
		}
#endif
		if(event.type == SDL_KEYDOWN)
		{
			SDL_Keysym key = event.key.keysym;
			if((((key.mod & KMOD_CAPS) == KMOD_CAPS && (key.mod & KMOD_SHIFT) == 0) || ((key.mod & KMOD_CAPS) == 0 && (key.mod & KMOD_SHIFT)))
			   && key.sym >= SDLK_a && key.sym <= SDLK_z)
				key.sym = (SDL_Keycode)(key.sym -32);
			// [U6 orig] u.exe main menu 0x1198F: getch's Ctrl-Q (0x11, with or without Shift) quits. Only outside the game
			// (no Event: the intro), where nuvie's quit action does nothing; the in-game ending keeps the quit dialog.
			// Other Ctrl letters stay with the key binder (sound toggles); 0 and 1 already mean mouse click and motion.
			if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->get_event() == NULL
			   && (key.mod & KMOD_CTRL) && !(key.mod & (KMOD_ALT | KMOD_GUI)) && (key.sym == SDLK_q || key.sym == 'Q'))
			{
				lua_pushinteger(L, 0x11);
				return 1;
			}
			if(key.sym > 0xFF || !isprint((char)key.sym) || (key.mod &KMOD_ALT) || (key.mod &KMOD_CTRL)|| (key.mod &KMOD_GUI))
			{
				ActionType a = keybinder->get_ActionType(key);
				switch(keybinder->GetActionKeyType(a))
				{
					case WEST_KEY: lua_pushinteger(L, INPUT_KEY_LEFT); return 1;
					case EAST_KEY: lua_pushinteger(L, INPUT_KEY_RIGHT); return 1;
					case SOUTH_KEY: lua_pushinteger(L, INPUT_KEY_DOWN); return 1;
					case NORTH_KEY: lua_pushinteger(L, INPUT_KEY_UP); return 1;
					case CANCEL_ACTION_KEY: key.sym = SDLK_ESCAPE; break;
					case DO_ACTION_KEY: key.sym = SDLK_RETURN; break;
					default: if(keybinder->handle_always_available_keys(a)) return 0; break;
				}
			}
			lua_pushinteger(L, key.sym);
			return 1;
		}
		if(event.type == SDL_MOUSEBUTTONDOWN)
		{
			lua_pushinteger(L, 0);
			return 1;
		}
		if(poll_mouse_motion && event.type == SDL_MOUSEMOTION)
		{
			lua_pushinteger(L, 1);
			return 1;
		}
	}

	return 0;
}

/* The scan code byte input_getch() still owes after giving the 0 of an extended key, -1 if none ([U6 orig] the DOS
 * console driver keeps it for the next read). Only input_getch() and input_flush_keys() use it. Plan 83. */
static int getch_pending = -1;

/* input_getch(): the next byte u.exe's getch 0x20F95 (DOS INT 21h AH=07h) would read, or nil when no key is waiting.
 * A key the BIOS turns into AL 0 or 0xE0 with a scan code (arrows, F keys, Alt + letters, ...) gives 0 now and the
 * scan code on the next call (U6DosKey.h, plan 83). Every key the BIOS keeps goes to the caller (the original's keys
 * come first); a key it drops (Alt-Enter, GUI keys, ...) only runs nuvie's always-available actions. A joystick
 * direction gives the arrow's two bytes, cancel ESC and confirm CR. Mouse events only update the state that
 * input_mouse_held() and get_mouse_x/y() read. */
static int nscript_input_getch(lua_State *L)
{
	if(getch_pending >= 0)
	{
		lua_pushinteger(L, getch_pending);
		getch_pending = -1;
		return 1;
	}
	SDL_Event event;
	while(SDL_PollEvent(&event))
	{
		if(GUI::get_gui())
			GUI::get_gui()->right_event_discarded(&event); // as input_poll (plan 46)
		if(event.type == SDL_QUIT && cutscene_can_close())
			return cutscene_window_closed(L);
		KeyBinder *keybinder = Game::get_game()->get_keybinder();
#ifdef HAVE_JOYSTICK_SUPPORT
		if(event.type >= SDL_JOYAXISMOTION && event.type <= SDL_JOYBUTTONUP)
		{
			SDL_Keysym key;
			memset(&key, 0, sizeof(key));
			key.sym = keybinder->get_key_from_joy_events(&event);
			if(key.sym == SDLK_UNKNOWN)
				continue;
			key.mod = KMOD_NONE;
			ActionType a = keybinder->get_ActionType(key);
			switch(keybinder->GetActionKeyType(a))
			{
				case NORTH_KEY: getch_pending = 0x48; lua_pushinteger(L, 0); return 1;
				case SOUTH_KEY: getch_pending = 0x50; lua_pushinteger(L, 0); return 1;
				case WEST_KEY: getch_pending = 0x4b; lua_pushinteger(L, 0); return 1;
				case EAST_KEY: getch_pending = 0x4d; lua_pushinteger(L, 0); return 1;
				case CANCEL_ACTION_KEY: lua_pushinteger(L, 0x1b); return 1;
				case DO_ACTION_KEY: lua_pushinteger(L, 0x0d); return 1;
				default: keybinder->handle_always_available_keys(a); break;
			}
			continue;
		}
#endif
		if(event.type == SDL_KEYDOWN)
		{
			Uint16 ax;
			if(U6DosKey::bios_key(event.key.keysym.scancode, event.key.keysym.mod, &ax))
			{
				uint8 al = ax & 0xff;
				uint8 ah = ax >> 8;
				if((al == 0 || al == 0xe0) && ah != 0)
				{
					getch_pending = ah;
					lua_pushinteger(L, 0);
					return 1;
				}
				lua_pushinteger(L, al);
				return 1;
			}
			keybinder->handle_always_available_keys(keybinder->get_ActionType(event.key.keysym));
		}
	}
	return 0;
}

/* input_mouse_held(): whether the left or right mouse button is down ([U6 orig] u.exe ds:5046/5047, the middle one is
 * not read), as of the last events taken (input_poll). Plan 51. */
static int nscript_input_mouse_held(lua_State *L)
{
	lua_pushboolean(L, (SDL_GetMouseState(NULL, NULL) & (SDL_BUTTON(SDL_BUTTON_LEFT) | SDL_BUTTON(SDL_BUTTON_RIGHT))) != 0);
	return 1;
}

/* input_flush_keys(): drops the key presses waiting ([U6 orig] u.exe 0x19A23 empties the BIOS key buffer only);
 * mouse and other events stay queued. Plan 53. */
static int nscript_input_flush_keys(lua_State *L)
{
	getch_pending = -1; // [U6 orig] 0x19A23 reads the waiting bytes away too (plan 83)
	SDL_PumpEvents();
	SDL_FlushEvent(SDL_KEYDOWN);
	return 0;
}

/* input_pump(): updates the mouse state for input_mouse_held without taking any event ([U6 orig] the button wait
 * 0x171FC-0x1720D leaves the key buffer alone). Plan 53. */
static int nscript_input_pump(lua_State *L)
{
	SDL_PumpEvents();
	return 0;
}

static int nscript_config_set(lua_State *L)
{
	const char *config_key = lua_tostring(L, 1);

	if(lua_isstring(L, 2))
	{
		cutScene->get_config()->set(config_key, lua_tostring(L, 2));
	}
	else if(lua_isnumber(L, 2))
	{
		cutScene->get_config()->set(config_key, (int)lua_tointeger(L, 2));
	}
	else if(lua_isboolean(L, 2))
	{
		cutScene->get_config()->set(config_key, (bool)lua_toboolean(L, 2));
	}

	return 0;
}

/* config_write(): writes the configuration to its file now. [U6 orig] u.exe 0x14066 writes the new character straight
 * into savegame\objlist (0x1414D-0x14170) before the creation returns, so it is there even if the game is never
 * saved; the intro writes config/newgame and config/newgamedata the same way. Plan 82. */
static int nscript_config_write(lua_State *L)
{
	cutScene->get_config()->write();
	return 0;
}

/* u6_game_in_progress(): true when the savegame has a character already ([U6 orig] u.exe 0x14066: savegame\objlist 0x1C72
 * is not 0) - Create and Transfer a Character are refused then. Plan 112w. */
static int nscript_u6_game_in_progress(lua_State *L)
{
	lua_pushboolean(L, SaveManager::u6_game_in_progress(cutScene->get_config()));
	return 1;
}

/* [U6 orig] u.exe 0x245A6 on one of its four paths: the whole file, which must have 1 to 0xFFFF bytes. DOS names have no
 * case: small and capital letters are tried. */
static bool u6_transfer_file(const std::string &dir, const char *sub, const char *name, std::string &data)
{
	std::string subs[2], names[2];
	subs[0] = sub; names[0] = name;
	subs[1] = subs[0]; names[1] = names[0];
	for(size_t i = 0; i < subs[1].length(); i++) subs[1][i] = toupper((unsigned char)subs[1][i]);
	for(size_t i = 0; i < names[1].length(); i++) names[1][i] = toupper((unsigned char)names[1][i]);

	for(int i = 0; i < 4; i++)
	{
		if(subs[0].empty() && i >= 2)
			break;
		std::string path = dir + "/" + (subs[i / 2].empty() ? "" : subs[i / 2] + "/") + names[i % 2];
		FILE *f = fopen(path.c_str(), "rb");
		if(f == NULL)
			continue;
		std::vector<char> buf(0x10000);
		size_t n = fread(&buf[0], 1, buf.size(), f);
		bool failed = ferror(f) != 0;
		fclose(f);
		if(failed || n == 0 || n == buf.size())
			continue;
		data.assign(&buf[0], n);
		return true;
	}
	return false;
}

/* u6_transfer_read(letter): Transfer a Character's look at drive "A".."K" ([U6 orig] 0x138E0-0x1393C, plan 112v):
 * \party.sav, \ultima\party.sav (Ultima IV), \saved.gam, \ultima\saved.gam (Ultima V), the first that can be read.
 * Returns 4 or 5 and its bytes, or nil. A drive's root is the host directory config/ultima6/drive_a .. drive_k; without
 * the key C is the Ultima VI directory and the others are drives that are not there. */
static int nscript_u6_transfer_read(lua_State *L)
{
	const char *letter = luaL_checkstring(L, 1);
	char drive = (char)tolower((unsigned char)letter[0]);
	std::string dir, data;

	cutScene->get_config()->value(std::string("config/ultima6/drive_") + drive, dir, "");
	if(dir.empty() && drive == 'c')
		cutScene->get_config()->value("config/ultima6/gamedir", dir, "");
	if(dir.empty())
		return 0;

	int kind = 0;
	if(u6_transfer_file(dir, "", "party.sav", data) || u6_transfer_file(dir, "ultima", "party.sav", data))
		kind = 4;
	else if(u6_transfer_file(dir, "", "saved.gam", data) || u6_transfer_file(dir, "ultima", "saved.gam", data))
		kind = 5;
	if(kind == 0)
		return 0;
	lua_pushinteger(L, kind);
	lua_pushlstring(L, data.data(), data.length());
	return 2;
}

/* u6_bell(): the console's BEL ([U6 orig] u.exe 0x13952 writes character 7 to stdout) as dosbox-x's INT 10h sounds it:
 * PIT 2 with 0x528 (904 Hz) for 1/3 s, nothing else going on (432 units of 17 samples at 22050 Hz). Returns false at once
 * when no sound can be made. Plan 112v. */
static int nscript_u6_bell(lua_State *L)
{
	SoundManager *sm = cutScene->get_sound_manager();
	U6AmbientPcm::Program *p = new U6AmbientPcm::Program(sm && sm->is_audio_enabled() && sm->is_sfx_enabled());
	p->event(U6Ambient::BEEP, 432, 904, 0, 0, 0);
	if(sm)
		lua_pushboolean(L, sm->playU6AmbientProgram(p));
	else
		{ delete p; lua_pushboolean(L, false); }
	return 1;
}

ScriptCutscene::ScriptCutscene(GUI *g, Configuration *cfg, SoundManager *sm) : GUI_Widget(NULL)
{
	config = cfg;
	gui = g;

	cursor = Game::get_game()->get_cursor();
	x_off = Game::get_game()->get_game_x_offset();
	y_off = Game::get_game()->get_game_y_offset();

	x_off += (Game::get_game()->get_game_width() - 320)/2; // center it
	y_off += (Game::get_game()->get_game_height() - 200)/2; // center it

	nuvie_game_t game_type = Game::get_game()->get_game_type();

	GUI_Widget::Init(NULL, 0, 0, g->get_width(), g->get_height());

	clip_rect.x = x_off;
	clip_rect.y = y_off;
	clip_rect.w = 320;
	clip_rect.h = 200;

	screen = g->get_screen();
	gui->AddWidget(this);
	Hide();
	sound_manager = sm;

	//FIXME this should be loaded by script.
	std::string path;


	font = new WOUFont();

	if(game_type == NUVIE_GAME_U6)
	{
		config_get_path(config, "u6.set", path);
		font->init(path.c_str());
	}
	// plan 137: the opening runs before the game's own catalog and fonts are there
	lang = NULL;
	lang_font = NULL;
	if(game_type == NUVIE_GAME_U6 && (lang = LangCatalog::create_scenes(config)) != NULL)
	{
		std::string dir;
		LangCatalog::directory(config, dir);
		build_path(dir, "font8.dat", path);
		lang_font = new LangFont();
		if(!lang_font->load(path))
		{
			DEBUG(0,LEVEL_ERROR,"no font for the language: %s\n", path.c_str());
			delete lang_font;
			delete lang;
			lang_font = NULL;
			lang = NULL;
		}
		else
			screen->use_large_letters(dir); // plan 138
	}
	//FIXME load other fonts for MD / SE if needed here.
	if(game_type == NUVIE_GAME_SE)
	{
	    std::string path;
	    U6Lib_n lib_file;

	    config_get_path(config, "savage.fnt", path);

	    lib_file.open(path,4,NUVIE_GAME_SE); //can be either SE or MD just as long as it isn't set to U6 type.

	    unsigned char *buf = lib_file.get_item(0);
	    font->initWithBuffer(buf, lib_file.get_item_size(0)); //buf will be freed by ~Font()
	}

	if(game_type == NUVIE_GAME_MD)
	{
	    std::string path;
	    U6Lib_n lib_file;

	    config_get_path(config, "fonts.lzc", path);

	    lib_file.open(path,4,NUVIE_GAME_MD);

	    unsigned char *buf = lib_file.get_item(0);
	    font->initWithBuffer(buf, lib_file.get_item_size(0)); //buf will be freed by ~Font()
	}
	next_time = 0;
	loop_interval = 40;

	screen_opacity = 255;
	bg_color = 0;
	solid_bg = true;
	rotate_game_palette = false;
	palette = NULL;
	memset(palette_shadow, 0, sizeof(palette_shadow));
	timer_rot_idx = 0;
	timer_rot_len = 0;
	timer_rot_start = 0;
	timer_rot_ticks = 0;
	timer_rot_toggle = 0;
	stars_on = false;
	shown_frame.resize(320 * 200);
	shown_frame_valid = false;
	hold_frame = false;
	stars_start = 0;
	stars_ticks = 0;
	garg_rot_toggle = 0;
	garg_tick = 0;
	star_count = 0;
	star_first = 0;
	star_lfsr = 1;
	memset(star_x, 0, sizeof(star_x));
	memset(star_y, 0, sizeof(star_y));
	memset(star_c, 0, sizeof(star_c));
	memset(star_lit, 0, sizeof(star_lit));
}

ScriptCutscene::~ScriptCutscene()
{
	delete font;
	delete lang_font;
	delete lang;
}

bool ScriptCutscene::lang_text(const std::string &english, const std::string *put, std::string &text) const
{
	return lang && lang->scene(english, put, text);
}

/* the width of a character: the letters of the language are 8 pixels wide */
int ScriptCutscene::char_width(uint32 cp, bool utf8) const
{
	return utf8 && cp > 0x7F ? 8 : ((WOUFont *)font)->getCharWidth((uint8)cp);
}

int ScriptCutscene::lang_width(const std::string &text) const
{
	int width = 0;
	uint32 cp;
	for(size_t i = 0; i < text.length();)
	{
		i += LangText::next(text, i, cp);
		width += char_width(cp, true);
	}
	return width;
}

/* a character of the language onto a picture ('?' when the font has none); nothing outside it */
void ScriptCutscene::draw_lang_char(CSImage *image, uint32 cp, int x, int y, uint8 color, bool note)
{
	uint16 img_w, img_h;
	image->shp->get_size(&img_w, &img_h);
	const uint8 *rows = cp > 0x7F && lang_font ? lang_font->glyph(cp) : NULL;
	if(!rows)
	{
		const uint8 c = cp > 0x7F ? '?' : (uint8)cp;
		if(x >= 0 && y >= 0 && x + ((WOUFont *)font)->getCharWidth(c) <= img_w && y + ((WOUFont *)font)->getCharHeight() <= img_h)
			((WOUFont *)font)->drawCharToShape(image->shp, c, x, y, color);
		return;
	}
	unsigned char *data = image->shp->get_data();
	const uint8 *large = note ? screen->large_letter(cp) : NULL;
	const LangLetters::Pixels px = { data, img_w, 1, img_w, img_h };
	if(large)
		lang_letters.before(px, x, y);
	for(int j = 0; j < 8; j++)
		for(int i = 0; i < 8; i++)
			if((rows[j] >> (7 - i) & 1) && x + i >= 0 && x + i < img_w && y + j >= 0 && y + j < img_h)
				data[(y + j) * img_w + x + i] = color;
	if(large)
		lang_letters.after(px, cp, rows, large, x, y);
}

/* Plan 138: the letters to be seen in the sprites' pictures (lang_seen), and the pictures without their strokes; false: none.
 * What is drawn then shows the ground of each letter, whatever the palette, the opacity and the sprites over it make of it. */
bool ScriptCutscene::lang_erase()
{
	std::map<CSImage *, std::vector<LangLetters::Found> > letters;
	lang_seen.clear();
	lang_erased.clear();
	for(std::list<CSSprite *>::iterator it = sprite_list.begin(); it != sprite_list.end(); it++)
	{
		CSSprite *s = *it;
		if(!s->visible || s->image == NULL || s->opacity == 0 || s->image->getScale() != 100)
			continue;
		uint16 w, h, hx, hy;
		s->image->shp->get_size(&w, &h);
		s->image->shp->get_hot_point(&hx, &hy);
		if(!letters.count(s->image))
		{
			const LangLetters::Pixels px = { s->image->shp->get_data(), w, 1, w, h };
			lang_letters.find(px, letters[s->image]);
		}
		const std::vector<LangLetters::Found> &found = letters[s->image];
		const SDL_Rect &cr = s->clip_rect.w != 0 ? s->clip_rect : clip_rect;
		for(size_t i = 0; i < found.size(); i++)
		{
			LangSeen seen;
			seen.x = s->x - hx + found[i].x;
			seen.y = s->y - hy + found[i].y;
			seen.cp = found[i].cp;
			if(seen.x >= 0 && seen.y >= 0 && seen.x + 8 <= 320 && seen.y + 8 <= 200 && seen.x + x_off >= cr.x && seen.y + y_off >= cr.y
			   && seen.x + x_off + 8 <= cr.x + cr.w && seen.y + y_off + 8 <= cr.y + cr.h)
				lang_seen.push_back(seen);
		}
	}
	if(lang_seen.empty())
		return false;
	for(std::map<CSImage *, std::vector<LangLetters::Found> >::iterator it = letters.begin(); it != letters.end(); it++)
	{
		if(it->second.empty())
			continue;
		uint16 w, h;
		it->first->shp->get_size(&w, &h);
		unsigned char *data = it->first->shp->get_data();
		lang_erased.push_back(std::make_pair(it->first, std::vector<uint8>(data, data + w * h)));
		for(size_t i = 0; i < it->second.size(); i++)
		{
			const LangLetters::Found &f = it->second[i];
			for(int k = 0; k < 64; k++)
				if(f.small[k / 8] & (0x80 >> (k % 8)))
					data[(f.y + k / 8) * w + f.x + k % 8] = (uint8)f.under[k];
		}
	}
	return true;
}

void ScriptCutscene::lang_put_back()
{
	for(size_t i = 0; i < lang_erased.size(); i++)
		memcpy(lang_erased[i].first->shp->get_data(), &lang_erased[i].second[0], lang_erased[i].second.size());
	lang_erased.clear();
}

void ScriptCutscene::lang_snapshot(U6Shape *shp)
{
	if(!screen->has_large_letters() || !lang_erase())
		return;
	std::vector<uint8> ground(320 * 200);
	compose_indices(&ground[0]);
	lang_put_back();
	const LangLetters::Pixels px = { shp->get_data(), 320, 1, 320, 200 }, below = { &ground[0], 320, 1, 320, 200 };
	for(size_t i = 0; i < lang_seen.size(); i++)
	{
		LangSeen &s = lang_seen[i];
		LangLetters::read(below, s.x, s.y, s.under);
		lang_letters.before(px, s.x, s.y, s.under);
		lang_letters.after(px, s.cp, lang_font->glyph(s.cp), screen->large_letter(s.cp), s.x, s.y, false, true);
	}
}

/* Plan 137: letters that are part of a picture, in the language of the configuration (scene.txt: "G <file> <picture> <row>"). The
 * picture is changed as it is loaded; its size, its border and the set of its colours - the fades take a step for each - stay.
 *  - the main menu: five rows, each of a colour of its own (the script lights the chosen one through the palette) with a light
 *    edge at the upper left and a dark one at the lower right, on stone; the letters twice as large
 *  - the buttons of the character maker: the letter to be pressed in another colour (here: the Latin letters); the letters and their
 *    edge change colours, the dark one is easier to read in letters of many strokes */
struct LangRow
{
	uint8 ground, light, shade; // light: 0 = none
	sint8 shade_x, shade_y;
	uint8 scale;
	uint8 key;                  // the colour of Latin letters (0: as the others)
	bool swapped;               // the letters in the shade's colour, the shade in the letters'
};

/* the row whose letters have this colour: they go, and the text comes into their middle. false: no such letters */
bool ScriptCutscene::lang_row(CSImage *image, const std::string &text, uint8 colour, const LangRow &row)
{
	uint16 w16, h16;
	image->shp->get_size(&w16, &h16);
	const int w = w16, h = h16;
	unsigned char *data = image->shp->get_data();
	const std::vector<uint8> before(data, data + w * h);
	int x0 = w, x1 = -1, y0 = h, y1 = -1;

	for(int y = 0; y < h; y++)
		for(int x = 0; x < w; x++)
			if(before[y * w + x] == colour || (row.key && before[y * w + x] == row.key))
			{
				x0 = std::min(x0, x); x1 = std::max(x1, x);
				y0 = std::min(y0, y); y1 = std::max(y1, y);
				for(int j = std::max(y - 2, 0); j <= std::min(y + 2, h - 1); j++)
					for(int i = std::max(x - 2, 0); i <= std::min(x + 2, w - 1); i++)
					{
						const uint8 c = before[j * w + i];
						if(c == colour || c == row.shade || (row.light && c == row.light) || (row.key && (c == row.key || c == colour + 1))) // (55: a few pixels of the buttons' letters)
							data[j * w + i] = row.ground;
					}
			}
	if(x1 < 0)
		return false;

	const int s = row.scale;
	const uint8 shade = row.swapped ? colour : row.shade;
	const LangLetters::Pixels px8 = { data, w, 1, w, h };
	std::vector<LangSeen> drawn; // plan 138
	const int left = (x0 + x1 + 1 - lang_width(text) * s) / 2, top = (y0 + y1 + 1 - 8 * s) / 2;
	for(int pass = 0; pass < 3; pass++) // the light edge, the dark one, the letters
	{
		if(pass == 0 && !row.light)
			continue;
		const int dx = pass == 0 ? -1 : pass == 1 ? row.shade_x : 0, dy = pass == 0 ? -1 : pass == 1 ? row.shade_y : 0;
		int x = left;
		uint32 cp;
		for(size_t i = 0; i < text.length();)
		{
			i += LangText::next(text, i, cp);
			const int cw = char_width(cp, true);
			U6Shape letter; // (on a small picture of its own: 1 where it is drawn)
			letter.init(cw, 8);
			memset(letter.get_data(), 0, cw * 8);
			CSImage small(&letter);
			draw_lang_char(&small, cp, 0, 0, 1, false);
			const uint8 *large = cp > 0x7F && lang_font && lang_font->has(cp) ? screen->large_letter(cp) : NULL; // (plan 138: twice as large as they are, or to be shown over them)
			if(large && s == 1 && pass == 2)
			{
				LangSeen seen;
				seen.x = x; seen.y = top; seen.cp = cp;
				if(LangLetters::read(px8, x, top, seen.under))
					drawn.push_back(seen);
			}
			const bool latin = (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
			const uint8 c = pass == 0 ? row.light : pass == 1 ? shade : latin && row.key ? row.key : row.swapped ? row.shade : colour;
			for(int j = 0; j < 8 * s; j++)
				for(int k = 0; k < cw * s; k++)
				{
					const int px = x + k + dx, py = top + j + dy;
					const bool dot = large && s == 2 ? large[j * 2 + k / 8] >> (7 - k % 8) & 1 : letter.get_data()[j / s * cw + k / s] != 0;
					if(dot && px >= 2 && px < w - 2 && py >= 2 && py < h - 2)
						data[py * w + px] = c;
				}
			x += cw * s;
		}
	}
	// a colour that went away altogether: one pixel of the shade gets it
	bool had[256] = { false }, has[256] = { false };
	for(int i = 0; i < w * h; i++)
	{
		had[before[i]] = true;
		has[data[i]] = true;
	}
	for(int c = 0, i = 0; c < 256; c++)
		if(had[c] && !has[c])
		{
			while(i < w * h && data[i] != shade)
				i++;
			if(i < w * h)
				data[i++] = c;
		}
	for(size_t i = 0; i < drawn.size(); i++)
	{
		lang_letters.before(px8, drawn[i].x, drawn[i].y, drawn[i].under);
		lang_letters.after(px8, drawn[i].cp, lang_font->glyph(drawn[i].cp), screen->large_letter(drawn[i].cp), drawn[i].x, drawn[i].y, false, true);
	}
	return true;
}

void ScriptCutscene::lang_picture(CSImage *image, const char *filename, int idx)
{
	static const uint8 menu[5] = { 14, 33, 34, 35, 36 };
	static const LangRow stone = { 21, 24, 18, 1, 1, 2, 0, false }, button = { 64, 0, 61, -1, 1, 1, 12, true };
	if(!lang || !filename || !image)
		return;
	const bool is_menu = !strcmp(filename, "mainmenu.shp");
	for(int r = 0; r < (is_menu ? 5 : 1); r++)
	{
		char place[64];
		std::string text;
		snprintf(place, sizeof(place), "%s %d %d", filename, idx, r);
		if(lang->picture(place, text))
			lang_row(image, text, is_menu ? menu[r] : 54, is_menu ? stone : button);
	}
}

uint16 ScriptCutscene::draw_lang_string(CSImage *image, const std::string &text, uint16 x, uint16 y, uint8 color)
{
	uint32 cp;
	for(size_t i = 0; i < text.length();)
	{
		i += LangText::next(text, i, cp);
		draw_lang_char(image, cp, x, y, color);
		x += char_width(cp, true);
	}
	return x;
}

bool ScriptCutscene::is_lzc(const char *filename)
{
  if(strlen(filename) > 4 && strcasecmp((const char *)&filename[strlen(filename)-4], ".lzc") == 0)
    return true;

  return false;
}

CSImage *ScriptCutscene::load_image_from_lzc(std::string filename, uint16 idx, uint16 sub_idx)
{
  CSImage *image;
  U6Lib_n lib_n;
  unsigned char *buf = NULL;

  if(!lib_n.open(filename, 4, NUVIE_GAME_MD))
  {
    return NULL;
  }

  if(idx >= lib_n.get_num_items())
  {
    return NULL;
  }

  buf = lib_n.get_item(idx,NULL);
  NuvieIOBuffer io;
  io.open(buf, lib_n.get_item_size(idx), false);
  U6Lib_n lib1;
  lib1.open(&io, 4, NUVIE_GAME_MD);

  if(sub_idx >= lib1.get_num_items())
  {
    return NULL;
  }

  U6Shape *shp = new U6Shape();
  if(shp->load(&lib1, (uint32)sub_idx))
  {
    image = new CSImage(shp);
  }

  free(buf);

  return image;
}

CSImage *ScriptCutscene::load_image(const char *filename, int idx, int sub_idx)
{
	U6Lib_n lib_n;
	std::string path;
	CSImage *image = NULL;

	config_get_path(config, filename, path);

  if(is_lzc(filename))
  {
    return load_image_from_lzc(path, (uint16)idx, (uint16)sub_idx);
  }

	U6Shape *shp = new U6Shape();

	if(idx >= 0)
	{
	  U6Lzw lzw;

	  U6Lib_n lib_n;
	  uint32 decomp_size;
	  unsigned char *buf = lzw.decompress_file(path.c_str(), decomp_size);
	  NuvieIOBuffer io;
	  io.open(buf, decomp_size, false);
	  if(lib_n.open(&io, 4, NUVIE_GAME_MD))
	  {
	    if(shp->load(&lib_n, (uint32)idx))
	    {
	      image = new CSImage(shp);
	    }
	  }
	  free(buf);
	}
	else
	{
		if(shp->load(path))
		{
			image = new CSImage(shp);
		}
	}

	if(image == NULL)
		delete shp;

	return image;
}

std::vector<std::vector<CSImage *> > ScriptCutscene::load_all_images(const char *filename)
{
	std::string path;
	CSImage *image = NULL;

	config_get_path(config, filename, path);



	std::vector<std::vector<CSImage *> > v;
	U6Lzw lzw;

	U6Lib_n lib_n;
	unsigned char *buf = NULL;

	if(is_lzc(filename))
	{
		if(!lib_n.open(path, 4, NUVIE_GAME_MD))
		{
			return v;
		}
		for(uint32 idx=0;idx<lib_n.get_num_items();idx++)
		{
			buf = lib_n.get_item(idx,NULL);
			NuvieIOBuffer io;
			io.open(buf, lib_n.get_item_size(idx), false);
			U6Lib_n lib1;
			lib1.open(&io, 4, NUVIE_GAME_MD);
			//printf("lib_size = %d\n", lib1.get_num_items());
			std::vector<CSImage *> v1;
			for(uint32 idx1=0;idx1<lib1.get_num_items();idx1++)
			{
				U6Shape *shp = new U6Shape();
				if(shp->load(&lib1, (uint32)idx1))
				{
					image = new CSImage(shp);
					v1.push_back(image);
				}
			}
			free(buf);
			buf=NULL;
			v.push_back(v1);
		}
	}
	else
	{
		uint32 decomp_size;
		buf = lzw.decompress_file(path.c_str(), decomp_size);
		NuvieIOBuffer io;
		io.open(buf, decomp_size, false);
		if(!lib_n.open(&io, 4, NUVIE_GAME_MD))
		{
			free(buf);
			return v;
		}

		for(uint32 idx=0;idx<lib_n.get_num_items();idx++)
		{
			std::vector<CSImage *> v1;
			U6Shape *shp = new U6Shape();
			if(shp->load(&lib_n, (uint32)idx))
			{
				image = new CSImage(shp);
				v1.push_back(image);
				v.push_back(v1);
			}
		}
	}

	if(buf)
		free(buf);

	return v;

}

void load_images_from_lib(std::vector<CSImage *> *images, U6Lib_n *lib, uint32 index)
{
  unsigned char *buf = lib->get_item(index,NULL);
  if(buf == NULL)
  {
    return;
  }

  NuvieIOBuffer io;
  io.open(buf, lib->get_item_size(index), false);
  U6Lib_n lib1;
  lib1.open(&io, 4, NUVIE_GAME_MD);

  for(uint16 i=0;i<lib1.get_num_items();i++)
  {
    U6Shape *shp = new U6Shape();
    if(shp->load(&lib1, i))
    {
      images->push_back(new CSImage(shp));
    }
  }
  free(buf);
}

std::vector<CSMidGameData> ScriptCutscene::load_midgame_file(const char *filename)
{
  std::string path;
  U6Lib_n lib_n;
  std::vector<CSMidGameData> v;
  nuvie_game_t game_type = Game::get_game()->get_game_type();

  config_get_path(config, filename, path);

  if(!lib_n.open(path, 4, NUVIE_GAME_MD))
  {
    return v;
  }

  for(uint32 idx=0;idx<lib_n.get_num_items();)
  {
    if(game_type == NUVIE_GAME_MD && idx == 0) //Skip the first entry in the lib for MD it is *bogus*
    {
      idx++;
      continue;
    }

    CSMidGameData data;
    for(int i=0;i<3;i++,idx++)
    {
      unsigned char *buf = lib_n.get_item(idx, NULL);
      data.text.push_back(string((const char*)buf));
      free(buf);
    }

    load_images_from_lib(&data.images, &lib_n, idx++);

    if(game_type == NUVIE_GAME_MD)
    {
      load_images_from_lib(&data.images, &lib_n, idx++);
    }

    v.push_back(data);
  }

  return v;
}

std::vector<std::string> ScriptCutscene::load_text(const char *filename, uint8 idx)
{
  std::string path;
  U6Lib_n lib_n;
  std::vector<string> v;
  unsigned char *buf = NULL;

  config_get_path(config, filename, path);

  if(!lib_n.open(path, 4, NUVIE_GAME_MD) || idx >= lib_n.get_num_items())
  {
    return v;
  }

  buf = lib_n.get_item(idx, NULL);
  uint16 len = lib_n.get_item_size(idx);
  if(buf != NULL)
  {
    uint16 start=0;
    for(uint16 i=0;i<len;i++)
    {
      if(buf[i] == '\r')
      {
        buf[i] = '\0';
        v.push_back(string((const char*)&buf[start]));
        i++;
        buf[i] = '\0'; // skip the '\n' character
        start=i+1;
      }
    }

    free(buf);
  }

  return v;
}

/* [U6 orig] the text boxes of u.exe (plan 70). The text routine 0x19A0B fills its window (xmin 0, ymin 0 .. xmax, ymax,
 * inclusive) with colour 0x31 (mcgadrv 0xC), buffers the text and lays it out once with 0x228DC; 0x1BBC5 then copies the
 * window opaquely onto the box at (ox, oy). Layout 0x228EF, from the cursor (0, 0):
 *  - a line runs from its start to the last space before the width summed from the cursor reaches xmax (or to just past
 *    a NUL / newline); with no such space it is the first word;
 *  - align 2 centres it: x += (xmax - x + 1 - width + 1) >> 1 when it fits; 1 puts it at the right; 3 (and others)
 *    justifies a line that does not end the text or a paragraph: the leading spaces and the first word as they are,
 *    then each later space gets (spare / spaces) more pixels and the first (spare % spaces) one more;
 *  - after a line not ended by NUL / newline: newline and the next line's leading spaces skipped.
 * A glyph (0x235E0, mcgadrv 0x12) wraps first when x + w - 1 > xmax, is drawn opaquely (font 15 = color, 0 = 0x31) and
 * moves x by its width, x clamped to xmax; newline: x = 0, y += font height (the screen scroll at ymax never happens in
 * the intro, so y stays). Returns the cursor in *x, *y. */
void ScriptCutscene::print_text_u6(CSImage *image, const char *s, uint16 ox, uint16 oy, uint16 xmax, uint16 ymax, uint8 align, uint8 color, uint16 *x, uint16 *y, bool utf8)
{
	WOUFont *f = (WOUFont *)font;
	uint16 img_w, img_h;
	image->shp->get_size(&img_w, &img_h);
	unsigned char *data = image->shp->get_data();
	uint16 h = f->getCharHeight();

	for(int j = 0; j <= ymax; j++)
		for(int i = 0; i <= xmax; i++)
			if(ox + i < img_w && oy + j < img_h)
				data[(oy + j) * img_w + ox + i] = 0x31;

	std::string str = s;
	std::vector<uint32> t; // (plan 137: characters; English: its bytes)
	for(size_t i = 0; i < str.length();)
	{
		uint32 cp = (uint8)str[i];
		i += utf8 ? LangText::next(str, i, cp) : 1;
		t.push_back(cp);
	}
	t.push_back(0);

	int cx = 0;
	int cy = 0;
	#define U6W(c) char_width(c, utf8)
	#define U6_NEWLINE() { cx = 0; if(cy + h < ymax) cy += h; }
	#define U6_PUTC(c) { uint32 ch_ = (c); \
		if(ch_ == 0xd) cx = 0; \
		else if(ch_ == 0xa) U6_NEWLINE() \
		else { \
			int w_ = U6W(ch_); \
			if(cx + w_ - 1 > xmax) U6_NEWLINE() \
			if(ox + cx + w_ <= img_w && oy + cy + h <= img_h) \
				{ if(utf8) draw_lang_char(image, ch_, ox + cx, oy + cy, color); \
				  else f->drawCharToShape(image->shp, (uint8)ch_, ox + cx, oy + cy, color); } \
			cx += w_; \
			if(cx > xmax) cx = xmax; \
		} }

	size_t p = 0;
	for(;;)
	{
		size_t start = p;
		size_t e = p;
		if(t[p] != 0)
		{
			size_t si = p;
			for(;;)
			{
				uint32 al = t[si++];
				if(al == 0 || al == 0xa)
					break;
				if(al == 0x20)
				{
					si--;
					break;
				}
			}
			e = si;
		}
		int sum = cx;
		for(size_t si = p;;)
		{
			uint32 al = t[si];
			if(al == 0 || al == 0xa)
			{
				e = si + 1;
				break;
			}
			if(al == 0x20)
				e = si;
			si++;
			sum += U6W(al);
			if(sum >= xmax)
				break;
		}
		int avail = xmax - cx + 1;
		int width = 0;
		for(size_t i = start; i < e; i++)
			width += U6W(t[i]);

		size_t from = start;
		if(align == 1)
			cx = (t[start] != 0 && width <= avail) ? xmax - width + 1 : 0;
		else if(align == 2)
		{
			if(t[start] != 0 && width <= avail)
				cx += (avail - width + 1) >> 1;
		}
		else if(align != 0 && !(width >= avail || t[e - 1] == 0 || t[e - 1] == 0xa))
		{
			while(t[from] == 0x20)
			{
				U6_PUTC(0x20);
				width -= U6W(0x20);
				from++;
			}
			while(t[from] != 0x20)
			{
				U6_PUTC(t[from]);
				width -= U6W(t[from]);
				from++;
			}
			int dx = xmax - cx + 1 - width;
			int n = 0;
			for(size_t k = from; k < e; k++)
				if(t[k] == 0x20)
					n++;
			if(n > 0)
			{
				int q = dx / n;
				int r = dx % n;
				for(; from < e && t[from] != 0; from++)
				{
					U6_PUTC(t[from]);
					if(t[from] == 0x20)
					{
						cx += q;
						if(r)
						{
							r--;
							cx++;
						}
					}
				}
			}
		}
		for(; from < e && t[from] != 0; from++)
			U6_PUTC(t[from]);

		p = e;
		uint32 last = t[p - 1];
		if(last != 0 && last != 0xa)
		{
			U6_NEWLINE();
			while(t[p] == 0x20)
				p++;
		}
		if(last == 0)
			break;
	}
	#undef U6_PUTC
	#undef U6_NEWLINE
	#undef U6W

	*x = cx;
	*y = cy;
}

void ScriptCutscene::print_text(CSImage *image, const char *s, uint16 *x, uint16 *y, uint16 startx, uint16 width, uint8 color, bool utf8)
{
	#define TEXT_WIDTH(s) (utf8 ? lang_width(s) : (int)font->getStringWidth((s).c_str()))
	#define DRAW_TEXT(s) (utf8 ? draw_lang_string(image, s, *x, *y, color) : ((WOUFont *)font)->drawStringToShape(image->shp, (s).c_str(), *x, *y, color))
	int len=*x-startx;
	size_t start=0;
	size_t found;
	std::string str = s;
	std::list<std::string> tokens;
	int space_width = font->getStringWidth(" ");
	//uint16 x1 = startx;

	  found=str.find_first_of(" ", start);
	  while (found!=string::npos)
	  {
	    std::string token = str.substr(start,found-start);

	    int token_len = TEXT_WIDTH(token);

	    if(len + token_len + space_width > width)
	    {
	    	//FIXME render line here.
	    	list<std::string>::iterator it;
	    	int new_space = 0;
	    	if(tokens.size() > 1)
	    		new_space = floor((width - (len - space_width * (tokens.size() - 1))) / (tokens.size() - 1));

	    	  for(it=tokens.begin() ; it != tokens.end() ; it++ )
	    	  {
	    		  *x = DRAW_TEXT((*it));
	    		  *x += new_space;
	    	  }
	    	*y += 8;
	    	*x = startx;
	    	len = token_len + space_width;
	    	tokens.clear();
	    	tokens.push_back(token);
	    }
	    else
	    {
	    	tokens.push_back(token);
	    	len += token_len + space_width;
	    }

	    start = found + 1;
	    found=str.find_first_of(" ", start);
	  }

	  list<std::string>::iterator it;

	  for(it=tokens.begin() ; it != tokens.end() ; it++ )
	  {
	  	 *x = DRAW_TEXT((*it));
	  	 *x += space_width;
	  }

	  if(start < str.length())
	  {
		std::string token = str.substr(start, str.length() - start);
	    if(len + TEXT_WIDTH(token) > width)
	    {
	    	*y += 8;
	    	*x = startx;
	    }
	  	*x = DRAW_TEXT(token);
	  }


	#undef DRAW_TEXT
	#undef TEXT_WIDTH
	//font->drawStringToShape(image->shp, string, x, y, color);
}

void ScriptCutscene::load_palette(const char *filename, int idx)
{
	NuvieIOFileRead file;
	uint8 buf[0x240+1];
	uint8 unpacked_palette[0x300];
	std::string path;

	config_get_path(config, filename, path);


	if(file.open(path.c_str()) == false)
	{
		DEBUG(0,LEVEL_ERROR,"loading palette.\n");
		return;
	}

	if(file.read4() == DELUXE_PAINT_MAGIC || has_file_extension(filename, ".lbm"))
	{
		//deluxe paint palette file.
		file.seek(0x30);
		file.readToBuf(unpacked_palette, 0x300);
	}
	else if(has_file_extension(filename, ".pal"))
	{
		U6Lib_n lib;
		lib.open(path, 4, NUVIE_GAME_MD);
		unsigned char *decomp_buf = lib.get_item(0,NULL);
		memcpy(unpacked_palette, &decomp_buf[idx * 0x300], 0x300);

		free(decomp_buf);
	}
	else
	{
		file.seek(idx * 0x240);

		file.readToBuf(buf, 0x240);
		buf[0x240] = 0; //protect from buf[byte_pos+1] overflow when processing last byte of data.

	    for (int i = 0; i < 0x100; i++)
	    {
	        for (int j = 0; j < 3; j++)
	        {
	            int byte_pos = (i*3*6 + j*6) / 8;
	            int shift_val = (i*3*6 + j*6) % 8;
	            int color = ((buf[byte_pos] +
	                        (buf[byte_pos+1] << 8))
	                        >> shift_val) & 0x3F;
	            unpacked_palette[i*3+j] = (uint8) (color << 2);
	        }
	    }
	}

	/*
	printf("GIMP Palette\nName: U6 ending\n#\n");
	for (int i = 0; i < 0x100; i++)
	{
		for (int j = 0; j < 3; j++)
		{
			printf("% 3d ", unpacked_palette[i*3+j]);
		}
		printf(" untitled\n");
	}
	*/
	memcpy(palette_shadow, unpacked_palette, 0x300);
	screen->set_palette(unpacked_palette);
}

void ScriptCutscene::set_palette_entry(uint8 idx, uint8 r, uint8 g, uint8 b)
{
	palette_shadow[idx*3] = r;
	palette_shadow[idx*3+1] = g;
	palette_shadow[idx*3+2] = b;
	screen->set_palette_entry(idx, r, g, b);
}

void ScriptCutscene::rotate_palette(uint8 idx, uint8 length)
{
	// the shadow turns the same way as Screen::rotate_palette: the last entry becomes the first
	if(length > 0)
	{
		uint8 tmp[3];
		memcpy(tmp, &palette_shadow[(idx + length - 1) * 3], 3);
		memmove(&palette_shadow[(idx + 1) * 3], &palette_shadow[idx * 3], (length - 1) * 3);
		memcpy(&palette_shadow[idx * 3], tmp, 3);
	}
	screen->rotate_palette(idx, length);
}

/* The colour indices the visible sprite images leave on the 320x200 canvas: drawn in paint order over bg_color with
 * the clipping of Display() (the sprite's clip_rect when its w is set, else the canvas; 0xFF is transparent). Text and
 * partial opacity (an RGB blend) are not composed; sprites at opacity 0 are left out. Plan 53 (split out in plan 58). */
void ScriptCutscene::compose_indices(uint8 *buf, bool with_stars)
{
	memset(buf, bg_color, 320 * 200);

	for(std::list<CSSprite *>::iterator it = sprite_list.begin(); it != sprite_list.end(); it++)
	{
		CSSprite *s = *it;
		if(!s->visible || s->image == NULL || s->opacity == 0)
			continue;

		uint16 w, h, hx, hy;
		s->image->shp->get_size(&w, &h);
		s->image->shp->get_hot_point(&hx, &hy);
		unsigned char *data = s->image->shp->get_data();
		SDL_Rect *cr = s->clip_rect.w != 0 ? &s->clip_rect : &clip_rect;
		sint32 cx0 = cr->x - x_off, cy0 = cr->y - y_off; // canvas coordinates
		sint32 cx1 = cx0 + cr->w, cy1 = cy0 + cr->h;

		for(sint32 j = 0; j < h; j++)
		{
			sint32 y = s->y - hy + j;
			if(y < 0 || y >= 200 || y < cy0 || y >= cy1)
				continue;
			for(sint32 i = 0; i < w; i++)
			{
				sint32 x = s->x - hx + i;
				if(x < 0 || x >= 320 || x < cx0 || x >= cx1)
					continue;
				uint8 p = data[j * w + i];
				if(p != 0xff)
					buf[y * 320 + x] = p;
			}
		}
	}

	if(!with_stars)
		return;
	// the twinkling stars over the sprites (plan 62)
	for(int i = 0; i < 200; i++)
	{
		if(star_lit[i] && star_x[i] < 320 && star_y[i] < 200)
			buf[star_y[i] * 320 + star_x[i]] = 0xf;
	}
}

/* the sprites of the frame shown last, as colour indices; false (and the current sprites) before the first frame */
bool ScriptCutscene::get_shown_frame(uint8 *buf)
{
	if(!shown_frame_valid)
	{
		compose_indices(buf, false);
		return false;
	}
	memcpy(buf, &shown_frame[0], 320 * 200);
	return true;
}

void ScriptCutscene::get_used_colours(bool used[256], int x0, int y0, int x1, int y1)
{
	std::vector<uint8> buf(320 * 200);
	compose_indices(&buf[0]);

	if(x0 < 0) x0 = 0;
	if(y0 < 0) y0 = 0;
	if(x1 > 319) x1 = 319;
	if(y1 > 199) y1 = 199;

	memset(used, 0, 256 * sizeof(bool));
	for(int y = y0; y <= y1; y++)
		for(int x = x0; x <= x1; x++)
			used[buf[y * 320 + x]] = true;
}

void ScriptCutscene::set_timer_palette_rotation(uint8 idx, uint8 length)
{
	timer_rot_idx = idx;
	timer_rot_len = length;
	timer_rot_start = SDL_GetTicks();
	timer_rot_ticks = 0;
	timer_rot_toggle = 0; // [U6 orig] ds:1308 starts at 0: the first tick turns the palette
}

/* [U6 orig] 0x1C7CC-0x1CA47 (plan 62): starpos.dat (LZW) holds 200 x, 200 y and 200 colour words; the first count are
 * shuffled by 512 swaps of (rand % count, rand % count); ds:60B2 = rand % 255 + 1, ds:60AE = 0; the first group is
 * written white without a check; then the callback runs every BIOS tick. ds:40CC and ds:40CE are not reset. */
bool ScriptCutscene::start_stars(const char *filename, uint16 count)
{
	std::string path;
	uint32 size = 0;
	U6Lzw lzw;

	config_get_path(config, filename, path);
	unsigned char *buf = lzw.decompress_file(path.c_str(), size);
	if(buf == NULL)
		return false;
	if(size < 1200 || count == 0 || count > 200)
	{
		free(buf);
		return false;
	}
	for(int i = 0; i < 200; i++)
	{
		star_x[i] = buf[i * 2] + (buf[i * 2 + 1] << 8);
		star_y[i] = buf[0x190 + i * 2] + (buf[0x190 + i * 2 + 1] << 8);
		star_c[i] = buf[0x320 + i * 2] + (buf[0x320 + i * 2 + 1] << 8);
	}
	free(buf);

	star_count = count;
	for(int i = 0; i < 0x200; i++)
	{
		uint16 a = NUVIE_RAND() % count;
		uint16 b = NUVIE_RAND() % count;
		uint16 t;
		t = star_x[a]; star_x[a] = star_x[b]; star_x[b] = t;
		t = star_y[a]; star_y[a] = star_y[b]; star_y[b] = t;
		t = star_c[a]; star_c[a] = star_c[b]; star_c[b] = t;
	}
	star_lfsr = NUVIE_RAND() % 0xff + 1;
	star_first = 0;

	memset(star_lit, 0, sizeof(star_lit));
	for(int i = star_first; i <= star_first + star_lfsr % 5; i++)
		star_lit[i] = true;

	stars_on = true;
	stars_start = SDL_GetTicks();
	stars_ticks = 0;
	return true;
}

/* [U6 orig] the callback 0x1C1E2 (VGA), once a BIOS tick (plan 62): the rotation of 0xE8-0xEF when ds:40CC is 0, ds:40CC
 * toggled; when the old ds:40CE is a multiple of 4 the stars of the group (ds:60AE .. + ds:60B2 % 5) that show white go
 * back to their colour; ds:40CE + 1; at a multiple of 20 the group moves on 7 (mod ds:60B0), the 8-bit LFSR ds:60B2
 * steps (0xB8) and the stars of the new group that show their own colour turn white. */
void ScriptCutscene::star_tick()
{
	if(garg_rot_toggle == 0)
		rotate_palette(0xe8, 8);
	garg_rot_toggle = (garg_rot_toggle == 0) ? 1 : 0;

	std::vector<uint8> screen_buf(320 * 200);
	bool composed = false;

	if((garg_tick & 3) == 0)
	{
		for(int i = star_first; i <= star_first + star_lfsr % 5 && i < 200; i++)
			star_lit[i] = false; // a lit star shows white; the original writes its colour back
	}
	garg_tick++;
	if(garg_tick % 20 == 0)
	{
		star_first = (star_first + 7) % star_count;
		if(star_lfsr & 1)
			star_lfsr = (star_lfsr >> 1) ^ 0xb8;
		else
			star_lfsr = star_lfsr >> 1;
		for(int i = star_first; i <= star_first + star_lfsr % 5 && i < 200; i++)
		{
			if(star_x[i] >= 320 || star_y[i] >= 200)
				continue;
			if(!composed)
			{
				// the screen the callback reads: while a button is held (plan 72) the frame shown last with the stars
				// lit now, else the current sprites with them
				if(hold_frame && shown_frame_valid)
				{
					memcpy(&screen_buf[0], &shown_frame[0], 320 * 200);
					for(int k = 0; k < 200; k++)
					{
						if(star_lit[k] && star_x[k] < 320 && star_y[k] < 200)
							screen_buf[star_y[k] * 320 + star_x[k]] = 0xf;
					}
				}
				else
					compose_indices(&screen_buf[0]);
				composed = true;
			}
			if(screen_buf[star_y[i] * 320 + star_x[i]] == star_c[i])
				star_lit[i] = true;
		}
	}
}

void ScriptCutscene::get_palette_entry(uint8 idx, uint8 *r, uint8 *g, uint8 *b)
{
	*r = palette_shadow[idx*3];
	*g = palette_shadow[idx*3+1];
	*b = palette_shadow[idx*3+2];
}

void ScriptCutscene::set_update_interval(uint16 interval)
{
	loop_interval = interval;
}

void ScriptCutscene::set_screen_opacity(uint8 new_opacity)
{
	screen_opacity = new_opacity;
}

void ScriptCutscene::hide_sprites()
{
	for(std::list<CSSprite *>::iterator it = sprite_list.begin(); it != sprite_list.end(); it++)
	{
		CSSprite *s = *it;
		if(s->visible)
			s->visible = false;
	}
}

void ScriptCutscene::update()
{
	if(cutScene->Status() == WIDGET_HIDDEN)
	{
		cutScene->Show();
		gui->force_full_redraw();
	}

	if(rotate_game_palette)
	{
	  GamePalette *palette = Game::get_game()->get_palette();
	  if(palette)
	  {
	    palette->rotatePalette();
	  }
	}

	// [U6 orig] the INT 1Ch rotation (plan 56): BIOS ticks of 65536 / 1193182 s since it was started, every one that
	// finds the toggle at 0 turns the palette (0x1744C); all ticks due are caught up before drawing
	if(timer_rot_len > 0)
	{
		Uint64 elapsed = (Uint64)(SDL_GetTicks() - timer_rot_start);
		uint32 ticks = (uint32)(elapsed * 1193182 / 65536 / 1000);
		while(timer_rot_ticks < ticks)
		{
			timer_rot_ticks++;
			if(timer_rot_toggle == 0)
				rotate_palette(timer_rot_idx, timer_rot_len);
			timer_rot_toggle ^= 1;
		}
	}
	// [U6 orig] the gargoyle intro's callback 0x1C1E2, also caught up tick by tick (plan 62)
	if(stars_on)
	{
		Uint64 elapsed = (Uint64)(SDL_GetTicks() - stars_start);
		uint32 ticks = (uint32)(elapsed * 1193182 / 65536 / 1000);
		while(stars_ticks < ticks)
		{
			stars_ticks++;
			star_tick();
		}
	}
	gui->Display();
	screen->preformUpdate();
	sound_manager->update();
	wait();
}

void ScriptCutscene::wait()
{
    uint32 now = SDL_GetTicks();
    if ( next_time <= now ) {
        next_time = now+loop_interval;
        return;
    }

    uint32 delay = next_time-now;
    next_time += loop_interval;
    SDL_Delay(delay);
}

/* Show the widget  */
/* the ground, the sprites, the stars and the fade */
void ScriptCutscene::draw_scene(bool full_redraw, bool held)
{
  if(solid_bg)
  {
    if(full_redraw)
      screen->fill(bg_color,0,0,area.w, area.h);
    else
      screen->fill(bg_color,x_off,y_off,320, 200);
  }

	if(screen_opacity > 0 && held)
		screen->blit(x_off, y_off, &shown_frame[0], 8, 320, 200, 320, false, &clip_rect, 255);

	if(screen_opacity > 0 && !held)
	{
		for(std::list<CSSprite *>::iterator it = sprite_list.begin(); it != sprite_list.end(); it++)
		{
			CSSprite *s = *it;
			if(s->visible)
			{
				if(s->image)
				{
					uint16 w, h;
					s->image->shp->get_size(&w, &h);
					uint16 x, y;
					s->image->shp->get_hot_point(&x, &y);
					screen->blit(x_off+s->x-x, y_off+s->y-y, s->image->shp->get_data(), 8, w, h, w, true, s->clip_rect.w != 0 ? &s->clip_rect : &clip_rect, s->opacity);
				}

				if(s->text.length() > 0)
				{
				  if(s->text_align != 0)
				  {
            display_wrapped_text(s);
				  }
				  else
				  {
				    if (s->text_color == 0xffff)
				    {
				      font->drawString(screen, s->text.c_str(), s->x + x_off, s->y + y_off);
				    }
				    else
				    {
				      font->drawString(screen, s->text.c_str(), s->x + x_off, s->y + y_off, (uint8) s->text_color, (uint8) s->text_color);
				    }
				  }
				}
			}
		}
	}

	if(screen_opacity > 0)
	{
		// [U6 orig] the twinkling stars the gargoyle intro writes straight to the screen (plan 62)
		for(int i = 0; i < 200; i++)
		{
			if(star_lit[i] && star_x[i] < 320 && star_y[i] < 200)
				screen->fill(0xf, x_off + star_x[i], y_off + star_y[i], 1, 1);
		}

		if(screen_opacity < 255)
		{
			screen->fade(x_off,y_off,320,200, screen_opacity, bg_color);
		}
	}
}

void ScriptCutscene::Display(bool full_redraw)
{
	if(cursor && cursor->is_visible())
		cursor->clear();

	// [U6 orig] a held mouse button (plan 72): the frame shown last again, drawn opaquely
	bool held = hold_frame && shown_frame_valid;

	const bool large = !held && screen_opacity > 0 && screen->has_large_letters() && lang_erase();
	if(large)
	{ // plan 138: once without the letters, for the ground of each
		std::vector<uint8> pixels;
		screen->keep_pixels(pixels);
		draw_scene(full_redraw, held);
		for(size_t i = 0; i < lang_seen.size(); i++)
			screen->lang_letter_pixels(x_off + lang_seen[i].x, y_off + lang_seen[i].y, lang_seen[i].under);
		screen->put_back_pixels(pixels);
		lang_put_back();
	}

	draw_scene(full_redraw, held);

	if(large)
		for(size_t i = 0; i < lang_seen.size(); i++)
		{
			const LangSeen &s = lang_seen[i];
			screen->lang_letter_before(x_off + s.x, y_off + s.y, s.under);
			screen->lang_letter_after(s.cp, lang_font->glyph(s.cp), x_off + s.x, y_off + s.y, false, true);
		}

	// the frame just shown, kept for a held button (plan 72)
	if(!held)
	{
		compose_indices(&shown_frame[0], false);
		shown_frame_valid = true;
	}

	if(cursor)
		cursor->display();

	if(full_redraw)
		screen->update(0,0,area.w,area.h);
	else
		screen->update(x_off,y_off,320, 200);
}

void ScriptCutscene::Hide()
{
  GUI_Widget::Hide();
  gui->force_full_redraw();
}

void ScriptCutscene::display_wrapped_text(CSSprite *s)
{
  uint8 text_color = (uint8) s->text_color;

  size_t start=0;
  size_t found;
  std::string str = s->text + "^";
  std::list<std::string> tokens;
  int y = s->y;


  std::string line = "";

    found=str.find_first_of("^", start);
    while (found!=string::npos)
    {
      std::string token = str.substr(start,found-start);

      y = display_wrapped_text_line(token, text_color, s->x, y, s->text_align);

      start = found + 1;
      found=str.find_first_of("^", start);
    }
}

int ScriptCutscene::display_wrapped_text_line(std::string str, uint8 text_color, int x, int y, uint8 align_val)
{

  //font->drawString(screen, s->text.c_str(), s->x + x_off, s->y + y_off, text_color, text_color);
  int len=0;
  size_t start=0;
  size_t found;
  str = str + " ";
  std::list<std::string> tokens;
  int space_width = font->getStringWidth(" ");
  //uint16 x1 = startx;
  int width = 320 - x * 2;

  int char_height = font->getCharHeight();

  std::string line = "";

    found=str.find_first_of(" ", start);
    while (found!=string::npos)
    {
      std::string token = str.substr(start,found-start);

      int token_len = font->getStringWidth(token.c_str());

      if(len + token_len > width)
      {
        if(len > 0)
        {
          len -= space_width;
        }
        font->drawString(screen, line.c_str(), x + x_off + (align_val == 1 ? 0 : (width - len)) / 2, y + y_off, text_color, text_color);
        line = "";
        y += char_height + 2;
        len = 0;
      }

      len += token_len + space_width;
      line = line + token + " ";

      start = found + 1;
      found=str.find_first_of(" ", start);
    }

    if(len > 0)
    {
      len -= space_width;
      font->drawString(screen, line.c_str(), x + x_off + (align_val == 1 ? 0 : (width - len)) / 2, y + y_off, text_color, text_color);
      y += char_height + 2;
    }

    return y;
}
void CSImage::setScale(uint16 percentage)
{
	if(scale == percentage)
	{
		return;
	}

	if(scaled_shp)
		delete scaled_shp;

	scale = percentage;
	if(scale == 100)
	{
		scaled_shp = NULL;
		shp = orig_shp;
		return;
	}

	uint16 sw, sh;
	uint16 sx, sy;

	uint16 tw, th;
	uint16 tx, ty;

	float scale_factor = (float)scale / 100;

	orig_shp->get_size(&sw, &sh);
	orig_shp->get_hot_point(&sx, &sy);

	tw = (uint16)((float)sw * scale_factor);
	th = (uint16)((float)sh * scale_factor);
	tx = (uint16)((float)sx * scale_factor);
	ty = (uint16)((float)sy * scale_factor);

	scaled_shp = new U6Shape();
	if(!scaled_shp->init(tw,th,tx,ty))
	{
		scale = 100;
		delete scaled_shp;
		scaled_shp = NULL;
		return;
	}

	scale_rect_8bit(orig_shp->get_data(), scaled_shp->get_data(), sw, sh, tw, th);
	shp = scaled_shp;

	return;
}

CSStarFieldImage::CSStarFieldImage(U6Shape *shape) : CSImage(shape)
{
	shp->get_size(&w, &h);

	for(int i=0;i<STAR_FIELD_NUM_STARS;i++)
	{
		stars[i].color = 2;
		stars[i].line = NULL;
	}
}

void CSStarFieldImage::updateEffect()
{
	unsigned char *data = shp->get_data();

	memset(data, 0, w * h);

	for(int i=0;i<STAR_FIELD_NUM_STARS;i++)
	{
		if(stars[i].line == NULL)
		{
			switch(NUVIE_RAND()%4)
			{
			case 0 : stars[i].line = new U6LineWalker(w/2,h/2, 0, NUVIE_RAND()%h); break;
			case 1 : stars[i].line = new U6LineWalker(w/2,h/2, w-1, NUVIE_RAND()%h); break;
			case 2 : stars[i].line = new U6LineWalker(w/2,h/2, NUVIE_RAND()%w, 0); break;
			case 3 : stars[i].line = new U6LineWalker(w/2,h/2, NUVIE_RAND()%w, h-1); break;
			}

			stars[i].color = NUVIE_RAND()%10 + 229;
			uint16 start_pos = NUVIE_RAND()%(w/2);
			for(int j=0;j<start_pos;j++)
			{
				if(stars[i].line->step() == false)
				{
					delete stars[i].line;
					stars[i].line = NULL;
					break;
				}
			}
		}
		else
		{
			uint32 cur_x, cur_y;
			if(stars[i].line->next(&cur_x,&cur_y) == false)
			{
				delete stars[i].line;
				stars[i].line = NULL;
			}
			else
			{
				data[cur_y*w+cur_x] = stars[i].color;
			}
		}
	}
}
