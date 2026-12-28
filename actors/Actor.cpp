/*
 *  Actor.cpp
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
#include "nuvieDefs.h" /* include before cmath to get roundf() */
#include <cstdlib>
#include <cmath>
#include <cassert>
#include "U6misc.h"
#include "U6LList.h"
#include "Game.h"
#include "GameClock.h"
#include "MapWindow.h"
#include "ObjManager.h"
#include "ActorManager.h"
#include "ViewManager.h"
#include "U6UseCode.h"
#include "Party.h"
#include "CombatPathFinder.h"
#include "SeekPath.h"
#include "Converse.h"
#include "Effect.h"
#include "Actor.h"
#include "U6ObjListBridge.h"
#include "Script.h"
#include "Event.h"
#include "U6Actor.h"

uint8 walk_frame_tbl[4] = {0,1,2,1};

class ActorManager;

Actor::Actor(Map *m, ObjManager *om, GameClock *c)
:sched(NULL), obj_inventory(NULL)
{
 map = m;
 obj_manager = om;
 usecode = NULL;
 clock = c;
 pathfinder = NULL;

 direction = 0;
 walk_frame = 0;
 ethereal = false;
 can_move = true;
 relocation_refused = false;
 temp_actor = false;
 readied_remove_depth = 0;
 readied_parsing = false;
 visible_flag = true;
 met_player = false;
// active = false;

 worktype = 0;
 sched_pos = 0;
 move_time = 0;
 num_schedules = 0;

 alignment = ACTOR_ALIGNMENT_NEUTRAL;
 
 memset(readied_objects,0,sizeof(readied_objects));
 moves = 0;
 light = 0;

 name ="";
 status_flags = 0;
 u6_saved_word = 0;
 combat_target = 0;
 talk_flags = 0;
 obj_flags = 0;
 body_armor_class = 0;
 readied_armor_class = 0;

 custom_tile_tbl = NULL;

 clear_error();
}

Actor::~Actor()
{
 // free sched array
 if(sched != NULL)
 {
    Schedule** cursched = sched;
    while(*cursched != NULL)
       free(*cursched++);

    free(sched);
 }
 if(pathfinder)
    delete pathfinder;

 for(uint8 location=0; location < ACTOR_MAX_READIED_OBJECTS; location++)
   {
    if(readied_objects[location] != NULL)
      {
       delete readied_objects[location];
      }
   }

 if(custom_tile_tbl)
 {
   delete custom_tile_tbl;
 }

 return;
}

bool Actor::init(uint8 obj_status)
{
 if(pathfinder)
    delete_pathfinder();
 set_moves_left(dex);
 return true;
}

void Actor::init_from_obj(Obj *obj, bool change_base_obj)
{
 U6ObjListBridge::get()->hook_init_from_obj(); // [U6 orig] plan 107: a translated boarding is expected
 x = obj->x;
 y = obj->y;
 z = obj->z;

 if(change_base_obj)
 {
	 base_obj_n = obj->obj_n;
 }
 obj_n = obj->obj_n;
 frame_n = obj->frame_n;
 obj_flags = obj->status;

 set_dead_flag(false);
 init();
 show();
 return;
}

/* Returns true if another NPC `n' is in proximity to location `where'.
 */
bool Actor::is_nearby(MapCoord &where, uint8 thresh)
{
    MapCoord here(x, y, z);
    if(here.xdistance(where) <= thresh && here.ydistance(where) <= thresh && z == where.z)
        return(true);
    return(false);
}


bool Actor::is_nearby(Actor *other)
{
    MapCoord there(other->get_location());
    return(is_nearby(there));
}


bool Actor::is_nearby(uint8 actor_num)
{
    return(is_nearby(Game::get_game()->get_actor_manager()->get_actor(actor_num)));
}

bool Actor::is_at_position(Obj *obj)
{
 if(obj->x == x && obj->y == y && obj->z == z)
   return true;

 return false;
}

bool Actor::is_passable()
{
 if(ethereal)
	return true;
 Tile *tile;

 tile = obj_manager->get_obj_tile(obj_n,frame_n);

 return tile->passable;
}

bool Actor::is_in_vehicle()
{
	if(is_in_party() == false)
		return false;

	return Game::get_game()->get_party()->is_in_vehicle();
}

void Actor::get_location(uint16 *ret_x, uint16 *ret_y, uint8 *ret_level)
{
 if(ret_x) *ret_x = x;
 if(ret_y) *ret_y = y;
 if(ret_level) *ret_level = z;
}


MapCoord Actor::get_location()
{
    return(MapCoord(x, y, z));
}


uint16 Actor::get_tile_num()
{
  if(custom_tile_tbl)
  {
    return get_custom_tile_num(obj_n);
  }

 return obj_manager->get_obj_tile_num(obj_n);
}

uint16 Actor::get_tile_num(uint16 obj_num)
{
  if(custom_tile_tbl)
  {
    return get_custom_tile_num(obj_num);
  }

 return obj_manager->get_obj_tile_num(obj_num);
}

uint16 Actor::get_custom_tile_num(uint16 obj_num)
{
  if(custom_tile_tbl)
  {
    std::map<uint16,uint16>::iterator it;
    it = custom_tile_tbl->find(obj_num);
    if(it != custom_tile_tbl->end())
    {
      return it->second;
    }
  }

  return obj_manager->get_obj_tile_num(obj_num);
}

Tile *Actor::get_tile()
{
  return Game::get_game()->get_tile_manager()->get_tile(get_tile_num()+frame_n);
}

uint8 Actor::u6_tab_alt = 0;

uint8 Actor::get_worktype()
{
 return u6_tab_moved(U6_TAB_WT) ? u6_tab_get(U6_TAB_WT, id_n) : worktype;
}

uint8 Actor::get_sched_worktype()
{
	if(sched[sched_pos])
		return sched[sched_pos]->worktype;

	return 0; //no worktype
}

uint16 Actor::get_downward_facing_tile_num()
{
 return obj_manager->get_obj_tile_num(obj_n) + frame_n;
}

/* Set direction faced by actor and change walk frame. */
void Actor::set_direction(uint8 d)
{
 if(is_alive() == false || is_immobile())
	 return;

 if(d < 4)
   direction = d;

 walk_frame = (walk_frame + 1) % 4;

 frame_n = direction * 4 + walk_frame_tbl[walk_frame];

}

/* Set direction as if moving in relative direction rel_x,rel_y. */
void Actor::set_direction(sint16 rel_x, sint16 rel_y)
{
    uint8 new_direction = direction;
    if(rel_x == 0 && rel_y == 0) // nowhere (just update frame)
        new_direction = direction;
    else if(rel_x == 0) // up or down
        new_direction = (rel_y < 0) ? NUVIE_DIR_N : NUVIE_DIR_S;
    else if(rel_y == 0) // left or right
        new_direction = (rel_x < 0) ? NUVIE_DIR_W : NUVIE_DIR_E;
// Add 2 to current direction if it is opposite the new direction
    else if(rel_x < 0 && rel_y < 0) // up-left
    {
        if(direction != NUVIE_DIR_N && direction != NUVIE_DIR_W)
            new_direction = direction + 2;
    }
    else if(rel_x > 0 && rel_y < 0) // up-right
    {
        if(direction != NUVIE_DIR_N && direction != NUVIE_DIR_E)
            new_direction = direction + 2;
    }
    else if(rel_x < 0 && rel_y > 0) // down-left
    {
        if(direction != NUVIE_DIR_S && direction != NUVIE_DIR_W)
            new_direction = direction + 2;
    }
    else if(rel_x > 0 && rel_y > 0) // down-right
    {
        if(direction != NUVIE_DIR_S && direction != NUVIE_DIR_E)
            new_direction = direction + 2;
    }
    // wrap
    if(new_direction >= 4)
        new_direction -= 4;
    set_direction(new_direction);
}

void Actor::face_location(MapCoord &loc)
{
 face_location(loc.x, loc.y);
}

/* Set direction towards an x,y location on the map. */
void Actor::face_location(uint16 lx, uint16 ly)
{
    set_direction(lx - x, ly - y);
}
#if 0
/* Set direction towards an x,y location on the map.
 */
void Actor::face_location(uint16 lx, uint16 ly)
{
    uint16 xdiff = abs(x - lx), ydiff = abs(y - ly);
    if(ydiff)
    {
        if(y < ly && direction != 2)
            set_direction(2); // down
        else if(y > ly && direction != 0)
            set_direction(0); // up
    }
    if(xdiff)
    {
        if(x < lx && direction != 1)
            set_direction(1); // right
        else if(x > lx && direction != 3)
            set_direction(3); // left
    }
}
#endif

void Actor::face_actor(Actor *a)
{
 uint16 ax, ay;
 uint8 al;

 a->get_location(&ax, &ay, &al);
 face_location(ax, ay);
}


void Actor::set_poisoned(bool poisoned)
{
 if(poisoned)
  {
   status_flags |= ACTOR_STATUS_POISONED;
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) // [U6 orig] plan 127: only the bit (0x2CD10, 0x21BF2, 0x12CCD, 0x31F33); the flash is their own 0x2C20F
     new HitEffect(this); // no direct hp loss
  }
 else
  {
   status_flags &= (0xff ^ ACTOR_STATUS_POISONED);
  }

  if(is_in_party())
  Game::get_game()->get_view_manager()->update();
}

/* Returns the proper (NPC) name of this actor if the Player knows it, or their
 * description if the name is unknown.
 */
const char *Actor::get_name(bool force_real_name)
{
    U6ObjListBridge::ds_ran |= U6ObjListBridge::RAN_NAME; // plan 114a
    ActorManager *actor_manager = Game::get_game()->get_actor_manager();
    Converse *converse = Game::get_game()->get_converse();
    Party *party = Game::get_game()->get_party();
    //Actor *player = Game::get_game()->get_player()->get_actor();
    const char *talk_name = NULL; // name from conversation script
    bool statue = (Game::get_game()->get_game_type() == NUVIE_GAME_U6 && id_n >= 189 && id_n <= 200);

    if(is_alive() && is_in_party())
    {
    	sint8 party_pos = party->get_member_num(this);
    	if(party_pos != -1)
    		name = party->get_actor_name((uint8)party_pos);
    }
    else if((is_met() || is_in_party() || force_real_name)
            && (talk_name = converse->npc_name(id_n)) // assignment
            && !statue)
        name = talk_name;
    else
        name = actor_manager->look_actor(this, false);
    return(name.c_str());
}

void Actor::add_surrounding_obj(Obj *obj)
{
	obj->set_actor_obj(true);
	surrounding_objects.push_back(obj);
}

void Actor::unlink_surrounding_objects(bool make_objects_temporary)
{
//	if(make_objects_temporary)
	{
		 std::list<Obj *>::iterator obj;

		 for(obj = surrounding_objects.begin(); obj != surrounding_objects.end(); obj++)
		 {
			if(make_objects_temporary)
				(*obj)->set_temporary();
		    (*obj)->set_actor_obj(false);
		 }
	}
	surrounding_objects.clear();
}

bool Actor::moveRelative(sint16 rel_x, sint16 rel_y, ActorMoveFlags flags)
{
 return move(x + rel_x, y + rel_y, z, flags);
}


