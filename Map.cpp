/*
 *  Map.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Thu Mar 13 2003.
 *  Copyright (c) 2003. All rights reserved.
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
#include <string>
#include <fstream>

#include "nuvieDefs.h"
#include "NuvieIOFile.h"
#include "U6DirtyRect.h"

#include "Configuration.h"
#include "Game.h"
#include "TileManager.h"
#include "ActorManager.h"
#include "Actor.h"
#include "Map.h"
#include "MapWindow.h"

#include "U6misc.h"
#include "pathfinder/U6MapWord.h"
#include "pathfinder/U6ObjListBridge.h"


Map::Map(Configuration *cfg)
{
 config = cfg;

 tile_manager = NULL;
 obj_manager = NULL;
 actor_manager = NULL;
 surface = NULL;
 roof_surface = NULL;
 dungeons[4] = NULL;

 config->value(config_get_game_key(config) + "/roof_mode", roof_mode, false);
}

Map::~Map()
{
 uint8 i;

 if(surface == NULL)
   return;

 free(surface);

 for(i=0;i<5;i++)
   free(dungeons[i]);

 if(roof_surface)
	 free(roof_surface);
}


unsigned char *Map::get_map_data(uint16 level)
{
 if(level == 0xFFFF)
   return const_cast<uint8 *>(u6_word_map(level));
 if(level == 0)
   return surface;

 if(level > 5 && level != 0xFFFF)
   return NULL;

 return dungeons[level - 1];
}

const uint8 *Map::u6_word_map(uint16 level)
{
	if(level <= 5)
		return get_map_data((uint8)level);
	if((level != 0xF && level != 0xFFFF) || Game::get_game()->get_game_type() != NUVIE_GAME_U6)
		return NULL;
	U6ObjListBridge *bridge = U6ObjListBridge::get();
	if(bridge->active())
	{
		std::vector<uint8> &pixels = u6_word_projection[level == 0xF ? 0 : 1];
		if(!bridge->terrain_projection(level, pixels)) return NULL;
		return &pixels[0];
	}
	if(level == 0xF) return NULL;
	if(!u6_ffff_map.empty())
		return &u6_ffff_map[0];
	// [U6 orig] 0x17F95..0x17FA5: sign-extend (FFFF * 3 << 9)'s low word, then add 5A00.
	std::string filename;
	config_get_path(config, "map", filename);
	std::ifstream map_file(filename.c_str(), std::ios::binary);
	if(!map_file)
		return NULL;
	uint8 table[0x600];
	map_file.seekg(0x5400);
	if(!map_file.read((char *)table, sizeof(table)))
		return NULL;
	config_get_path(config, "chunks", filename);
	std::ifstream chunks_file(filename.c_str(), std::ios::binary | std::ios::ate);
	std::streamoff size = chunks_file.tellg();
	if(size <= 0)
		return NULL;
	// Twelve-bit indices cannot refer beyond this prefix, even if the file has trailing data.
	if(size > 4096 * 64) size = 4096 * 64;
	std::vector<uint8> chunks((size_t)size), tiles(256 * 256);
	chunks_file.seekg(0);
	if(!chunks_file.read((char *)&chunks[0], chunks.size())
	   || !U6MapWord::decode(table, sizeof(table), &chunks[0], chunks.size(), &tiles[0]))
		return NULL;
	u6_ffff_map.swap(tiles);
	return &u6_ffff_map[0];
}

uint16 *Map::get_roof_data(uint16 level)
{
	if(level == 0)
		return roof_surface;

	return NULL;
}

Tile *Map::get_tile(uint16 x, uint16 y, uint16 level, bool original_tile)
{
 Tile *map_tile;
 uint8 *ptr;

 if(level > 5 && level != 0xFFFF)
   return NULL;

 ptr = get_map_data(level);
 if(!ptr) return NULL;
 
 WRAP_COORD(x,level);
 WRAP_COORD(y,level);
 
 if(original_tile)
    map_tile = tile_manager->get_original_tile(ptr[y * get_width(level) + x]);
 else
    map_tile = tile_manager->get_tile(ptr[y * get_width(level) + x]);

 return map_tile;
}

uint16 Map::get_width(uint16 level)
{
 if(level == 0)
   return 1024; // surface

 return 256; // dungeon
}

bool Map::is_passable(uint16 x, uint16 y, uint16 level)
{
 uint8 *ptr;
 Tile *map_tile;
 ptr = get_map_data(level);
 if(!ptr) return false;

 WRAP_COORD(x,level);
 WRAP_COORD(y,level);

 uint8 obj_status = obj_manager->is_passable(x, y, level);
 if(obj_status == OBJ_NOT_PASSABLE)
  {
   return false;
  }

//special case for bridges, hacked doors and dungeon entrances etc.
 if(obj_status != OBJ_NO_OBJ && obj_manager->is_forced_passable(x, y, level))
   return true;


 map_tile = tile_manager->get_original_tile(ptr[y * get_width(level) + x]);

 return map_tile->passable;
}

/***
 * Can we enter this map location by traveling in a given direction?
 * Used by MD
 */
