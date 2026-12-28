
#include <stdlib.h>
#include <cmath>
#include <misc/U6misc.h>
#include <misc/SDLUtils.h>

#include "Game.h"
#include "Screen.h"
#include "FontManager.h"
#include "LangFont.h"
#include "LangText.h"
#include "GUI_font.h"
#include "GUI_loadimage.h"

/* use default 8x8 font */
GUI_Font::GUI_Font(Uint8 fontType)
{
  SDL_Surface *temp;

  w_data = NULL;

  if(fontType == GUI_FONT_6X8)
	  temp = GUI_Font6x8();
  else if(fontType == GUI_FONT_GUMP)
  {
	  temp = GUI_FontGump();
	  w_data = GUI_FontGumpWData();
  }
  else
	  temp = GUI_DefaultFont();


  fontStore=SDL_ConvertSurface(temp,temp->format,SDL_SWSURFACE);
  charh = fontStore->h/16;
  charw = fontStore->w/16;
  freefont=1;
  SetTransparency(1);
}

/* open named BMP file */
GUI_Font::GUI_Font(char *name)
{
  fontStore=SDL_LoadBMP(name);
  if (fontStore!=NULL)
  {
    charh = fontStore->h/16;
    charw = fontStore->w/16;
    freefont=1;
  }
  else
  {
    freefont=0;
    DEBUG(0,LEVEL_EMERGENCY,"Could not load font.\n");
    exit(1);
  }
  SetTransparency(1);
  w_data = NULL;
}

/* use given YxY surface */
GUI_Font::GUI_Font(SDL_Surface *bitmap)
{
  if (bitmap==NULL)
    fontStore=GUI_DefaultFont();
  else
    fontStore=bitmap;
  charh = fontStore->h/16;
  charw = fontStore->w/16;
  freefont=0;
  SetTransparency(1);
  w_data = NULL;
}

/* copy constructor */
GUI_Font::GUI_Font(GUI_Font& font)
{
  SDL_Surface *temp=font.fontStore;
  fontStore=SDL_ConvertSurface(temp,temp->format,SDL_SWSURFACE);
  charh = fontStore->h/16;
  charw = fontStore->w/16;
  freefont=1;
  SetTransparency(1);
  w_data = NULL;
}

GUI_Font::~GUI_Font()
{
  if (freefont)
    SDL_FreeSurface(fontStore);
}

/* determine drawing style */
void GUI_Font::SetTransparency(int on)
{
  if ( (transparent=on) )  // single "=" is correct
    SDL_SetColorKey(fontStore,SDL_TRUE,0);
  else
    SDL_SetColorKey(fontStore,0,0);
}

/* determine foreground and background color values RGB*/
void GUI_Font::SetColoring(Uint8 fr, Uint8 fg, Uint8 fb, Uint8 br, Uint8 bg, Uint8 bb)
{
  SDL_Color colors[3]={{br,bg,bb,0},{fr,fg,fb,0}};
  SDL_SetColors(fontStore,colors,0,2);
}

void GUI_Font::SetColoring(Uint8 fr, Uint8 fg, Uint8 fb, Uint8 fr1, Uint8 fg1, Uint8 fb1, Uint8 br, Uint8 bg, Uint8 bb)
{
  SDL_Color colors[4]={{br,bg,bb,0},{fr,fg,fb,0},{fr1,fg1,fb1,0}};
  SDL_SetColors(fontStore,colors,0,3);
}

/* put the text onto the given surface using the preset mode and colors */
void GUI_Font::TextOut(SDL_Surface* context,int x, int y, const char* text, int line_wrap)
{
  int i;
  int j;
  Uint8 ch;
  SDL_Rect src;
  SDL_Rect dst;

  src.w = charw;
  src.h = charh-1;
  dst.w = charw;
  dst.h = charh-1;
  i=0;
  j=0;
  while ( (ch=text[i]) )  // single "=" is correct!
  {
    if(line_wrap && j == line_wrap)
       {
        j=0;
        y += charh;
       }

    src.x = (ch%16)*charw;
    src.y = (ch/16)*charh;
    if(w_data)
    {
    	dst.x = x;
    	dst.w = w_data[ch];
    	x += dst.w;
    }
    else
    	dst.x = x+(j*charw);
    dst.y = y;
    SDL_BlitSurface(fontStore, &src, context, &dst);
    i++;
    j++;
  }
}