bool Actor::check_move(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags)
{
 Actor *a;
 bool ignore_actors = flags & ACTOR_IGNORE_OTHERS;
 bool ignore_danger = (flags & ACTOR_IGNORE_DANGER);
// bool ignore_danger = true;
/*
    uint16 pitch = map->get_width(new_z);
    if(new_x < 0 || new_x >= pitch)
        return(false);
    if(new_y < 0 || new_y >= pitch)
        return(false);
*/
    if(!ignore_actors)
       {
        a = map->get_actor(new_x,new_y,new_z,false);
        if(a /*&& a->is_visible()*/)
        {
          bool ignore_party_members = (flags & ACTOR_IGNORE_PARTY_MEMBERS);
          if(ignore_party_members && a->is_in_party())
            return true;
          return a->can_be_passed(this); // we can move over or under some actors. eg mice, dragons etc.
        }
       }

//    if(map->is_passable(new_x,new_y,new_z) == false)
//        return(false);

    if(!ignore_danger)
        if(map->is_damaging(new_x, new_y, new_z))
            return false;

    return(true);
}

bool Actor::check_moveRelative(sint16 rel_x, sint16 rel_y, ActorMoveFlags flags)
{
 return check_move(x + rel_x, y + rel_y, z, flags);
}


bool Actor::can_be_moved()
{
 return can_move;
}

bool Actor::can_be_passed(Actor *other)
{
    return(other->is_passable() || is_passable());
}

uint8 Actor::get_object_readiable_location(Obj *obj)
{
	int loc = Game::get_game()->get_script()->call_obj_get_readiable_location(obj);

	if(loc >= 0)
		return (uint8)loc;

	return ACTOR_NOT_READIABLE;
}

bool Actor::move(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags)
{
// assert(new_z < 6); // shouldn't need to check anymore

 //const uint8 move_cost = 5; // base cost to move
 bool force_move = (bool)(flags & ACTOR_FORCE_MOVE);
 bool open_doors = (bool)(flags & ACTOR_OPEN_DOORS);
 bool ignore_actors = (bool)(flags & ACTOR_IGNORE_OTHERS);
 bool ignore_danger = (bool)(flags & ACTOR_IGNORE_DANGER);
// bool ignore_danger = true;
 bool ignore_moves = (bool)(flags & ACTOR_IGNORE_MOVES);
 Obj *obj = NULL;
 MapCoord oldpos(x, y, z);

 clear_error();
 Game *game = Game::get_game();
 bool u6 = game->get_game_type() == NUVIE_GAME_U6;
 bool u6_relocate = u6 && U6ObjListBridge::get()->active() && (flags & ACTOR_U6_RELOCATE);
 uint16 level = u6_relocate ? uint16(U6ObjListBridge::get()->model().level)
                          : u6 ? U6ObjListBridge::get()->movement_level(this, new_z) : new_z;
 if(level != new_z && !map->u6_word_map(level))
   {
    set_error(ACTOR_BLOCKED_BY_OBJECT);
    return false;
   }
 if(!usecode)
   usecode = obj_manager->get_usecode();
 // no moves left
 if(!(force_move||ignore_moves) && moves <= 0)
 {
    set_error(ACTOR_OUT_OF_MOVES);
//    return false;
    DEBUG(0,LEVEL_WARNING,"actor %d is out of moves %d\n", id_n, moves);
 }

 // blocking actors are checked for later
 obj = obj_manager->get_obj(new_x,new_y,new_z, OBJ_SEARCH_TOP, OBJ_INCLUDE_IGNORED); //we include ignored objects here to pick up the sacred quest blocking object.
 // [U6 orig] can_move_to 0x25D7F tests danger itself (global 3F004), so U6 passes the caller's choice in
 ActorMoveFlags check_flags = u6 ? ((flags & ACTOR_IGNORE_DANGER) | ACTOR_IGNORE_OTHERS) : (ACTOR_IGNORE_DANGER | ACTOR_IGNORE_OTHERS);
 if(!force_move && !u6_relocate && !check_move(new_x, new_y, new_z, check_flags))
   {
    // open door
    if(!(obj && usecode->is_unlocked_door(obj) && open_doors)
       || (!usecode->use_obj(obj, this)))
      {
       set_error(ACTOR_BLOCKED_BY_OBJECT);
       error_struct.blocking_obj = obj;
       return false; // blocked by object or map tile
      }
   }
 // avoid dangerous objects
 if(!u6 && !ignore_danger
		 && !force_move
		 && ((is_in_party() && map->is_damaging(new_x, new_y, new_z))
				 || (obj && obj_manager->is_damaging(new_x, new_y, new_z))))
   {
    set_error(ACTOR_BLOCKED_BY_OBJECT);
    error_struct.blocking_obj = obj;
    return false;
   }
 // usecode must allow movement
 if(!u6_relocate && obj && usecode->has_passcode(obj))
   {
    if(!usecode->pass_obj(obj, this, new_x,new_y) && !force_move) // calling item is this actor
      {
       set_error(ACTOR_BLOCKED_BY_OBJECT);
       error_struct.blocking_obj = obj;
       return false;
      }
   }
 Actor *other = map->get_actor(new_x, new_y, new_z, false);
 // [U6 orig] plan 131 U9: the whole 0x25D7F for U6 - a wide man reaches over this square from the next one
 const bool others_test = !u6_relocate && !ignore_actors && !force_move;
 if(others_test && (u6 ? !((U6Actor *)this)->u6_can_step(new_x, new_y, new_z, flags) : other && !other->can_be_passed(this))
    && (!game->get_party()->get_autowalk() || !other || other->is_visible()))
   {
    set_error(ACTOR_BLOCKED_BY_ACTOR);
    error_struct.blocking_actor = other;
    return false; // blocked by actor
   }

 // move
 x = WRAPPED_COORD(new_x,new_z); // FIXME: this is probably needed because PathFinder is not wrapping coords
 y = WRAPPED_COORD(new_y,new_z);
 z = new_z;

 can_move = true;
 //FIXME move this into Player::moveRelative()
 /*
 if(!(force_move || ignore_moves) && (id_n == game->get_player()->get_actor()->id_n || id_n == 0 || (is_in_party() && game->get_party()->is_in_combat_mode() == false))) // subtract from moves left for party members only. Other actors have their movement points deducted in actor_update_all()
 {
    set_moves_left(moves - (move_cost+map->get_impedance(oldpos.x, oldpos.y, oldpos.z)));
    if(oldpos.x != x && oldpos.y != y) // diagonal move, double cost
        set_moves_left(moves - (move_cost+map->get_impedance(oldpos.x, oldpos.y, oldpos.z)));
 }
 */
 // post-move
 // close door
 if(open_doors)
   {
    obj = obj_manager->get_obj(oldpos.x, oldpos.y, z);
    if(obj && usecode->is_door(obj))
       usecode->use_obj(obj, this);
   }

 // re-center map if actor is player character
 if(id_n == game->get_player()->get_actor()->id_n && game->get_player()->is_mapwindow_centered())
   {
    MapWindow *mw = game->get_map_window();
    if(level != z)
      {
       uint16 cx,cy; mw->u6_effect_centre(cx,cy);
       mw->centerMap(cx,cy,level); // terrain was checked before any move mutation
      }
    else mw->centerMapOnActor(this);
   }
 // allows a delay to be set on actor movement, in lieu of using animations
 move_time = clock->get_ticks();
 return true;
}


void Actor::update()
{
	if(!is_alive())  //we don't need to update dead actors.
	   return;

    if(pathfinder)
    {
        // NOTE: don't delete pathfinder right after walking, because the scheduled
        // activity still needs to be checked, and depends on pathfinder existing
        if(pathfinder->reached_goal())
            delete_pathfinder();
        else walk_path();
    }

//    update_time = clock->get_ticks(); moved to move()
}

/* Returns true if actor moved. */
bool Actor::walk_path()
{
    pathfinder->update_location(); // set location from actor, if already moved

    // validate path and get move
    MapCoord next_loc, loc(x, y, z);
    if(!pathfinder->get_next_move(next_loc)) // nothing to do here
        return false;
    // FIXME: move to SchedPathFinder (or delete; worktype will handle refresh)
    if(next_loc == loc) // ran out of steps? get a new path
    {
        if(pathfinder->have_path())
            pathfinder->find_path();
        return false;
    }
    // a jump to the goal (SchedPathFinder: both squares off screen) is the schedule teleport [U6 orig] 0x2868C does with
    // ds:06E6 = 0 (plan 109i-15); an ordinary step keeps its step side effects
    bool jump = next_loc.z != loc.z || abs((int)next_loc.x - (int)loc.x) > 1 || abs((int)next_loc.y - (int)loc.y) > 1;
    bool moved;
    if(jump)
      {
       U6StepDamageOff no_step_damage;
       moved = move(next_loc.x,next_loc.y,next_loc.z,ACTOR_OPEN_DOORS);
      }
    else
       moved = move(next_loc.x,next_loc.y,next_loc.z,ACTOR_OPEN_DOORS);
    if(!moved)
        return false; // don't get a new path; probably just blocked by an actor
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
    {
        // [U6 orig] scheduled steps as 0x29046: the direction into the movement flags, then the facing 0x263D4 (plan 102a)
        sint8 d = get_original_dir_code(get_direction_code((sint16)x-(sint16)loc.x, (sint16)y-(sint16)loc.y));
        set_u6_move_dir(d);
        static_cast<U6Actor *>(this)->u6_face(d, true);
    }
    else
        set_direction(x-loc.x, y-loc.y);
    pathfinder->actor_moved();
    return true;
}

// gz 255 = current map plane
void Actor::pathfind_to(uint16 gx, uint16 gy, uint8 gz)
{
    if(gz == 255)
        gz = z;
    MapCoord d(gx, gy, gz);
    pathfind_to(d);
}

void Actor::pathfind_to(MapCoord &d)
{
    if(pathfinder)
    {
        pathfinder->set_actor(this);
        pathfinder->set_goal(d);
    }
    else
        set_pathfinder(new ActorPathFinder(this, d), new SeekPath);
    pathfinder->update_location();
}

// actor will take management of new_pf, and delete it when no longer needed
void Actor::set_pathfinder(ActorPathFinder *new_pf, Path *path_type)
{
    if(pathfinder != NULL && pathfinder != new_pf)
        delete_pathfinder();
    pathfinder = new_pf;
    if(path_type != 0)
        pathfinder->set_search(path_type);
}

void Actor::delete_pathfinder()
{
    delete pathfinder;
    pathfinder = NULL;
}