bool Map::is_passable(uint16 x, uint16 y, uint16 level, uint8 dir)
{
  if(is_passable_from_dir(x, y, level, get_reverse_direction(dir)))
  {
    sint16 rel_x, rel_y;
    uint16 tx, ty;
    get_relative_dir(get_reverse_direction(dir), &rel_x, &rel_y);
    tx = wrap_signed_coord((sint16)x + rel_x, level);
    ty = wrap_signed_coord((sint16)y + rel_y, level);
    return is_passable_from_dir(tx, ty, level, dir);
  }
  return false;
}

bool Map::is_passable_from_dir(uint16 x, uint16 y, uint16 level, uint8 dir)
{
 uint8 *ptr;
 Tile *map_tile;
 ptr = get_map_data(level);
 if(!ptr) return false;

 WRAP_COORD(x,level);
 WRAP_COORD(y,level);

 uint8 obj_status = obj_manager->is_passable(x, y, level);
 if(obj_status == OBJ_NOT_PASSABLE)
  {
   return false;
  }

//special case for bridges, hacked doors and dungeon entrances etc.
 if(obj_status != OBJ_NO_OBJ && obj_manager->is_forced_passable(x, y, level))
   return true;


 map_tile = tile_manager->get_original_tile(ptr[y * get_width(level) + x]);

 if(!map_tile->passable && !(map_tile->flags1 & TILEFLAG_WALL))
 {
   switch(dir)
   {
   case NUVIE_DIR_W :
     return (map_tile->flags1 & TILEFLAG_WALL_WEST);
   case NUVIE_DIR_S :
     return (map_tile->flags1 & TILEFLAG_WALL_SOUTH);
   case NUVIE_DIR_E :
     return (map_tile->flags1 & TILEFLAG_WALL_EAST);
   case NUVIE_DIR_N :
     return (map_tile->flags1 & TILEFLAG_WALL_NORTH);
   case NUVIE_DIR_NE :
     return !(!(map_tile->flags1 & TILEFLAG_WALL_NORTH) || !(map_tile->flags1 & TILEFLAG_WALL_EAST));
   case NUVIE_DIR_NW :
     return !(!(map_tile->flags1 & TILEFLAG_WALL_NORTH) || !(map_tile->flags1 & TILEFLAG_WALL_WEST));
   case NUVIE_DIR_SE :
     return !(!(map_tile->flags1 & TILEFLAG_WALL_SOUTH) || !(map_tile->flags1 & TILEFLAG_WALL_EAST));
   case NUVIE_DIR_SW :
     return !(!(map_tile->flags1 & TILEFLAG_WALL_SOUTH) || !(map_tile->flags1 & TILEFLAG_WALL_WEST));
   }
 }

 return map_tile->passable;
}

/* Returns true if an entire area is_passable(). */
bool Map::is_passable(uint16 x1, uint16 y1, uint16 x2, uint16 y2, uint16 level)
{
    for(int x = x1; x<=x2; x++)
        for(int y = y1; y<=y2; y++)
            if(!is_passable((uint16)x,(uint16)y,level))
                return false;
    return true;
}

bool Map::is_boundary(uint16 x, uint16 y, uint16 level)
{
 uint8 *ptr;

 WRAP_COORD(x,level);
 WRAP_COORD(y,level);

 ptr = get_map_data(level);
 if(!ptr) return true;
 return is_boundary_tile(ptr[y * get_width(level) + x], x, y, level);
}

bool Map::is_boundary_tile(uint16 tile, uint16 x, uint16 y, uint16 level)
{
 WRAP_COORD(x,level);
 WRAP_COORD(y,level);
 Tile *map_tile = tile_manager->get_tile(tile);

 if(map_tile->boundary && obj_manager->is_forced_passable(x, y, level) == false)
   return true;

 if(obj_manager->is_boundary(x, y, level))
   return true;

 return false;
}

bool Map::is_missile_boundary(uint16 x, uint16 y, uint16 level, Obj *excluded_obj)
{
 uint8 *ptr;
 Tile *map_tile;

 WRAP_COORD(x,level);
 WRAP_COORD(y,level);

 ptr = get_map_data(level);
 if(!ptr) return true;
 map_tile = tile_manager->get_tile(ptr[y * get_width(level) + x]);

 if((map_tile->flags2 & TILEFLAG_MISSILE_BOUNDARY) != 0 && obj_manager->is_forced_passable(x, y, level) == false)
   return true;

 if(obj_manager->is_boundary(x, y, level, TILEFLAG_MISSILE_BOUNDARY, excluded_obj))
   return true;

 return false;
}