void GUI_Font:: TextExtent(const char *text, int *w, int *h, int line_wrap)
{
 int len = strlen(text);
 if(w_data) //variable width font.
 {
	 //FIXME we're not handling line_wrap properly for variable width fonts!
	 *w = 0;
	 for(int i=0;i < len;i++)
	 {
		 *w += w_data[text[i]];
	 }
 }
 else
 {
	 if(line_wrap && len > line_wrap)
		 *w = line_wrap * charw;
	 else
		 *w=len * charw;
 }

 if(line_wrap && len > line_wrap)
 {
	 *h = (int)ceil((float)len / (float)line_wrap);
	 *h *= charh-1;
 }
 else
	 *h=charh-1;
 return;
}

void GUI_Font::Utf8Out(SDL_Surface* context, int x, int y, const std::string &text, std::vector<Spot> *spots)
{
  const LangFont *lang_font = Game::get_game()->get_font_manager()->get_lang_font();
  Screen *screen = Game::get_game()->get_screen();
  const bool shown = screen && screen->has_large_letters() && context == screen->get_sdl_surface(); // plan 138
  for(size_t i = 0; i < text.length();)
  {
    uint32 cp;
    i += LangText::next(text, i, cp);
    const uint8 *glyph = cp >= 0x80 && lang_font ? lang_font->glyph(cp) : NULL;
    if(glyph == NULL)
    {
      const char ch[2] = { cp < 0x80 ? (char)cp : '?', 0 };
      TextOut(context, x, y, ch);
      x += w_data ? w_data[(Uint8)ch[0]] : charw;
      continue;
    }
    SDL_Surface *cell = SDL_CreateRGBSurface(0, 8, 8, 8, 0, 0, 0, 0);
    if(cell == NULL)
      return;
    SDL_SetColors(cell, fontStore->format->palette->colors, 0, 3); // (the colours and the drawing style of the letters)
    if(transparent)
      SDL_SetColorKey(cell, SDL_TRUE, 0);
    for(int r = 0; r < 8; r++)
      for(int c = 0; c < 8; c++)
        ((Uint8 *)cell->pixels)[r * cell->pitch + c] = glyph[r] >> (7 - c) & 1;
    SDL_Rect dst = { (Sint16)x, (Sint16)y, 8, 8 };
    if(spots && x >= 0 && y >= 0 && x < context->w && y < context->h)
    {
      Uint32 ground = 0;
      const int bpp = context->format->BytesPerPixel;
      const Uint8 *at = (const Uint8 *)context->pixels + y * context->pitch + x * bpp;
      if(bpp == 2)
        ground = *(const Uint16 *)at;
      else if(bpp == 4)
        ground = *(const Uint32 *)at;
      Spot s = { cp, (Sint16)x, (Sint16)y, 0, 0, 0 };
      SDL_GetRGB(ground, context->format, &s.r, &s.g, &s.b);
      if(!transparent)
      { // (the letters bring their own)
        const SDL_Color &c = fontStore->format->palette->colors[0];
        s.r = c.r; s.g = c.g; s.b = c.b;
      }
      spots->push_back(s);
    }
    if(shown && !transparent)
    {
      const SDL_Color &c = fontStore->format->palette->colors[0];
      SDL_Rect all = dst;
      SDL_FillRect(context, &all, SDL_MapRGB(context->format, c.r, c.g, c.b));
    }
    if(shown)
      screen->lang_letter_before(x, y);
    SDL_BlitSurface(cell, NULL, context, &dst);
    if(shown)
      screen->lang_letter_after(cp, glyph, x, y);
    SDL_FreeSurface(cell);
    x += 8;
  }
}

int GUI_Font::Utf8Width(const std::string &text)
{
  const LangFont *lang_font = Game::get_game()->get_font_manager()->get_lang_font();
  int w = 0;
  for(size_t i = 0; i < text.length();)
  {
    uint32 cp;
    i += LangText::next(text, i, cp);
    if(cp >= 0x80 && lang_font && lang_font->has(cp))
      w += 8;
    else
      w += w_data ? w_data[cp < 0x80 ? cp : '?'] : charw;
  }
  return w;
}

uint16 GUI_Font::get_center(const char *text, uint16 width)
{
	int w,h;
	TextExtent(text, &w, &h);
	if(w < width)
		return ((width - w) / 2);
	else
		return 0;
}