void Actor::set_in_party(bool state, bool keep_worktype)
{
	if(Game::get_game()->is_ethereal())
		set_ethereal(state);
    //in_party = state;
    delete_pathfinder();
    if(state == true) // joined
    {
//        obj_n = base_obj_n; U6Actor::set_worktype
        can_move = true;
        // [U6 orig] plan 109 S8c: with the original schedule machine live the join 0x1EF66 writes ds:3544 = 1 and
        // ds:9E35 = 3 raw and turns a playing musician's type 0x188 into 0x182 (frame kept) - no wake, no base type
        if(!keep_worktype && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->sched_live_now())
        {
            u6_set_worktype_byte(0x01);
            u6_set_combat_mode_byte(3);
            if((obj_n & 0x3FF) == 0x188)
            {
                static_cast<U6Actor *>(this)->u6_set_type_keep_frame(0x182);
                U6ObjListBridge::get()->actor_word_written(this);
            }
        }
        else if(!keep_worktype)
            set_worktype(0x01); // U6_IN_PARTY
        status_flags |= ACTOR_STATUS_IN_PARTY;
        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
        {
            // [U6 orig] plan 109 S8d: 0x1EF66:27-29 turns a neutral alignment (ds:9FAB & 0x60 == 0) good and leaves
            // any other - a charmed actor's current one too - and the charm's saved alignment (4D4C) alone; the
            // original-image load (keep_worktype) keeps the saved byte
            if(!keep_worktype && get_alignment() == ACTOR_ALIGNMENT_NEUTRAL)
                set_alignment(ACTOR_ALIGNMENT_GOOD);
        }
        else if(!is_charmed())
            set_alignment(ACTOR_ALIGNMENT_GOOD);
        else
            set_old_alignment(ACTOR_ALIGNMENT_GOOD);
    }
    else // left
    {
        if(is_alive() == true)
          {
           if(is_invisible())
               visible_flag = false;
           if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->sched_live_now())
               u6_set_worktype_byte(0x8f); // [U6 orig] plan 109 S8c: the leave 0x1F048 writes ds:3544 = 0x8F raw
           else
               set_worktype(0x8f); // U6_WANDER_AROUND
           // [U6 orig] plan 109 §373: 0x1F048:29 clears 0x80 (& 0x7F) - a member twice in the roster (0x1EF66) left twice
           // stays out (nuvie's ^= turned it back on)
           if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
               status_flags &= ~ACTOR_STATUS_IN_PARTY;
           else
               status_flags ^= ACTOR_STATUS_IN_PARTY;
           inventory_drop_all(); // needs to be after party status change
           if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
           {   // [U6 orig] plan 109 S8d: 0x1F048:31-33 - only a good alignment becomes neutral; the saved one is left
               if(get_alignment() == ACTOR_ALIGNMENT_GOOD)
                   set_alignment(ACTOR_ALIGNMENT_NEUTRAL);
           }
           else if(is_charmed())
                set_old_alignment(ACTOR_ALIGNMENT_NEUTRAL);
           else
                set_alignment(ACTOR_ALIGNMENT_NEUTRAL);
          }
    }
}

/*void Actor::attack(MapCoord pos)
{
 return;
}*/

Obj *Actor::get_weapon_obj(sint8 readied_obj_location)
{
   if(readied_obj_location != ACTOR_NO_READIABLE_LOCATION && readied_objects[readied_obj_location] && readied_objects[readied_obj_location]->obj != NULL)
      return readied_objects[readied_obj_location]->obj;
   return NULL;
}

uint8 Actor::get_range(uint16 target_x, uint16 target_y)
{
 sint16 off_x, off_y;
 uint16 map_pitch = map->get_width(z);

 if(target_x <= x)
	 off_x = x - target_x;
 else //target_x > x
 {
	 if(target_x - x < 8) //small positive offset
		 off_x = target_x - x;
	 else // target wrapped around the map.
	 {
		 if(map_pitch - target_x + x < 11)
			 off_x = target_x - map_pitch - x; //negative offset
		 else
			 off_x = 9; // x out of range
	 }
 }

 if(target_y <= y)
	 off_y = y - target_y;
	else //target_y > y
	{
		if(target_y - y < 8) //small positive offset
			off_y = target_y - y;
		else // target wrapped around the map.
		{
			if(map_pitch - target_y + y < 11)
				off_y = target_y - map_pitch - y; //negative offset
			else
				off_y = 9; // y out of range
		}
	}

 return Game::get_game()->get_script()->call_get_combat_range(abs(off_x), abs(off_y));
}

bool Actor::weapon_can_hit(const CombatType *weapon, uint16 target_x, uint16 target_y)
{
 if(!weapon)
   return false;

 Script *script = Game::get_game()->get_script();
 if(get_range(target_x, target_y) > script->call_get_weapon_range(weapon->obj_n))
	return false;
 return true;
}

bool Actor::weapon_can_hit_type(uint16 obj_n, uint16 target_x, uint16 target_y)
{
 Script *script = Game::get_game()->get_script();
 return get_range(target_x, target_y) <= script->call_get_weapon_range(obj_n);
}

// attack another actor with melee attack or a weapon (short or long range)
// plan 109i-42 §154: as attack() with the weapon object itself (NULL: bare hands / the ship, Lua takes the actor)
void Actor::attack_with(Obj *weapon, MapCoord target, Actor *foe, Actor *weapon_actor)
{
   if(!Game::get_game()->get_script()->call_actor_attack(this, target, weapon, foe, weapon_actor)) return;
   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
      return;                                    // §149: the command's one 10 points (Event's try_next_attack)
   set_moves_left(moves - 10);
}

/* [U6 orig] plan 109i-42 §154: Ready's 0x1B59D(0x18, A, r) relinks r right after the actor - the head of nuvie's list
 * (a held object only; the container case is added at the head already) */
void Actor::u6_inventory_to_front(Obj *obj)
{
 U6LList *inv = get_inventory_list();
 if(!inv || !inv->start() || inv->start()->data == obj)
   return;
 if(inv->remove(obj))
   inv->addAtPos(0, obj);
 // [U6 orig] plan 109i-42 §197: a readied one moved first in the chain - the slots follow 0x1DA30 (Ready's 0x1E272 after
 // 0x1B59D)
 if(keep_slotless_readied() && obj->is_readied() && readied_remove_depth == 0 && !readied_parsing)
   rebuild_readied_slots();
}

void Actor::attack(sint8 readied_obj_location, MapCoord target, Actor *foe)
{
   const uint8 attack_cost = 10; // base cost to attack

   if(!Game::get_game()->get_script()->call_actor_attack(this, target, get_weapon_obj(readied_obj_location), foe)) return;

   // [U6 orig] plan 109i-42 §149: the Attack command 0x2DA99 costs 0x26CC4(10) once, at its end (0x2DBC6 - Event's
   // try_next_attack); 0x2D865 / 0x2D13D take nothing per weapon
   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
      return;
   set_moves_left(moves - attack_cost);
}
const CombatType *Actor::get_weapon(sint8 readied_obj_location)
{
 if(readied_obj_location == ACTOR_NO_READIABLE_LOCATION)
   return get_hand_combat_type();

 if(readied_objects[readied_obj_location])
   return readied_objects[readied_obj_location]->combat_type;

 return NULL;
}

U6LList *Actor::get_inventory_list()
{
 return obj_manager->get_actor_inventory(id_n);
}


bool Actor::inventory_has_object(uint16 obj_n, uint8 qual, bool match_quality, uint8 frame_n, bool match_frame_n)
{
    if(inventory_get_object(obj_n, qual, match_quality, frame_n, match_frame_n))
        return(true);
    return(false);
}

uint32 Actor::inventory_count_objects(bool inc_readied_objects)
{
 Obj *obj;
 uint32 count = 0;
 U6Link *link;
 U6LList *inventory = get_inventory_list();

 if(inc_readied_objects)
  {
   return inventory->count();
  }
 else
  {
   for(link=inventory->start();link != NULL;link=link->next)
     {
      obj = (Obj *)link->data;
      if(!obj->is_readied())
        count++;
     }
  }

 return count;
}


/* Returns the number of objects in the actor's inventory with matching object
 * number and quality.
 */
uint32 Actor::inventory_count_object(uint16 obj_n)
{
    uint32 qty = 0;
    U6Link *link = 0;
    Obj *obj = 0;
    U6LList *inv = get_inventory_list();
    std::vector<Obj *> run;
    // [U6 orig] plan 109i-42 §261: an irregular chain (S7e) - 0x1B9ED's run from the first child, while below the actor
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->fn_desc_run(id_n, true, run))
    {
        uint16 q = 0;
        for(size_t i = 0; i < run.size(); i++)
            if(run[i]->obj_n == obj_n)
                q = (uint16)(q + obj_manager->u6_units(run[i]));
        return q;
    }

    for(link = inv->start(); link != NULL; link = link->next)
    {
        obj = (Obj *)link->data;
        if(obj)
          qty += obj->get_total_qty(obj_n);
    }

    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
      qty = (uint16)qty; // [U6 orig] plan 109i-42 §205: 0x1B9ED sums in a word (0x1BA14)
    return(qty);
}


/* Returns object descriptor of object in the actor's inventory, or NULL if no
 * matching object is found. */
Obj *Actor::inventory_get_object(uint16 obj_n, uint8 qual, bool match_quality, uint8 frame_n, bool match_frame_n)
{
 U6LList *inventory;
 U6Link *link;
 Obj *obj;
 std::vector<Obj *> run;
 // [U6 orig] plan 109i-42 §261: an irregular chain (S7e) - 0x21B03's run from nxt[actor], while below it; nuvie's match
 // rules kept (the frame only for a direct inventory object, as the recursion below)
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->fn_desc_run(id_n, false, run))
 {
   for(size_t i = 0; i < run.size(); i++)
   {
     Obj *o = run[i];
     bool direct = o->get_engine_loc() == OBJ_LOC_INV || o->get_engine_loc() == OBJ_LOC_READIED;
     if(o->obj_n == obj_n && (match_quality == false || o->quality == qual) && (!direct || match_frame_n == false || o->frame_n == frame_n))
       return o;
   }
   return NULL;
 }

 inventory = get_inventory_list();
 for(link=inventory->start();link != NULL;link=link->next)
 {
   obj = (Obj *)link->data;
   if(obj->obj_n == obj_n && (match_quality == false || obj->quality == qual) && (match_frame_n == false || obj->frame_n == frame_n)) //FIXME should qual = 0 be an all quality search!?
     return(obj);
   else if(obj->has_container())
   {
     if( (obj = obj->find_in_container(obj_n, qual, match_quality)) )
       return(obj);
   }
 }
 
 return NULL;
}

bool Actor::is_double_handed_obj_readied()
{
	if(readied_objects[ACTOR_ARM] != NULL && readied_objects[ACTOR_ARM]->double_handed == true)
		return true;

	return false;
}

Obj *Actor::inventory_get_readied_object(uint8 location)
{
 if(readied_objects[location] != NULL)
   return readied_objects[location]->obj;

 return NULL;
}

const CombatType *Actor::inventory_get_readied_object_combat_type(uint8 location)
{
 if(readied_objects[location] != NULL)
   return readied_objects[location]->combat_type;

 return NULL;
}


bool Actor::inventory_add_object(Obj *obj, Obj *container, bool stack)
{
 U6ObjListBridge::get()->hook_inv_add(this, obj, container);
 obj_manager->unlink_from_engine(obj);
 U6LList *inventory = get_inventory_list(), *add_to = inventory;

 // we have the item now so we don't consider it stealing if we get it at any time in the future.
 obj->set_ok_to_take(true);

 //remove temp flag on inventory items.
 obj->set_temporary(false);

 if(container) // assumes actor is holding the container
 {
   container->add(obj, stack);
 }
 else
 {
   // only objects outside containers are marked in_inventory
   /* obj->status |= OBJ_STATUS_IN_INVENTORY; */ // luteijn: don't manipulate this directly!
   obj->set_in_inventory();
   obj->x = id_n;
   obj->parent = (void *)this;

   if(obj->is_lit()) // light up actor
     add_light(TORCH_LIGHT_LEVEL);
   
   obj_manager->list_add_obj(add_to, obj, stack);
 }
 
 return true;
}

/* Stacks the new object with existing objects if possible.
   Returns a pointer to the new object in inventory. */