/* [U6 orig] Range table ds:196C (linear 0x3F1BC, file 0x325DC in reverse/bin/unpacked/game.exe), indexed
 * [|dx|*8 + |dy|]; Euclidean approximation capped at 8. Byte-identical to g_combat_range_tbl in
 * data/scripts/common/actor.lua (tools/compare/check_los_table.py verifies all three copies). */
static const uint8 u6_los_range_tbl[64] = {
 0, 1, 2, 3, 4, 5, 6, 7,
 1, 1, 2, 3, 4, 5, 6, 7,
 2, 2, 2, 3, 4, 5, 6, 7,
 3, 3, 3, 4, 5, 6, 7, 7,
 4, 4, 4, 5, 6, 7, 7, 8,
 5, 5, 5, 6, 7, 7, 8, 8,
 6, 6, 6, 7, 7, 8, 8, 8,
 7, 7, 7, 7, 8, 8, 8, 8 };

/* [U6 orig] Does the tile of an object/actor record anchored at (x + (k&1), y + (k>>1)) cover (x,y) with a
 * missile-boundary tile? Mirrors the object iterator map_objects_next_at 0x199FF: anchor itself -> offset 0;
 * (x+1,y) only when flags2 & 0x80 (double width) -> tile-1; (x,y+1) only when flags2 & 0x40 (double height)
 * -> tile-1, or tile-2 when also double width; (x+1,y+1) only when both bits -> tile-3. The flags come from
 * the original (un-animated) tile number, as the original indexes tileflag2 by raw tile number. */
static bool u6_covered_tile_is_missile_boundary(TileManager *tm, uint16 tile_num, uint8 k)
{
 Tile *t = tm->get_original_tile(tile_num);
 if(!t)
   return false;
 uint8 f2 = t->flags2;
 uint8 off;
 switch(k)
  {
   case 0: off = 0; break;
   case 1: if(!(f2 & 0x80)) return false; off = 1; break;
   case 2: if(!(f2 & 0x40)) return false; off = (f2 & 0x80) ? 2 : 1; break;
   default: if((f2 & 0xc0) != 0xc0) return false; off = 3; break;
  }
 Tile *ct = tm->get_original_tile(tile_num - off);
 return ct && (ct->flags2 & TILEFLAG_MISSILE_BOUNDARY) != 0;
}

/* [U6 orig] projectile_engine 0x37CBD:218-236 object pass: walk every object record on the tile (the original
 * iterator skips records held in containers/inventories, which nuvie's per-tile lists never contain) and stop
 * at the first whose covering tile has tileflag2 & 0x20. Actors are records of the same table in the original,
 * so they are tested the same way here (unused records, obj_n == 0, are skipped). */
bool Map::u6_obj_missile_boundary_at(uint16 x, uint16 y, uint16 z)
{
 if(!get_map_data(z)) return true;
 for(uint8 k = 0; k < 4; k++)
  {
   uint16 ax = WRAPPED_COORD(x + (k & 1), z);
   uint16 ay = WRAPPED_COORD(y + (k >> 1), z);
   U6LList *list = obj_manager->get_obj_list(ax, ay, z);
   if(list)
    {
     for(U6Link *link = list->end(); link != NULL; link = link->prev)
      {
       Obj *o = (Obj *)link->data;
       if(u6_covered_tile_is_missile_boundary(tile_manager, obj_manager->get_obj_tile_num(o->obj_n) + o->frame_n, k))
         return true;
      }
    }
   Actor *a = actor_manager->get_actor(ax, ay, z, false);
   if(a && a->get_obj_n() != 0
      && u6_covered_tile_is_missile_boundary(tile_manager, a->get_tile_num() + a->get_frame_n(), k))
     return true;
  }
 return false;
}

/* [U6 orig] los_range_check(tile, range, &y, &x, actor) 0x2BB2F = projectile_engine(0, tile, range, &y, &x, 1,
 * actor_y, actor_x) 0x37CBD (Ghidra FUN_3789_042d). Rules, drawing left out (reverse/notes/projectile.md):
 *  - pixel coordinates are tile*16+8; Bresenham steps one pixel along the major axis per iteration with the
 *    error term 2*minor-major (lines 104-137, 150-154);
 *  - the start tile is never tested; each time the path enters a new tile (line 195): dxt=|x-from_x|,
 *    dyt=|y-from_y| must both be < 8 and range_tbl[dxt*8+dyt] <= range, otherwise stop *before* entering;
 *  - the current tile is then updated (lines 202-203) BEFORE the boundary tests, so a boundary stops the path
 *    *on* the boundary tile: a target that is itself a boundary is still "reached";
 *  - map tile: pass when (dxt<2 && dyt<2 && flags2 & TILEFLAG_WINDOW) || !(flags2 & TILEFLAG_MISSILE_BOUNDARY);
 *  - objects/actors on the tile: stop at the first with a missile-boundary covering tile (see above);
 *  - result (lines 293-298, flags=0): 1 when the final tile equals the requested target.
 * Not reproduced: the original also rewrites the caller's target coordinates to the stop tile and, when
 * iRam3f1ba >= 0 (los_range_check only), re-targets ec9e to the object at the stop tile. Map lookups wrap
 * at the map edge (the original does not wrap, but never reads outside the map in practice). */
