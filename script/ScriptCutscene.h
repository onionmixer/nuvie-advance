#ifndef __ScriptCutscene_h__
#define __ScriptCutscene_h__

/*
 *  Script.h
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

#include "GUI.h"
#include "GUI_widget.h"
#include "U6Shape.h"
#include "WOUFont.h"
#include "Configuration.h"
#include "LangLetters.h"

class SoundManager;
class Font;
class U6LineWalker;
class Cursor;
class LangCatalog;
class LangFont;

#include "lua.hpp"

class CSImage {
public:
	U6Shape *orig_shp;
	U6Shape *scaled_shp;
	U6Shape *shp;
	uint16 scale;
	uint16 refcount;

	CSImage(U6Shape *shape)
	{
		orig_shp = shape;
		scaled_shp = NULL;
		shp = shape;
		scale = 100;
		refcount = 0;
	}

	void setScale(uint16 percentage);
	uint16 getScale() { return scale; }

	virtual void updateEffect() { };
};

#define STAR_FIELD_NUM_STARS 70

class CSStarFieldImage : public CSImage {

private:
	uint16 w;
	uint16 h;
	struct {
		uint8 color;
		U6LineWalker *line;
	} stars[STAR_FIELD_NUM_STARS];
public:
	CSStarFieldImage(U6Shape *shape);
	virtual void updateEffect();
};

struct CSSprite {
	sint16 x;
	sint16 y;
	uint8 opacity;
	CSImage *image;
	bool visible;
	SDL_Rect clip_rect;
	std::string text;
	uint16 text_color;
	uint8 text_align;

	CSSprite()
	{
		x = 0;
		y = 0;
		opacity = 255;
		image = NULL;
		visible = false;
		clip_rect.x = 0;
		clip_rect.y = 0;
		clip_rect.w = 0;
		clip_rect.h = 0;
		text = "";
		text_color = 0xffff;
		text_align = 0;
	}
};

struct CSMidGameData {
  std::vector<std::string> text;
  std::vector<CSImage *> images;
};

void nscript_init_cutscene(lua_State *L, Configuration *cfg, GUI *gui, SoundManager *sm);
extern bool nscript_window_closed; // the window's close request ended the cutscene (plan 113e)

class ScriptCutscene : public GUI_Widget
{
private:
	Configuration *config;
	GUI *gui;
	Cursor *cursor;
	std::list<CSSprite *> sprite_list; // in paint order
	Screen *screen;
	uint8 *palette;
	SoundManager *sound_manager;
	WOUFont *font;
	LangCatalog *lang; // plan 137: the texts of the scenes in the language of the configuration, and its letters (NULL: English)
	LangFont *lang_font;
	int char_width(uint32 cp, bool utf8) const;
	bool lang_row(CSImage *image, const std::string &text, uint8 colour, const struct LangRow &row);
	void draw_lang_char(CSImage *image, uint32 cp, int x, int y, uint8 color, bool note = true);
	// plan 138: the letters in the pictures, for the 16 x 16 ones over the window. All the pictures share the record: a letter is
	// known by its place in its picture and the 64 colours there
	struct LangSeen { int x, y; uint32 cp; uint32 under[64]; }; // on the canvas
	LangLetters lang_letters;
	std::vector<LangSeen> lang_seen;
	std::vector<std::pair<CSImage *, std::vector<uint8> > > lang_erased;
	bool lang_erase();
	void lang_put_back();
	void draw_scene(bool full_redraw, bool held);
	uint16 draw_lang_string(CSImage *image, const std::string &text, uint16 x, uint16 y, uint8 color);
	SDL_Rect clip_rect;
	uint16 x_off, y_off;
	uint32 next_time;
	uint32 loop_interval;
	uint8 screen_opacity;
	uint8 bg_color;
	bool solid_bg;
	bool rotate_game_palette;
	uint8 palette_shadow[0x300]; // [U6 orig] the palette as set through this cutscene, for the u.exe fades (plan 52)
	// [U6 orig] u.exe's INT 1Ch palette rotation 0x1744C (plan 56): entries timer_rot_idx.. turn every second BIOS tick
	uint8 timer_rot_idx;
	uint8 timer_rot_len;
	uint32 timer_rot_start;
	uint32 timer_rot_ticks;
	uint8 timer_rot_toggle;
	// [U6 orig] the gargoyle intro's INT 1Ch callback 0x1C1E2 (plan 62): the 0xE8-0xEF rotation and the twinkling stars of
	// starpos.dat, written straight to the screen (here an overlay drawn over the sprites)
	bool stars_on;
	uint32 stars_start;
	uint32 stars_ticks;
	uint16 garg_rot_toggle; // ds:40CC, kept from one run to the next
	uint16 garg_tick;       // ds:40CE, kept from one run to the next
	uint16 star_x[200], star_y[200], star_c[200];
	bool star_lit[200];
	uint16 star_count;      // ds:60B0
	uint16 star_first;      // ds:60AE
	uint16 star_lfsr;       // ds:60B2
	void star_tick();
	// [U6 orig] the button wait 0x171FC-0x1720D draws nothing: the frame shown last stays while the INT 1Ch work goes on
	// (plan 72). shown_frame: the sprites of the last frame drawn, as colour indices (no stars).
	std::vector<uint8> shown_frame;
	bool shown_frame_valid;
	bool hold_frame;

public:
	ScriptCutscene(GUI *g, Configuration *cfg, SoundManager *sm);
	~ScriptCutscene();

	std::vector<std::string> load_text(const char *filename, uint8 idx);

	std::vector<CSMidGameData> load_midgame_file(const char *filename);

	CSImage *load_image(const char *filename, int idx, int sub_idx=0);
	std::vector<std::vector<CSImage *> > load_all_images(const char *filename);
	void add_sprite(CSSprite *s) { sprite_list.push_back(s); }
	void remove_sprite(CSSprite *s) { sprite_list.remove(s); }

	void load_palette(const char *filename, int idx);
	void set_palette_entry(uint8 idx, uint8 r, uint8 g, uint8 b);
	void rotate_palette(uint8 idx, uint8 length);
	void get_palette_entry(uint8 idx, uint8 *r, uint8 *g, uint8 *b);
	void compose_indices(uint8 *buf, bool with_stars = true);
	void set_hold_frame(bool on) { hold_frame = on; }
	bool get_shown_frame(uint8 *buf);
	void get_used_colours(bool used[256], int x0 = 0, int y0 = 0, int x1 = 319, int y1 = 199);
	void set_timer_palette_rotation(uint8 idx, uint8 length);
	bool start_stars(const char *filename, uint16 count);
	void stop_stars() { stars_on = false; }
	void flush_stars() { memset(star_lit, 0, sizeof(star_lit)); }
	void set_screen_opacity(uint8 new_opacity);
	void enable_game_palette_rotation(bool val) { rotate_game_palette = val; }

	void set_update_interval(uint16 interval);
	void update();

	void wait();
	void Display(bool full_redraw);
	virtual void Hide();

	void print_text(CSImage *image, const char *string, uint16 *x, uint16 *y, uint16 startx, uint16 width, uint8 color, bool utf8 = false);
	void print_text_u6(CSImage *image, const char *string, uint16 ox, uint16 oy, uint16 xmax, uint16 ymax, uint8 align, uint8 color, uint16 *x, uint16 *y, bool utf8 = false);
	bool has_lang() const { return lang != NULL; } // plan 137
	bool lang_text(const std::string &english, const std::string *put, std::string &text) const; // false: none
	int lang_width(const std::string &text) const;
	void lang_picture(CSImage *image, const char *filename, int idx);
	void lang_snapshot(U6Shape *shp); // plan 138: the letters on the sprites are on this picture of the canvas now

	SoundManager *get_sound_manager() { return sound_manager; }

	uint16 get_x_off() { return x_off; }
	uint16 get_y_off() { return y_off; }

	Font *get_font() { return (Font *)font; }
	Configuration *get_config() { return config; }

	void hide_sprites();

	void set_bg_color(uint8 new_color) { bg_color = new_color; }
  void set_solid_bg(bool value) { solid_bg = value; }

	Screen *get_screen() { return screen; }

	uint16 get_text_width(const char *text) { return font->getStringWidth(text); }

private:
  bool is_lzc(const char *filename);
  CSImage *load_image_from_lzc(std::string filename, uint16 idx, uint16 sub_idx);
  void display_wrapped_text(CSSprite *s);
  int display_wrapped_text_line(std::string str, uint8 text_color, int x, int y, uint8 align_val);
};

ScriptCutscene *get_cutscene();

#endif /* __ScriptCutscene_h__ */