Obj *Actor::inventory_new_object(uint16 obj_n, uint32 qty, uint8 quality)
{
 Obj *obj = 0;
 uint8 frame_n = 0;

 if(obj_n >= 1024)
   {
    frame_n = (uint8)floorf(obj_n / 1024);
	obj_n -= frame_n * 1024;
   }

 obj = new Obj;
 obj->obj_n = obj_n;
 obj->frame_n = frame_n;
 obj->quality = quality;
 obj->qty = obj_manager->is_stackable(obj) ? 1 : 0; // stackable objects must have a quantity
 // [U6 orig] plan 109 §513 R2b-2c-5 K1a: 0x1B687 classes the full word (NEW 0x20574 passes it): a framed record is class 0 - separate
 // records, no merge (ObjManager::u6_stack2_add takes the masked type, as Get / Drop / Move / Pickpocket pass it)
 const bool stack = !(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && frame_n != 0);
 if(qty > 1) // this will combine with others, only if object is stackable
    for(uint32 q=1;q<qty;q++)
    {
        inventory_add_object(obj_manager->copy_obj(obj), NULL, stack);
    }
 inventory_add_object(obj, NULL, stack);
 return inventory_get_object(obj_n, quality);
}

/* Delete `qty' objects of type from inventory (or from a container).
 * Returns the number removed (may be less than requested). */
// [U6 orig] plan 109i-42 §205: the record after o in the chain order, as 0x1B8B8 saves it before a deletion: o's first child, else the next
// after o in its own list, else after its parent (the walk ends at root, the list it runs under)
static Obj *u6_chain_next(Obj *o, U6LList *root)
{
 if(o->container && o->container->start())
   return (Obj *)o->container->start()->data;
 for(;;)
   {
    U6LList *list = o->is_in_container() ? ((Obj *)o->parent)->container : root;
    for(U6Link *link = list->start(); link != NULL; link = link->next)
      if(link->data == o)
        {
         if(link->next)
           return (Obj *)link->next->data;
         break;
        }
    if(list == root)
      return NULL;
    o = (Obj *)o->parent;
   }
}

// [U6 orig] plan 109i-42 §205: 0x1AC65's spill: each direct child goes to the deleted record's parent in the record's location
// class, flags and order kept (0x1B59D, no stacking; each to the head)
void Actor::u6_delete_gold(Obj *o)
{
 Obj *parent = o->is_in_container() ? o->get_container_obj() : NULL;
 bool readied = o->is_readied();
 std::vector<Obj *> children;
 if(o->container)
   for(U6Link *link = o->container->start(); link != NULL; link = link->next)
     children.push_back((Obj *)link->data);
 for(size_t i = 0; i < children.size(); i++)
   {
    Obj *c = children[i];
    uint8 status = c->status;
    if(parent)
      {
       obj_manager->unlink_from_engine(c);
       parent->add(c, false);
      }
    else
      {
       inventory_add_object(c, NULL, false);
       if(readied)
         {
          c->readied();
          rebuild_readied_slots();
         }
      }
    c->status = status;
   }
 inventory_remove_obj(o, false);
 delete_obj(o);
}

// [U6 orig] plan 109i-42 §205: 0x1B8B8 for the word 0x58: the records of gold's type in chain order, a record's units from its full
// word (framed = 1); need < units (signed): the whole word takes the rest; else the record goes and the walk goes on after it.
// Returns the amount it could not subtract.
uint16 Actor::u6_subtract_gold(uint16 need, U6LList *scope)
{
 U6LList *root = scope ? scope : get_inventory_list();
 // [U6 orig] plan 109i-42 §262: an irregular chain (S7e) - 0x1B8B8 on a copy of the model says which records go and
 // which keeps the rest; nuvie applies that with the same calls as below (the command's check then sees the same).
 // Anything else (a spill) is a typed stop and nuvie's own subtraction (refusing would duplicate a credited gold)
 U6ObjListBridge *fb = U6ObjListBridge::get();
 if(fb->fn_scope_irregular(this, root))
   {
    std::vector<int> gone; int part = -1, part_qty = 0;
    if(fb->fn_subtract_trial(need, OBJ_U6_GOLD, fb->fn_scope_record(this, root), gone, part, part_qty))
      {
       std::vector<Obj *> objs; Obj *po = part >= 0 ? fb->record_obj(part) : NULL;
       bool bound = part < 0 || po != NULL;
       for(size_t i = 0; i < gone.size() && bound; i++) { Obj *o = fb->record_obj(gone[i]); bound = o != NULL && !o->container; objs.push_back(o); }
       if(bound)
         {
          uint16 left = need;
          for(size_t i = 0; i < objs.size(); i++) { left = (uint16)(left - obj_manager->u6_units(objs[i])); u6_delete_gold(objs[i]); }
          if(po)
            {
             U6ObjListBridge::get()->hook_inv_remove(this, po);
             po->qty = (uint16)part_qty;
             po->quality = (uint8)(po->qty >> 8);
             return 0;
            }
          return left;
         }
      }
    fb->stop("fn view: a subtraction on an irregular chain (S7e, step C3)");
   }
 Obj *next = root->start() ? (Obj *)root->start()->data : NULL;
 while(next != NULL)
   {
    Obj *o = next;
    next = u6_chain_next(o, root); // [U6 orig] 0x1B950: saved before the deletion, which moves the children
    if(o->obj_n != OBJ_U6_GOLD)
      continue;
    uint16 units = obj_manager->u6_units(o);
    if((sint16)need < (sint16)units)
      {
       if(need != 0)
         {
          U6ObjListBridge::get()->hook_inv_remove(this, o);
          o->qty = (uint16)(o->qty - need);
          o->quality = (uint8)(o->qty >> 8);
         }
       return 0;
      }
    need = (uint16)(need - units);
    u6_delete_gold(o);
   }
 return need;
}

/* [U6 orig] plan 109 §513 2c-1 stage 3a-1: 0x1B8B8 (1B8B8.c) for any type - the records of the type (any frame) in chain
 * order, for a type other than gold only those whose quality byte is the request's (qword >> 8, arithmetic: >= 0x80
 * never matches) unless that is 0; the units by the record's word (0x1B6BD: class 4 the word, class 2 the count byte,
 * else 1); need < units (signed): that record loses need (class 4 the word, else the count byte), else it goes (0x1AC65,
 * its children spilled) and the walk goes on. The request: class 4 the word, else the low byte. Returns what it could
 * not subtract. Gold keeps u6_subtract_gold (the same rule) */
uint16 Actor::u6_subtract_units(uint16 type, uint16 qword, U6LList *scope)
{
 if(type == OBJ_U6_GOLD)
   return u6_subtract_gold(qword, scope);
 U6LList *root = scope ? scope : get_inventory_list();
 uint16 need = qword & 0xFF;
 uint16 q = (uint16)((sint16)qword >> 8);
 U6ObjListBridge *fb = U6ObjListBridge::get();
 if(fb->fn_scope_irregular(this, root))
   {
    std::vector<int> gone; int part = -1, part_qty = 0;
    if(fb->fn_subtract_trial(qword, type, fb->fn_scope_record(this, root), gone, part, part_qty))
      {
       std::vector<Obj *> objs; Obj *po = part >= 0 ? fb->record_obj(part) : NULL;
       bool bound = part < 0 || po != NULL;
       for(size_t i = 0; i < gone.size() && bound; i++) { Obj *o = fb->record_obj(gone[i]); bound = o != NULL && !o->container; objs.push_back(o); }
       if(bound)
         {
          uint16 left = need;
          for(size_t i = 0; i < objs.size(); i++) { left = (uint16)(left - obj_manager->u6_units(objs[i])); u6_delete_gold(objs[i]); }
          if(po)
            {
             U6ObjListBridge::get()->hook_inv_remove(this, po);
             po->qty = (uint16)((po->qty & 0xFF00) | (part_qty & 0xFF)); // the count byte; a stack's packed quality kept
             return 0;
            }
          return left;
         }
      }
    fb->stop("fn view: a subtraction on an irregular chain (S7e, step C3)");
   }
 Obj *next = root->start() ? (Obj *)root->start()->data : NULL;
 while(next != NULL)
   {
    Obj *o = next;
    next = u6_chain_next(o, root); // [U6 orig] 0x1B950: saved before the deletion, which moves the children
    if(o->obj_n != type || (q != 0 && o->quality != q))
      continue;
    uint16 units = obj_manager->u6_units(o);
    if((sint16)need < (sint16)units)
      {
       if(need != 0)
         {
          U6ObjListBridge::get()->hook_inv_remove(this, o);
          o->qty = (uint16)((o->qty & 0xFF00) | ((o->qty - need) & 0xFF)); // the count byte (0x1BA0D)
         }
       return 0;
      }
    need = (uint16)(need - units);
    u6_delete_gold(o);
   }
 return need;
}

uint32 Actor::inventory_del_object(uint16 obj_n, uint32 qty, uint8 quality)
{
 Obj *obj;
 uint16 oqty = 0;
 uint32 deleted = 0;
 // [U6 orig] plan 109i-42 §261: an irregular chain (S7e) - 0x1B8B8's run is not nuvie's list: typed stop, then nuvie's
 // own deletion (a caller may have credited something already)
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->fn_scope_irregular(this, NULL))
    U6ObjListBridge::get()->stop("fn view: a subtraction on an irregular chain (S7e, step C3)");

 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && obj_n == OBJ_U6_GOLD)
   return (uint16)qty - u6_subtract_gold((uint16)qty);

 while((obj = inventory_get_object(obj_n, quality, false))
       && (deleted < qty))
 {
    oqty = obj->qty == 0 ? 1 : obj->qty;
    if(oqty <= (qty - deleted))
    {
        inventory_remove_obj(obj);
       delete_obj(obj);
       deleted += oqty;
    }
    else
    {
       obj->qty = oqty - (qty - deleted);
       deleted += (qty - deleted);
    }
 }
 return(deleted);
}

void Actor::inventory_del_all_objs(bool run_usecode)
{
   U6LList *inventory = get_inventory_list();
   if(!inventory)
      return;
   
   U6Link *link = inventory->start();
   for(;link != NULL; )
   {
      Obj *obj = (Obj *)link->data;
      link = link->next;
      inventory_remove_obj(obj, run_usecode);
      delete_obj(obj);
   }
   
}

bool Actor::inventory_remove_obj(Obj *obj, bool run_usecode)
{
 U6ObjListBridge::get()->hook_inv_remove(this, obj);
 U6LList *inventory;
 Obj *container = NULL;
  
 inventory = get_inventory_list();
 if(obj->is_readied())
    remove_readied_object(obj, run_usecode);
 if(obj->is_in_container())
    container = obj->get_container_obj();
 
 obj->set_noloc(); //remove engine location

 if(container)
 {
   return container->remove(obj);
 }

 if(obj->status & OBJ_STATUS_LIT) // remove light from actor
    subtract_light(TORCH_LIGHT_LEVEL);
 
 return inventory->remove(obj);
}

float Actor::get_inventory_weight()
{
 U6LList *inventory;
 U6Link *link;
 Obj *obj;
 float weight = 0;

 if(obj_manager->actor_has_inventory(id_n) == false)
   return 0;

 inventory = obj_manager->get_actor_inventory(id_n);

 for(link=inventory->start();link != NULL;link=link->next)
  {
   obj = (Obj *)link->data;
   weight += obj_manager->get_obj_weight(obj);
  }

 return (weight);
}