bool Map::u6_los_range_check(uint16 from_x, uint16 from_y, uint16 to_x, uint16 to_y, uint16 z, uint8 range,
                             uint16 *stop_x, uint16 *stop_y, uint16 tile, uint16 flags)
{
 /* plan 109 §513 F11: flags & 1 (37CBD flag 1, the boomerang's return 2D13D 196-200): the walk still runs from -> to, but the
  * range / window tests measure from (to_x, to_y) (param_8 / param_7, 37CBD.c 197-203), ray 0's sound is local_256 - u
  * and the result compares only x (37CBD.c 295) */
 const sint32 ref_x = (flags & 1) ? (sint32)to_x : (sint32)from_x, ref_y = (flags & 1) ? (sint32)to_y : (sint32)from_y;
 /* plan 109 §513 E2c: the dirty rect after this 37CBD call - tile 0 undrawn (E2c-a), a known tile drawn (E2c-b1),
  * U6_LOS_TILE_UNKNOWN: a drawn path whose tile the caller does not give */
 U6DirtyRect::token().on = false;
 U6DirtyRect::flight().on = false;    /* §513 F1: set again by drawn_path */
 if(tile == U6_LOS_TILE_UNKNOWN) U6DirtyRect::unknown();
 if(!get_map_data(z)) { U6DirtyRect::unknown(); return false; }
 sint32 px = (sint32)from_x * 16 + 8, py = (sint32)from_y * 16 + 8;
 sint32 cur_x = from_x, cur_y = from_y;
 sint32 dx = ((sint32)to_x - (sint32)from_x) * 16;
 sint32 dy = ((sint32)to_y - (sint32)from_y) * 16;
 sint32 sign_x = 1, sign_y = 1;
 if(dx < 0) { dx = -dx; sign_x = -1; }
 if(dy < 0) { dy = -dy; sign_y = -1; }
 /* step applied when error < 0 (lo) / >= 0 (hi); x is the major axis unless dx < dy (lines 107-129) */
 sint32 x_lo = sign_x, x_hi = sign_x, y_lo = 0, y_hi = sign_y;
 if(dx < dy)
  {
   sint32 tmp = dx; dx = dy; dy = tmp;
   y_lo = y_hi;
   x_hi = x_lo;
   x_lo = 0;
  }
 sint32 err = 2 * dy - dx;
 const sint32 inc_lo = 2 * dy, inc_hi = 2 * (dy - dx);

 sint32 stop_step = -1;                 /* E2c-a: the pixel step the path stopped at */
 for(sint32 i = 0; i < dx; i++)
  {
   bool hi = (err >= 0);
   err += hi ? inc_hi : inc_lo;
   px += hi ? x_hi : x_lo;
   py += hi ? y_hi : y_lo;
   sint32 nx = px >> 4, ny = py >> 4;
   if(nx == cur_x && ny == cur_y)
     continue;
   sint32 dxt = abs(nx - ref_x), dyt = abs(ny - ref_y);
   if(!(dxt < 8 && dyt < 8 && u6_los_range_tbl[dxt * 8 + dyt] <= range))
     { stop_step = i; break; }            /* out of range: stay on the previous tile */
   cur_x = nx; cur_y = ny;                /* entered (before the boundary tests, as in the original) */
   Tile *mt = get_tile(WRAPPED_COORD(nx, z), WRAPPED_COORD(ny, z), z, true);
   if(!mt)
     { stop_step = i; break; }
   bool window_ok = (dxt < 2 && dyt < 2 && (mt->flags2 & TILEFLAG_WINDOW) != 0);
   if(!(window_ok || (mt->flags2 & TILEFLAG_MISSILE_BOUNDARY) == 0))
     { stop_step = i; break; }
   if(u6_obj_missile_boundary_at(WRAPPED_COORD(nx, z), WRAPPED_COORD(ny, z), z))
     { stop_step = i; break; }
  }
 if(tile == 0)
  {
   U6DirtyRect::undrawn_path(dx, stop_step); /* tile 0: unchanged / (A8,7,A8,7) / stack residue (37CBD 138-243) */
   U6DirtyRect::Flight &f = U6DirtyRect::flight(); /* §513 F1b: its 0x1297E(0) / 36E85(0, 0) still run */
   f.begin(false, 0);
  }
 else if(tile != U6_LOS_TILE_UNKNOWN)
  {
   uint16 cx = 0, cy = 0;                 /* ds:2C56 / 2C58 at the call (the bridge's model centre) */
   Game::get_game()->get_map_window()->u6_effect_centre(cx, cy);
   U6DirtyRect::drawn_path(from_x, from_y, to_x, to_y, cur_x, cur_y, tile, cx, cy, stop_step);
   if(flags & 1) U6DirtyRect::flight().path.flags = 1;
   if(flags & 1) U6DirtyRect::flight().rev = dx; /* local_256: the path's pixel length (37CBD.c 98-133) */
  }
 if(stop_x) *stop_x = (uint16)cur_x;
 if(stop_y) *stop_y = (uint16)cur_y;
 if(flags & 1) return cur_x == (sint32)to_x;
 return cur_x == (sint32)to_x && cur_y == (sint32)to_y;
}

