#ifndef __ObjManager_h__
#define __ObjManager_h__

/*
 *  ObjManager.h
 *  Nuvie
 *
 *  Created by Eric Fry on Sat Mar 15 2003.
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

#include <list>
#include <set>
#include <cstring>
#include "iAVLTree.h"
#include "TileManager.h"
#include "U6LList.h"

//class U6LList;
class Configuration;
class EggManager;
class UseCode;
class NuvieIO;
class MapCoord;
class Actor;

//is_passable return codes
#define OBJ_NO_OBJ       0
#define OBJ_NOT_PASSABLE 1
#define OBJ_PASSABLE     2

#define OBJ_WEIGHT_INCLUDE_CONTAINER_ITEMS true
#define OBJ_WEIGHT_EXCLUDE_CONTAINER_ITEMS false

#define OBJ_WEIGHT_DO_SCALE true
#define OBJ_WEIGHT_DONT_SCALE false

#define OBJ_WEIGHT_EXCLUDE_QTY false

#define OBJ_ADD_TOP true

#define OBJ_SHOW_PREFIX true

#define OBJ_TEMP_INIT 255 // this is used to stop temporary objects from being cleaned upon startup.

#define OBJ_SEARCH_TOP true
#define OBJ_INCLUDE_IGNORED true
#define OBJ_EXCLUDE_IGNORED false

#include "Obj.h"

struct ObjTreeNode
{
 iAVLKey key;
 U6LList *obj_list;
};

Obj *new_obj(uint16 obj_n, uint8 frame_n, uint16 x, uint16 y, uint16 z);
void delete_obj(Obj *obj);

void clean_obj_tree_node(void *node);

class ObjManager
{
 Configuration *config;
 int game_type;
 EggManager *egg_manager;
 TileManager *tile_manager;
 //chunk object trees.
 iAVLTree *surface[64];
 iAVLTree *dungeon[5];

 uint16 obj_to_tile[1024]; //maps object number (index) to tile number.
 uint8 obj_weight[1024];
 uint8 obj_stackable[1024];
 U6LList *actor_inventories[256];

 bool show_eggs;
 uint16 egg_tile_num;

 UseCode *usecode;

 std::list<Obj *> temp_obj_list;
 // [U6 orig] superchunk window state (0x1C636: ds:06E8 slots, ds:06F0 origin, ds:06F2 level), cache origin
 // (0x18146: ds:05DA/05DC/05DE) and coordinate mask (ds:05CA) - only to know when the original cleans up
 sint16 u6_win_slots[4], u6_win_origin, u6_win_level;
 bool u6_window_first; // a real load, separate from the valid word level FFFF
 sint16 u6_cache_x, u6_cache_y, u6_cache_z;
 uint16 u6_coord_mask;
 void u6_window_step(uint16 z, uint16 y, uint16 x);
 // [U6 orig] map objects whose records are not in the original's list (their block / level was written out to an
 // objblk file and not loaded again); anything put on the map later is in the list wherever it is
 std::set<Obj *> u6_unloaded;
 void u6_mark_tree(iAVLTree *t, bool unloaded);
 public:
 bool u6_resident(Obj *o); // [U6 orig] the record is in the original's list (its block is loaded)
 void u6_forget(Obj *o) { u6_unloaded.erase(o); }
 void u6_save_window_reset();
 protected:
 std::list<Obj *> tile_obj_list; // SE single instance 'map tile' objects
 uint16 last_obj_blk_x, last_obj_blk_y;
 uint8 last_obj_blk_z;

 uint16 obj_save_count;

 bool custom_actor_tiles;

 public:

 ObjManager(Configuration *cfg, TileManager *tm, EggManager *em);
 ~ObjManager();

 bool use_custom_actor_tiles() { return custom_actor_tiles; }
 bool is_showing_eggs() { return show_eggs; }
 void set_show_eggs(bool value) { show_eggs = value; }

 bool loadObjs();
 bool load_super_chunk(NuvieIO *chunk_buf, uint8 level, uint8 chunk_offset);
 void startObjs();
 void clean();
 void clean_actor_inventories();

 bool save_super_chunk(NuvieIO *save_buf, uint8 level, uint8 chunk_offset);
 bool save_eggs(NuvieIO *save_buf);
 bool save_inventories(NuvieIO *save_buf);
 bool save_obj(NuvieIO *save_buf, Obj *obj, uint16 parent_objblk_n);

 void set_usecode(UseCode *uc) { usecode = uc; }
 UseCode *get_usecode()        { return(usecode); }
 EggManager *get_egg_manager() { return(egg_manager); }

 //U6LList *get_obj_superchunk(uint16 x, uint16 y, uint8 level);
 bool is_boundary(uint16 x, uint16 y, uint8 level, uint8 boundary_type=TILEFLAG_BOUNDARY, Obj *excluded_obj = NULL);
 //bool is_door(Obj * obj);
 bool is_damaging(uint16 x, uint16 y, uint8 level);
 uint8 is_passable(uint16 x, uint16 y, uint8 level);
 bool is_forced_passable(uint16 x, uint16 y, uint8 level);
 bool is_stackable(Obj *obj);
 bool is_qty_shown(Obj *obj);
 bool u6_gold_merge(U6LList *list, Obj *obj);
 bool u6_stack2_add(U6LList *list, Obj *obj, Obj *cont = NULL); // [U6 orig] plan 109 §513 R2b-2c-5 K1a: 0x1B701 class 2 (merge / fill to 0x90 / new records)
 Obj *u6_stack2_target(U6LList *list, uint16 obj_n, uint8 q, Obj *skip = NULL); // [U6 orig] K1e-a: 0x1B701's class-2 search (0x19FA2, ds:0656 = 1)
 uint16 u6_units(Obj *obj);
 bool is_breakable(Obj *obj);
 bool can_store_obj(Obj *target, Obj *src); // Bag, open chest, spellbook.
 bool can_get_obj(Obj *obj);
 bool has_reduced_weight(uint16 obj_n);
 bool has_reduced_weight(Obj *obj) { return has_reduced_weight(obj->obj_n); }
 bool has_toptile(Obj *obj);
 bool obj_is_damaging(Obj *obj, Actor *actor = NULL); // if actor, it will damage and display text
 bool is_door(uint16 x, uint16 y, uint8 level);

 U6LList *get_obj_list(uint16 x, uint16 y, uint8 level);
 int u6_first_record(uint16 x, uint16 y, uint8 z); // 19C1A on reconstructed native map order/cache

 Tile *get_obj_tile(uint16 obj_n, uint8 frame_n);
 Tile *get_obj_tile(uint16 x, uint16 y, uint8 level, bool top_obj = true);
 Tile *get_obj_dmg_tile(uint16 x, uint16 y, uint8 level);
 Obj *get_obj(uint16 x, uint16 y, uint8 level, bool top_obj = OBJ_SEARCH_TOP, bool include_ignored_objects = OBJ_EXCLUDE_IGNORED, Obj *excluded_obj = NULL);
 Obj *get_obj_of_type_from_location_inc_multi_tile(uint16 obj_n, uint16 x, uint16 y, uint8 z);
 Obj *get_obj_of_type_from_location_inc_multi_tile(uint16 obj_n, sint16 quality, sint32 qty, uint16 x, uint16 y, uint8 z);
 Obj *get_obj_of_type_from_location(uint16 obj_n, uint16 x, uint16 y, uint8 z);
 Obj *get_obj_of_type_from_location(uint16 obj_n, sint16 quality, sint32 qty, uint16 x, uint16 y, uint8 z);
 Obj *get_objBasedAt(uint16 x, uint16 y, uint8 level, bool top_obj, bool include_ignored_objects = true, Obj *excluded_obj = NULL);
 Obj *get_tile_obj(uint16 obj_n);

 uint16 get_obj_tile_num(uint16 obj_num);
 inline bool is_corpse(Obj *obj);
 uint16 get_obj_tile_num(Obj *obj);
 void set_obj_tile_num(uint16 obj_num, uint16 tile_num);

 U6LList *get_actor_inventory(uint16 actor_num);
 bool actor_has_inventory(uint16 actor_num);

 Obj *find_next_obj(uint8 level, Obj *prev_obj, bool match_frame_n=OBJ_NOMATCH_FRAME_N, bool match_quality=OBJ_MATCH_QUALITY);
 Obj *find_obj(uint8 level, uint16 obj_n, uint8 quality, bool match_quality=OBJ_MATCH_QUALITY, uint16 frame_n=0, bool match_frame_n=OBJ_NOMATCH_FRAME_N,  Obj **prev_obj=NULL);

 bool move(Obj *obj, uint16 x, uint16 y, uint8 level);
 bool add_obj(Obj *obj, bool addOnTop=false);
 void u6_update(uint16 x, uint16 y, uint16 z, bool teleport); // [U6 orig] 0x1838C list part: window, cache refresh, eggs, moongates
 void u6_cache_origin(sint16 &x, sint16 &y, sint16 &z) const { x = u6_cache_x; y = u6_cache_y; z = u6_cache_z; } // ds:BBC8/BBCA (-1: none yet)
 void u6_selftest_last_update(uint16 &x, uint16 &y, uint8 &z) const { x=last_obj_blk_x; y=last_obj_blk_y; z=last_obj_blk_z; }
 void u6_cleanup(uint16 z, uint16 cy, uint16 cx, bool refresh = false, uint16 ly = 0, uint16 lx = 0); // [U6 orig] 0x1AE6A (both phases)
 void u6_delete_obj_spill(Obj *obj); // [U6 orig] 0x1AC65 for a map object: contents to its square, then delete
 bool temp_obj_list_add(Obj *obj);
 bool temp_obj_list_remove(Obj *obj); // public: U6EggHatch clears the temporary bit of serpent segments
 bool remove_obj_from_map(Obj *obj);
 bool remove_obj_type_from_location(uint16 obj_n, uint16 x, uint16 y, uint8 z);

 
 Obj *copy_obj(Obj *obj);
 const char *look_obj(Obj *obj, bool show_prefix = false);
 Obj *get_obj_from_stack(Obj *obj, uint32 count);

 bool list_add_obj(U6LList *list, Obj *obj, bool stack_objects=true, uint32 pos=0);

 const char *get_obj_name(Obj *obj);
 const char *get_obj_name(uint16 obj_n);
 const char *get_obj_name(uint16 obj_n, uint8 frame_n);
 
 float get_obj_weight(Obj *obj, bool include_container_items=OBJ_WEIGHT_INCLUDE_CONTAINER_ITEMS, bool scale=true, bool include_qty = true);
 uint8 get_obj_weight_unscaled(uint16 obj_n) { return(obj_weight[obj_n]); }
 float get_obj_weight(uint16 obj_n);
 uint32 u6_obj_weight_int(Obj *obj, bool include_contents);

 void animate_forwards(Obj *obj, uint32 loop_count = 1);
 void animate_backwards(Obj *obj, uint32 loop_count = 1);

 void update(uint16 x, uint16 y, uint8 z, bool teleport = false);

 bool unlink_from_engine(Obj *obj, bool run_usecode = true);
 
 bool moveto_map(Obj *obj, MapCoord location);
 bool moveto_inventory(Obj *obj, uint16 actor_num);
 bool moveto_inventory(Obj *obj, Actor *actor);
 bool moveto_container(Obj *obj, Obj *container_obj, bool stack = true);
   
 protected:

 void remove_obj(Obj *obj);
 
 bool load_basetile();
 bool load_weight_table();


 bool addObjToContainer(U6LList *list, Obj *obj);
 Obj *loadObj(NuvieIO *buf);
 iAVLTree *get_obj_tree(uint16 x, uint16 y, uint8 level);

 iAVLKey get_obj_tree_key(Obj *obj);
 iAVLKey get_obj_tree_key(uint16 x, uint16 y, uint8 level);
 //inline U6LList *ObjManager::get_schunk_list(uint16 x, uint16 y, uint8 level);

 void temp_obj_list_clean_level(uint8 z);
 void temp_obj_list_clean_area(uint16 x, uint16 y);

 void remove_temp_obj(Obj *tmp_obj);

 inline Obj *find_obj_in_tree(uint16 obj_n, uint8 quality, bool match_quality, uint8 frame_n, bool match_frame_n, Obj **prev_obj, iAVLTree *obj_tree);
 inline void start_obj_usecode(iAVLTree *obj_tree);
 inline void print_egg_tree(iAVLTree *obj_tree);

 public:
 void print_object_list();
 void print_egg_list();
 void print_obj(Obj *obj, bool in_container, uint8 indent=0);
};



#endif /* __ObjManager_h__ */