/* [U6 orig] Inventory load as the conversation CANCARRY opcode sees it (FUN_1d25_07e0, 0x1DA30):
 * [U6 orig]   readied objects (a0ab & 0x18 == 0x18): the raw weight byte of obj_n, no qty, no reduction;
 * [U6 orig]   everything else at the top level: u6_obj_weight_int(obj) + the same for all its contents.
 * [U6 orig] The original keeps the two sums in ds:E6F4 / ds:E6F7 and the caller adds them. */
uint32 Actor::u6_inventory_load_int()
{
 U6LList *inventory;
 U6Link *link;
 Obj *obj;
 uint32 load = 0;

 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   {
    uint16 e6f4, e6f7;
    u6_inventory_sums(&e6f4, &e6f7);
    return (uint16)(e6f4 + e6f7); // word sums: the same value as adding item by item
   }
 if(obj_manager->actor_has_inventory(id_n) == false)
   return 0;

 inventory = obj_manager->get_actor_inventory(id_n);

 for(link=inventory->start();link != NULL;link=link->next)
  {
   obj = (Obj *)link->data;
   if(U6ObjListBridge::get()->inventory_weight_readied(obj))
      load += obj_manager->get_obj_weight_unscaled(obj->obj_n);
   else
      load += obj_manager->u6_obj_weight_int(obj, true);
  }

 return load;
}

/* [U6 orig] 0x1D998 / 0x1DA30 (plan 109i10c weight-display): ds:E6F4 = the raw weight bytes of the readied records,
 * ds:E6F7 = own + descendants (0x1D8B1 + 0x1D957) of every other record held directly, both words. */
void Actor::u6_inventory_sums(uint16 *e6f4, uint16 *e6f7)
{
 *e6f4 = 0;
 *e6f7 = 0;
 if(obj_manager->actor_has_inventory(id_n) == false)
   return;
 U6LList *inventory = obj_manager->get_actor_inventory(id_n);
 for(U6Link *link = inventory->start(); link != NULL; link = link->next)
  {
   Obj *obj = (Obj *)link->data;
   if(U6ObjListBridge::get()->inventory_weight_readied(obj))
      *e6f4 = (uint16)(*e6f4 + obj_manager->get_obj_weight_unscaled(obj->obj_n));
   else
      *e6f7 = (uint16)(*e6f7 + obj_manager->u6_obj_weight_int(obj, true));
  }
}

float Actor::get_inventory_equip_weight()
{
 U6LList *inventory;
 U6Link *link;
 Obj *obj;
 float weight = 0;

 if(obj_manager->actor_has_inventory(id_n) == false)
   return 0;

 inventory = obj_manager->get_actor_inventory(id_n);

 for(link=inventory->start();link != NULL;link=link->next)
  {
   obj = (Obj *)link->data;
   if(obj->is_readied()) //object readied
      weight += obj_manager->get_obj_weight(obj);
  }

 return (weight);
}


/* Can the actor carry a new object of this type?
 */
bool Actor::can_carry_object(uint16 obj_n, uint32 qty)
{
    if(Game::get_game()->using_hackmove())
        return true;
    float obj_weight = obj_manager->get_obj_weight(obj_n);
    if(qty) obj_weight *= qty;
    return(can_carry_weight(obj_weight));
}

bool Actor::can_carry_object(Obj *obj)
{
	if(Game::get_game()->using_hackmove())
		return true;
	if(obj_manager->can_get_obj(obj) == false)
		return false;

	return can_carry_weight(obj);
}

bool Actor::can_carry_weight(Obj *obj)
{
	// [U6 orig] cmd_get 0x30F85:44-62: w = obj_weight(0x1D8B1) + contents(0x1D957) in integer tenths of a
	// [U6 orig] stone (per-stack qty, reduced-weight /10 truncated, 255 -> 10000); the leader's load is
	// [U6 orig] recomputed by 0x1D998 (readied weight bytes + the same integer weights for the rest);
	// [U6 orig] 0x311C7/311CB ADD wraps the total to a word; 0x311CF/311D1 CMP/JGE is signed (equality allowed).
	// [U6 orig] "The total is too heavy." when str*20 < signed word(w + load). The getability tests (weight 0 unless
	// [U6 orig] reduced, > 9999, actors, 0x19B) live in ObjManager::can_get_obj / Lua actor_get_obj.
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->using_hackmove())
	{
		uint32 w = obj_manager->u6_obj_weight_int(obj, true);
		uint32 load = u6_inventory_load_int();
		sint16 total = (sint16)(uint16)(w + load);
		return !((sint32)strength * 20 < total);
	}
	return(can_carry_weight(obj_manager->get_obj_weight(obj, OBJ_WEIGHT_INCLUDE_CONTAINER_ITEMS, OBJ_WEIGHT_DO_SCALE)));
}

/* Can the actor carry new object(s) of this weight?
 * (return from get_obj_weight())
 */
bool Actor::can_carry_weight(float obj_weight)
{
	if(Game::get_game()->using_hackmove())
		return true;
    // obj_weight /= 10;
	float inv_weight = get_inventory_weight() + obj_weight;
	float max_weight = inventory_get_max_weight();
    return(inv_weight <= max_weight);
}


void Actor::inventory_parse_readied_objects()
{
 U6LList *inventory;
 U6Link *link;
 Obj *obj;

 if(obj_manager->actor_has_inventory(id_n) == false)
   return;

 inventory = obj_manager->get_actor_inventory(id_n);
 bool slotless = false;

 readied_parsing = true;
 for(link=inventory->start();link != NULL;)
  {
   obj = (Obj *)link->data;
   link=link->next;
   obj->parent = (void *)this;
   if(obj->is_readied()) //object readied
      {
       // no slot for it (a save made with another readied-location rule, plan 28 24.7): keep it as an ordinary
       // inventory object instead of a readied one that no view shows and nothing can unready.
       // [U6 orig] plan 109i-42 §153: U6 keeps it readied without a slot - 0x1DA30 rebuilds the slots from the chain
       if(!add_readied_object(obj))
         {
          if(keep_slotless_readied())
            slotless = true;
          else
            obj->set_in_inventory();
         }
      }
   if(obj->status & OBJ_STATUS_LIT) // torch
      {
       add_light(TORCH_LIGHT_LEVEL); // light up actor
      }
  }
 readied_parsing = false;
 // [U6 orig] plan 109i-42 §197: the slots are 0x1DA30's from the chain (the same as the add order unless a class-5
 // object comes before a class-2 one, or two of one class)
 if(slotless || keep_slotless_readied())
   rebuild_readied_slots();

 return;
}

bool Actor::can_ready_obj(Obj *obj)
{
  uint8 location =  get_object_readiable_location(obj);

  switch(location)
    {
     case ACTOR_NOT_READIABLE : return false;

     case ACTOR_ARM : if(readied_objects[ACTOR_ARM] != NULL) //if full try other arm
                      {
                         if(readied_objects[ACTOR_ARM]->double_handed)
                            return false;

                          location = ACTOR_ARM_2;
                      }
                      break;

     case ACTOR_ARM_2 : if(readied_objects[ACTOR_ARM] != NULL || readied_objects[ACTOR_ARM_2] != NULL)
                           return false;
                        location = ACTOR_ARM;
                        break;

     case ACTOR_HAND : if(readied_objects[ACTOR_HAND] != NULL) // if full try other hand
                           location = ACTOR_HAND_2;
                       break;
    }

  if(readied_objects[location] != NULL)
    return false;

  return true;
}

//FIX handle not readiable, no place to put, double handed objects
void Actor::u6_replace_readied(Obj *old_obj, Obj *new_obj)
{
 for(int i = 0; i < ACTOR_MAX_READIED_OBJECTS; i++)
   if(readied_objects[i] != NULL && readied_objects[i]->obj == old_obj)
     readied_objects[i]->obj = new_obj;
}

bool Actor::add_readied_object(Obj *obj)
{
 uint8 location;
 bool double_handed = false;

 location =  get_object_readiable_location(obj);

 switch(location)
   {
    case ACTOR_NOT_READIABLE : return false;

    case ACTOR_ARM : if(readied_objects[ACTOR_ARM] != NULL) //if full try other arm
                     {
                        if(readied_objects[ACTOR_ARM]->double_handed)
                           return false;

                         location = ACTOR_ARM_2;
                     }
                     break;

    case ACTOR_ARM_2 : if(readied_objects[ACTOR_ARM] != NULL || readied_objects[ACTOR_ARM_2] != NULL)
                          return false;
                       location = ACTOR_ARM;
                       double_handed = true;
                       break;

    case ACTOR_HAND : if(readied_objects[ACTOR_HAND] != NULL) // if full try other hand
                          location = ACTOR_HAND_2;
                      break;
   }

 if(readied_objects[location] != NULL)
   return false;
                
 readied_objects[location] = new ReadiedObj;

 if(obj->is_in_container())
    inventory_add_object_nostack(obj);

 readied_objects[location]->obj = obj;
 readied_objects[location]->combat_type = get_object_combat_type(obj->obj_n);
 readied_objects[location]->double_handed = double_handed;

 if(readied_objects[location]->combat_type != NULL)
   readied_armor_class += readied_objects[location]->combat_type->defence;

 obj->readied(); //set object to readied status
 // [U6 orig] plan 109i-42 §197: Ready 0x1E69B calls 0x1E272 after 0x1B59D - the slots are rebuilt from the chain by
 // 0x1DA30 (a class-5 object alone in slot 5, the first of two weapons in slot 2); not inside a removal (its readycode
 // can re-enter) nor while loading (the rest are readied but not slotted yet)
 if(keep_slotless_readied() && readied_remove_depth == 0 && !readied_parsing)
   rebuild_readied_slots();
 return true;
}

void Actor::remove_readied_object(Obj *obj, bool run_usecode)
{
 uint8 location;
 bool found = false;

 readied_remove_depth++;
 for(location=0; location < ACTOR_MAX_READIED_OBJECTS; location++)
   {
    if(readied_objects[location] != NULL && readied_objects[location]->obj == obj)
      {
       remove_readied_object(location, run_usecode);
       found = true;
       break;
      }
   }
 // [U6 orig] plan 109i-42 §153: a readied object without a slot has no slot metadata (no readycode: the original's
 // Unready reaches only cached slots, 0x1E644)
 if(!found && keep_slotless_readied() && obj->is_readied() && obj->get_actor_holding_obj() == this)
   obj->set_in_inventory();
 readied_remove_depth--;
 // plan 109i-42 §197: always - the original's next 0x1E272 rebuilds from the chain (a hidden one shown, no compaction)
 if(readied_remove_depth == 0 && keep_slotless_readied())
   rebuild_readied_slots();

 return;
}

/* plan 109i-42 §153: a readied direct inventory object that is in no slot */
bool Actor::has_slotless_readied()
{
 U6LList *inv = obj_manager->actor_has_inventory(id_n) ? get_inventory_list() : NULL;
 for(U6Link *link = inv ? inv->start() : NULL; link != NULL; link = link->next)
   {
    Obj *o = (Obj *)link->data;
    if(!o->is_readied())
      continue;
    bool slotted = false;
    for(int k = 0; k < ACTOR_MAX_READIED_OBJECTS && !slotted; k++)
      slotted = readied_objects[k] != NULL && readied_objects[k]->obj == o;
    if(!slotted)
      return true;
   }
 return false;
}