bool Map::is_water(uint16 x, uint16 y, uint16 level, bool ignore_objects)
{
 uint8 *ptr;
 Tile *map_tile;
 Obj *obj;

 WRAP_COORD(x,level);
 WRAP_COORD(y,level);

 if(!ignore_objects)
   {
    obj = obj_manager->get_obj(x, y, level);
    if(obj != NULL)
      return false;
   }

 ptr = get_map_data(level);
 if(!ptr) return false;
 map_tile = tile_manager->get_original_tile(ptr[y * get_width(level) + x]);

 if(map_tile->water)
   return true;

 return false;
}

bool Map::is_damaging(uint16 x, uint16 y, uint16 level, bool ignore_objects)
{
  uint8 *ptr=get_map_data(level);
 if(!ptr) return false;

  WRAP_COORD(x,level);
  WRAP_COORD(y,level);

  Tile *map_tile=tile_manager->get_original_tile(ptr[y*get_width(level) + x]);

  if(map_tile->damages)
    return true;

  if(!ignore_objects)
  {
    if(obj_manager->is_damaging(x, y, level))
      return true;
  }
  return false;
}

bool Map::can_put_obj(uint16 x, uint16 y, uint16 level)
{
	if(!get_map_data(level)) return false;
	LineTestResult lt;

	if(lineTest(x, y, x, y, level, LT_HitActors | LT_HitUnpassable, lt))
	{
		if(lt.hitObj)
		{
			// We can place an object on a bench or table. Or on any other object if
			// the object is passable and not on a boundary.

			Tile *obj_tile = obj_manager->get_obj_tile(lt.hitObj->obj_n, lt.hitObj->frame_n);
			if((obj_tile->flags3 & TILEFLAG_CAN_PLACE_ONTOP) ||
					(obj_tile->passable && !is_boundary(lt.hit_x, lt.hit_y, lt.hit_level)) )
			{
				return true;
			}
			else
			{
				return false;
			}
		}
	}

	if(is_missile_boundary(x, y, level))
		return false;

	return true;
}

uint8 Map::get_impedance(uint16 x, uint16 y, uint16 level, bool ignore_objects)
{
	uint8 *ptr=get_map_data(level);
 if(!ptr) return 255;
	WRAP_COORD(x,level);
	WRAP_COORD(y,level);
	Tile *map_tile=tile_manager->get_original_tile(ptr[y*get_width(level) + x]);
	uint8 impedance = 0;

	if(!ignore_objects)
	{
		U6LList *obj_list = obj_manager->get_obj_list(x,y,level);
		if(obj_list)
		{
			for(U6Link *link=obj_list->start();link != NULL;link=link->next)
			{
				Obj *obj = (Obj *)link->data;
				if(obj != NULL)
				{
					uint8 tile_flag = obj_manager->get_obj_tile(obj->obj_n, obj->frame_n)->flags1;
					if((tile_flag & TILEFLAG_BLOCKING) == 0)
					{
						impedance += (tile_flag & TILEFLAG_IMPEDANCE)>>TILEFLAG_IMPEDANCE_SHIFT;
					}
				}
			}
		}
	}

	if((map_tile->flags1 & TILEFLAG_BLOCKING) == 0)
		impedance += (map_tile->flags1 & TILEFLAG_IMPEDANCE)>>TILEFLAG_IMPEDANCE_SHIFT;

	return impedance;
}

Tile *Map::get_dmg_tile(uint16 x, uint16 y, uint16 level)
{
	Tile *tile = get_tile(x, y, level);

	if(!tile) return NULL;
	if(tile->damages)
		return tile;

	return obj_manager->get_obj_dmg_tile(x, y, level);
}

bool Map::actor_at_location(uint16 x, uint16 y, uint16 level, bool inc_surrounding_objs)
{
  WRAP_COORD(x,level);
  WRAP_COORD(y,level);
  //check for blocking Actor at location.
  if(actor_manager->get_actor(x,y,level, inc_surrounding_objs) != NULL)
    return true;

  return false;
}

