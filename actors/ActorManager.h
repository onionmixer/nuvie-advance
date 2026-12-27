#ifndef __ActorManager_h__
#define __ActorManager_h__

/*
 *  ActorManager.h
 *  Nuvie
 *
 *  Created by Eric Fry on Thu Mar 20 2003.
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
#include <list>
#include <set>
#include "ObjManager.h"
#include "ActorList.h"

class Configuration;
class Actor;
class Map;
class TileManager;
class GameClock;
class MapCoord;



#define ACTORMANAGER_MAX_ACTORS 256

class ActorManager
{
 Configuration *config;
 TileManager *tile_manager;
 ObjManager *obj_manager;

 bool update; // ActorManager is not paused
 bool wait_for_player; // Player's turn; wait until updateActors() is called
 bool combat_movement; // Defines actor movement type (individual/party)
 bool should_clean_temp_actors; // If set, temp actors are cleaned when > 19 tiles from player.
 public:
 bool u6_alloc_ungated; // plan 109 §513 C2a-3a: a construction the model already allocated (the dismount's horse)
 sint16 u6_pending_serpent_qty; // [U6 orig] embryo qty for a silver serpent being hatched (egg_spawn 0x366B0), -1 otherwise
 unsigned long long u6_native_generation = 0; // physical actor world, distinct from a bridge-only reset
 protected:

 Map *map;
 Actor *actors[ACTORMANAGER_MAX_ACTORS];
 uint8 player_actor;
 uint8 temp_actor_offset;
 std::list<uint8> u6_temp_free; // [U6 orig] free temporary actor records 0xE0..0xFF (ds:BDD6 chain): built ascending at load (0x1D03D), freed ones go first (0x1AC65)
 GameClock *clock;

 uint16 last_obj_blk_x, last_obj_blk_y;
 uint16 last_obj_blk_z;
 uint16 cur_x, cur_y;
 uint16 cur_z;
 MapCoord *cmp_actor_loc; // data for sort_distance() & cmp_distance_to_loc()

 public:

 ActorManager(Configuration *cfg, Map *m, TileManager *tm, ObjManager *om, GameClock *c);
 ~ActorManager();

 void init();
 void clean();

 bool load(NuvieIO *objlist);
 bool save(NuvieIO *objlist);
 // ActorList
 ActorList *get_actor_list(); // *returns a NEW list*
 ActorList *sort_nearest(ActorList *list, uint16 x, uint16 y, uint8 z); // ascending distance
 ActorList *filter_distance(ActorList *list, uint16 x, uint16 y, uint8 z, uint16 dist);
 ActorList *filter_alignment(ActorList *list, uint8 align);
 ActorList *filter_party(ActorList *list);

 Actor *get_actor(uint8 actor_num);
 Actor *get_actor(uint16 x, uint16 y, uint16 z,  bool inc_surrounding_objs=true, Actor *excluded_actor = NULL);
 Actor *get_actor_holding_obj(Obj *obj);

 Actor *get_avatar();

 Actor *get_player();
 const std::list<uint8> &u6_free_actor_ids() const { return u6_temp_free; }
 void set_player(Actor *a);

 const char *look_actor(Actor *a, bool show_prefix = true);

 void set_update(bool u) { update = u; }
 bool get_update()       { return(update); }
 void set_combat_movement(bool c);

 void updateActors(uint16 x, uint16 y, uint16 z);
 uint16 world_level() const { return cur_z; }
 void twitchActors();
 void moveActors();
 void startActors();
 bool turn_pending() { return update && !wait_for_player; } // plan 126
 void updateSchedules(bool teleport = false);
 void u6_schedule_refresh_pos(); // plan 109 S6f-3
 void u6_schedule_takeover();

 void clear_actor(Actor *actor);
 bool resurrect_actor(Obj *actor_obj, MapCoord new_position);

 bool is_temp_actor(Actor *actor);
 bool is_temp_actor(uint8 id_n);
 bool u6_reused_fixed(uint8 id_n); // plan 112d
 bool u6_old_save; // plan 114a: the file being loaded is a nuvie save of version 3 / 4 (the self-tests' fixtures)
 bool create_temp_actor(uint16 obj_n, uint8 obj_status, uint16 x, uint16 y, uint8 z, uint8 alignment, uint8 worktype, Actor **new_actor = NULL, bool from_egg = false, bool *cancelled = NULL);
 void u6_delete_temp_actor(Actor *actor); // [U6 orig] 0x1AC65 for a temporary actor: spill its inventory on its square, then clear
 bool u6_ghost_cleared(Actor *a); // plan 112e
 void u6_record_gone(Actor *a, bool freed); // plan 112q
 int u6_next_free_actor() const; // same candidate as find_free_temp_actor, without removing it
 void u6_unfree(uint8 id) { u6_temp_free.remove(id); } // plan 109 §448: a deleted record 0x1AC65 did not push (no predecessor)
 bool u6_discard_dismount_horse(Actor *actor); // No room: keep constructor payload when freeing its word
 bool u6_release_look_actor(Actor *actor, bool filed = false); // 1AC65 only: empty slot, preserve all scalar fields/raw saved word
 void u6_cleanup(uint16 z, uint16 cx, uint16 cy); // [U6 orig] 0x1AE6A phase 1 (temporary actors outside cx-20..cx+19 / cy-20..cy+19 or another level)
 bool clone_actor(Actor *actor, Actor **new_actor, MapCoord new_location);
 bool toss_actor(Actor *actor, uint16 xrange, uint16 yrange);
 bool toss_actor_get_location(uint16 start_x, uint16 start_y, uint8 start_z, uint16 xrange, uint16 yrange, MapCoord *location);
 void print_actor(Actor *actor);
 bool can_put_actor(MapCoord location);
 /* [U6 orig] cmd_rest foes check FUN_39c8_0160 (0x39DE0): any record with obj_n != 0, alignment EVIL or
  * CHAOTIC, same z, inside the 8-aligned 39x39 box ((c - ((leader_c - 16) & 0x3F8)) & mask) < 0x27
  * (mask 0x3FF surface / 0xFF dungeon). No party, visibility or alive test. */
 bool u6_rest_foes_near(MapCoord leader);
 bool u6_rest_others_near(MapCoord leader); // [U6 orig] FUN_39c8_0226 (0x39EA6), see ActorManager.cpp
 void enable_temp_actor_cleaning(bool value) { should_clean_temp_actors = value; }

 protected:

 Actor *get_multi_tile_actor(uint16 x, uint16 y, uint8 z);

 bool loadActorSchedules();
 inline Actor *find_free_temp_actor();
 inline ActorList *filter_active_actors(ActorList *list, uint16 x, uint16 y, uint8 z);

 void update_temp_actors(uint16 x, uint16 y, uint8 z);
 void clean_temp_actors_from_level(uint8 level);
 void clean_temp_actors_from_area(uint16 x, uint16 y);

 inline void clean_temp_actor(Actor *actor);

 private:

 bool loadCustomTiles(nuvie_game_t game_type);
 void loadNPCTiles(std::string datadir);
 void loadAvatarTiles(std::string datadir);
 void loadCustomBaseTiles(std::string datadir);
 std::set<std::string> getCustomTileFilenames(std::string datadir, std::string filenamePrefix);
};

#endif /* __ActorManager_h__ */