void Actor::remove_readied_object(uint8 location, bool run_usecode)
{
 Obj *obj;

 readied_remove_depth++;
 obj = inventory_get_readied_object(location);

 if(obj)
   {
    if(readied_objects[location]->combat_type)
      readied_armor_class -= readied_objects[location]->combat_type->defence;
    if(obj_manager->get_usecode()->has_readycode(obj) && run_usecode)
      obj_manager->get_usecode()->ready_obj(obj, this);
    delete readied_objects[location];
    readied_objects[location] = NULL;
    //ERIC obj->status ^= 0x18; // remove "readied" bit flag.
    //ERIC obj->status |= OBJ_STATUS_IN_INVENTORY; // keep "in inventory"
    obj->set_in_inventory();

    if(location == ACTOR_ARM && readied_objects[ACTOR_ARM_2] != NULL) //move contents of left hand to right hand.
      {
       readied_objects[ACTOR_ARM] = readied_objects[ACTOR_ARM_2];
       readied_objects[ACTOR_ARM_2] = NULL;
      }

    if(location == ACTOR_HAND && readied_objects[ACTOR_HAND_2] != NULL) //move contents of left hand to right hand.
      {
       readied_objects[ACTOR_HAND] = readied_objects[ACTOR_HAND_2];
       readied_objects[ACTOR_HAND_2] = NULL;
      }
   }
 readied_remove_depth--;
 // plan 109i-42 §153 / §197: after the outermost removal (readycode can re-enter) the slots are 0x1DA30's again - a
 // hidden one takes the freed slot, the other hand is not compacted into ARM / HAND
 if(readied_remove_depth == 0 && keep_slotless_readied())
   rebuild_readied_slots();

 return;
}

void Actor::remove_all_readied_objects()
{
 uint8 location;

 readied_remove_depth++;
 for(location=0; location < ACTOR_MAX_READIED_OBJECTS; location++)
   {
    if(readied_objects[location] != NULL)
      remove_readied_object(location);
   }
 // plan 109i-42 §153: the ones without a slot are unreadied too (no slot metadata, no readycode)
 U6LList *inv = keep_slotless_readied() && obj_manager->actor_has_inventory(id_n) ? get_inventory_list() : NULL;
 for(U6Link *link = inv ? inv->start() : NULL; link != NULL; link = link->next)
   if(((Obj *)link->data)->is_readied())
     ((Obj *)link->data)->set_in_inventory();
 readied_remove_depth--;

 return;
}

// returns true if the actor has one or more readied objects
bool Actor::has_readied_objects()
{
 uint8 location;

 for(location=0; location < ACTOR_MAX_READIED_OBJECTS; location++)
   {
    if(readied_objects[location] != NULL)
      return true;
   }

 return false;
 
}

void Actor::inventory_drop_all()
{
    U6LList *inv = NULL;
    Obj *obj = NULL;

    while(inventory_count_objects(true))
    {
        inv = get_inventory_list();
        obj = (Obj *)(inv->start()->data);
        if(!inventory_remove_obj(obj))
            break;

        Tile *obj_tile = obj_manager->get_obj_tile(obj->obj_n, obj->frame_n);
		if(obj_tile && (obj_tile->flags3 & TILEFLAG_IGNORE)) //Don't drop charges.
		{
			delete_obj(obj);
		}
		else
		{
			if(temp_actor)
				obj->status |= OBJ_STATUS_TEMPORARY;
			obj->status |= OBJ_STATUS_OK_TO_TAKE;
			obj->x = x; obj->y = y; obj->z = z;
			obj_manager->add_obj(obj, true); // add to map
		}
    }
}

// Moves inventory and all readied items into a container object.
void Actor::all_items_to_container(Obj *container_obj, bool stack)
{
 U6LList *inventory;
 U6Link *link;
 Obj *obj;

 inventory = get_inventory_list();

 if(!inventory)
   return;

 for(link=inventory->start(); link != NULL;)
   {
    obj = (Obj *)link->data;
    link = link->next;

    if(temp_actor)
      obj->status |= OBJ_STATUS_TEMPORARY;

    Tile *obj_tile = obj_manager->get_obj_tile(obj->obj_n, obj->frame_n);
    if(obj_tile && obj_tile->flags3 & TILEFLAG_IGNORE)
    {
        inventory_remove_obj(obj);
        delete_obj(obj);
    }
    else
    	obj_manager->moveto_container(obj, container_obj, stack);
   }


 return;
}

void Actor::loadSchedule(unsigned char *sched_data, uint16 num)
{
 uint16 i;
 unsigned char *sched_data_ptr;

 sched = (Schedule**)malloc(sizeof(Schedule*) * (num+1));
 num_schedules = num;
 sched_data_ptr = sched_data;

 for(i=0;i<num;i++)
   {
    sched[i] = (Schedule *)malloc(sizeof(Schedule));

    sched[i]->hour = sched_data_ptr[0] & 0x1f; // 5 bits for hour
    sched[i]->day_of_week = sched_data_ptr[0] >> 5; // 3 bits for day of week
    sched[i]->worktype = sched_data_ptr[1];

    sched[i]->x = sched_data_ptr[2];
    sched[i]->x += (sched_data_ptr[3] & 0x3) << 8;

    sched[i]->y = (sched_data_ptr[3] & 0xfc) >> 2;
    sched[i]->y += (sched_data_ptr[4] & 0xf) << 6;

    sched[i]->z = (sched_data_ptr[4] & 0xf0) >> 4;
    sched_data_ptr += 5;
#ifdef ACTOR_DEBUG
    DEBUG(0,LEVEL_DEBUGGING,"#%04d %03x,%03x,%x hour %2d day of week %2d worktype %02x\n",id_n,sched[i]->x,sched[i]->y,sched[i]->z,sched[i]->hour,sched[i]->day_of_week,sched[i]->worktype);
#endif
   }

 sched[i] = NULL;

 return;
}

//FIX for day_of_week

bool Actor::updateSchedule(uint8 hour, bool teleport)
{
 uint8 day_of_week;
 uint16 new_pos;

 if(obj_n == 0 && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->is_armageddon())
   return false; // [U6 orig] plan 112d: 0x2AED5 skips a record without a word

 if(is_alive() == false  //don't update schedule for dead actors.
    ||(Game::get_game()->get_player()->get_actor() == this
    && Game::get_game()->get_event()->using_control_cheat()))
   return false;

 //hour = clock->get_hour();
 day_of_week = clock->get_day_of_week();

 new_pos = getSchedulePos(hour);

 if(new_pos == sched_pos) // schedules are the same so we do nothing.
  return false;

 sched_pos = new_pos;

 if(sched[sched_pos] == NULL)
   return false;

 // U6: temp. fix for walking statues; they shouldn't have schedules
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && id_n >= 188 && id_n <= 200)
  {
   DEBUG(0,LEVEL_WARNING,"tried to update schedule for non-movable actor %d\n", id_n);
   return(false);
  }

 set_worktype(sched[sched_pos]->worktype);
 if(teleport)
   {
    U6StepDamageOff no_step_damage; // [U6 orig] 0x2868C relocates with ds:06E6 = 0 (plan 109i-15)
    move(sched[sched_pos]->x, sched[sched_pos]->y, sched[sched_pos]->z, ACTOR_FORCE_MOVE);
   }
 return true;
}

/* plan 109 S6f-3 (nuvie only: the compatibility mode after the original list model stopped): rebuild this actor's own
 * schedule step for the current hour as at a load (the original machine's worktypes 0x81 / 0x83..0x85 have no nuvie
 * handler). The caller checks eligibility; the index is forced to a different valid entry so updateSchedule runs. */
bool Actor::u6_schedule_takeover(uint8 hour)
{
 if(!sched || !sched[0])
   return false;
 uint16 p = getSchedulePos(hour);
 delete_pathfinder();
 sched_pos = (p == 0) ? 1 : 0; // sched[] ends with NULL, so index 1 is valid when there is one entry
 return updateSchedule(hour, false);
}

// returns the current schedule entry based on hour
uint16 Actor::getSchedulePos(uint8 hour)
{
 uint16 i;

 for(i=0;sched[i] != NULL;i++)
  {
   if(sched[i]->hour > hour)
     {
      if(i != 0)
        return i-1;
      else // i == 0 this means we are in the last schedule entry
        for(;sched[i+1] != NULL;)
          i++;
     }
  }

 if(i==0)
  return 0;

 return i-1;
}

/*
// returns the current schedule entry based on hour
uint16 Actor::getSchedulePos(uint8 hour, uint8 day_of_week)
{
 uint16 i,j;
 if(id_n == 133)
  DEBUG(0,LEVEL_DEBUGGING,".");

 i = getSchedulePos(hour);

 for(j=i;sched[j] != NULL && sched[j]->hour == sched[i]->hour;j++)
  {
   if(sched[j]->day_of_week > day_of_week)
     {
      if(j != i)
        return j-1;
      else // hour is in the last schedule entry.
        {
         for(;sched[j+1] != NULL && sched[j+1]->hour == sched[i]->hour;) // move to the last schedule entry.
          j++;
        }
     }
  }

 if(j==i)
  return j;

 return j-1;
}

inline uint16 Actor::getSchedulePos(uint8 hour)
{
 uint16 i;
 uint8 cur_hour;

 for(i=0;sched[i] != NULL;i++)
  {
   if(sched[i]->hour > hour)
     {
      if(i != 0)
        return i-1;
      else // hour is in the last schedule entry.
        {
         for(;sched[i+1] != NULL;) // move to the last schedule entry.
          i++;

         if(sched[i]->day_of_week > 0) //rewind to the start of the hour set.
           {
            cur_hour = sched[i]->hour;
            for(;i >= 1 && sched[i-1]->hour == cur_hour;)
              i--;
           }
        }
     }
   else
      for(;sched[i+1] != NULL && sched[i+1]->hour == sched[i]->hour;) //skip to next hour set.
        i++;
  }

 if(sched[i] != NULL && sched[i]->day_of_week > 0) //rewind to the start of the hour set.
   {
    cur_hour = sched[i]->hour;
    for(;i >= 1 && sched[i-1]->hour == cur_hour;)
      i--;
   }

 if(i==0)
  return 0;

 return i-1;
}
*/

void Actor::set_combat_mode(uint8 new_mode)
{
	u6_set_combat_mode_byte(new_mode);
	if(Game::get_game()->get_party()->is_in_combat_mode())
	{
		set_worktype(new_mode);
	}
}

void Actor::set_worktype(uint8 new_worktype, bool init)
{
 u6_set_worktype_byte(new_worktype);
 work_location.x = x;
 work_location.y = y;
 work_location.z = z;


 return ;
}

uint8 Actor::get_flag(uint8 bitflag)
{
  if(bitflag > 7)
    return 0;

  return (talk_flags >> bitflag) & 1;
}

/* Set NPC flag `bitflag' to 1.
 */
void Actor::set_flag(uint8 bitflag)
{
    if(bitflag > 7)
        return;
    talk_flags = talk_flags | (1 << bitflag);
}


/* Set NPC flag `bitflag' to 0.
 */
void Actor::clear_flag(uint8 bitflag)
{
    if(bitflag > 7)
        return;
    talk_flags = talk_flags & ~(1 << bitflag);
}

Obj *Actor::make_obj()
{
 Obj *obj;

 obj = new Obj();

 obj->x = x;
 obj->y = y;
 obj->z = z;

 obj->obj_n = obj_n;
 obj->frame_n = frame_n;
 obj->quality = id_n;
 obj->status = obj_flags;

 return obj;
}