/* Return pointer to actor standing at map coordinates.
 */
Actor *Map::get_actor(uint16 x, uint16 y, uint16 z, bool inc_surrounding_objs)
{
  WRAP_COORD(x,z);
  WRAP_COORD(y,z);
  return(actor_manager->get_actor(x,y,z, inc_surrounding_objs));
}


const char *Map::look(uint16 x, uint16 y, uint16 level)
{
 unsigned char *ptr;
 uint16 tile_num;
 Obj *obj;
 uint16 qty = 0;

 ptr = get_map_data(level);
 if(!ptr) return "";

 WRAP_COORD(x,level);
 WRAP_COORD(y,level);
 obj = obj_manager->get_obj(x, y, level);
 if(obj != NULL && !(obj->status & OBJ_STATUS_INVISIBLE) //only show visible objects.
    && !Game::get_game()->get_map_window()->tile_is_black(obj->x, obj->y, obj))
 {
   //      tile = tile_manager->get_original_tile(obj_manager->get_obj_tile_num(obj->obj_n)+obj->frame_n);
   //      tile_num = tile->tile_num;
   //      qty = obj->qty;
   return obj_manager->look_obj(obj);
 }
 tile_num =  ptr[y * get_width(level) + x];
 return tile_manager->lookAtTile(tile_num,qty,true);
}


bool Map::loadMap(TileManager *tm, ObjManager *om)
{
	u6_ffff_map.clear();
	u6_word_projection[0].clear(); u6_word_projection[1].clear();
 std::string filename;
 NuvieIOFileRead map_file;
 NuvieIOFileRead chunks_file;
 unsigned char *map_data;
 unsigned char *map_ptr;
 unsigned char *chunk_data;

 uint8 i;

 tile_manager = tm;
 obj_manager = om;

 config_get_path(config,"map",filename);
 if(map_file.open(filename) == false)
   return false;

 config_get_path(config,"chunks",filename);
 if(chunks_file.open(filename) == false)
   return false;

 map_data = map_file.readAll();
 if(map_data == NULL)
   return false;

 chunk_data = chunks_file.readAll();
 if(chunk_data == NULL)
   return false;

 map_ptr = map_data;

surface = (unsigned char *)malloc(1024 * 1024);
if(surface == NULL)
  return false;

 for(i=0;i<64;i++)
   {
    insertSurfaceSuperChunk(map_ptr,chunk_data,i);
    map_ptr += 384;
   }

 for(i=0;i < 5; i++)
   {
    dungeons[i] = (unsigned char *)malloc(256 * 256);
    if(dungeons[i] == NULL)
      return false;

    insertDungeonSuperChunk(map_ptr,chunk_data,i);
    map_ptr += 1536;
   }

 free(map_data);
 free(chunk_data);

 if(roof_mode)
	loadRoofData();

/* ERIC Useful for testing map wrapping
   I plan to add a map patch function
   to allow custom map changes to be
   loaded easily into nuvie.
   
 uint16 mx,my;
 for(my=100;my<130;my++)
	 for(mx=0;mx<30;mx++)
		 surface[my * 1024 + mx] = 1;
 
 for(my=100;my<130;my++)
	 for(mx=1000;mx<1024;mx++)
		 surface[my * 1024 + mx] = 111;
*/
 /*
 printf("\n\n\n\n\n\n\n");

 uint16 mx,my;
 for(my=0;my<1024;my++)
 {
   for(mx=0;mx<1024;mx++)
   {
     printf("%3d,", surface[my * 1024 + mx]+1);
   }
   printf("\n");
 }
 */
 return true;
}

bool Map::has_roof(uint16 x, uint16 y, uint16 level)
{
	if(!roof_mode || level != 0)
		return false;

	if(roof_surface[y * 1024 + x] != 0)
		return true;

	return false;
}

std::string Map::getRoofDataFilename()
{
	std::string game_type, datadir, path, mapfile;

	config->value("config/datadir", datadir, "");
	config->value("config/GameID", game_type);

	build_path(datadir, "maps", path);
	datadir = path;
	build_path(datadir, game_type, path);
	datadir = path;
	build_path(datadir, "roof_map_00.dat", mapfile);

	return mapfile;
}

std::string Map::getRoofTilesetFilename()
{
  std::string datadir;
  std::string imagefile;
  std::string path;

  config->value("config/datadir", datadir, "");
  build_path(datadir, "images", path);
  datadir = path;
  build_path(datadir, "roof_tiles.bmp", imagefile);
  return imagefile;
}

void Map::set_roof_mode(bool roofs)
{
	roof_mode = roofs;
	if(roof_mode) {
		if(roof_surface)
			return;
		else
			loadRoofData();
	} else {
		if(roof_surface) {
			free(roof_surface);
			roof_surface = NULL;
		}
	}
}

void Map::loadRoofData()
{
	NuvieIOFileRead file;
	uint16 *ptr;
	roof_surface = (uint16 *)malloc(1024 * 1024 * 2);

	if(file.open(getRoofDataFilename()))
	{
		memset(roof_surface, 0, 1024 * 1024 * 2);
		ptr = roof_surface;
		while(!file.is_eof())
		{
			uint16 offset = file.read2();
			ptr += offset;
			uint8 run_len = file.read1();
			for(uint8 i=0;i<run_len;i++)
			{
				*ptr = file.read2();
				ptr++;
			}
		}
	}
	else
	{
		if(roof_surface)
		{
			free(roof_surface);
			roof_surface = NULL;
		}
		roof_mode = false;
	}
}

void Map::saveRoofData()
{
	NuvieIOFileWrite file;
	uint32 prev_offset = 0;
	uint32 cur_offset = 0;
	uint16 run_length = 0;

	if(roof_surface && file.open(getRoofDataFilename()))
	{
		for(;cur_offset < 1048576;)
		{
			for(;cur_offset<prev_offset + 65535 && cur_offset < 1048576;)
			{
				if(roof_surface[cur_offset] != 0)
				{
					file.write2((uint16)(cur_offset-prev_offset));
					for(run_length = 0;run_length < 256; run_length++)
					{
						if(roof_surface[cur_offset+run_length] == 0)
							break;
					}
					if(run_length == 256)
						run_length--;

					file.write1((uint8)run_length);
					for(uint8 i=0;i<run_length;i++)
					{
						file.write2(roof_surface[cur_offset+i]);
					}
					cur_offset += run_length;
					break;
				}

				cur_offset++;
				if(cur_offset == prev_offset + 65535)
				{
					//write blank.
					file.write2(65535);
					file.write1(0);
				}
			}

			prev_offset = cur_offset;
		}
	}
}

void Map::insertSurfaceSuperChunk(unsigned char *schunk, unsigned char *chunk_data, uint8 schunk_num)
{
 uint16 world_x, world_y;
 uint16 c1,c2;
 uint8 i,j;

 world_x = schunk_num % 8;
 world_y = (schunk_num - world_x) / 8;

 world_x *= 128;
 world_y *= 128;

 for(i=0;i<16;i++)
   {
    for(j=0;j<16;j += 2)
      {
       c1 = ((schunk[1] & 0xf) << 8) | schunk[0];
       c2 = (schunk[2] << 4) | (schunk[1] >> 4);

       insertSurfaceChunk(&chunk_data[c1*64],world_x + j * 8, world_y + i * 8);
       insertSurfaceChunk(&chunk_data[c2*64],world_x + (j+1) * 8, world_y + i * 8);

       schunk += 3;
      }
   }
}

void Map::insertSurfaceChunk(unsigned char *chunk, uint16 x, uint16 y)
{
 unsigned char *map_ptr;
 uint8 i;

 map_ptr = &surface[y * 1024 + x];

 for(i=0;i<8;i++)
   {
    memcpy(map_ptr,chunk,8);
    map_ptr += 1024;
    chunk += 8;
   }

}

void Map::insertDungeonSuperChunk(unsigned char *schunk, unsigned char *chunk_data, uint8 level)
{
 uint16 c1,c2;
 uint8 i,j;

 for(i=0;i<32;i++)
   {
    for(j=0;j<32;j += 2)
      {
       c1 = ((schunk[1] & 0xf) << 8) | schunk[0];
       c2 = (schunk[2] << 4) | (schunk[1] >> 4);

       insertDungeonChunk(&chunk_data[c1*64], j * 8, i * 8,level);
       insertDungeonChunk(&chunk_data[c2*64], (j+1) * 8, i * 8,level);

       schunk += 3;
      }
   }
}

void Map::insertDungeonChunk(unsigned char *chunk, uint16 x, uint16 y, uint8 level)
{
 unsigned char *map_ptr;
 uint8 i;

 map_ptr = &dungeons[level][y * 256 + x];

 for(i=0;i<8;i++)
   {
    memcpy(map_ptr,chunk,8);
    map_ptr += 256;
    chunk += 8;
   }

}


/* Get absolute coordinates for relative destination from MapCoord.
 */
MapCoord MapCoord::abs_coords(sint16 dx, sint16 dy)
{
//    uint16 pitch = Map::get_width(z); cannot call function without object
    uint16 pitch = (z == 0) ? 1024 : 256;
    dx += x;
    dy += y;
    // wrap on map boundary for MD
    if(dx < 0)
        dx = pitch + dx;
    else if(dx >= pitch)
        dx = pitch - dx;
    if(dy < 0)
        dy = 0;
    else if(dy >= pitch)
        dy = pitch - 1;
    return(MapCoord(dx, dy, z));
}