void Actor::clear()
{
 x = 0;
 y = 0;
 z = 0;
 hide();
 // [U6 orig] plan 113l: 0x1AC65 / 0x1BD48 clear the word only - the worktype byte stays (behind an altered ds:3544 another record reads it)
 if(U6ObjListBridge::get()->active())
   { work_location.x = x; work_location.y = y; work_location.z = z; }
 else
 Actor::set_worktype(0);
 light = 0;
 light_source.clear();
}

void Actor::show()
{
	visible_flag = true;

	std::list<Obj *>::iterator obj_iter;
	for(obj_iter = surrounding_objects.begin(); obj_iter != surrounding_objects.end(); obj_iter++)
	{
		(*obj_iter)->set_invisible(false);
	}

}

void Actor::hide()
{
	visible_flag = false;

	std::list<Obj *>::iterator obj_iter;
	for(obj_iter = surrounding_objects.begin(); obj_iter != surrounding_objects.end(); obj_iter++)
	{
		(*obj_iter)->set_invisible(true);
	}
}

/* Get pushed by `pusher' to location determined by `where'. */
bool Actor::push(Actor *pusher, uint8 where)
{
    if(where == ACTOR_PUSH_HERE) // move to pusher's square and use up moves
    {
        MapCoord to(pusher->x, pusher->y, pusher->z), from(get_location());
        if(to.distance(from) > 1 || z != to.z)
            return(false);
        face_location(to.x, to.y);
        move(to.x, to.y, to.z, ACTOR_FORCE_MOVE); // can even move onto blocked squares
        if(moves > 0)
            set_moves_left(0); // we use up our moves exchanging positions
        return(true);
    }
    else if(where == ACTOR_PUSH_ANYWHERE) // go to any neighboring direction
    {
        MapCoord from(get_location());
        const uint16 square = 1;
        if(this->push(pusher, ACTOR_PUSH_FORWARD))
            return(true); // prefer forward push
        for(uint16 x=(from.x-square); x<=(from.x+square); x+=square)
            for(uint16 y=(from.y-square); y<=(from.y+square); y+=square)
                if(x != from.x && y != from.y && move(x, y, from.z))
                    return(true);
    }
    else if(where == ACTOR_PUSH_FORWARD) // move away from pusher
    {
        MapCoord from(get_location());
        MapCoord pusher_loc(pusher->x, pusher->y, pusher->z);
        if(pusher_loc.distance(from) > 1 || z != pusher->z)
            return(false);
        sint8 rel_x = -(pusher_loc.x-from.x), rel_y = -(pusher_loc.y-from.y);
        if(moveRelative(rel_x, rel_y))
        {
            set_direction(rel_x, rel_y);
            return(true);
        }
    }
    return(false);
}

/* Subtract amount from hp. May die if hp is too low. */
void Actor::reduce_hp(uint8 amount)
{
 { U6ObjListBridge::QuietNames quiet; DEBUG(0,LEVEL_DEBUGGING,"hit %s for %d points\n", get_name(), amount); } // (plan 114a: no name of the original's)

    if(amount <= hp)
    	set_hp(hp - amount);
    else
    	set_hp(0);
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style() && is_in_party())
      Game::get_game()->get_view_manager()->u6_ptext_hp(this); // [U6 orig] plan 109 §513 C3-1b stage 3d: 0x2C2E5's HP print
// FIXME... game specific?
    if(hp == 0)
        die();
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
        U6ObjListBridge::get()->panel_hit(id_n); // plan 113n: the end of 0x2C2E5
}

void Actor::set_hp(uint8 val)
{
	hp = val;
	if(is_in_party())
	{
		Game::get_game()->get_view_manager()->update();
	}
}

void Actor::set_obj_flag(uint8 bitFlag, bool value)
{
  if(value)
  {
    obj_flags |= (1 << bitFlag);
  }
  else
  {
    obj_flags &= (0xff ^ (1 << bitFlag));
  }
}

void Actor::set_status_flag(uint8 bitFlag, bool value)
{
  if(value)
  {
    status_flags |= (1 << bitFlag);
  }
  else
  {
    status_flags &= (0xff ^ (1 << bitFlag));
  }
}

void Actor::set_hit_flag(bool val)
{
	if(val)
	{
		movement_flags |= ACTOR_MOVEMENT_HIT_FLAG;
	}
	else
	{
		movement_flags &= (0xff ^ ACTOR_MOVEMENT_HIT_FLAG);
	}
}

void Actor::die(bool create_body)
{
    hp = 0;
    visible_flag = false;
    Game *game = Game::get_game();

    if(game->get_game_type() != NUVIE_GAME_U6) // set in U6 before removing items for torch usecode
        set_dead_flag(true);                   // may need to add it elsewhere for other games

    if(game->get_player()->get_actor() == this && game->get_event()->using_control_cheat())
        game->get_event()->party_mode();
    if(is_temp())
        game->get_actor_manager()->clear_actor(this);
}

void Actor::resurrect(MapCoord new_position, Obj *body_obj)
{
	U6ObjListBridge::get()->hook_unsupported("resurrection");
	U6Link *link;
	bool remove_obj = false;

	if(body_obj == NULL)
	{
		body_obj = find_body();
		if(body_obj != NULL)
			remove_obj = true;
	}

	set_dead_flag(false);

	show();

	x = new_position.x;
	y = new_position.y;
	z = new_position.z;
	obj_n = base_obj_n;
	init((Game::get_game()->get_game_type() == NUVIE_GAME_U6 && id_n == 130)
	      ? OBJ_STATUS_MUTANT : NO_OBJ_STATUS);

	frame_n = 0;

	set_direction(NUVIE_DIR_N);
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		((U6Actor*)this)->do_twitch(); // fixes actors with more than 1 tile

	set_hp(1);
	//actor->set_worktype(0x1);

	// [U6 orig] plan 103c: a dead Avatar stays in party slot 0 (0x2C4AC-0x2C4B5): do not add it twice
	// [U6 orig] plan 109 §377: 0x22B02 (22B02.c:70-71) joins every raised actor with 0x80 through 0x1EF66 - no membership
	// test, so a dead copy still in the roster (a member twice there, 0x2C4AC pulled one slot) gets another slot;
	// 0x1EF66's own answers stay (aboard 1, a party of 8 2). The Avatar is raised without it (0x1890C: 0x1897B)
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && id_n != 1)
	{
		Party *pty = Game::get_game()->get_party();
		pty->u6_dead_kept_erase(id_n);
		if(is_in_party() && !Game::get_game()->get_player()->u6_aboard() && pty->get_party_size() < pty->get_party_max())
			pty->add_actor(this);
	}
	else
	if(is_in_party() && Game::get_game()->get_party()->get_member_num(this) < 0) //actor in party
		Game::get_game()->get_party()->add_actor(this);

	if(body_obj != NULL)
	{
		//add body container objects back into actor's inventory.
		if(body_obj->has_container())
		{
			for(link = body_obj->container->start(); link != NULL;)
			{
				Obj *inv_obj = (Obj *)link->data;
				link = link->next;
				inventory_add_object(inv_obj);
			}

			body_obj->container->removeAll();
		}

		obj_manager->unlink_from_engine(body_obj);
	}

	if(remove_obj)
		delete_obj(body_obj);

	Game::get_game()->get_script()->call_actor_resurrect(this);

	return;
}

void Actor::display_condition()
{
    MsgScroll *scroll = Game::get_game()->get_scroll();

    if(hp == get_maxhp())
        return;
    scroll->display_string(get_name());
    scroll->display_string(" ");
    if(hp < get_maxhp()/4) // 25%
        scroll->display_string("critical!\n");
    else
    {
        if(hp < get_maxhp()/2) // 50%
            scroll->display_string("heavily");
        else if(hp < get_maxhp()/1.33) // 75%
            scroll->display_string("lightly");
        else
            scroll->display_string("barely");
        scroll->display_string(" wounded.\n");
    }
}

/* Get hit and take damage by some indirect effect. (no source) */
void Actor::hit(uint8 dmg, bool force_hit)
{
 MsgScroll *scroll = Game::get_game()->get_scroll();
 uint8 total_armor_class = body_armor_class; //+ readied_armor_class;
      
 if(dmg == 0)
   {
    scroll->display_string(get_name());
    scroll->display_string(" grazed!\n");
   }
 else if(dmg > total_armor_class || force_hit)
   {
    new HitEffect(this);
    reduce_hp(force_hit ? dmg : dmg - total_armor_class);
    
//    if(!force_hit)
//      {
       if(hp == 0)
         {
          scroll->display_string(get_name());
          scroll->display_string(" killed!\n");
         }
       else
         {
          display_condition();
         }
//      }
   }
}

void Actor::attract_to(Actor *target)
{
    delete_pathfinder();
    set_pathfinder(new CombatPathFinder(this));
    ((CombatPathFinder*)pathfinder)->set_chase_mode(target);
}

void Actor::repel_from(Actor *target)
{
    delete_pathfinder();
    set_pathfinder(new CombatPathFinder(this, target));
    ((CombatPathFinder*)pathfinder)->set_flee_mode(target);
    ((CombatPathFinder*)pathfinder)->set_distance(2);
}

uint8 Actor::get_light_level()
{
  Tile *tile = get_tile();
  return MAX(light, GET_TILE_LIGHT_LEVEL(tile));
}

void Actor::add_light(uint8 val)
{
    if(is_in_party() || (Actor*)this == Game::get_game()->get_player()->get_actor())
        Game::get_game()->get_party()->add_light_source();
//    light += val;
    light_source.push_back(val);
    if(val > light)
        light = val;
}

void Actor::subtract_light(uint8 val)
{
    if(is_in_party() || (Actor*)this == Game::get_game()->get_player()->get_actor())
        Game::get_game()->get_party()->subtract_light_source();
//    if(light >= val)
//        light -= val;
//    else
//        light = 0;
    vector<uint8>::iterator l = light_source.begin();
    for(;l!=light_source.end();l++)
        if(*l == val)
        {
            light_source.erase(l);
            break;
        }
    light = 0; // change to next highest light source
    for(unsigned int l=0;l<light_source.size();l++)
        if(light_source[l] > light)
            light = light_source[l];
}

void Actor::set_moves_left(sint8 val)
{
    moves = clamp(val, -127, dex);
}

void Actor::set_dead_flag(bool value)
{
	  if(value)
	    status_flags |= ACTOR_STATUS_DEAD;
	  else if (!is_alive()) //if not alive then clear dead flag
	    status_flags ^= ACTOR_STATUS_DEAD;

	  return;
}

/* Set error/status information. */
void Actor::set_error(ActorErrorCode err)
{
    clear_error();
    error_struct.err = err;
}

void Actor::clear_error()
{
    error_struct.err = ACTOR_NO_ERROR;
    error_struct.blocking_obj = NULL;
    error_struct.blocking_actor = NULL;
}

ActorError *Actor::get_error()
{
    return(&error_struct);
}

// frozen by worktype or status
bool Actor::is_immobile()
{
    return(false);
}