/* Returns true if this map coordinate is visible in the game window.
 */
bool MapCoord::is_visible()
{
    return(Game::get_game()->get_map_window()->in_window(x, y, z));
}


bool Map::testIntersection(int x, int y, uint16 level, uint8 flags, LineTestResult &Result, Obj *excluded_obj)
{
	if(!get_map_data(level)) { Result.init(x,y,level,NULL,NULL); return true; }
/* more checks added, may need more testing (SB-X) */
#if 0
	if (flags & LT_HitUnpassable)
	{
		if (!is_passable (x, y, level))
		{
			Result.init (x, y, level, NULL, obj_manager->get_obj (x, y, level, true));
			return	true;
		}
	}

	if (flags & LT_HitForcedPassable)
	{
		if (obj_manager->is_forced_passable (x, y, level))
		{
			Result.init (x, y, level, NULL, obj_manager->get_obj (x, y, level, true));
			return	true;
		}
	}

	if (flags & LT_HitActors)
	{
		// TODO:
	}

	return	false;
#else
	if (flags & LT_HitUnpassable)
	{
		if (!is_passable (x, y, level))
		{
			Obj *obj_hit = obj_manager->get_obj (x, y, level);
			if (!obj_hit  || !excluded_obj || obj_hit  != excluded_obj) {
				Result.init (x, y, level, NULL, obj_manager->get_obj (x, y, level, true));
				return	true;
			}
		}
	}

	if (flags & LT_HitMissileBoundary)
	{
		if (is_missile_boundary (x, y, level, excluded_obj))
		{
			Result.init (x, y, level, NULL, obj_manager->get_obj (x, y, level, true));
			return	true;
		}
	}

	if (flags & LT_HitForcedPassable)
	{
		if (obj_manager->is_forced_passable (x, y, level))
		{
			Result.init (x, y, level, NULL, obj_manager->get_obj (x, y, level, true));
			return	true;
		}
	}

	if (flags & LT_HitActors)
	{
		if (actor_manager->get_actor (x, y, level))
		{
			Result.init (x, y, level, actor_manager->get_actor (x, y, level), NULL);
			return	true;
		}
	}

	if ( (flags & LT_HitLocation) && Result.loc_to_hit)
	{
		if (x == Result.loc_to_hit->x && y == Result.loc_to_hit->y)
		{
			Result.init (x, y, level, NULL, NULL);
			Result.loc_to_hit->z = level;
                        Result.hitLoc = Result.loc_to_hit;
			return	true;
		}
	}

	if (flags & LT_HitObjects)
	{
		if (obj_manager->get_obj (x, y, level))
		{
			Result.init (x, y, level, NULL, obj_manager->get_obj (x, y, level, true));
			return	true;
		}
	}

	return	false;
#endif
}

//	returns true if a line hits something travelling from (start_x, start_y) to
//	(end_x, end_y).  If a hit occurs Result is filled in with the relevant info.
bool Map::lineTest(int start_x, int start_y, int end_x, int end_y, uint16 level,
				   uint8 flags, LineTestResult &Result, uint32 skip, Obj *excluded_obj)
{
	//	standard Bresenham's algorithm.
	int	deltax = abs (end_x - start_x);
	int	deltay = abs (end_y - start_y);

	int	x = start_x;
	int	y = start_y;
	int d;
	int xinc1, xinc2;
	int yinc1, yinc2;
	int dinc1, dinc2;
	uint32 count;


	if (deltax >= deltay)
	{
		d = (deltay << 1) - deltax;

		count = deltax + 1;
		dinc1 = deltay << 1;
		dinc2 = (deltay - deltax) << 1;
		xinc1 = 1;
		xinc2 = 1;
		yinc1 = 0;
		yinc2 = 1;
	}
	else
	{
		d = (deltax << 1) - deltay;

		count = deltay + 1;
		dinc1 = deltax << 1;
		dinc2 = (deltax - deltay) << 1;
		xinc1 = 0;
		xinc2 = 1;
		yinc1 = 1;
		yinc2 = 1;
	}

	if (start_x > end_x)
	{
		xinc1 = -xinc1;
		xinc2 = -xinc2;
	}
	if (start_y > end_y)
	{
		yinc1 = -yinc1;
		yinc2 = -yinc2;
	}

	for (uint32 i = 0; i < count; i++)
	{
		//	test the current location
		if ((i >= skip) && (testIntersection(x, y, level, flags, Result, excluded_obj) == true))
			return	true;

		if (d < 0)
		{
			d += dinc1;
			x += xinc1;
			y += yinc1;
		}
		else
		{
			d += dinc2;
			x += xinc2;
			y += yinc2;
		}
	}

	return	false;
}