void Actor::print()
{
    Actor *actor = this;
    DEBUG(0,LEVEL_INFORMATIONAL,"\n");
    DEBUG(1,LEVEL_INFORMATIONAL,"%s at %x, %x, %x\n", get_name(), actor->x, actor->y, actor->z);
    DEBUG(1,LEVEL_INFORMATIONAL,"id_n: %d\n", actor->id_n);

    DEBUG(1,LEVEL_INFORMATIONAL,"obj_n: %03d    frame_n: %d\n", actor->obj_n, actor->frame_n);
    DEBUG(1,LEVEL_INFORMATIONAL,"base_obj_n: %03d    old_frame_n: %d\n", actor->base_obj_n, actor->old_frame_n);

    uint8 direction = actor->direction;
    DEBUG(1,LEVEL_INFORMATIONAL,"direction: %d (%s)\n", direction, (direction==NUVIE_DIR_N)?"north":
                                              (direction==NUVIE_DIR_E)?"east":
                                              (direction==NUVIE_DIR_S)?"south":
                                              (direction==NUVIE_DIR_W)?"west":"???");
    DEBUG(1,LEVEL_INFORMATIONAL,"walk_frame: %d\n", actor->walk_frame);

    DEBUG(1,LEVEL_INFORMATIONAL,"can_move: %s\n", actor->can_move ? "true" : "false");
    DEBUG(1,LEVEL_INFORMATIONAL,"alive: %s\n", actor->is_alive() ? "true" : "false");
    DEBUG(1,LEVEL_INFORMATIONAL,"in_party: %s\n", is_in_party() ? "true" : "false");
    DEBUG(1,LEVEL_INFORMATIONAL,"visible_flag: %s\n", actor->visible_flag ? "true" : "false");
    DEBUG(1,LEVEL_INFORMATIONAL,"met_player: %s\n", actor->met_player ? "true" : "false");
    DEBUG(1,LEVEL_INFORMATIONAL,"is_immobile: %s\n", actor->is_immobile() ? "true" : "false");

    DEBUG(1,LEVEL_INFORMATIONAL,"moves: %d\n", actor->moves);

    const char *wt_string = get_worktype_string(actor->get_worktype());
    if(!wt_string) wt_string = "???";
    DEBUG(1,LEVEL_INFORMATIONAL,"worktype: 0x%02x/%03d %s\n", actor->get_worktype(), actor->get_worktype(), wt_string);

    DEBUG(1,LEVEL_INFORMATIONAL,"NPC stats:\n");
    DEBUG(1,LEVEL_INFORMATIONAL," level: %d    exp: %d    hp: %d / %d\n", actor->get_level(), actor->exp,
           actor->hp, actor->get_maxhp());
    DEBUG(1,LEVEL_INFORMATIONAL," strength: %d    dex: %d    int: %d\n", actor->strength, actor->dex,
           actor->intelligence);
    DEBUG(1,LEVEL_INFORMATIONAL," magic: %d / %d\n", actor->magic, actor->get_maxmagic());

    DEBUG(1,LEVEL_INFORMATIONAL,"alignment: %s (%d)\n", get_actor_alignment_str(actor->get_alignment()), actor->get_alignment());

    uint8 combat_mode = actor->get_combat_mode();
    wt_string = get_worktype_string(combat_mode);
    if(!wt_string) wt_string = "???";
    DEBUG(1,LEVEL_INFORMATIONAL,"combat_mode: %d %s\n", combat_mode, wt_string);

    DEBUG(1,LEVEL_INFORMATIONAL,"Object flags: ");
    print_b(LEVEL_INFORMATIONAL,actor->obj_flags);
    DEBUG(1,LEVEL_INFORMATIONAL,"\n");

    DEBUG(1,LEVEL_INFORMATIONAL,"NPC flags: ");
    print_b(LEVEL_INFORMATIONAL,actor->status_flags);
    DEBUG(1,LEVEL_INFORMATIONAL,"\n");

    DEBUG(1,LEVEL_INFORMATIONAL,"Talk flags: ");
    print_b(LEVEL_INFORMATIONAL,actor->talk_flags);
    DEBUG(1,LEVEL_INFORMATIONAL,"\n");

    uint32 inv = actor->inventory_count_objects(true);
    if(inv)
    {
        DEBUG(1,LEVEL_INFORMATIONAL,"Inventory (+readied): %d objects\n", inv);
        U6LList *inv_list = actor->get_inventory_list();
        for(U6Link *link = inv_list->start(); link != NULL; link=link->next)
        {
            Obj *obj = (Obj *)link->data;
            DEBUG(1,LEVEL_INFORMATIONAL," %24s (%03d:%d) status=%d qual=%d qty=%d    (weighs %f)\n",
                   obj_manager->look_obj(obj), obj->obj_n, obj->frame_n, obj->status, obj->quality,
                   obj->qty, obj_manager->get_obj_weight(obj, false));
        }
        DEBUG(1,LEVEL_INFORMATIONAL,"(weight %f / %f)\n", actor->get_inventory_weight(),
               actor->inventory_get_max_weight());
    }
    if(actor->sched && *actor->sched)
    {
        DEBUG(1,LEVEL_INFORMATIONAL,"Schedule:\n");
        Schedule **s = actor->sched;
        uint32 sp = 0;
        do
        {
            wt_string = get_worktype_string(s[sp]->worktype);
            if(!wt_string) wt_string = "???";
            if(sp == actor->sched_pos && s[sp]->worktype == actor->worktype)
                DEBUG(1,LEVEL_INFORMATIONAL,"*%d: location=0x%03x,0x%03x,0x%x  time=%02d:00  day=%d  worktype=0x%02x(%s)*\n", sp, s[sp]->x, s[sp]->y, s[sp]->z, s[sp]->hour, s[sp]->day_of_week, s[sp]->worktype, wt_string);
            else
                DEBUG(1,LEVEL_INFORMATIONAL," %d: location=0x%03x,0x%03x,0x%x  time=%02d:00  day=%d  worktype=0x%02x(%s)\n", sp, s[sp]->x, s[sp]->y, s[sp]->z, s[sp]->hour, s[sp]->day_of_week, s[sp]->worktype, wt_string);
        } while(s[++sp]);
    }

    if(!actor->surrounding_objects.empty())
        DEBUG(1,LEVEL_INFORMATIONAL,"Actor has multiple tiles\n");
    if(actor->pathfinder)
        DEBUG(1,LEVEL_INFORMATIONAL,"Actor is on a path\n");
    DEBUG(1,LEVEL_INFORMATIONAL,"\n");
}


const char *get_actor_alignment_str(uint8 alignment)
{
 switch(alignment)
 {
  case ACTOR_ALIGNMENT_DEFAULT : return "default";
  case ACTOR_ALIGNMENT_NEUTRAL : return "neutral";
  case ACTOR_ALIGNMENT_EVIL : return "evil";
  case ACTOR_ALIGNMENT_GOOD : return "good";
  case ACTOR_ALIGNMENT_CHAOTIC : return "chaotic";
  default : break;
 }
 
 return "unknown";
}

void Actor::set_invisible(bool invisible)
{
    if(invisible)
    {
        if(!is_in_party())
            visible_flag = false;
        obj_flags |= OBJ_STATUS_INVISIBLE;
    }
    else
    {
        visible_flag = true;
        obj_flags &= ~OBJ_STATUS_INVISIBLE;
    }
}

sint8 Actor::count_readied_objects(sint32 obj_n, sint16 frame_n, sint16 quality)
{
    sint8 count = 0;
    for(int o=0; o<ACTOR_MAX_READIED_OBJECTS; o++)
    {
        if(readied_objects[o] == 0) continue;
        if(obj_n == -1
           || (readied_objects[o]->obj->obj_n == obj_n
               && (frame_n == -1 || frame_n == readied_objects[o]->obj->frame_n)
               && (quality == -1 || quality == readied_objects[o]->obj->quality)))
            ++count;
    }
    return count;
}

// GOOD->CHAOTIC,EVIL
// NEUTRAL->CHAOTIC
// EVIL->GOOD,CHAOTIC
// CHAOTIC->ALL except CHAOTIC
ActorList *Actor::find_enemies()
{
    const uint8 in_range = 24;
    ActorManager *actor_mgr = Game::get_game()->get_actor_manager();
    ActorList *actors = actor_mgr->filter_distance(actor_mgr->get_actor_list(), x,y,z, in_range);
    actor_mgr->filter_alignment(actors, alignment); // filter own alignment
    if(alignment != ACTOR_ALIGNMENT_CHAOTIC)
    {
        if(alignment == ACTOR_ALIGNMENT_NEUTRAL)
        {
            actor_mgr->filter_alignment(actors, ACTOR_ALIGNMENT_GOOD); // filter other friendlies
            actor_mgr->filter_alignment(actors, ACTOR_ALIGNMENT_EVIL);
        }
        else
            actor_mgr->filter_alignment(actors, ACTOR_ALIGNMENT_NEUTRAL);
    }

    // remove party members and invisible actors FIXME: set party members to leader's alignment
    ActorIterator a = actors->begin();
    while(a != actors->end())
        if(is_in_party() && (*a)->is_in_party())
            a = actors->erase(a);
        else if((*a)->is_invisible())
            a = actors->erase(a);
        else ++a;
    if(actors->empty())
    {
        delete actors;
        return NULL; // no enemies in range
    }
    return actors;
}

Obj *Actor::find_body()
{
  Party *party;
  Actor *actor;
  Obj *body_obj = NULL;
  uint8 level;
  
  party = Game::get_game()->get_party();
  actor = party->who_has_obj(339,id_n,true);

  if(actor) //get from collective party inventory if possible
    return actor->inventory_get_object(339,id_n,OBJ_MATCH_QUALITY);
    
  // try to find on map. [U6 orig] plan 103c: U6 has a level 5 (the gargoyle world); a corpse inside a container on
  // the map is still not found (the original 0x1890C searches the whole object chain)
  uint8 levels = Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? 6 : 5;
  for(level=0;level < levels && body_obj == NULL;level++)
    body_obj = obj_manager->find_obj(level, 339, id_n);
  
  return body_obj;
}

/* Change actor type. */
bool Actor::morph(uint16 obj_n)
{
    uint8 old_dir = get_direction(); // FIXME: this should get saved through init_from_obj()

    Obj *actor_obj = make_obj();
    actor_obj->obj_n = obj_n;
    actor_obj->frame_n = 0;
    init_from_obj(actor_obj);
    set_dead_flag(false);
    set_direction(old_dir); // FIXME: this should get saved through init_from_obj()
    return true;
}

bool Actor::get_schedule_location(MapCoord *loc)
{
   if(sched[sched_pos] == NULL)
      return false;
   
   loc->x = sched[sched_pos]->x;
   loc->y = sched[sched_pos]->y;
   loc->z = sched[sched_pos]->z;   
   return true;
}   

bool Actor::is_at_scheduled_location()
{
   if(sched[sched_pos] != NULL && x == sched[sched_pos]->x && y == sched[sched_pos]->y && z == sched[sched_pos]->z)
	   return true;

   return false;
}

Schedule *Actor::get_schedule(uint8 index) {
  if(index >= num_schedules)
    return NULL;

  return sched[index];
}

void Actor::cure()
{
	set_poisoned(false);
	set_paralyzed(false);
	set_charmed(false);
	set_corpser_flag(false);
	set_cursed(false);
	set_asleep(false);
}

void Actor::set_custom_tile_num(uint16 obj_num, uint16 tile_num)
{
  if(custom_tile_tbl == NULL)
  {
    custom_tile_tbl = new std::map<uint16,uint16>();
  }

  custom_tile_tbl->insert(std::pair<uint16,uint16>(obj_num, tile_num));
}
