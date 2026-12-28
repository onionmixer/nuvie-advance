/*
 *  U6UseCode.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Fri May 30 2003.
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
#include <algorithm>
#include <cstdlib>
#include <cassert>
#include <cstdio>
#include <set>
#include "nuvieDefs.h"
#include "U6LList.h"
#include "U6misc.h"
#include "MapEntity.h"

#include "Game.h"
#include "View.h"
#include "ViewManager.h"
#include "ActorManager.h"
#include "Actor.h"
#include "U6Actor.h"
#include "Party.h"
#include "Player.h"
#include "MsgScroll.h"
#include "Map.h"
#include "GameClock.h"
#include "Book.h"
#include "LangCatalog.h"
#include "Event.h"
#include "MapWindow.h"
#include "TimedEvent.h"
#include "EggManager.h"
#include "AnimManager.h"
#include "SoundManager.h"
#include "Effect.h"
#include "Weather.h"
#include "Script.h"
#include "Keys.h"
#include "Background.h"
#include "CommandBar.h"

#include "U6UseCode.h"
#include "U6ObjListBridge.h"
#include "U6CanMoveTo.h"
#include "U6DrvBlock.h"
#include "U6Combat.h"
#include "Magic.h"
#include "U6Rune.h"
#include "U6Vortex.h"
#include "U6Balloon.h"
#include "U6Orb.h"
#include "U6Lockable.h"
#include "U6Moonstone.h"
#include "U6Key.h"
#include "U6Make.h"
#include "U6ObjectDamage.h"
#include "NuvieIO.h"
#include "TileManager.h"
#include "InventoryView.h"
#include "InventoryWidget.h"
#include "U6ObjectTypes.h"
#include "U6WorkTypes.h"

#include <math.h> // floorf (used in part which I think ought to be moved out of here)

#define MESG_ANIM_HIT_WORLD  ANIM_CB_HIT_WORLD
#define MESG_ANIM_HIT        ANIM_CB_HIT
#define MESG_TEXT_READY      MSGSCROLL_CB_TEXT_READY
#define MESG_DATA_READY      CB_DATA_READY
#define MESG_EFFECT_COMPLETE EFFECT_CB_COMPLETE
#define MESG_TIMED           CB_TIMED
#define MESG_INPUT_CANCELED  CB_INPUT_CANCELED

// numbered by entrance quality, "" = no name
static const char *u6_dungeons[21] =
{
    "",
    "Deceit",
    "Despise",
    "Destard",
    "Wrong",
    "Covetous",
    "Shame",
    "Hythloth",
    "GSA",
    "Control",
    "Passion",
    "Diligence",
    "Tomb of Kings",
    "Ant Mound",
    "Swamp Cave",
    "Spider Cave",
    "Cyclops Cave",
    "Heftimus Cave",
    "Heroes' Hole",
    "Pirate Cave",
    "Buccaneer's Cave"
};

// Red moongate teleport locations.
static const struct { uint16 x; uint16 y; uint8 z; } red_moongate_tbl[] =
{ {0x0,   0x0,   0x0},
  {0x383, 0x1f3, 0x0},
  {0x3a7, 0x106, 0x0},
  {0x1b3, 0x18b, 0x0},
  {0x1f7, 0x166, 0x0},
  {0x93,  0x373, 0x0},
  {0x397, 0x3a6, 0x0},
  {0x44,  0x2d,  0x5},
  {0x133, 0x160, 0x0},
  {0xbc,  0x2d,  0x5},
  {0x9f,  0x3ae, 0x0},
  {0x2e3, 0x2bb, 0x0},
  {0x0,   0x0,   0x0},
  {0x0,   0x0,   0x0},
  {0x0,   0x0,   0x0},
  {0xe3,  0x83,  0x0},
  {0x17,  0x16,  0x1},
  {0x80,  0x56,  0x5},
  {0x6c,  0xdd,  0x5},
  {0x39b, 0x36c, 0x0},
  {0x127, 0x26,  0x0},
  {0x4b,  0x1fb, 0x0},
  {0x147, 0x336, 0x0},
  {0x183, 0x313, 0x0},
  {0x33f, 0xa6,  0x0},
  {0x29b, 0x43,  0x0}
 };

#define USE_U6_POTION_BLUE   0x0
#define USE_U6_POTION_RED    0x1
#define USE_U6_POTION_YELLOW 0x2
#define USE_U6_POTION_GREEN  0x3
#define USE_U6_POTION_ORANGE 0x4
#define USE_U6_POTION_PURPLE 0x5
#define USE_U6_POTION_BLACK  0x6
#define USE_U6_POTION_WHITE  0x7

// convenient macro to grab a target object - when first called the player will
// be prompted with P, and upon target selection the object will be set to O
#define USECODE_SELECT_OBJ(O, P) \
{ \
    static bool selected_obj = false; \
    if(!selected_obj) \
    { \
        game->get_event()->get_direction(P); \
        game->get_event()->request_input(this, obj); \
        selected_obj = true; \
        return false; \
    } \
    else { O = items.obj_ref; selected_obj = false; } \
}
#define USECODE_SELECT_ACTOR(O, P) \
{ \
    static bool selected_obj = false; \
    if(!selected_obj) \
    { \
        game->get_event()->get_target(P); \
        game->get_event()->request_input(this, obj); \
        selected_obj = true; \
        return false; \
    } \
    else { A = items.actor2_ref; selected_obj = false; } \
}
#define USECODE_SELECT_TARGET(T, P) \
{ \
    static bool selected_obj = false; \
    if(!selected_obj) \
    { \
        game->get_event()->get_target(P); \
        game->get_event()->request_input(this, obj); \
        selected_obj = true; \
        return false; \
    } \
    else { T = items.mapcoord_ref; selected_obj = false; } \
}
#define USECODE_SELECT_DIRECTION(T, P) \
{ \
    static bool selected_obj = false; \
    if(!selected_obj) \
    { \
        game->get_event()->get_target(P); \
        game->get_event()->request_input(this, obj); \
        selected_obj = true; \
        return false; \
    } \
    else { T = items.mapcoord_ref; selected_obj = false; } \
}


U6UseCode::U6UseCode(Game *g, Configuration *cfg) : UseCode(g, cfg), u6_fished(0), u6_fish_hours(-1)
{
}

U6UseCode::~U6UseCode()
{
}


/* Is the object a food (or drink) item? */
bool U6UseCode::is_food(Obj *obj)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n);
    return(type && (type->flags & OBJTYPE_FOOD));
}


bool U6UseCode::is_container(Obj *obj)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n);
    return(type && (type->flags & OBJTYPE_CONTAINER));
}

bool U6UseCode::is_container(uint16 obj_n, uint8 frame_n)
{
    const U6ObjectType *type = get_object_type(obj_n, frame_n);
    return(type && (type->flags & OBJTYPE_CONTAINER));
}

bool U6UseCode::is_readable(Obj *obj)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n);
    return((type && (type->flags & OBJTYPE_BOOK)) || obj->obj_n == OBJ_U6_CLOCK
           || obj->obj_n == OBJ_U6_SUNDIAL);
}


/* [U6 orig] plan 131 U1: 0x2F86E - the 85 types of ds:1C30, all that Use knows (0x358F3); any other is "Not usable" at once: no turn of
 * the head, no range test, no movement points (0x3590D -> 0x35F4D) */
static const uint16 u6_use_types[] = {
	0x3E, 0x3F, 0x40, 0x49, 0x4D, 0x4E, 0x57, 0x5A, 0x5D, 0x5F, 0x60, 0x61, 0x62, 0x67, 0x68, 0x73, 0x74,
	0x75, 0x7A, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x87, 0x91, 0x99, 0x9A, 0x9B, 0x9C, 0x9D, 0x9E, 0xA4,
	0xA9, 0xAE, 0xB4, 0xB5, 0xB6, 0xB8, 0xBA, 0xC0, 0xCE, 0xD1, 0xD2, 0xD4, 0xDD, 0xDF, 0xE9, 0xEA, 0xEC,
	0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFD, 0x108, 0x109, 0x10C, 0x10E, 0x113, 0x116, 0x118, 0x120,
	0x128, 0x129, 0x12A, 0x12B, 0x12C, 0x131, 0x139, 0x14E, 0x19C, 0x19E, 0x19F, 0x1A3, 0x1A4, 0x1A7, 0x1AC, 0x1AE, 0x1AF,
};

/* Is there `ev' usecode for an object? */
bool U6UseCode::has_usecode(Obj *obj, UseCodeEvent ev)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, ev);
    if(ev == USE_EVENT_USE
       && !std::binary_search(u6_use_types, u6_use_types + sizeof(u6_use_types) / sizeof(u6_use_types[0]), obj->obj_n)
       && !(type && (type->flags & OBJTYPE_CONTAINER) && Game::get_game()->doubleclick_opens_containers())) // (nuvie's container view stays as an option)
        return(false);
    if(!type && !UseCode::has_usecode(obj, ev))
        return(false);
    return(true);
}

bool U6UseCode::has_usecode(Actor *actor, UseCodeEvent ev)
{
    const U6ObjectType *type = get_object_type(actor->get_obj_n(), actor->get_frame_n(), ev);
    if(!type || type->flags == OBJTYPE_CONTAINER)
        return(false);
    return(true);
}

/* USE object. Actor is the actor using the object. */
bool U6UseCode::use_obj(Obj *obj, Actor *actor)
{
    if(UseCode::has_usecode(obj, USE_EVENT_USE)) //use script based usecode.
    {
      return UseCode::use_obj(obj, actor);
    }

    if(actor == player->get_actor() && (obj->obj_n == OBJ_U6_CRATE || obj->obj_n == OBJ_U6_BARREL))
        return u6_use_crate(obj, obj->is_on_map(), obj->x, obj->y);

    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_USE);
    set_itemref(actor, items.actor2_ref);
    return(uc_event(type, USE_EVENT_USE, obj));
}

// [U6 orig] 0x35C73 reads B6AF/B6B1, not the object's anchor or its parent's map square.
bool U6UseCode::use_obj_at(Obj *obj, Actor *actor, uint16 x, uint16 y)
{
    if(actor != player->get_actor() || (obj->obj_n != OBJ_U6_CRATE && obj->obj_n != OBJ_U6_BARREL)
       || UseCode::has_usecode(obj, USE_EVENT_USE))
        return use_obj(obj,actor);
    return u6_use_crate(obj,true,x,y);
}

bool U6UseCode::u6_use_crate(Obj *obj, bool square_valid, uint16 x, uint16 y)
{
    // [U6 orig] 0x35C73: only frame 1 opens, no container trap or auto-unlock; search is attempted for every frame.
    if(obj->frame_n == 1) obj->frame_n = 0;
    else scroll->display_string("\nNot usable\n");
    if(Game::get_game()->doubleclick_opens_containers())
    {
        game->get_view_manager()->open_container_view(obj); // explicit Nuvie UI extension
        return true;
    }
    if(!square_valid)
    {
        fprintf(stderr,"U6 crate Use: held object requires an explicit command square\n");
        return true;
    }
    bool active = U6ObjListBridge::get()->active();
    if(u6_search(obj,x,y) >= 0 || active) return true; // an active failure must not enter native search

    Actor *selected = player->get_actor();
    if(U6Combat::abs16((int)x-selected->get_x()) >= 2 || U6Combat::abs16((int)y-selected->get_y()) >= 2)
        return true;
    uint16 tile = obj_manager->get_obj_tile_num(obj->obj_n) + obj->frame_n;
    Tile *tt = game->get_tile_manager()->get_original_tile(tile);
    if(tt->flags1 & 8) return true;
    // The stock crate/barrel tiles have no flags3&10 at any frame. An altered ignored tile needs cover().
    if(tt->flags3 & 0x10)
    {
        fprintf(stderr,"U6 crate Use: native ignored crate tile is unsupported\n");
        return true;
    }
    if(obj->frame_n != 0)
    {
        scroll->display_string("\nSearching here, you find nothing.\n");
        return true;
    }
    if(!obj->is_on_map())
    {
        // Native containers do not retain the original parent record + third packed position byte.
        fprintf(stderr,"U6 crate Use: native held search has no original packed parent key\n");
        return true;
    }
    std::vector<Obj *> direct, pending;
    std::set<Obj *> seen;
    for(U6Link *l = obj->container ? obj->container->start() : NULL; l; l = l->next)
    {
        Obj *child = (Obj *)l->data;
        if(child->obj_n == 0x150 || child->obj_n == 0x151) continue;
        if(child->obj_n == 0x4C)
        {
            fprintf(stderr,"U6 crate Use: original search does not terminate for 0x4C\n");
            return true;
        }
        direct.push_back(child); pending.push_back(child);
    }
    while(!pending.empty())
    {
        Obj *o = pending.back(); pending.pop_back();
        if(o->is_readied() || !seen.insert(o).second)
        {
            fprintf(stderr,"U6 crate Use: native contents have an unsupported link\n");
            return true;
        }
        for(U6Link *l = o->container ? o->container->start() : NULL; l; l = l->next)
            pending.push_back((Obj *)l->data);
    }
    for(int a = 0; a < 0x100; ++a)
    {
        std::list<Obj *> *body = actor_manager->get_actor((uint8)a)->get_surrounding_obj_list();
        for(std::list<Obj *>::iterator i = body ? body->begin() : std::list<Obj *>::iterator(); body && i != body->end(); ++i)
            if(seen.count(*i))
            {
                fprintf(stderr,"U6 crate Use: native contents are linked to an actor body\n");
                return true;
            }
    }
    // [U6 orig] 0x30215: current level, source's own raw X/Y, nonmerging direct children; charges/traps stay inside.
    MapCoord where(obj->x,obj->y,selected->get_z());
    scroll->display_string("\nSearching here, you find ");
    for(size_t i = 0; i < direct.size(); ++i)
    {
        Obj *o = direct[i];
        if(!obj_manager->moveto_map(o,where))
        {
            fprintf(stderr,"U6 crate Use: native relocation failed\n");
            return true;
        }
        if(o->obj_n == 0x165) o->frame_n = 0;
        else if(o->obj_n == 0x177) U6Actor::u6_slime_frames();
        if(i) scroll->display_string(i+1 < direct.size() ? ", " : " and ");
        scroll->display_string(u6_count_name(o));
    }
    scroll->display_string(direct.empty() ? "nothing.\n" : ".\n");
    return true;
}

/* LOOK at object. Actor is the actor looking at the object. */
bool U6UseCode::look_obj(Obj *obj, Actor *actor)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_LOOK);
    set_itemref(actor);
    return(uc_event(type, USE_EVENT_LOOK, obj));
}

/* PASS object. Actor is the actor trying to pass the object. It takes
   target coordinates in case the object has multiple tiles. */
bool U6UseCode::pass_obj(Obj *obj, Actor *actor, uint16 x, uint16 y)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_PASS);
    static MapCoord loc;
    loc.x = x; loc.y = y;
    loc.z = obj->z;
    set_itemref(actor);
    set_itemref(&loc);
    return(uc_event(type, USE_EVENT_PASS, obj));
}

/* SEARCH nearby object. Actor is the actor searching. */
bool U6UseCode::search_obj(Obj *obj, Actor *actor)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_SEARCH);
    set_itemref(actor);
    return(uc_event(type, USE_EVENT_SEARCH, obj));
}


/* [U6 orig] the search 0x30031 (plan 105) for obj at (x, y) by the selected actor, decided by the shadow list's model:
 * "\nSearching here, you find " then "a secret door", or the things put on the map in the model's order as "a, b and c"
 * (0x30271-0x3029C: ", " before each further one but the last, " and " before the last), then ".\n" or "nothing.\n".
 * Names and counts come from nuvie's look_obj (the original 0x2FED1 / 0x1D15C: noted in plan 105). Returns -1 when the
 * shadow list does not handle it (nuvie's old search), 0 when the original prints nothing, 1 when it searched. */
int U6UseCode::u6_search(Obj *obj, uint16 x, uint16 y)
{
    bool door;
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    int rs = bridge->search_begin(obj, x, y, &door);
    if(rs <= 0)
        return rs;
    scroll->display_string("\nSearching here, you find ");
    if(door)
    {
        scroll->display_string("a secret door");
        if(!bridge->search_door())                       // [U6 orig] frame, 0x18F86, 0x12C6C; a refusal ends here
            return 1;
        scroll->display_string(".\n");
        Game::get_game()->get_map_window()->updateBlacking();
        return 1;
    }
    // [U6 orig] plan 109i-11: each child is moved, A re-placed (0x12F9B), 0x18F86 / 0x12C6C, the next child read again,
    // then ", " / " and " (whether another follows, 0x30271-0x3029C) and this child's count / article and name
    bool found = false;                                   // ds:049D carries over from the last printed number (plan 109i-39)
    for(;;)
    {
        Obj *c = NULL;
        bool more = false;
        int st = bridge->search_step(&c, &more);
        if(st < 0)
            return 1;                                     // a typed stop: no normal ending after the prefix done so far
        if(st == 0)
            break;
        if(found)
            scroll->display_string(more ? ", " : " and ");
        scroll->display_string(u6_count_name(c));
        found = true;
        if(!more)
            break;
    }
    scroll->display_string(found ? ".\n" : "nothing.\n");
    return 1;
}

/* [U6 orig] the count or article 0x2FED1 and the name 0x1D15C of a found thing (plan 106): stack class 4 (gold) prints its
 * whole quantity word as a signed "%d ", class 2 without flag 0x80 (a lit torch) its count byte (1 too), anything else
 * the tile's article; a printed number sets the plural flag (value != 1, ds:049D), which the name's '/' '\' sections
 * follow - an article leaves it as it was */
std::string U6UseCode::u6_count_name(Obj *o, int *count, Obj *named)
{
    TileManager *tm = game->get_tile_manager();
    uint16 tile = obj_manager->get_obj_tile_num(o->obj_n) + o->frame_n;
    int qword = o->obj_n == 0x58 ? o->qty : ((o->qty & 0xFF) | ((o->quality & 0xFF) << 8));
    std::string out;
    char b[16];
    int n;
    if(U6Search::count_word(o->obj_n, o->status, qword, &n))
    {
        snprintf(b, sizeof(b), "%d ", n);
        out = b;
        MsgScroll::u6_number(n);
        if(count) *count = n;
    }
    else
    {
        static const char *art[4] = { "", "a ", "an ", "the " };
        out = art[tm->u6_article(tile)];
        if(count) *count = 1;                             // [U6 orig] 0x2FF2D: 2FED1 returns 1 with an article
    }
    if(named) tile = obj_manager->get_obj_tile_num(named->obj_n) + named->frame_n; // (plan 124: Look's wide sign - the name of the record it moved to)
    out += tm->u6_look_text(tile, MsgScroll::u6_plural);
    return out;
}

/* [U6 orig] plan 109i-39: a name printed alone (0x1D15C then "%s"): its '/' '\\' sections follow ds:049D as the last
 * printed number left it, not the thing's quantity */
std::string U6UseCode::u6_name(Obj *o)
{
    TileManager *tm = game->get_tile_manager();
    return tm->u6_look_text(obj_manager->get_obj_tile_num(o->obj_n) + o->frame_n, MsgScroll::u6_plural);
}

/* Callback from timer or other class. User_data is the object which will
 * receive the message (if applicable). */
uint16 U6UseCode::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    Obj *obj = (Obj *)callback_user_data;
    if(!obj)
    {
        DEBUG(0,LEVEL_ERROR, "UseCode: internal message %d sent to NULL object\n", msg);
        return(0);
    }
    return(message_obj(obj, (CallbackMessage)msg, msg_data));
}


/* Call MESSAGE function for an object. Msg_data is assigned to the appropriate
 * itemref. The USE function is called in response to a DATA_READY message.
 * Returns false if there is no usecode for that object.
 */
bool U6UseCode::message_obj(Obj *obj, CallbackMessage msg, void *msg_data)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_MESSAGE);
    items.msg_ref = &msg;
    switch(msg) // set itemref from msgdata
    {
        case MESG_TIMED:
            items.uint_ref = (uint32 *)msg_data;
            break;
        case MESG_ANIM_HIT_WORLD:
            items.mapcoord_ref = (MapCoord *)msg_data;
            break;
        case MESG_ANIM_HIT:
            items.ent_ref = (MapEntity *)msg_data;
            break;
        case MESG_TEXT_READY:
            items.string_ref = (string *)msg_data;
            break;
        case MESG_DATA_READY:
            items.data_ref = (char *)msg_data; // pointer to EventInput structure
            items.obj_ref = ((EventInput*)items.data_ref)->obj;
            items.actor2_ref = ((EventInput*)items.data_ref)->actor;
            items.mapcoord_ref = ((EventInput*)items.data_ref)->loc;
            items.string_ref = ((EventInput*)items.data_ref)->str;
            return uc_event(get_object_type(obj->obj_n,obj->frame_n),
                            USE_EVENT_USE, obj);
        case MESG_INPUT_CANCELED:
            return uc_event(get_object_type(obj->obj_n,obj->frame_n),
        	                USE_EVENT_INPUT_CANCEL, obj);
        default : break;
    }

 return uc_event(type, USE_EVENT_MESSAGE, obj);
}


/* MOVE nearby object in a relative direction. */
bool U6UseCode::move_obj(Obj *obj, sint16 rel_x, sint16 rel_y)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_MOVE);
    static MapCoord dir;
    dir.sx = rel_x;
    dir.sy = rel_y;
    set_itemref(&dir);
    return(uc_event(type, USE_EVENT_MOVE, obj));
}


/* Call post-LOAD or UNLOAD usecode for an object.
 * Returns false if there is no usecode for that object. */
bool U6UseCode::load_obj(Obj *obj)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_LOAD);
    return(uc_event(type, USE_EVENT_LOAD, obj));
}


/* Call READY or UNREADY usecode for an object. */
bool U6UseCode::ready_obj(Obj *obj, Actor *actor)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_READY);
    set_itemref(actor);
    return(uc_event(type, USE_EVENT_READY, obj));
}


/* Call GET usecode for an object. */
bool U6UseCode::get_obj(Obj *obj, Actor *actor)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_GET);
    set_itemref(actor);
    return(uc_event(type, USE_EVENT_GET, obj));
}


/* Call DROP usecode for an object. */
bool U6UseCode::drop_obj(Obj *obj, Actor *actor, uint16 x, uint16 y, uint16 qty)
{
    const U6ObjectType *type = get_object_type(obj->obj_n, obj->frame_n, USE_EVENT_DROP);
    static MapCoord loc; // use statics for pointers
    static uint32 obj_qty;
    loc.x = x;
    loc.y = y;
    set_itemref(actor);
    set_itemref(&loc);
    items.uint_ref = &obj_qty;
    return(uc_event(type, USE_EVENT_DROP, obj));
}


/* Return pointer to object-type in list for object N:F, or NULL if none. */
inline const U6ObjectType *U6UseCode::get_object_type(uint16 n, uint8 f, UseCodeEvent ev)
{
    const U6ObjectType *type = U6ObjectTypes;
    while(type->obj_n != OBJ_U6_NOTHING)
    {
        if(type->obj_n == n && (type->frame_n == 0xFF || type->frame_n == f)
           && ((type->trigger & ev) || ev == 0))
            return(type);
        ++type;
    }
    return(NULL);
}


/* Call usecode function of the U6ObjectType, with event `ev', for `obj'.
 * The meaning of the return value is different for each event.
 * Returns false if the type is invalid or doesn't respond to the event.
 */
bool U6UseCode::uc_event(const U6ObjectType *type, UseCodeEvent ev, Obj *obj)
{
    if(!type || type->obj_n == OBJ_U6_NOTHING)
        return(false);
    if(type->trigger & ev)
    {
        dbg_print_event(ev, obj);
        bool ucret = (this->*type->usefunc)(obj, ev);
        clear_items(); // clear references for next call
        return(ucret); // return from usecode function
    }
    return(false); // doesn't respond to event
}


void U6UseCode::lock_door(Obj *obj)
{
    if(is_unlocked_door(obj))
        obj->frame_n += 4;
}

void U6UseCode::unlock_door(Obj *obj)
{
    if(is_locked_door(obj))
        obj->frame_n -= 4;
}

void U6UseCode::unlock(Obj *obj)
{
	if(is_locked_door(obj))
	{
		unlock_door(obj);
	}
	else if(is_locked_chest(obj))
	{
		unlock_chest(obj);
	}
}

void U6UseCode::lock(Obj *obj)
{
	if(is_magically_locked(obj) || is_locked(obj))
		return;

	if(is_closed_door(obj))
	{
		lock_door(obj);
	}
	else if(is_closed_chest(obj))
	{
		lock_chest(obj);
	}
}

// USE: unlock locked doors, open/close other doors
/* [U6 orig] plan 106: the player's Use is the original's: Use's "Not now!" (0x35A25-0x35A99, the model's first record of
 * the square - without the shadow nuvie's check for closing below) then 0x320D4(r, 0, 0, 0) (U6Lockable::door): "closed!"
 * / the trap or "opened!" / "locked" / "magically locked!", no key needed or used (the key's own Use unlocks). Other
 * actors (walking through doors) keep nuvie's way. */
bool U6UseCode::use_door(Obj *obj, UseCodeEvent ev)
{
 Obj *key_obj;
 bool print = (items.actor_ref == player->get_actor());

 if(print && obj->is_on_map())
   {
    int blocked = U6ObjListBridge::get()->use_blocked(obj);
    if(blocked == 1)
      {
       scroll->display_string("\nNot now!\n");
       return true;
      }
    if(blocked < 0 && obj->frame_n < 4
       && (!map->is_passable(obj->x,obj->y,obj->z) || map->actor_at_location(obj->x, obj->y, obj->z)))
      {
       scroll->display_string("\nNot now!\n");
       return true;
      }
    scroll->display_string("\n");                       // 0x17A13(10)
    U6Lockable::Result r = U6Lockable::door(obj->frame_n, 0, 0, 0);
    int trapped = r.trap ? u6_trap(obj) : 0;
    if(trapped < 0) return true;
    if(r.msg != U6Lockable::MSG_OPENED || !trapped)
       scroll->display_string(U6Lockable::text(r.msg));
    obj->frame_n = r.frame;
    return true;
   }

 if(is_magically_locked_door(obj))
   {
    if(print) scroll->display_string("\nmagically locked\n");
    return true;
   }

 if(is_locked_door(obj)) // locked door
   {
    key_obj = player->get_actor()->inventory_get_object(OBJ_U6_KEY, obj->quality);
    if(obj->quality != 0 && key_obj != NULL) // we have the key for this door so lets unlock it.
      {
       unlock_door(obj);
       if(print) scroll->display_string("\nunlocked\n");
      }
    else
       if(print) scroll->display_string("\nlocked\n");

    return true;
   }

 if(obj->frame_n <= 3) //the door is open
   {
    if(!map->is_passable(obj->x,obj->y,obj->z) || map->actor_at_location(obj->x, obj->y, obj->z)) //don't close door if blocked
      {
       if(print) scroll->display_string("\nNot now!\n");
      }
    else //close the door
      {
       obj->frame_n += 4;
       if(print) scroll->display_string("\nclosed!\n");
      }
   }
 else
   {
	process_effects(obj, items.actor_ref); //process traps.
    obj->frame_n -= 4;
    if(print) scroll->display_string("\nopened!\n");
   }

 return true;
}

/* [U6 orig] the trap 0x31F33 of a chest / door r on the map (plan 106): the effects (Lua u6_trap_effect) on the selected
 * actor centred on r - aboard (ds:2C54 == ds:8E50) on party member 0 centred on the vehicle actor 0 - then 0x1AC65 of
 * the first descendant 0x151 / 0x16 (0x21B03). The trap is looked for as 0x19FA2 does (a direct child). Without the
 * shadow the same on nuvie's containers (their order). Returns whether a trap went off.
 * Plan 109: r not on the map (flags & 0x18, 0x31F3E) - a chest opened in an inventory window (0x1595D) - the target is
 * the viewed party member (ds:04B3) centred on itself; aboard the same exception (0x2F698 / 0x2F6B8 / 0x2F6E1). */
static Obj *u6_trap_child(Obj *obj, bool deep)
{
    U6LList *l = obj->container;
    for(U6Link *k = l ? l->start() : NULL; k; k = k->next)
    {
        Obj *c = (Obj *)k->data;
        if(c->obj_n == 0x151 && c->quality == 0x16)
            return c;
        if(deep)
        {
            Obj *d = u6_trap_child(c, true);
            if(d)
                return d;
        }
    }
    return NULL;
}

// [U6 orig] plan 125: 0x2C20F on a thing's record - where it is shown goes by the record's X / Y (ds:6828)
bool U6UseCode::u6_object_flash(Obj *obj)
{
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    if(!obj) return false;
    if(!bridge->active()) return U6Actor::u6_flash(obj->x, obj->y);
    const int r = bridge->obj_record(obj);
    if(!bridge->object_flash_ok(obj, r)) return false;
    return U6Actor::u6_flash(bridge->model().X(r), bridge->model().Y(r)) && bridge->object_flash_ok(obj, r);
}

// [U6 orig] 0x2C2E5: byte durability, qualified trap before deletion, original spill and mirror exception.
bool U6UseCode::u6_object_damage(Obj *obj, int amount)
{
    if(!obj) return false;
    // [U6 orig] 0x2C2E5 (plan 109i-42 §138): a signed negative word does nothing (0x2C2F0, zero still kills); a trail
    // [U6 orig] 0x16E (record > 0xFF) takes the vine branch before any durability / trap / deletion test
    if(obj->obj_n == 0x16E) return U6Combat::s16(amount) < 0 || U6ObjListBridge::get()->vine_damage(obj);
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    InventoryView *iv = game->get_view_manager()->get_inventory_view();
    Actor *viewer = u6_trap_viewer(iv && iv->get_inventory_widget() ? iv->get_inventory_widget()->get_actor() : NULL);
    struct DamageHost : U6ObjectDamage::Host
    {
        U6UseCode *uc; Game *game; Obj *obj; Actor *viewer; U6ObjListBridge *bridge;
        bool active, consumed, failed; int r, amount, ctx; unsigned generation;
        DamageHost(U6UseCode *u, Game *g, Obj *o, Actor *v, U6ObjListBridge *b, int d)
            : uc(u), game(g), obj(o), viewer(v), bridge(b), active(b->active()), consumed(false), failed(false),
              r(b->active() ? b->obj_record(o) : -1), amount(d), ctx(0), generation(b->generation()) {}
        int word() { return obj->obj_n | (obj->frame_n << 10); }
        int quantity() { return obj->obj_n == 0x58 ? obj->qty : (obj->qty & 0xFF) | (obj->quality << 8); }
        int context() { return ctx; }
        void context(int value) { ctx = value; } // engine callbacks use their own call context, not a DOS DS variable
        bool ok() { return !failed && !bridge->effects_frame_refused() && generation == bridge->generation()
            && (!active || (bridge->active() && (consumed || bridge->object_damage_alive(obj,r)))); }
        bool spill_supported()
        {
            if(obj->is_readied() && obj->container && obj->container->start())
            {
                Actor *owner = obj->get_actor_holding_obj();
                if(!owner || !owner->get_actor_num() || obj->parent != owner
                   || game->get_actor_manager()->get_actor(owner->get_actor_num()) != owner) return false;
                std::vector<Obj *> children;
                for(U6Link *p = obj->container->start(); p; p = p->next)
                {
                    Obj *child = (Obj *)p->data;
                    if(!child || !child->is_in_container() || child->get_container_obj() != obj) return false;
                    children.push_back(child);
                }
                if(!static_cast<U6Actor *>(owner)->u6_can_ready_spill(obj,children)) return false;
            }
            // 0x1AC65 retries a rejected child forever. Map relocation always rejects 4C; without a live model
            // the contained move's ds:065A is unknown, so do not substitute a successful engine move.
            for(U6Link *p = obj->container ? obj->container->start() : NULL; p; p = p->next)
                if(((Obj *)p->data)->obj_n == 0x4C) return false;
            return obj->is_on_map() || obj->get_container_obj() || obj->get_actor_holding_obj();
        }
        bool prepare()
        {
            if(active) return bridge->object_damage_prepare(obj,amount,viewer);
            if(obj->get_engine_loc() == OBJ_LOC_NONE) return false;
            // Do not destroy an object still referenced by an actor's multi-tile body list, including nested contents.
            for(int a = 0; a < 0x100; ++a)
            {
                std::list<Obj *> *parts = game->get_actor_manager()->get_actor((uint8)a)->get_surrounding_obj_list();
                if(!parts) continue;
                for(std::list<Obj *>::iterator i = parts->begin(); i != parts->end(); ++i)
                    for(Obj *p = *i; p; p = p->get_container_obj()) if(p == obj) return false;
            }
            int t = obj->obj_n, f = obj->frame_n;
            bool breaking = U6Combat::s16(amount) >= (quantity() & 0xFF)
                && !(t >= 0x129 && t <= 0x12C && f >= 12) && !(t == 0x62 && f == 3);
            if(breaking && t != 0x7B && t != OBJ_U6_SHIP && !spill_supported()) return false;
            if(breaking && trapped())
            {
                Obj *t = u6_trap_child(obj,true);
                if((!game->get_player()->u6_aboard() && !obj->is_on_map() && (!viewer || !game->get_party()->contains_actor(viewer)))
                   || !t || (t->container && t->container->count())) return false;
            }
            return true;
        }
        void hit()
        {
            if(!uc->u6_object_flash(obj)) failed = true;
        }
        void quantity(int value)
        {
            obj->qty = obj->obj_n == 0x58 ? value : ((obj->qty & 0xFF00) | (value & 0xFF));
            obj->quality = (value >> 8) & 0xFF;
            if(active) bridge->model().qty[r] = value & 0xFFFF;
        }
        void broken() { game->get_scroll()->display_string(std::string("`")+uc->u6_name(obj)+" broken!\n"); } // [U6 orig] 0x2C835 (plan 109i-39b)
        bool trapped()
        {
            if(active) { Obj *t = NULL; return bridge->trap_find(obj,&t) > 0; }
            return u6_trap_child(obj,false) != NULL;
        }
        void trap() { if(uc->u6_trap(obj,obj->is_on_map() ? NULL : viewer,active) < 0) failed = true; }
        void sound() { game->get_sound_manager()->playSfx(NUVIE_SFX_BROKEN_GLASS); }
        void word(int value)
        {
            obj->obj_n = value & 0x3FF; obj->frame_n = (value >> 10) & 0x3F;
            if(active) bridge->mirror_objw(-1,obj,value);
        }
        void dirty()
        {
            if(active) bridge->model().dat17b0 = 1;
            game->get_map_window()->updateBlacking();
        }
        void karma(int value) { game->get_player()->subtract_karma((uint8)value); }
        void destroy()
        {
            if(active)
            {
                if(!bridge->object_damage_delete(obj,&consumed)) failed = true;
                return;
            }
            if(obj->obj_n == OBJ_U6_SHIP) return; // 0x1AC65's explicit no-op, not an engine deletion
            if(!spill_supported()) { failed = true; return; }
            ObjManager *om = game->get_obj_manager();
            Obj *parent = obj->get_container_obj(); Actor *owner = obj->get_actor_holding_obj();
            MapCoord position(obj->x,obj->y,obj->z); bool map = obj->is_on_map(), readied = obj->is_readied();
            std::vector<Obj *> children;
            for(U6Link *p = obj->container ? obj->container->start() : NULL; p; p = p->next) children.push_back((Obj *)p->data); // (the chain order, S1a)
            for(size_t i = 0; i < children.size(); ++i)
            {
                Obj *child = children[i]; uint8 flags = child->status;
                if(map) om->moveto_map(child,position);
                else if(parent) om->moveto_container(child,parent,false);
                else if(owner) owner->inventory_add_object(child,NULL,false);
                else { failed = true; return; }
                child->set_ok_to_take((flags & 1) != 0); child->set_temporary((flags & 0x20) != 0);
            }
            if(obj->container && obj->container->start()) { failed = true; return; }
            om->unlink_from_engine(obj,false); delete_obj(obj); consumed = true;
            // 1AC65/1B59D preserve readied state; the source slot must be freed before raw child assignment.
            if(readied)
                for(size_t i = children.size(); i > 0; --i)
                    if(!owner->add_readied_object(children[i-1])) { failed = true; return; }
        }
    } host(this,game,obj,viewer,bridge,amount);
    if(host.active) bridge->sync_payload();
    int result = U6ObjectDamage::damage(host,amount);
    bridge->object_damage_end();
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST object damage: result %d active %d\n",result,(int)bridge->active());
    // [U6 orig] 2C2E5's zero object EXP is a completed result; native refusal must stop the caller's suffix.
    bool good = result == U6ObjectDamage::DONE && host.ok();
    if(!good) bridge->effects_note_refused();
    return good;
}

/* [U6 orig] plan 109 §513 2c-1 stage 3c-2b: 0x31F33 takes a held record's target from 0x2F698(ds:04B3) - roster[04B3],
 * the panel's member slot. nuvie passes the inventory widget's actor, which is that member except with Pickpocket's
 * target shown (E70D): then the inventory view's member. Any other viewer (a container gump's owner, NULL) is kept. */
Actor *U6UseCode::u6_trap_viewer(Actor *viewer)
{
    if(!viewer || game->get_game_type() != NUVIE_GAME_U6 || game->is_new_style())
        return viewer;
    ViewManager *vm = game->get_view_manager();
    InventoryView *iv = vm ? vm->get_inventory_view() : NULL;
    if(!iv || vm->get_current_view() != (View *)iv || !iv->u6_e70d_shown() || viewer != vm->u6_e70d_actor())
        return viewer;
    Actor *member = party->get_actor(iv->get_party_member_num());
    return member ? member : viewer;
}

int U6UseCode::u6_trap(Obj *obj, Actor *viewer, bool strict)
{
    viewer = u6_trap_viewer(viewer);
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bool active = bridge->active(); unsigned generation = bridge->generation();
    Obj *trap = NULL;
    if(bridge->trap_find(obj, &trap) < 0)
    {
        if(strict || active) return -1; // preserve a refused active operation's completed prefix
        trap = u6_trap_child(obj, false);
    }
    if(!trap)
        return 0;
    Actor *target = viewer ? viewer : player->get_actor();
    uint16 cx = viewer ? viewer->get_x() : obj->x, cy = viewer ? viewer->get_y() : obj->y;
    if(player->u6_aboard())
    {
        // [U6 orig] 0x2F698/0x2F6B8/0x2F6E1: aboard (ds:2C54 == ds:8E50) ignores the viewed roster slot; target roster[0],
        // centre record 0's X / Y - actor 0, not the player actor (plan 109i-42 §214: in the selector alias actor 0 is no
        // vehicle, at 0,0; after an orange potion aboard nuvie selects the leader). The level stays the effect's.
        Actor *record0 = actor_manager->get_actor(0);
        cx = record0->get_x(); cy = record0->get_y();
        target = party->get_actor(0);
    }
    if(target && !game->get_script()->call_u6_trap_effect(target, cx, cy)) return -1;
    if(generation != bridge->generation() || (active && !bridge->active())) return -1;
    if(bridge->trap_delete(obj) < 0)
    {
        if(strict || active) return -1;
        Obj *t = u6_trap_child(obj, true);
        if(t)
        {
            obj_manager->unlink_from_engine(t);
            delete_obj(t);
        }
    }
    if(generation != bridge->generation() || (active && !bridge->active())) return -1;
    return 1;
}

// USE: climb up or down a ladder (entire party)
bool U6UseCode::use_ladder(Obj *obj, UseCodeEvent ev)
{
 uint16 x = obj->x, y = obj->y;
 uint8 z;
 if(!player->in_party_mode())
  {
    scroll->display_string("\nNot in solo mode.\n");
    return true;
  }

  if(UseCode::out_of_use_range(obj, true))
    return true;

 // [U6 orig] plan 109i-42-2b-1: with the shadow list the level change 0x186DE in the original's order
 // (U6ObjListBridge::teleport_wrapper mode 2): the direction -1 on level 5 or for the word 0x531 (an up ladder) below
 // the surface, else +1 (0x186F2..0x18711); the conversion 0x1876A..0x1881A; strip / wind only for 0<->1 and 4<->5
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 if(bridge->active() && !party->is_in_vehicle())
   {
    int oz = obj->z;
    int si = (oz != 0 && (oz == 5 || (obj->obj_n | (obj->frame_n << 10)) == 0x531)) ? -1 : 1;
    int nz = oz + si;
    int nx = obj->x, ny = obj->y;
    if(oz == 0 && nz == 1)
      { nx = ((obj->x >> 2) & 0xF8) + (obj->x & 7); ny = ((obj->y >> 2) & 0xF8) + (obj->y & 7); }
    else if(oz == 1 && nz == 0)
      {
       nx = ((obj->x << 2) & 0x3E0) + (obj->x & 7) + ((obj->quality & 1) ? 8 : 0) + ((obj->quality & 2) ? 16 : 0);
       ny = ((obj->y << 2) & 0x3E0) + (obj->y & 7) + ((obj->quality & 4) ? 8 : 0) + ((obj->quality & 8) ? 16 : 0);
      }
    bool refresh = nz == 0 || nz == 5 || (nz == 1 && si == 1) || (nz == 4 && si == -1);
    // [U6 orig] plan 109i-42 §99: both directions may resurrect inside 0x183B2; an up walk leaves word level FFFF.
    bridge->tele_ladder_avatar = true;
    unsigned generation = bridge->generation();
    bool done = bridge->teleport_wrapper(2, nx, ny, nz, obj->x, obj->y, refresh, si, obj->quality);
    if(generation != bridge->generation()) return true;
    bridge->tele_ladder_avatar = false;
    if(!bridge->active()) return true;
    if(done || bridge->tele_started)
      {
       party->u6_music_377c8(); // [U6 orig] 0x1886F 0x377C8
       return true;
      }
   }

 if(obj->frame_n == 0) // DOWN
   {
    if(obj->z == 0)//handle the transition from the surface to the first dungeon level
      {
       x = (obj->x & 0x07) | (obj->x >> 2 & 0xF8);
       y = (obj->y & 0x07) | (obj->y >> 2 & 0xF8);
      }
    z = obj->z + 1;
   }
 else //UP
   {
    if(obj->z == 1)//we use obj->quality to tell us which surface chunk to come up in.
      {
       x = obj->x / 8 * 8 * 4 + ((obj->quality & 0x03) * 8) + (obj->x - obj->x / 8 * 8);
       y = obj->y / 8 * 8 * 4 + ((obj->quality >> 2 & 0x03) * 8) + (obj->y - obj->y / 8 * 8);
      }
    z = obj->z - 1;
   }

 // [U6 orig] level change 0x186DE:8: party-mode reset 0x2B1AC only while in combat (0x186ED), then the centre = the
 // ladder's square (0x18724/0x1873B), then the gathering 0x183B2 with its dismounting (plan 109i-41a)
 if(party->is_in_combat_mode())
   party->u6_party_mode_reset();
 game->get_map_window()->u6_centre_override(true, obj->x, obj->y);
 if(!party->dismount_from_horses()) return true;

 MapCoord ladder(obj->x, obj->y, obj->z), destination(x, y, z);
 party->walk(&ladder, &destination, 100, true);
 // [U6 orig] plan 109 §497: without the shadow list 0x186DE's 0x39255 (Player::u6_level_change_unshadowed) decides the wind
 if(z != 0 && z != 5 && U6ObjListBridge::get()->active())
     game->get_weather()->set_wind_dir(NUVIE_DIR_NONE);
 return true;
}


// [U6 orig] 0x35482: frame 0 opens without a destination query; all other frames close, retaining frame bit 0.
bool U6UseCode::use_passthrough(Obj *obj, UseCodeEvent ev)
{
 bool print = (items.actor_ref == player->get_actor());
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bool active = bridge->active();
 int msg = bridge->passthrough_use(obj);
 if(active && msg < 0) return true; // preserve a failed active prefix; never fall back to a different movement
 if(msg < 0)
 {
    int f = obj->frame_n, x = obj->x, y = obj->y;
    bool opening = f == 0;
    if(obj->obj_n == OBJ_U6_V_PASSTHROUGH) y += opening ? -1 : 1;
    else x += opening ? -1 : 1;
    int z = player->get_actor()->get_z(), mask = z == 0 ? 0x3FF : 0xFF;
    int first = opening ? -1 : obj_manager->u6_first_record(x,y,z);
    if(!opening && first != -1 && first < 0x100) msg = 0x27A4;
    else
    {
        obj_manager->moveto_map(obj,MapCoord(x & mask,y & mask,z));
        obj->frame_n = opening ? 2 : f & 1;
        msg = opening ? 0x27E0 : 0x27F8;
    }
 }
 if(print)
    scroll->display_string(msg == 0x27E0 ? "\nOpen the passthrough.\n" :
                           msg == 0x27F8 ? "\nClose the passthrough.\n" : "\nNot now!\n");
 return true;
}

// for use with levers and switches, target_obj_n is either OBJ_U6_PORTCULLIS or OBJ_U6_ELECTRIC_FIELD
bool U6UseCode::use_switch(Obj *obj, UseCodeEvent ev)
{
 Obj *doorway_obj;
 Obj *portc_obj;
 U6LList *obj_list;
 U6Link *link;
 uint16 target_obj_n = 0;
 const char *message = NULL;
 const char *fail_message = NULL;
 bool success = false;
 bool print = (items.actor_ref == player->get_actor());

 if(obj->obj_n == OBJ_U6_LEVER)
 {
     target_obj_n = OBJ_U6_PORTCULLIS;
     message = "\nSwitch the lever, you hear a noise.\n";
     fail_message = "\nSwitch the lever, strange, nothing happened.\n";
 }
 else if(obj->obj_n == OBJ_U6_SWITCH)
 {
     if(obj->quality == 113 && obj->x == 139 && obj->y == 0 && obj->z == 1) // hack for Covetous
     {
         doorway_obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_DOORWAY, 0, 0, 160, 3, 1);
         if(doorway_obj)
         {
             doorway_obj->quality = 113;
             // [U6 orig] nuvie's own data repair (the original's doorway keeps quality 0): the shadow model follows it
             // when the doorway has a record (plan 105)
             U6ObjListBridge *br = U6ObjListBridge::get();
             if(br->active())
             {
                 if(br->obj_record(doorway_obj) >= 0) br->mirror_quality(-1, doorway_obj, 113);
                 else br->stop("switch: the repaired Covetous doorway has no record");
             }
         }
     }
     target_obj_n = OBJ_U6_ELECTRIC_FIELD;
     message = "\nOperate the switch, you hear a noise.\n";
     fail_message = "\nOperate the switch, strange, nothing happened.\n";
 }

 // [U6 orig] 0x33B09 / 0x33D02 with the shadow list (plan 105): the doorways of this quality among the current level's
 // map records in memory, the portcullis frame from the doorway's frame bit 1, the lever stopping at a doorway an actor
 // stands in, the original's messages. Without it nuvie's rules below (all doorways of the level, its own frames).
 if(obj->obj_n == OBJ_U6_LEVER || obj->obj_n == OBJ_U6_SWITCH)
 {
     int res = U6ObjListBridge::get()->use_switch(obj, obj->obj_n == OBJ_U6_LEVER);
     if(res >= 0)
     {
         if(print)
         {
             scroll->display_string(obj->obj_n == OBJ_U6_LEVER ? "\nSwitch the lever, " : "\nOperate the switch, ");
             scroll->display_string(res == U6Switch::NOISE ? "you hear a noise.\n"
                                    : res == U6Switch::CANT_CLOSE ? "can't close the portcullis.\n" : "strange, nothing happened.\n");
         }
         return true;
     }
 }

 doorway_obj = obj_manager->find_obj(obj->z, OBJ_U6_DOORWAY, obj->quality);
 for(;doorway_obj != NULL;doorway_obj = obj_manager->find_next_obj(obj->z, doorway_obj))
   {
    obj_list = obj_manager->get_obj_list(doorway_obj->x,doorway_obj->y,doorway_obj->z);

    for(portc_obj=NULL,link=obj_list->start();link != NULL;link=link->next) // find existing portcullis.
     {
      if(((Obj *)link->data)->obj_n == target_obj_n)
        {
         portc_obj = (Obj *)link->data;
         break;
        }
     }
    success = true;

    if(portc_obj == NULL) //no barrier object, so lets create one.
     {
      portc_obj = obj_manager->copy_obj(doorway_obj);
      portc_obj->obj_n = target_obj_n;
      portc_obj->quality = 0;
      if(target_obj_n == OBJ_U6_PORTCULLIS)
        {
         if(portc_obj->frame_n == 9) //FIX Hack for cream buildings might need one for virt wall.
           portc_obj->frame_n = 1;
        }
      else
         portc_obj->frame_n = 0;

      obj_manager->add_obj(portc_obj,true);
     }
    else //delete barrier object.
     {
      U6ObjListBridge::get()->hook_unsupported("switch barrier (direct list removal)");
      obj_list->remove(portc_obj);
      delete_obj(portc_obj);
     }
   }

 toggle_frame(obj);
 if(print)
   scroll->display_string(success ? message : fail_message);
 return true;
}


/* USE: light or douse various fire objects (toggling their frame number)
 */
/* [U6 orig] plan 109i-42 §219s: 0x35EAB - "\n%s\n" with ds:0DF2 ("Not usable") from a type's handler (the brazier with
 * frame & 2), after the command's range tests; the command then charges 5 (0x35F2C) */
bool U6UseCode::u6_not_usable_late(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_USE)
        scroll->display_string("\nNot usable\n");
    return true;
}

bool U6UseCode::use_firedevice(Obj *obj, UseCodeEvent ev)
{
    if(obj->obj_n == OBJ_U6_BRAZIER && obj->frame_n == 2)
        return(true); // holy flames can't be doused
    if(obj->obj_n == OBJ_U6_FIREPLACE)
    {
        if(obj->frame_n == 1 || obj->frame_n == 3)
        {
            use_firedevice_message(obj,false);
            obj->frame_n--;
        }
        else
        {
            use_firedevice_message(obj,true);
            obj->frame_n++;
        }
    }
    else
    {
        toggle_frame(obj);
        use_firedevice_message(obj,(bool)obj->frame_n);
    }
    return(true);
}


/* SEARCH: discover and open door
 * USE: open or close door
 */
bool U6UseCode::use_secret_door(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_USE)
    {
        // [U6 orig] plan 106: Use's "Not now!" (0x35A80-0x35A99: the square's first record is not 0x14E), then 0x3298A:
        // an odd frame becomes frame & 2, an even one frame | 1
        if(items.actor_ref == player->get_actor() && obj->is_on_map() && U6ObjListBridge::get()->use_blocked(obj) == 1)
        {
            scroll->display_string("\nNot now!\n");
            return(true);
        }
        if(obj->frame_n & 1)
            obj->frame_n &= 2;
        else
            obj->frame_n |= 1;
        return(true);
    }
    else if(ev == USE_EVENT_SEARCH)
    {
        scroll->display_string("a secret door");
        if(obj->frame_n == 0 || obj->frame_n == 2)
            obj->frame_n++;
        return(true);
    }
    return(true);
}


/* Use: Open/close container. If container is open, Search.
 * Search: Dump container contents.
 */
bool U6UseCode::use_container(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_USE)
    {
        uint16 t = obj->obj_n;
        if(t == OBJ_U6_SHIP || t == OBJ_U6_SKIFF || items.actor_ref != player->get_actor())
            return use_container_nuvie(obj);
        bool view = Game::get_game()->doubleclick_opens_containers();
        if(t == OBJ_U6_CHEST)
        {
            // [U6 orig] 0x35D05: a chest in a container / inventory is "Not usable" (nuvie's container view stays, with no
            // trap); on the map 0x3224C(r, 0, 0, 0)
            if(!obj->is_on_map())
            {
                if(view) game->get_view_manager()->open_container_view(obj);
                else scroll->display_string("\nNot usable\n");
                return true;
            }
            scroll->display_string("\n");                   // 0x17A13(10)
            U6Lockable::Result r = U6Lockable::chest(obj->frame_n, 0, 0, 0);
            int trapped = r.trap ? u6_trap(obj) : 0;
            if(trapped < 0) return true;
            if(r.msg != U6Lockable::MSG_OPENED || !trapped)
                scroll->display_string(U6Lockable::text(r.msg));
            obj->frame_n = r.frame;
            if(r.search)
            {
                if(view) game->get_view_manager()->open_container_view(obj);
                else u6_search_any(obj, obj->x, obj->y);      // 0x30031(r, X(r), Y(r))
            }
            return true;
        }
        if(t == OBJ_U6_CRATE || t == OBJ_U6_BARREL)
        {
            return u6_use_crate(obj,obj->is_on_map(),obj->x,obj->y);
        }
        // [U6 orig] the other containers (bags, furniture, corpses, creatures) are not in Use's table (0x2F86E / cs:6467):
        // "Not usable" (a corpse is searched by Look); nuvie's container view stays as an option
        if(view && t != OBJ_U6_DEER && t != OBJ_U6_STONE_LION)
            game->get_view_manager()->open_container_view(obj);
        else
            scroll->display_string("\nNot usable\n");
        return true;
    }
    else if(ev == USE_EVENT_SEARCH) // search message already printed
    {
        return(UseCode::search_container(obj));
//        if(obj->container && obj->container->end())
//        {
//            new TimedContainerSearch(obj);
//            return(true);
//        }
    }
    else if(ev == USE_EVENT_GET)
    {
    	if(is_chest(obj) && obj->frame_n == 0) //open chest
    		obj->frame_n = 1; //close the chest
    	return true;
    }
    return(false);
}

/* Legacy extension API: ships and explicit other-actor container Use. Player crates use 0x35C73. */
bool U6UseCode::use_container_nuvie(Obj *obj)
{
    bool active = U6ObjListBridge::get()->active();
    if(is_locked_chest(obj) || is_magically_locked_chest(obj))
    {
        if(is_locked_chest(obj) && obj->quality != 0)
        {
            Obj *key_obj = player->get_actor()->inventory_get_object(OBJ_U6_KEY, obj->quality);
            if(key_obj != NULL) // we have the key for this chest so lets unlock it.
            {
                unlock_chest(obj);
                scroll->display_string("\nunlocked\n");
                return true;
            }
        }

        scroll->display_string("\nNo effect\n");
        return true;
    }
    if((obj->obj_n == OBJ_U6_CHEST && !obj->is_in_inventory()) || obj->obj_n == OBJ_U6_CRATE || obj->obj_n == OBJ_U6_BARREL)
        toggle_frame(obj); //open / close object
    if(obj->frame_n == 0 || (obj->obj_n != OBJ_U6_CHEST && obj->obj_n != OBJ_U6_CRATE && obj->obj_n != OBJ_U6_BARREL)
       || (obj->obj_n == OBJ_U6_CHEST && obj->frame_n < 2 && obj->is_in_inventory()))
    {
        process_effects(obj, items.actor_ref); //run any effects that might be stored in this container. Eg Poison explosion.

        if(Game::get_game()->doubleclick_opens_containers() && obj->obj_n != OBJ_U6_DEER
           && obj->obj_n != OBJ_U6_SHIP && obj->obj_n != OBJ_U6_STONE_LION) // just search for these
        {
        	game->get_view_manager()->open_container_view(obj);
        }
        else if(obj->is_in_inventory())
        {
        	scroll->display_string("\nNot usable\n");
        	return true;
        }
        else if(u6_search(obj, obj->x, obj->y) < 0 && !active) // initial active failures cannot use native search
        {
        	scroll->display_string("\nSearching here, you find ");
        	bool found_objects = search_obj(obj, items.actor_ref);
        	scroll->display_string(found_objects ? ".\n" : "nothing.\n");
        }
    }
    return(true);
}

/* [U6 orig] 0x30031 through the shadow list (plan 105), else nuvie's old search */
void U6UseCode::u6_search_any(Obj *obj, uint16 x, uint16 y)
{
    bool active = U6ObjListBridge::get()->active();
    if(u6_search(obj, x, y) < 0 && !active)
    {
        scroll->display_string("\nSearching here, you find ");
        bool found_objects = search_obj(obj, items.actor_ref);
        scroll->display_string(found_objects ? ".\n" : "nothing.\n");
    }
}

/* Use rune to free shrine */
bool U6UseCode::use_rune(Obj *obj, UseCodeEvent ev)
{
 scroll->cancel_input_request();
 if(ev == USE_EVENT_USE)
 {
    scroll->display_string("Mantra: ");
    scroll->set_input_mode(true, NULL, true);
    scroll->set_input_keyboard_only();
    scroll->set_input_max_length(4);
    scroll->request_input(this, obj);
    return false;
 }
 if(ev == USE_EVENT_MESSAGE && items.string_ref)
 {
    scroll->display_string("\n");
    int spoken = scroll->was_input_escaped() ? -1 : U6Rune::mantra_index(*items.string_ref);
    int rune = obj->obj_n - OBJ_U6_RUNE_HONESTY;
    U6ObjListBridge *b=U6ObjListBridge::get();
    if(b->effects_frame_refused()) return true;
    const unsigned gen=b->generation(); const bool active=b->active();
    int result = b->rune_use(obj, spoken);
    if(b->effects_frame_refused() || gen!=b->generation() || (active && !b->active()))
    {
        b->effects_note_refused();
        return true; // an active bridge failure is not an inactive compatibility request
    }
    if(result < 0)
    {
        // Compatibility path: engine object order; the active bridge uses the original shared iterator.
        result = U6Rune::WRONG;
        if(rune >= 0 && rune < 8 && spoken == rune)
        {
            result = U6Rune::NONE;
            MapCoord p = player->get_actor()->get_location();
            for(int dx = -1; dx <= 1; ++dx) for(int dy = -1; dy <= 1; ++dy)
            {
                if(dx == 0 && dy == 0) continue;
                Obj *stone = obj_manager->get_obj_of_type_from_location(OBJ_U6_MOONSTONE, p.x + dx, p.y + dy, p.z);
                if(!stone || stone->frame_n != rune) continue;
                Obj *field = obj_manager->get_obj_of_type_from_location(OBJ_U6_FORCE_FIELD, p.x + dx, p.y + dy, p.z);
                if(field) { obj_manager->unlink_from_engine(field); delete_obj(field); }
                remove_gargoyle_egg(stone->x, stone->y, stone->z);
                result = U6Rune::DONE;
                break;
            }
        }
    }
    if(result == U6Rune::DONE)
    {
        game->get_sound_manager()->playSfx(NUVIE_SFX_CASTING_MAGIC_P1, SFX_PLAY_ASYNC);
        // A disabled output also returns false; refusal has its own boundary state.
        if(b->effects_frame_refused() || gen!=b->generation() || (active && !b->active())) { b->effects_note_refused(); return true; }
        game->get_sound_manager()->playSfx(NUVIE_SFX_CASTING_MAGIC_P2, SFX_PLAY_SYNC);
        if(b->effects_frame_refused() || gen!=b->generation() || (active && !b->active())) { b->effects_note_refused(); return true; }
        // [U6 orig] 343A5 -> 21145 precedes Done at 343B3. Keep the applied list prefix on refusal.
        XorEffect *xor_effect=new XorEffect(2*(4000+10000)*259/3000,true); // plan 126 3-A: a step of 0x3B956 is 129.5 instructions, 3000 a ms
        bool completed=(new AsyncEffect(xor_effect))->run_checked(*xor_effect);
        if(getenv("U6_SELFTEST")) fprintf(stderr,"SELFTEST RUNE xor-completed=%d\n",completed);
        if(!completed) return true;
    }
    if(getenv("U6_SELFTEST")) fprintf(stderr,"SELFTEST RUNE terminal-message=%d\n",result);
    scroll->display_string(result == U6Rune::WRONG ? "\nWrong mantra!\n" : result == U6Rune::DONE ? "\nDone\n" : "\nNo effect\n");
    scroll->command_prompt(); // [U6 orig] plan 123: the prompt's own line break (0x14618)
 }
 return true;
}

void U6UseCode::remove_gargoyle_egg(uint16 x, uint16 y, uint8 z)
{
    std::list<Egg *> *eggs = game->get_egg_manager()->get_egg_list();
    for(std::list<Egg *>::iterator it = eggs->begin(); it != eggs->end();)
    {
        Obj *egg = (*it++)->obj;
        if(abs(int(x) - int(egg->x)) > 20 || abs(int(y) - int(egg->y)) > 20 || z != egg->z) continue;
        U6Link *first = egg->container ? egg->container->start() : NULL; // (the chain's first child: S1a)
        if(!first) continue; // objw[-1] is not available to the compatibility path
        Obj *child = (Obj *)first->data;
        if(child->obj_n != OBJ_U6_GARGOYLE && child->obj_n != OBJ_U6_WINGED_GARGOYLE) continue;
        // First direct child qualifies; then all direct children, followed by the egg.
        while(egg->container && egg->container->start())
        {
            child = (Obj *)egg->container->start()->data;
            obj_manager->unlink_from_engine(child);
            delete_obj(child);
        }
        obj_manager->unlink_from_engine(egg); // ObjManager also removes its EggManager entry
        delete_obj(egg);
    }
}

bool U6UseCode::use_vortex_cube(Obj *obj, UseCodeEvent ev)
{
 if(ev == USE_EVENT_SEARCH)
    return UseCode::search_container(obj);
 // [U6 orig] 0x3563C:31-35 continues after the swirl, message and key wait (U6SwirlEffect) with the ending.
 // Must come before the Codex search: the Codex is already gone at this point.
 if(ev == USE_EVENT_MESSAGE)
 {
    if(items.msg_ref && *items.msg_ref == MESG_EFFECT_COMPLETE)
    {
       U6ObjListBridge::get()->code_run(U6RefCode::H_EXEC); // plan 113s S3c-1: 0x116CE
       game->get_map_window()->Hide();
       game->get_scroll()->Hide();
       game->get_background()->Hide();
       game->get_command_bar()->Hide();
       game->get_event()->close_gumps();
       if(game->get_view_manager()->get_current_view())
           game->get_view_manager()->get_current_view()->Hide();

       game->get_script()->play_cutscene("/ending.lua");
       game->quit();
    }
    return true;
 }

 if(ev != USE_EVENT_USE) return false;
 MapCoord centre = player->get_actor()->get_location();
 Obj *codex = obj_manager->get_obj_of_type_from_location(OBJ_U6_CODEX, 0x39B, 0x353, 0);
 bool near = codex && U6Combat::s16(centre.x - 5) <= 0x39B && U6Combat::s16(centre.x + 5) >= 0x39B
                   && U6Combat::s16(centre.y - 5) <= 0x353 && U6Combat::s16(centre.y + 5) >= 0x353;
 // Keep the explicitly enabled container UI policy separate from the original Use algorithm.
 if(Game::get_game()->doubleclick_opens_containers() && (obj->is_in_inventory() || !near))
 {
    game->get_view_manager()->open_container_view(obj);
    return true;
 }
 // [U6 orig] Use wrapper 0x35EF8: Armageddon prevents invoking 0x3563C.
 if(game->is_armageddon()) { scroll->display_string("\nNo effect\n"); return true; }
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bool was_active = bridge->active();
 int result = bridge->vortex_use(obj, &codex, false);
 if(result < 0 && was_active) { scroll->display_string("\nNo effect\n"); return true; }
 if(result < 0)
 {
    unsigned frames = 0;
    bool bad_frame = false;
    // 0x19D00 / 0x19D59: direct children, not descendants; their type is deliberately not checked.
    for(U6Link *link = obj->container ? obj->container->end() : NULL; link; link = link->prev)
    {
        Obj *child = (Obj *)link->data;
        if(child->frame_n > 8) bad_frame = true;
        else if(child->frame_n < 8) frames |= 1U << child->frame_n;
    }
    result = !bad_frame && frames == 0xFF && near
          && obj_manager->get_obj_of_type_from_location(OBJ_U6_BRITANNIAN_LENS, 0x399, 0x353, 0)
          && obj_manager->get_obj_of_type_from_location(OBJ_U6_GARGOYLE_LENS, 0x39D, 0x353, 0) ? 1 : 0;
    if(result == 1)
    {
        SDL_Surface *captured = game->get_map_window()->get_sdl_surface();
        if(!captured) return true;
        obj_manager->unlink_from_engine(codex);
        delete_obj(codex);
        game->get_event()->u6_focus2_erase(0); // [U6 orig] plan 109 S14b-3: 0x3945E (0x16125(0), 0492 = 0) inside the Use
        new U6SwirlEffect(obj, captured);
        return false;
    }
 }
 else if(result == 1)
 {
    // Capture the Codex while it is still present. Do not start a timer/pause/overlay before commit succeeds.
    SDL_Surface *captured = game->get_map_window()->get_sdl_surface();
    if(!captured) return true;
    if(bridge->vortex_use(obj, &codex, true) == 1)
    {
        game->get_event()->u6_focus2_erase(0); // [U6 orig] plan 109 S14b-3: 0x3945E inside the Use
        new U6SwirlEffect(obj, captured);
        return false;
    }
    SDL_FreeSurface(captured);
 }
 scroll->display_string("\nNo effect\n");
 return true;
}


/* Use bell or pull-chain, ring and animate nearby bell.
 */
bool U6UseCode::use_bell(Obj *obj, UseCodeEvent ev)
{
    Obj *bell = NULL;
    if(ev != USE_EVENT_USE)
        return(false);
    if(U6ObjListBridge::get()->active()) // [U6 orig] plan 120: 0x32A1D - whichever of the two is used, no bell is looked for
    {
        if(U6ObjListBridge::get()->bell())
        {
            if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST bell sound\n");
            Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_BELL); // 0x32AAD
        }
        return(true);
    }
    if(obj->obj_n == OBJ_U6_BELL)
        bell = obj;
    else
        bell = bell_find(obj);
    if(bell)
    {
        obj_manager->animate_forwards(bell, 2);
    }
    Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_BELL);

    return(true);
}


/* Find bell near its pull-chain.
 */
Obj *U6UseCode::bell_find(Obj *chain_obj)
{
    Obj *bell = NULL;
    for(uint16 x = chain_obj->x-8; x <= chain_obj->x+8; x++)
        for(uint16 y = chain_obj->y-8; y <= chain_obj->y+8 && !bell; y++)
            bell = obj_manager->get_obj_of_type_from_location(OBJ_U6_BELL, x, y, chain_obj->z);
    return(bell);
}


// [U6 orig] 0x3525F: ordinary object probe, perimeter search, temporary eggs and immediate original hatching.
bool U6UseCode::use_silver_horn(Obj *obj, UseCodeEvent ev)
{
 if(ev != USE_EVENT_USE) return false;
 int result = game->get_egg_manager()->u6_silver_horn();
 if(result == 0) scroll->display_string("\nNot now!\n");
 else if(result == 1) scroll->display_string("\nNone generated!\n");
 else if(result == 2) scroll->display_string("\nSilver snakes are generated!\n");
 return true;
}

//cranks control drawbridges.
bool U6UseCode::use_crank(Obj *obj, UseCodeEvent ev)
{
 U6ObjListBridge *shadow = U6ObjListBridge::get();
 if(shadow->active())
 {
	Obj *bridge = NULL;
	int found = shadow->crank_find(obj,&bridge);
	if(found < 0) return true;
	if(found == 0)
	{
		scroll->display_string("\nNo correspondent drawbridge\n");
		return true;
	}
	TileManager *tiles = game->get_tile_manager();
	int flag = bridge->frame_n == 3 ? 2 : 1;
	// [U6 orig] 0x339CD: tile animation flags, then twenty refresh calls BEFORE changing the bridge.
	tiles->u6_set_anim_flag(flag,0x3F1); tiles->u6_set_anim_flag(flag,0x3FC);
	// [U6 orig] plan 119: each is 0x12C6C (0x33A76) - the idle pass, the frame, the ambient sound and its wait for the clock tick
	const unsigned generation = shadow->generation();
	bool alive = true;
	for(int i = 0; i < 20 && alive; ++i)
	{
		alive = shadow->spell_effects(3, "crank") && shadow->active() && shadow->generation() == generation;
		if(getenv("U6_OBJLIST_TRACE"))
			fprintf(stderr, "U6OBJLIST crank frame %d: 3f1 %x 3fc %x\n", i, tiles->get_tile(0x3F1)->tile_num, tiles->get_tile(0x3FC)->tile_num);
		game->get_sound_manager()->update();
	}
	int result = alive ? shadow->drawbridge_toggle(bridge) : -1;
	if(result == 1 || result == 2) shadow->spell_effects(0, "drawbridge"); // [U6 orig] plan 119: 0x33771 / 0x339B9 0x18F86
	static const char *messages[] = { "\nStrange, nothing happened.\n", "\nClose the drawbridge.\n",
		"\nOpen the drawbridge.\n", "\nCan't close the drawbridge.\n", "\nCan't open the drawbridge.\n" };
	if(result >= 0 && result <= 4) scroll->display_string(messages[result]);
	tiles->u6_set_anim_flag(0,0x3F1); tiles->u6_set_anim_flag(0,0x3FC);
	return true; // a refused active operation never falls through to compatibility changes
 }
 // Initially inactive compatibility keeps nuvie's local search; no original list-order/quality claim here.
 uint16 x,y;
 uint8 level;
 uint16 b_width;
 bool bridge_open;
 Obj *start_obj;

 start_obj = drawbridge_find(obj);

 if(!start_obj)
 {
	scroll->display_string("\nNo correspondent drawbridge\n");
	return true;
 }

 if(start_obj->frame_n == 3) // bridge open
    bridge_open = true;
 else
    bridge_open = false;

 x = start_obj->x;
 y = start_obj->y;
 level = start_obj->z;
 if(!drawbridge_remove(x, y, level, &b_width))
 {
	scroll->display_string("\nNo effect\n");
	return true;
 }

 // find and animate chain
 if(!(start_obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_CHAIN, obj->x+1, obj->y, obj->z)))
   start_obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_CHAIN, obj->x-1, obj->y, obj->z);
 if(start_obj)
   obj_manager->animate_forwards(start_obj, 3);

 if(bridge_open)
 {
   obj_manager->animate_backwards(obj, 3); // animate crank
   drawbridge_close(x, y, level, b_width);
 }
 else
 {
   obj_manager->animate_forwards(obj, 3);
   drawbridge_open(x, y, level, b_width);
 }

 return true;
}

Obj *U6UseCode::drawbridge_find(Obj *crank_obj)
{
 uint16 i,j;
 Obj *start_obj, *tmp_obj;

 for(i=0;i<6;i++) // search on right side of crank.
  {
   start_obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_DRAWBRIDGE, crank_obj->x+1, crank_obj->y+i,  crank_obj->z);
   if(start_obj != NULL) // this means we are using the left crank.
     return start_obj;
  }

 for(i=0;i<6;i++) // search on left side of crank.
  {
   tmp_obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_DRAWBRIDGE, crank_obj->x-1, crank_obj->y+i,  crank_obj->z);

   if(tmp_obj != NULL) // this means we are using the right crank.
     {
      //find the start of the drawbridge on the left.
      // we do this by searching to the left of the crank till we hit the crank on the otherside.
      // we then move right 1 tile and down 'i' tiles to the start object. :)
      for(j=1; j < crank_obj->x; j++)
        {
         tmp_obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_CRANK, crank_obj->x-j, crank_obj->y,  crank_obj->z);
         if(tmp_obj && tmp_obj->obj_n == OBJ_U6_CRANK)
           {
            start_obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_DRAWBRIDGE, tmp_obj->x+1, tmp_obj->y+i,  tmp_obj->z);
            return start_obj;
           }
        }
     }
  }

 return NULL;
}

void U6UseCode::drawbridge_open(uint16 x, uint16 y, uint8 level, uint16 b_width)
{
 uint16 i,j;
 Obj *obj;

 y++;

 for(i=0;;i++)
  {
   obj = new_obj(OBJ_U6_DRAWBRIDGE,3,x,y+i,level); //left side chain
   obj_manager->add_obj(obj,true);

   obj = new_obj(OBJ_U6_DRAWBRIDGE,5,x+b_width-1,y+i,level); //right side chain
   obj_manager->add_obj(obj,true);

   for(j=0;j<b_width-2;j++)
    {
     obj = new_obj(OBJ_U6_DRAWBRIDGE,4,x+1+j,y+i,level);
     obj_manager->add_obj(obj,true);
    }

   if(map->is_passable(x,y+i+1,level)) //we extend the drawbridge until we hit a passable tile.
    break;
  }

 i++;

 for(j=0;j<b_width-2;j++) //middle bottom tiles
  {
   obj = new_obj(OBJ_U6_DRAWBRIDGE,1,x+1+j,y+i,level);
   obj_manager->add_obj(obj,true);
  }

 obj = new_obj(OBJ_U6_DRAWBRIDGE,0,x,y+i,level); //bottom left
 obj_manager->add_obj(obj,true);

 obj = new_obj(OBJ_U6_DRAWBRIDGE,2,x+b_width-1,y+i,level);  // bottom right
 obj_manager->add_obj(obj,true);

 scroll->display_string("\nOpen the drawbridge.\n");

 return;
}

void U6UseCode::drawbridge_close(uint16 x, uint16 y, uint8 level, uint16 b_width)
{
 uint16 i;
 Obj *obj;

 y--;

 obj = new_obj(OBJ_U6_DRAWBRIDGE,6,x-1,y,level);  //left side
 obj_manager->add_obj(obj,true);

 obj = new_obj(OBJ_U6_DRAWBRIDGE,8,x+b_width-1,y,level);  //right side
 obj_manager->add_obj(obj,true);

 for(i=0;i<b_width-1;i++)
  {
   obj = new_obj(OBJ_U6_DRAWBRIDGE,7,x+i,y,level);  //middle
   obj_manager->add_obj(obj,true);
  }

 scroll->display_string("\nClose the drawbridge.\n");
}

/* GET: clear buried moonstone location
 *      (we never know if it is buried or just lying there)
 * USE: drop at user's current location, and update buried location 
 */
bool U6UseCode::use_moonstone(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_GET) 
    {
      Weather *weather = game->get_weather();
      // [U6 orig] cmd_get = ours 0x30F85 (Ghidra FUN_2f69_18f5): the buried-location words at
      // [U6 orig] ds:2C74 + frame*6 (objlist 0x1C1B, OBJLIST_OFFSET_U6_MOONSTONES) are cleared only in the
      // [U6 orig] success branch, after the "Not possible" and STR*20 weight checks and the inventory add.
      // nuvie calls GET usecode before the Lua weight check (Event::perform_get, drag paths), so skip the
      // clear when the pickup is going to fail on weight; the caller then prints "The total is too heavy."
      if(items.actor_ref && !items.actor_ref->can_carry_weight(obj))
        return true;
      weather->set_moonstone(obj->frame_n,MapCoord(0,0,0)) ;
      weather->update_moongates();
      return true;
    } else if(ev == USE_EVENT_USE)
    {
		Weather *weather = game->get_weather();
		MapCoord loc=Game::get_game()->get_player()->get_actor()->get_location();
		Tile *map_tile = map->get_tile(loc.x,loc.y,loc.z,true); // [U6 orig] 0x18C09 reads the raw terrain byte

		if(!U6Moonstone::terrain(map_tile->tile_num))
		{
			scroll->display_string("Cannot be buried here!\n");
			return true;
		}

		// [U6 orig] 0x32AB5: table, stone relocation, same-square selected actor relocation. The shadow
		// replays both moves; moveto_map's unlink also handles an equipped stone without a second unready.
		U6ObjListBridge *bridge = U6ObjListBridge::get();
		Actor *actor = player->get_actor();
		bool mirrored = bridge->moonstone_bury_begin(obj, actor);
		scroll->display_string("buried.\n");
		weather->set_moonstone(obj->frame_n,loc);
		game->get_view_manager()->u6_cache_count_member(); // [U6 orig] plan 109 §513 C1a: 0x32B78 0x1D998(roster[04B3]) before the moves

		obj_manager->moveto_map(obj, loc);
		actor->set_movement_flags(actor->get_movement_flags() & 0xF7); // [U6 orig] 0x1B578; aboard the vehicle's record (plan 129)
		if(mirrored) bridge->moonstone_bury_end(obj, actor);
		// [U6 orig] 0x32BA4: inventory redraw only; gates wait for the normal cache / hour update.
		game->get_view_manager()->u6_redraw_1df45(); // plan 109 §513 2b-3: that redraw (04C0 0x92 -> 0x1DF45)
		return true;
    }
  return false;
}

/* USE: select location on ground to bury orb; when location is passed, open
 *      a red moongate to a new location
 */
bool U6UseCode::use_orb(Obj *obj, UseCodeEvent ev)
{
 // [U6 orig] 0x35DFD tests the used record's direct contained bits, including a chest on the map.
 uint8 loc = obj->get_engine_loc();
 if(loc != OBJ_LOC_CONT && loc != OBJ_LOC_INV && loc != OBJ_LOC_READIED)
 {
	scroll->display_string("\nNot usable\n");
	return true;
 }
 Actor *selected = player->get_actor();
 Actor *lord_british = actor_manager->get_actor(U6_LORD_BRITISH_ACTOR_NUM);
 if(!(lord_british->get_talk_flags() & U6_LORD_BRITISH_ORB_CHECK_FLAG))
 {
	scroll->display_string("\nYou can't figure out how to use it.\n");
	return true;
 }
 MapCoord *target = items.mapcoord_ref;
 bool inventory_target = items.obj_ref && !items.obj_ref->is_on_map();
 if(ev != USE_EVENT_INPUT_CANCEL && !target && !inventory_target)
 {
	game->get_event()->get_target(selected->get_location(), "Where: ");
	game->get_event()->request_input(this, obj);
	return false;
 }
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bool active = bridge->active();
 // 0x17099's inventory selection writes y=-1, x=panel slot+1. A normal centre's y proves it out of range.
 // The engine callback does not retain that panel ordinal: refuse the ambiguous map-edge case before mutation.
 if(ev != USE_EVENT_INPUT_CANCEL && !target && inventory_target)
 {
	if(selected->get_y() < 2 && active) bridge->stop("orb: inventory target ordinal unavailable at map edge");
	scroll->display_string("Failed\n");
	return true;
 }
 // [U6 orig] ESC/Space set BOTH target words to -1; helper 0x34E19 ignores input AX.
 int x = ev == USE_EVENT_INPUT_CANCEL ? -1 : target->x;
 int y = ev == USE_EVENT_INPUT_CANCEL ? -1 : target->y;
 // [U6 orig] plan 109 §513 W6-1b-6b-2b-2: 0xA9 reaches the helper without 0x16399 - B6AF / B6B1 as they are (signed)
 if(ev == USE_EVENT_INPUT_CANCEL && game->get_event()->u6_use_stale)
 {
	x = game->get_event()->u6_pick_x;
	y = game->get_event()->u6_pick_y;
 }
 int result = bridge->orb_gate(obj,x,y);
 if(result < 0 && active) return true; // a refused active command must not mutate through compatibility code
 if(result < 0)
 {
	// Initially inactive compatibility: original range/selector/type checks, without allocator order/status alias.
	result = U6Orb::FAILED;
	int cx = selected->get_x(), cy = selected->get_y(), z = selected->get_z();
	if(U6Orb::in_range(cx,cy,x,y))
	{
		Obj *gate = new_obj(OBJ_U6_RED_GATE,1,0,0,z);
		gate->qty = 0; gate->quality = U6Orb::selector(cx,cy,x,y) & 0xFF;
		gate->status = OBJ_STATUS_TEMPORARY;
		// [U6 orig] 0x34E19: can_move_to with ds:17B4 = 0 (only the walks 0x29046 / 0x291E0 set it; plan 109i-42 §114-k)
		if(U6Actor::u6_can_place(NULL,gate,x,y,z,false)
		   && !obj_manager->get_obj_of_type_from_location(0x12D,x,y,z)
		   && !obj_manager->get_obj_of_type_from_location(0x12E,x,y,z))
		{
			gate->x = x; gate->y = y; obj_manager->add_obj(gate,true); result = U6Orb::MADE;
		}
		else delete_obj(gate);
	}
 }
 if(result == U6Orb::MADE)
 {
	scroll->display_string("a red moon gate appears.\n");
	new VanishEffect(VANISH_WAIT); // display boundary; the object-list algorithm above follows the original
	if(active) bridge->spell_effects(2, "orb"); // [U6 orig] plan 119: 0x34F83 2A48 = 1, 0x18F86, 0x12C6C (after the old screen is kept)
	else game->get_map_window()->updateBlacking();
 }
 else scroll->display_string("Failed\n");
 return true;
}

// Compatibility removes every matching part at a cell, so check the same complete set before deleting anything.
static bool u6_drawbridge_children(ObjManager *objects, uint16 x, uint16 y, uint8 level)
{
 U6LList *list = objects->get_obj_list(x,y,level);
 for(U6Link *link = list ? list->start() : NULL; link; link = link->next)
 {
	Obj *o = (Obj *)link->data;
	if(o->obj_n == OBJ_U6_DRAWBRIDGE && o->container && o->container->start()) return true;
 }
 return false;
}

bool U6UseCode::drawbridge_remove(uint16 x, uint16 y, uint8 level, uint16 *bridge_width)
{
 uint16 w,h;

 // Initially inactive compatibility must not recursively lose a bridge part's contents on a retry.
 if(x > 0 && u6_drawbridge_children(obj_manager,x-1,y,level)) return false;
 uint32 mask = level == 0 ? 0x3FF : 0xFF;
 for(h=0,w=1; w!=0; ++h)
 {
	for(w=0;;++w)
	{
		if((uint32)x+w > mask || (uint32)y+h > mask) return false;
		Obj *o = obj_manager->get_obj_of_type_from_location(OBJ_U6_DRAWBRIDGE,x+w,y+h,level);
		if(!o) break;
		if(u6_drawbridge_children(obj_manager,x+w,y+h,level)) return false;
	}
 }
 //remove end of closed drawbridge.
 // if present.
 if(x > 0)
   obj_manager->remove_obj_type_from_location(OBJ_U6_DRAWBRIDGE,x-1,y,level);

 *bridge_width = 0;

 //remove the rest of the bridge.
 for(h=0,w=1;w != 0;h++)
  {
   for(w=0;;w++)
    {
     if(obj_manager->remove_obj_type_from_location(OBJ_U6_DRAWBRIDGE,x+w,y+h,level) == false)
       {
        if(w != 0)
          *bridge_width = w;
        break;
       }
    }
  }

 return true;
}

// USE: fishing pole. Attempt to catch a fish from an adjacent water square.
/* [U6 orig] plan 110c-2: the fishing pole 0x343D6. The actor is 0x2F698 (u6_use_actor), the square 0x2F6B8 / 0x2F6E1
 * (aboard the vehicle's). The scan reads the terrain (flags1 & 1) at NW three times, the square itself twice and SE three
 * times - both coordinates add the outer loop index (0x3441A-0x34427, an original defect kept). At the first water:
 * fished this hour (ds:2C6F) or random(0,4) != 0: "Didn't get a fish."; else strength * 20 < the load + 5: "Got it,
 * but can't carry it." (nothing made); else "Got it!", a fish 0x109 (quantity 1, flags 0x30: temporary) for the actor
 * (0x1A968) and 2C6F = 1. ds:2C6F is cleared by 0x13305 when the hour changes (here when the fishing sees another hour
 * than the last one) and saved at objlist 0x1C16. */
bool U6UseCode::use_fishing_pole(Obj *obj, UseCodeEvent ev)
{
 if(ev != USE_EVENT_USE)
    return(false);
 Actor *a = u6_use_actor();
 if(a == NULL)
    return true;
 u6_fish_hour_check();
 // [U6 orig] 0x343D6: the square is 0x2F6B8 / 0x2F6E1(a) - aboard record 0's (plan 109i-42 §214), else a's - on the
 // level ds:2C5A (the selected actor's)
 Actor *square = player->u6_aboard() ? actor_manager->get_actor(0) : a;
 MapCoord at(square->get_x(), square->get_y(), player->get_actor()->get_z());
 bool water = false;
 for(int si = 0; si < 3 && !water; si++)
   for(int j = 0; j < 3 && !water; j++)
     if(!(si == 1 && j == 1) && map->is_water(at.x + si - 1, at.y + si - 1, at.z, true))
       water = true;
 if(!water)
   scroll->display_string("\nYou need to stand next to water.\n");
 else if(u6_fished != 0 || U6ObjListBridge::code_rand() % 5 != 0)
   scroll->display_string("\nDidn't get a fish.\n");
 // [U6 orig] plan 109 §513 C1a: 343D6.c 24-25 - a catch first runs 0x1D998(a) (0x3445A), then the carry test
 else if((game->get_view_manager()->u6_cache_count(a), (sint16)(a->get_strength() * 20) < (sint16)((game->get_view_manager()->u6_cache_classic() ? game->get_view_manager()->u6_cache_load() : a->u6_inventory_load_int()) + 5)))
   scroll->display_string("\nGot it, but can't carry it.\n");
 else
   {
    scroll->display_string("\nGot it!\n");
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    int slot; bool shown;
    u6_inventory_view_state(slot, shown);
    if(bridge->fish_catch(a, slot, shown) == -2)
      {
       // [U6 orig] plan 109i-40d2b: the pool is empty - no fish, ds:2C6F still set (0x344A5)
       u6_fished = 1;
       game->get_view_manager()->update();
       game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x343D6's tail (04C0 0x92) -> 0x1DF45
       return true;
      }
    Obj *fish = new Obj();
    fish->obj_n = OBJ_U6_FISH;
    fish->qty = 1;
    a->inventory_add_object_nostack(fish);
    fish->status = (fish->status & ~OBJ_STATUS_OK_TO_TAKE) | OBJ_STATUS_TEMPORARY;
    u6_fished = 1;
    game->get_view_manager()->update();
    bridge->make_use_end(&fish, 1);
   }
 game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x343D6's tail - every message (04C0 0x92) -> 0x1DF45
 return true;
}

/* [U6 orig] 0x13867-0x138A7: when the hour ds:2C4D differs from the last one seen (ds:0369, 0xFF at start), 2C6F / 2C6E
 * are cleared unless it was the first time. Checked lazily at the fishing with the hours counted from the year. */
void U6UseCode::u6_fish_hour_check()
{
 GameClock *clock = game->get_clock();
 sint32 h = (((sint32)clock->get_year() * 13 + clock->get_month()) * 28 + clock->get_day()) * 24 + clock->get_hour();
 if(h != u6_fish_hours)
   {
    if(u6_fish_hours != -1)
       u6_fished = 0;
    u6_fish_hours = h;
   }
}

void U6UseCode::u6_fish_load(NuvieIO *objlist)
{
 objlist->seek(0x1C16);                                // [U6 orig] ds:2C6F in the saved block ds:2C4A
 u6_fished = objlist->read1();
 u6_fish_hours = -1;
}

void U6UseCode::u6_fish_save(NuvieIO *objlist)
{
 u6_fish_hour_check();
 objlist->seek(0x1C16);
 objlist->write1(u6_fished);
}

inline bool U6UseCode::use_find_water(uint16 *x, uint16 *y, uint8 *z)
{
 if(map->is_water(*x, *y-1, *z))  //UP
   {
    *y = *y - 1;
    return true;
   }
 if(map->is_water(*x+1, *y, *z)) //RIGHT
   {
    *x = *x + 1;
    return true;
   }
 if(map->is_water(*x, *y+1, *z)) //DOWN
   {
    *y = *y + 1;
    return true;
   }
 if(map->is_water(*x-1, *y, *z)) //LEFT
   {
    *x = *x - 1;
    return true;
   }

 return false;
}


/* Use shovel in one of 8 directions. If used in a dungeon level get a chance of
 * finding gold or a fountain (to make a wish).
 */
bool U6UseCode::use_shovel(Obj *obj, UseCodeEvent ev)
{
    Obj *dug_up_obj = NULL;
    Obj *ladder_obj;
    MapCoord from, dig_at, ladder;

    if(ev == USE_EVENT_INPUT_CANCEL)
    {
    	scroll->display_string("nowhere.\n");
    	return true;
    }

    if(!items.mapcoord_ref) // get direction (FIXME: should return relative dir)
    {
        if(!obj->is_readied())
        {
            scroll->display_string("\nNot readied.\n");
            return(true);
        }
        if(items.actor_ref == NULL) // happens when you use on a widget
        {
            scroll->display_string("nowhere.\n");
            return true;
        }
        Actor *parent = obj->get_actor_holding_obj();
        from = parent->get_location();

//        game->get_event()->useselect_mode(obj, "Direction: ");
        // [U6 orig] 0x34656: "Direction:" (ds:25E6), read with ds:04BE = 0 from the view centre (plan 49)
        game->get_event()->u6_focus2_erase(1); // [U6 orig] plan 109 S14b-3: 0x34656:15-19 (04BE 0, 0x16125(0), 0492 1)
        game->get_event()->get_direction(from, "Direction:");
        game->get_event()->u6_press_dir_begin();
        if(game->get_map_window()->get_interface() == INTERFACE_NORMAL)
            game->get_event()->do_not_show_target_cursor = true;
        game->get_event()->request_input(this, obj);
        return(false);
    }

    // [U6 orig] plan 110c-3: 0x34656 after the direction - the square is the view centre ds:2C56 / 2C58 (the player's
    // actor, aboard the vehicle) plus the direction on its level, "%s." then: level 0 at (0x2C3, 0x343) without a hole
    // 0x134 covering it: a hole of quality 0x13 (0x1A80C, flags 0x20); levels 1-4 on the terrain 0x6C-0x6F:
    // random(0,31) == 0 a water fountain 0xEA, else random(0,9) == 0 a gold nugget 0x59 (quantity 1), else "Failed";
    // anything else "No effect". The original has no range / screen / line check, no ladder search and no other tile.
    from = player->get_actor()->get_location();
    dig_at = *items.mapcoord_ref;
    dig_at.sx = (dig_at.sx == 0) ? 0 : (dig_at.sx < 0) ? -1 : 1;
    dig_at.sy = (dig_at.sy == 0) ? 0 : (dig_at.sy < 0) ? -1 : 1;
    if(dig_at.sx == 0 && dig_at.sy == 0)
    {
        scroll->display_string("nowhere.\n");
        return(true);
    }
    scroll->display_string(get_direction_name(dig_at.sx, dig_at.sy));
    scroll->display_string(".\n");
    sint32 x = (sint32)from.x + dig_at.sx, y = (sint32)from.y + dig_at.sy;
    uint8 z = from.z;
    uint16 wx = WRAPPED_COORD(x, z), wy = WRAPPED_COORD(y, z);
    Tile *t = map->get_tile(wx, wy, z, true);
    int tile = t ? (t->tile_num & 0xFF) : 0;
    bool hole_square = z == 0 && x == 0x2c3 && y == 0x343;
    bool hole_there = hole_square && obj_manager->get_obj_of_type_from_location(OBJ_U6_HOLE, wx, wy, z) != NULL;
    int r1 = 0, r2 = 0;
    bool dungeon = U6Make::dig_dungeon(z, tile);
    if(!(hole_square && !hole_there) && dungeon)
    {
        r1 = U6ObjListBridge::code_rand() % 32;
        if(r1 != 0)
            r2 = U6ObjListBridge::code_rand() % 10;
    }
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bridge->shovel_dig(x, y, z, tile, r1, r2);
    Obj *made = NULL;
    if(hole_square && !hole_there)
    {
        if(!bridge->dig_no_record()) // [U6 orig] plan 109i-40d2d: 0x34734 found the pool empty - ds:4EE3 = 0x13, no hole
        {
            made = new_obj(OBJ_U6_HOLE, 0, wx, wy, z);
            made->quality = 0x13;
        }
        scroll->display_string("\nYou dig a hole.\n");
    }
    else if(!dungeon)
        scroll->display_string("\nNo effect\n");
    else if(r1 == 0)
    {
        made = new_obj(OBJ_U6_FOUNTAIN, 0, wx, wy, z);
        scroll->display_string("\nYou find a water fountain.\n");
    }
    else if(r2 == 0)
    {
        made = new_obj(OBJ_U6_GOLD_NUGGET, 0, wx, wy, z);
        made->qty = 1;
        scroll->display_string("\nYou find a gold nugget.\n");
    }
    else
        scroll->display_string("\nFailed\n");
    if(made)
    {
        made->status = OBJ_STATUS_TEMPORARY;
        obj_manager->add_obj(made, OBJ_ADD_TOP);
    }
    bridge->dig_end(made);
    return(true);
}


/* [U6 orig] plan 109 §513 W6-1b-6b-2b-4: 0x3452B read 0x17099 (no echo); a code other than 'Y' (0x59) - 0xA9's 2CC5 here -
 * prints "\n" (ds:1D6F, 3452B.c 45-46), then 0x1D25:0CF5 with 04C0 0x92 (u6_redraw_1df45); the command ends */
void U6UseCode::u6_fountain_decline()
{
    scroll->display_string("\n");
    game->get_view_manager()->u6_redraw_1df45();
    scroll->command_prompt();
}

/* USE: Magic fountain. Make a wish!
 */
bool U6UseCode::use_fountain(Obj *obj, UseCodeEvent ev)
{
    static bool get_wish = false;

    scroll->cancel_input_request();
    if(ev == USE_EVENT_USE)
    {
        scroll->display_string("Make a wish?");
        // [U6 orig] 0x34549-0x34558: MsgScroll recognises this first read in classic U6.
        scroll->set_input_mode(true, "yn", false);
        scroll->request_input(this, obj);
        return(false);
    }
    else if(ev == USE_EVENT_MESSAGE && items.string_ref)
    {
        if(!get_wish) // answered with Y/N
        {
            scroll->display_string("\n");
            // Y:
            if(*items.string_ref == "y" || *items.string_ref == "Y")
            {
                scroll->display_string("Wish for: ");
                // get string
                scroll->set_input_mode(true);
                scroll->set_input_keyboard_only();
                if(game->is_orig_style())
                    scroll->set_input_max_length(9); // [U6 orig] plan 123: 0x34570
                scroll->request_input(this, obj);
                get_wish = true;
            }
            else // [U6 orig] 0x34637 and the Use tail at 0x35F2C: finish the decline with a second LF and the prompt.
            {
                game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x3452B's tail (04C0 0x92) -> 0x1DF45
                scroll->command_prompt();
            }
        }
        else // answered with wish
        {
            // [U6 orig] plan 110c-4: 0x3452B - the wish is compared case-insensitively as a whole (0x3CD38) with Food,
            // Mutton, Wine, Fruit, Meat and then five pointers outside the table (0x100 / 0x101 hold 0 in the image: an
            // empty wish matches - their runtime contents are not verified); no match: "No effect"; random(0,4) != 0:
            // "Failed"; else "You got food" and, unless strength * 20 < the load + 2 (", but you can't carry it."), a
            // meat portion 0x81 for the actor 0x2F698 by 0x1B701's rule ".\n".
            get_wish = false;
            static const char *words[5] = { "Food", "Mutton", "Wine", "Fruit", "Meat" };
            const char *wish = scroll->was_input_escaped() ? "" : items.string_ref->c_str(); // (ESC: 0x173CE)
            bool match = wish[0] == '\0';
            for(int i = 0; i < 5 && !match; i++)
                match = strcasecmp(wish, words[i]) == 0;
            Actor *a = u6_use_actor();
            if(!match)
                scroll->display_string("\n\nNo effect\n");
            else if(U6ObjListBridge::code_rand() % 5 != 0)
                scroll->display_string("\n\nFailed\n");
            else
            {
                scroll->display_string("\n\nYou got food");
                if(a)
                    game->get_view_manager()->u6_cache_count(a); // [U6 orig] plan 109 §513 C1a: 3452B.c 24 0x1D998(a) after the message
                if(a == NULL || (sint16)(a->get_strength() * 20) < (sint16)((game->get_view_manager()->u6_cache_classic() ? game->get_view_manager()->u6_cache_load() : a->u6_inventory_load_int()) + 2)) // C1b: E6F7 + E6F4
                    scroll->display_string(", but you can't carry it.\n");
                else
                {
                    u6_add_meat(a);
                    scroll->display_string(".\n");
                }
            }
            game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x3452B's tail
            scroll->command_prompt(); // (plan 123: the prompt's own line break)
            return(true);
        }
    }
    else
        get_wish = false;
    return(false);
}


/* the status view the original's ds:033A writers test (ds:04B3 / ds:04C0 == 0x92): nuvie's inventory view member and
 * whether that view is shown (as u6_use_torch) */
void U6UseCode::u6_inventory_view_state(int &slot, bool &shown)
{
 ViewManager *vm = game->get_view_manager();
 InventoryView *iv = vm ? vm->get_inventory_view() : NULL;
 slot = iv ? iv->get_party_member_num() : 0;
 if(party->get_actor(slot) == NULL)
   slot = 0;
 shown = iv && vm->get_current_view() == (View *)iv;
}

/* [U6 orig] plan 110c-4 / 109i-42 §175: 0x1B701(count, 0x81, A) for meat portions (stack class 2): the first direct
 * unreadied record of type 0x81 and quality 0 takes the count when the sum stays within 0x90 (0x1B82B); else it is
 * filled to 0x90 and a new record right after A gets the rest (the other stacks are not looked at). The fountain gives
 * one, Create Food 0x23C5A rand(1, 10). With the shadow the model picks the record. */
void U6UseCode::u6_add_meat(Actor *a, int count)
{
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 Obj *into = NULL;
 int slot; bool shown;
 u6_inventory_view_state(slot, shown);
 int mr = bridge->meat_add(a, &into, slot, shown, count);
 if(mr == -2)
   {
    // [U6 orig] plan 109i-40d2b: a new record was needed and the pool is empty - no meat (the fountain goes on)
    game->get_view_manager()->update();
    return;
   }
 if(mr < 0)
   {
    into = NULL;
    U6LList *inv = a->get_inventory_list();
    for(U6Link *link = inv ? inv->start() : NULL; link != NULL; link = link->next)
      {
       Obj *o = (Obj *)link->data;
       if(o->obj_n == OBJ_U6_MEAT_PORTION && o->quality == 0 && !o->is_readied())
         { into = o; break; }
      }
   }
 Obj *made = NULL;
 int left = count;
 if(into)
   {
    int lo = into->qty & 0xFF;
    if(lo + left <= 0x90)
      { into->qty = (into->qty & 0xFF00) | (lo + left); left = 0; }
    else
      { left -= 0x90 - lo; into->qty = (into->qty & 0xFF00) | 0x90; }
    if(left > 0 && mr >= 0)
       into = NULL; // with the shadow a new record was made: the full stack is unchanged
   }
 if(left > 0)
   {
    made = new Obj();
    made->obj_n = OBJ_U6_MEAT_PORTION;
    made->qty = left;
    a->inventory_add_object_nostack(made);
    made->status |= OBJ_STATUS_TEMPORARY | OBJ_STATUS_OK_TO_TAKE;
   }
 game->get_view_manager()->update();
 bridge->meat_add_end(into, made);
}

/* USE: Make a rubber ducky sound. */
bool U6UseCode::use_rubber_ducky(Obj *obj, UseCodeEvent ev)
{
    if(items.actor_ref == player->get_actor())
        scroll->display_string("\nSqueak!\n");
    Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_RUBBER_DUCK); //FIXME towns says "Quack! Quack!" and plays sfx twice.
    return(true);
}

// [U6 orig] plan 123: 0x2F895 modes 1 / 2 - the first character that is no digit decides: the axis' letter ends the number at once, any
// other (and none at all: 0x2F936) gives 100
sint16 U6UseCode::parseLatLongString(U6UseCodeLatLonEnum mode, std::string *input)
{
	uint16 val = 0;
	for(size_t i=0;i<input->length();i++)
	{
		const char c = (*input)[i];
		if(c < '0' || c > '9')
		{
			const char u = toupper((unsigned char)c);
			if(u == (mode == LAT ? 'S' : 'E'))
				return (sint16)val;
			return u == (mode == LAT ? 'N' : 'W') ? -(sint16)val : 100;
		}
		val = val * 10 + c - 48;
	}

	return 100;
}

// [U6 orig] plan 123: 0x35051 / 0x3508E - at most four characters, keys only
void U6UseCode::u6_ball_read(Obj *obj)
{
	scroll->set_input_mode(true);
	scroll->set_input_keyboard_only();
	if(game->is_orig_style())
		scroll->set_input_max_length(4);
	scroll->request_input(this, obj);
}

// [U6 orig] plan 123: 0x350AF - "0   " over the answer, then the Use's end
void U6UseCode::u6_ball_refused()
{
	scroll->u6_line_rewind();
	scroll->display_string("0   \n");
	scroll->command_prompt();
}

/* USE: Crystal ball
 */
bool U6UseCode::use_crystal_ball(Obj *obj, UseCodeEvent ev)
{
    static enum { GET_LAT, GET_LON} mode = GET_LAT;
    static MapCoord loc;
    static Actor *actor = NULL;

    scroll->cancel_input_request();
    if(ev == USE_EVENT_USE)
    {
    	// [U6 orig] 0x34FC5: the actor is 0x2F698(ds:2C54) - party member 0 aboard (plan 109i-42 §214); the saving roll
    	// 0x323F1 is random(1, 30) < (45 - INT) / 2 (signed)
    	actor = u6_use_actor();
    	if(U6ObjListBridge::code_rand()%30 + 1 < (45 - actor->get_intelligence()) / 2) //use crystal ball saving roll.
    	{
    		// [U6 orig] 0x34FF6-0x35012 (plan 109i-42 §161): rand(1, 10), the hit, '\n', the wound text, then the command ends
    		if(game->get_script()->call_actor_hit(actor, (U6ObjListBridge::code_rand()%10)+1))
    		{
    			scroll->display_string("\n");
    			if(game->get_script()->call_actor_wound_msg(actor))
    			{
    				scroll->command_prompt(); // (plan 123: the prompt's own line break)
    			}
    		}
    		return false;
    	}

    	game->get_event()->u6_focus2_erase(0); // [U6 orig] plan 109 S14b-3: 0x34FC5:18-22 after the saving roll
    	mode = GET_LAT;
    	scroll->display_string("\nEnter degrees followed by N, S, E or W.\n\nAt latitude="); // [U6 orig] ds:2753, ds:277D
    	u6_ball_read(obj);

        return(false);
    }
    else if(ev == USE_EVENT_MESSAGE && items.string_ref)
    {
		std::string answer = scroll->was_input_escaped() ? std::string() : *items.string_ref; // (ESC: 0x173CE)
		if(mode == GET_LAT)
		{
			sint16 lat = parseLatLongString(LAT, &answer);
			if(lat > 80 || lat < -44)
			{
				u6_ball_refused();
				return false;
			}

			loc.y = lat * 8 + 360;
			scroll->display_string("\n");
			scroll->display_string("  longitude=");
    		u6_ball_read(obj);
    		mode = GET_LON;
		}
		else if(mode == GET_LON)
		{
			sint16 lon = parseLatLongString(LON, &answer);
			if(lon > 88 || lon < -37)
			{
				u6_ball_refused();
				return false;
			}
			scroll->display_string("\n"); // [U6 orig] 0x350CD

			loc.x = lon * 8 + 304;

			loc.z = player->get_actor()->get_z(); // [U6 orig] 0x350FA: ds:2C5A, the current level (plan 109i-42 §214)
			if(loc.z != 0)
			{
				loc.x = loc.x / 4;
				loc.y = loc.y / 4;
			}

			// [U6 orig] 0x350D2 / 0x3511B: ds:2C72 (the sound) off while the eye runs
			game->get_sound_manager()->u6_sound_off = true;
			AsyncEffect *e = new AsyncEffect(new WizardEyeEffect(loc, 0x28));
			e->run(EFFECT_PROCESS_GUI_INPUT);
			game->get_sound_manager()->u6_sound_off = false;
			scroll->display_string("\nDone\n");
			WizardEyeEffect::u6_panel_after();
			scroll->command_prompt();
		}

    }

    return(false);
}

/* USE: Enter instrument playing mode, with sound for used object. */
bool U6UseCode::play_instrument(Obj *obj, UseCodeEvent ev)
{
// FIXME: need intrument sounds AND a config option to simply change music
// track when an instrument is played. Maybe NORTH_KEY and SOUTH_KEY can cycle through sounds/music and DO_ACTION_KEY can play it.
/// FIXME: also some floating music note icons like in U7
    game->get_event()->close_gumps(); // gumps will steal input
    const char *musicmsg = (obj->obj_n == OBJ_U6_PANPIPES) ? "panpipes"
                 : (obj->obj_n == OBJ_U6_HARPSICHORD) ? "harpsichord"
                 : (obj->obj_n == OBJ_U6_HARP) ? "harp"
                 : (obj->obj_n == OBJ_U6_LUTE) ? "lute"
                 : (obj->obj_n == OBJ_U6_XYLOPHONE) ? "xylophone"
                 : "musical instrument";
    if(items.data_ref)
    {
            // [U6 orig] Use switch 0x35AF3: panpipes/harpsichord/harp/lute/xylophone -> sub_329EA(voice): while the
            // [U6 orig] key is a digit, play FUN_36e2_0065(ds:1CEE[digit], voice); any other key leaves the
            // [U6 orig] mode. Frequency table ds:1CEE (a major scale, '0' is the octave):
            static const uint16 u6_note_freq[10] = {7851, 3116, 3497, 3926, 4159, 4668, 5240, 5882, 6231, 6995};
            SDL_Keycode key = ((EventInput*)items.data_ref)->key;
            if(key >= SDLK_0 && key <= SDLK_9)
            {
                // [U6 orig] voices: harp 2, harpsichord 3, lute 0x12, panpipes 0x13, xylophone 0x14 (0x35F24)
                uint8 voice = (obj->obj_n == OBJ_U6_HARP) ? 2 : (obj->obj_n == OBJ_U6_HARPSICHORD) ? 3
                            : (obj->obj_n == OBJ_U6_LUTE) ? 18 : (obj->obj_n == OBJ_U6_XYLOPHONE) ? 20 : 19; // panpipes
                Game::get_game()->get_sound_manager()->playInstrumentNote(voice, u6_note_freq[key - SDLK_0]);
                return true; // stay in playing mode
            }
            DEBUG(0,LEVEL_DEBUGGING,"%s: key %d ends playing mode\n", musicmsg, (int)key);
            return false;
    }
    else
        game->get_event()->key_redirect(this, obj);
    return false;
}


// use_firedevice()
bool U6UseCode::use_firedevice_message(Obj *obj, bool lit)
{
 if(items.actor_ref != player->get_actor())
   return true;
 scroll->display_string("\n");
 scroll->display_string(obj_manager->get_obj_name(obj));
 if(lit)
   scroll->display_string(" is lit.\n");
 else
   scroll->display_string(U6ObjListBridge::get()->ds_text(0x222F, " is doused.\n")); // [U6 orig] 0x3294A (plan 113s S3c-6)

 return true;
}

/* USE: Eat/drink food object. Hic!
 */
bool U6UseCode::use_food(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_USE)
    {
        if(items.actor_ref == player->get_actor())
        {
            if(obj->obj_n == OBJ_U6_WINE || obj->obj_n == OBJ_U6_MEAD
               || obj->obj_n == OBJ_U6_ALE)
            {
                scroll->display_string("\nYou drink it.\n");

                player->add_alcohol(); // add to drunkeness
            }
            else
                scroll->display_string("\nYou eat the food.\n");
        }
        // [U6 orig] plan 110a: a drink 0x344FF is always deleted, food 0x355D3 loses one of a stack (0x1B687) else goes
        bool drink = obj->obj_n == OBJ_U6_WINE || obj->obj_n == OBJ_U6_MEAD || obj->obj_n == OBJ_U6_ALE;
        bool held = !obj->is_on_map(); // [U6 orig] 0x355D3 reads the record's flags before the deletion
        u6_consume(obj, drink ? U6ObjListBridge::CONSUME_DEL : U6ObjListBridge::CONSUME_FOOD);
        if(drink || held) // [U6 orig] plan 109 §513 2b-3: 0x344FF (04C0 0x92) / 0x355D3 (the food not on the map): 0x1DF45
            game->get_view_manager()->u6_redraw_1df45();
    }
    return(true);
}


namespace {
/* A potion's effect waits (a hit, a fade, the X-ray): the same model and the same potion after it? (a cut record's stand-in, plan
 * 112k R7, is bound to no record: the model alone) */
class U6PotionGuard
{
    U6ObjListBridge *b; Obj *potion; unsigned gen; bool active; int rec;
public:
    U6PotionGuard(Obj *o) : b(U6ObjListBridge::get()), potion(o), gen(b->generation()), active(b->active()), rec(active ? b->obj_record(o) : -1) { if(rec >= 0 && b->record_obj(rec) != o) rec = -1; }
    bool kept() const
    {
        return !b->effects_frame_refused() && gen == b->generation() && active == b->active() && (rec < 0 || b->record_obj(rec) == potion);
    }
};
}

/* [U6 orig] 0x241CC(0x49), the white potion's X-ray (plan 113g): the casting effect 0x21145(5) - the noise, then the screen xored
 * while the two tones sound -, the fade 0x37940(0, the selected member), 100 times 0x12C6C seeing through, "Done".
 * false: a step was refused or the potion is gone (nothing more is printed or used up). */
bool U6UseCode::u6_xray_spell(Obj *potion)
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    if(b->effects_frame_refused()) return false;
    const U6PotionGuard guard(potion);
    const uint8 circle = 0x49 / 0x10 + 1;
    SoundManager *sm = game->get_sound_manager();

    if(!sm->playSfxChecked(NUVIE_SFX_CASTING_MAGIC_P1 + circle - 1)) return false;
    sm->playSfx(NUVIE_SFX_CASTING_MAGIC_P2 + circle - 1, SFX_PLAY_SYNC);
    XorEffect *xor_effect = new XorEffect(2 * (circle * 4000 + 10000) * 259 / 3000, true);
    if(!(new AsyncEffect(xor_effect))->run_checked(*xor_effect)) return false;
    const int faded = b->fade(0, player->get_actor()->get_actor_num());
    if(faded < 0) return false;
    if(faded == 0) // (no shadow list: nuvie's own, as magic.lua's magic_casting_fade_effect)
        (new AsyncEffect(new TileBlackFadeEffect(player->get_actor(), 12, 20)))->run();
    (new AsyncEffect(new XRayEffect(6000)))->run();
    if(!guard.kept()) return false;
    scroll->display_string("\nDone\n");
    return true;
}

/* [U6 orig] 0x32EC2 with a record that is no actor (plan 122: a thing picked on the map, or 0xA9's stale words): 0x1D15C's name,
 * then 9FAB[B6B3] & 0x80 - past the 0x100-byte table: A0AB[B6B3 - 0x100] (ds:9FAB + 0x100 = 0xA0AB), that record's flags */
void U6UseCode::u6_potion_on_record(int b, Obj *ro, Obj *potion)
{
    U6ObjListBridge *ub = U6ObjListBridge::get();
    if(ro)
        scroll->display_string(game->get_event()->u6_name(ro));
    scroll->display_string("\n");
    const int fr = b - 0x100;
    if(!ub->active() || (fr >= 0 && fr < U6ObjList::N && !(ub->model().flags[fr] & 0x80)))
        scroll->display_string("No effect\n");
    else if(fr >= 0 && potion->frame_n == USE_U6_POTION_WHITE) // (0x241CC(0x49) does not read B6B3)
    {
        if(u6_xray_spell(potion)) u6_potion_used(potion);
    }
    else if(getenv("U6_OBJLIST_TRACE")) // (the effect reads the actor tables with a record's number - a bug chain)
        fprintf(stderr, "U6OBJLIST stop: latched potion on record %d (A0AB[%d] & 0x80) (W6-1b-6b-2b-2, recorded)\n", b, fr);
}

/* [U6 orig] 0x330A7, 0x330AC: a potion is used up after every case, the refusing ones too */
void U6UseCode::u6_potion_used(Obj *potion)
{
    u6_consume(potion, U6ObjListBridge::CONSUME_DEL);
    game->get_view_manager()->u6_033a_if_status();
}

/* [U6 orig] the potions' case of 0x32EC2 (0x32F7E's table, plan 122). false: a step was refused or the potion is gone (it is not
 * used up). The model's side where it runs; without it nuvie's own effects, and nothing waits but the X-ray. */
bool U6UseCode::u6_potion_effect(Obj *potion, U6Actor *target)
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    if(b->effects_frame_refused()) return false;
    const U6PotionGuard guard(potion);
    const uint8 id = target->get_actor_num(), st = target->u6_status_byte();
    const uint16 type = b->active() ? b->model().objw[id] & 0x3FF : target->get_obj_n();
    const uint16 immune = U6CanMoveTo::type_flags(U6CanMoveTo::type_index(type)); // (0x2CEA:0242: 4 poison, 0x80 sleep)
    const int held = b->f4c_a_flags(target); // (a member whose record is a contained object: its A0AB byte, else -1)
    if(!guard.kept()) return false;
    bool effect = true;
    switch(potion->frame_n)
    {
        case USE_U6_POTION_BLUE: // 0x32F8E: status 4, objw = ds:8C30[n]
            if(!(effect = (st & 4) != 0)) break;
            if(!b->active()) { target->set_asleep(false); break; }
            target->u6_set_status_byte(st & ~4);
            target->u6_restore_base_obj();
            b->status_sync(target);
            break;
        case USE_U6_POTION_RED: // 0x32FCC
            if(!(effect = (st & 8) != 0)) break;
            target->u6_set_status_byte(st & ~8);
            b->status_sync(target);
            break;
        case USE_U6_POTION_YELLOW: // 0x2220D(6): nothing for the dead (EBB2 = 2, which the next Cast sets anew)
        {
            if(st & 0x10) break;
            const uint16 hp = target->get_hp() + (U6ObjListBridge::code_rand() % 30) + 1;
            target->set_hp(hp < target->get_maxhp() ? hp : target->get_maxhp());
            break;
        }
        case USE_U6_POTION_GREEN: // 0x32FEB: status 8, then the hit 0x2C20F (which wakes a sleeper)
            if(!(effect = !(immune & 4))) break;
            target->u6_set_status_byte(st | 8);
            b->status_sync(target);
            if(!b->active()) { new HitEffect(target); break; }
            return target->u6_hit() && guard.kept();
        case USE_U6_POTION_ORANGE: // 0x33022: 0x2C20F, status 4, 0x2B5A4 - a rider gets off first (plan 121)
            // plan 109i-42 §218: it selects nobody - a sleeping selected member is replaced by 0x2A8DA's unfit search at the next
            // turn (Party::u6_control_fixup); aboard the vehicle stays selected (nuvie's set_actor made actor 0 WT 0)
            if(!(effect = !(immune & 0x80))) break;
            if(!b->active()) { new HitEffect(target); target->set_asleep(true); break; }
            if(!target->u6_hit() || !guard.kept()) return false;
            if(!target->u6_sleep() && !b->active())
                target->set_asleep(true); // (also after a refusal that stopped the model, plan 121: the potion is used up)
            return !b->active() || guard.kept();
        case USE_U6_POTION_PURPLE: // 0x33064
            if(!(effect = !(st & 1))) break;
            target->u6_set_status_byte(st | 1);
            b->status_sync(target);
            break;
        case USE_U6_POTION_BLACK: // 0x33079: A0AB & 2
            if(!(effect = held >= 0 ? !(held & 2) : !target->is_invisible())) break;
            if(held < 0 || !b->f4c_a_flags_write(target, 0, 2))
                target->set_invisible(true);
            break;
        case USE_U6_POTION_WHITE: // 0x3309B
            return u6_xray_spell(potion);
        default: // 0x32F72: no case
            break;
    }
    if(!effect)
        scroll->display_string("\nNo effect\n");
    else if(potion->frame_n == USE_U6_POTION_PURPLE || potion->frame_n == USE_U6_POTION_BLACK)
    {
        if(b->fade(1, id) < 0) return false; // 0x3308C: 0x37940(1, n), blue (none without the shadow list)
    }
    return guard.kept();
}

/* USE: Use potion. If actor2 is passed, give them the potion, else select
 * actor2. */
bool U6UseCode::use_potion(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_USE)
    {
        // [U6 orig] plan 122: a square of the map without somebody for nuvie - B6B3 as 0x15747 reads it there
        int rec = -1, dark = 0;
        const bool square = !game->is_new_style() && !items.actor2_ref && items.mapcoord_ref && (!items.obj_ref || items.obj_ref->is_on_map());
        const bool known = square && game->get_event()->u6_map_pick_query(items.mapcoord_ref->x, items.mapcoord_ref->y, items.mapcoord_ref->z, rec, dark);
        if(known && rec >= 0 && rec < 0x100)
            items.actor2_ref = actor_manager->get_actor((uint8)rec);
        if(!items.actor2_ref && !items.obj_ref && !items.mapcoord_ref)
        {
            game->get_event()->get_target(items.actor_ref->get_location(), "On whom: ");
            game->get_event()->request_input(this, obj);
        }
        else if(!game->is_new_style() && items.obj_ref && !items.obj_ref->is_on_map())
        {
            // [U6 orig] §220p: an inventory / doll pick sets B6B1 -1 -> 0x32EC2 "nothing\n" (nuvie gave the potion to the owner)
            scroll->display_string("nothing\n");
            return(true);
        }
        else if(!items.actor2_ref) // no selection
        {
            U6ObjListBridge *ub = U6ObjListBridge::get();
            if(known && rec >= 0x100) // [U6 orig] a thing on the map: its name, "No effect"
                u6_potion_on_record(rec, ub->record_obj(rec), obj);
            else if(!known && !game->is_new_style() && items.obj_ref)
                u6_potion_on_record(ub->active() ? ub->obj_record(items.obj_ref) : -1, items.obj_ref, obj);
            else // (0x32F10: nothing there)
                scroll->display_string(game->is_new_style() ? "nobody\n" : "nothing\n");
            return(true);
        }
        else // use potion
        {
            U6Actor *target = static_cast<U6Actor *>(items.actor2_ref);
            // [U6 orig] 0x32F29: 0x1D15C's name, then "\n" (plan 109i-42 §157)
            scroll->display_string(target->u6_name());
            scroll->display_string("\n");

            // [U6 orig] 0x32F43 (plan 109 §513 W6-1b-6b-2b-2, plan 122): 9FAB[B6B3] & 0x80, the status byte - a roster member can
            // lack it (Party.cpp §375)
            const bool u6_member = game->is_new_style() ? party->get_member_num(target) >= 0 : (target->u6_status_byte() & 0x80) != 0;
            if(!u6_member) // can't force potions on non-party members
                scroll->display_string("No effect\n");
            else if(u6_potion_effect(obj, target))
                u6_potion_used(obj);
            return true;
        }
    }
    else if(ev == USE_EVENT_INPUT_CANCEL && !game->is_new_style() && game->get_event()->u6_use_stale)
    {
    	// [U6 orig] plan 109 §513 W6-1b-6b-2b-2: 0xA9 - 32EC2.c 328-375 with the words as they are: a -1 among B6B3 / B6AF / B6B1
    	// -> "nothing"; else 0x1D15C(B6B3) + "\n", 9FAB[B6B3] & 0x80 or "No effect", then the effect on it
    	Event *ue = game->get_event();
    	const int b = (sint16) ue->u6_pick_rec;
    	if(b == -1 || ue->u6_pick_x == -1 || ue->u6_pick_y == -1)
    	{
    		scroll->display_string("nothing\n");
    		return true;
    	}
    	if(b >= 0 && b < 0x100)
    	{
    		items.actor2_ref = actor_manager->get_actor((uint8)b);
    		items.obj_ref = NULL;
    		items.mapcoord_ref = NULL;
    		return use_potion(obj, USE_EVENT_USE);
    	}
    	U6ObjListBridge *ub = U6ObjListBridge::get();
    	u6_potion_on_record(b, ub->active() ? ub->record_obj(b) : NULL, obj);
    	return true;
    }
    else if(ev == USE_EVENT_INPUT_CANCEL)
    {
    	// [U6 orig] §220p: a raw key / an empty slot (B6B3 / B6B1 -1, 32EC2:328) -> "nothing\n"
    	scroll->display_string(game->is_new_style() ? "No effect\n" : "nothing\n");
    	return true;
    }
    return false;
}

/* Use a key on obj_ref (a door). */
bool U6UseCode::use_key(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_USE)
    {
        // [U6 orig] §220p: the macro's static flag survived a cancel (the next Use skipped "On "): a member, reset by the cancel
        if(!u6_key_prompting)
        {
            game->get_event()->get_direction("On ");
            game->get_event()->request_input(this, obj);
            u6_key_prompting = true;
            return false;
        }
        u6_key_prompting = false;
        // [U6 orig] 0x3241E after its 0x17099 (plan 123): the record ds:B6B3 - the square's record 0x2B8E1 (a person too), the panel's
        // thing or person - and the square ds:B6AF / B6B1 its range is measured from. The answer is an event of its own (items cleared
        // since the prompt): only the player's Use asks
        const EventInput *in = (EventInput *)items.data_ref;
        const MapCoord from = player->get_actor()->get_location();
        Obj *target = items.obj_ref;
        Actor *who = target ? NULL : items.actor2_ref;
        int rec = -1, dark = 0, dx = 0, dy = 0;
        bool known = false;
        if(in && in->type == EVENTINPUT_MAPCOORD && !in->u6_map_pick) // a person by number or the owner icon
        {
            who = items.actor2_ref;
            target = NULL;
            dx = (sint16)(game->get_event()->u6_pick_x - from.x);
            dy = (sint16)(game->get_event()->u6_pick_y - from.y);
        }
        else if(in && (in->type != EVENTINPUT_OBJECT || (target && target->is_on_map())))
        {
            if(in->type == EVENTINPUT_OBJECT)
                { dx = target->x - from.x; dy = target->y - from.y; }
            else if(in->loc && in->type == EVENTINPUT_MAPCOORD_DIR)
                { dx = in->loc->sx; dy = in->loc->sy; }
            else if(in->loc)
                { dx = in->loc->x - from.x; dy = in->loc->y - from.y; }
            // (B6AF / B6B1 are counted from the view, over the world's edge)
            const int size = WRAPPED_COORD(-1, from.z) + 1;
            dx = WRAPPED_COORD(dx, from.z);
            dy = WRAPPED_COORD(dy, from.z);
            if(dx >= size / 2) dx -= size;
            if(dy >= size / 2) dy -= size;
            known = !game->is_new_style() && game->get_event()->u6_map_pick_query(WRAPPED_COORD(from.x + dx, from.z), WRAPPED_COORD(from.y + dy, from.z), from.z, rec, dark);
            if(known)
            {
                target = U6ObjListBridge::get()->record_obj(rec);
                who = rec >= 0 && rec < 0x100 ? actor_manager->get_actor((uint8)rec) : NULL;
            }
        }
        if(!target && !who && !(known && rec >= 0x100)) // (a record of the list without an engine object: named by nothing here)
        {
            scroll->display_string("nothing\n");
            return true;
        }
        return u6_use_key(obj, target, who, dx, dy);
    }
    else if(ev == USE_EVENT_INPUT_CANCEL)
    {
    	u6_key_prompting = false;
    	scroll->display_string("nothing\n");
    	return true;
    }
    // [U6 orig] plan 109: the original has no special Get / Search of a lockpick - a record inside one (the rolling pin
    // of the original world) stays there until the lockpick breaks (0x1AC65 puts it into the lockpick's parent)

    return false;
}

/* [U6 orig] plan 109: the key / lockpick Use 0x3241E after the target was chosen (the rules in U6Key.h): a thing t or a
 * person who (plan 123). dx, dy: the chosen square from the player's (0x324E1-0x32503). The time stop is the Lua timer 14 (ds:2C6A). */
bool U6UseCode::u6_use_key(Obj *k, Obj *t, Actor *who, int dx, int dy)
{
    Actor *u = player->get_actor();
    if(t) // [U6 orig] 0x32486: the name alone (plan 109i-39b)
        scroll->display_string(u6_name(t));
    else if(who)
        scroll->display_string(static_cast<U6Actor *>(who)->u6_name());
    scroll->display_string("\n");
    if((!t || t->is_on_map()) && !U6Key::in_range(0, 0, dx, dy))
    {
        scroll->display_string("Out of range!\n");      // ds:1F25 "%s!\n" with ds:0DE2
        return true;
    }
    if(!t || !U6Key::lockable(t->obj_n))
    {
        scroll->display_string("No effect\n");             // ds:1D6D "%s\n"
        return true;
    }
    bool door = t->obj_n >= 0x129 && t->obj_n <= 0x12C;
    if(k->obj_n == OBJ_U6_LOCK_PICK)
    {
        int dex = U6Key::dexterity(u->get_dexterity(), u->is_cursed() ? 0x40 : 0,
                                   (u->is_sleeping() ? 4 : 0) | (u->is_in_party() ? 0x80 : 0),
                                   Game::get_game()->get_clock()->get_timer(14));
        int roll = 1 + U6ObjListBridge::code_rand() % 30;                  // 0x3B8F9(1, 30)
        if(U6Key::breaks(roll, dex))
        {
            Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_FAILURE);
            scroll->display_string("\nKey broke.\n");
            if(U6ObjListBridge::get()->lockpick_break(k) < 0)
            {
                if((k->qty & 0xFF) != 1)
                    k->qty = U6Key::count_after(k->qty);
                else
                {
                    U6LList *in = k->container;            // 0x1AC65: its records go to its parent
                    Actor *holder = k->get_actor_holding_obj();
                    Obj *cont = k->get_container_obj();
                    while(in && in->start())
                    {
                        Obj *c = (Obj *)in->start()->data;
                        if(k->is_in_container() && cont) obj_manager->moveto_container(c, cont, false);
                        else if(holder) obj_manager->moveto_inventory(c, holder);
                        else obj_manager->moveto_map(c, MapCoord(k->x, k->y, k->z));
                    }
                    obj_manager->unlink_from_engine(k);
                    delete_obj(k);
                }
            }
            game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x3241E 0x32592 - after the count / deletion, 04C0 0x92 -> 0x1DF45
            return true;
        }
    }
    if(U6Key::fits(k->obj_n, k->quality, t->quality))
    {
        U6Lockable::Result r = door ? U6Lockable::door(t->frame_n, 1, 0, 0) : U6Lockable::chest(t->frame_n, 1, 0, 0);
        scroll->display_string("\n");                     // 0x17A13(10)
        scroll->display_string(U6Lockable::text(r.msg));
        t->frame_n = r.frame;
        if(!door && !t->is_on_map()) // [U6 orig] plan 109 §513 2b-3: 0x3224C's tail LAB_2f69_2d22 (a chest not on the map)
            game->get_view_manager()->u6_redraw_1df45();
        return true;
    }
    scroll->display_string("\nNo effect\n");             // ds:1F13 "\n%s\n"
    return true;
}


/* [U6 orig] 0x34919's deed test 0x1F176(quality, 0x95): the first party member, in roster order, that is available
 * (0x1EE03 - aboard every member is) and holds a deed of that quality (plan 109i-30; nuvie took any member). */
static bool u6_deed_available(Party *party, uint8 quality)
{
 for(int i = 0; i < party->get_party_size(); i++)
 {
   Actor *a = party->get_actor(i);
   if(a && Game::get_game()->get_event()->u6_actor_available(a, "deed")
      && a->inventory_get_object(OBJ_U6_SHIP_DEED, quality, true) != NULL)
     return true;
 }
 return false;
}

/* USE: Enter and exit sea-going vessels. (entire party)
 */
// [U6 orig] 109g: boarding deletes the vehicle as type 58, spilling direct children without merging / effects.
// This is the native compatibility path; active calls use the original model's ordered spill metadata.
bool U6UseCode::u6_vehicle_cargo(Obj *source, MapCoord where, bool apply)
{
 std::vector<Obj *> direct, pending(1,source);
 std::set<Obj *> seen;
 if(source->container)
   for(U6Link *l = source->container->start(); l; l = l->next) // (the chain order, S1a)
   {
     Obj *o = (Obj *)l->data;
     if(o->obj_n == 0x4C) return false; // original relocate refuses it, so 1AC65 would never finish
     direct.push_back(o);
   }
 while(!pending.empty())
 {
    Obj *o = pending.back(); pending.pop_back();
    if(!seen.insert(o).second) return false;
    if(o->container)
      for(U6Link *l = o->container->start(); l; l = l->next) pending.push_back((Obj *)l->data);
 }
 for(int a = 0; a < 0x100; ++a)
 {
    std::list<Obj *> *body = actor_manager->get_actor((uint8)a)->get_surrounding_obj_list();
    for(std::list<Obj *>::iterator i = body ? body->begin() : std::list<Obj *>::iterator(); body && i != body->end(); ++i)
      if(seen.count(*i)) return false;
 }
 if(!apply) return true;
 for(size_t i = 0; i < direct.size(); ++i)
 {
    Obj *o = direct[i];
    if(!obj_manager->moveto_map(o,where)) return false;
    if(o->obj_n == 0x165) o->frame_n = 0;
    else if(o->obj_n == 0x177) U6Actor::u6_slime_frames();
 }
 return !source->container || !source->container->start();
}

bool U6UseCode::use_boat(Obj *obj, UseCodeEvent ev)
{
 bool original_active = U6ObjListBridge::get()->active();
 Actor *ship_actor;
 uint16 lx, ly;
 uint8 lz;

 if(ev == USE_EVENT_SEARCH)
    return(UseCode::search_container(obj));
 else if(ev == USE_EVENT_GET)
 {
    if(obj->quality != 0 && party->has_obj(OBJ_U6_SHIP_DEED, obj->quality))
    {
      if(obj->obj_n == OBJ_U6_SKIFF)
        obj->set_ok_to_take(true);
      obj->quality = 0;
    }
    return true;
 }

 if(ev != USE_EVENT_USE)
    return(false);
 if(U6ObjListBridge::get()->active() && U6ObjListBridge::get()->ghost0)   // plan 109 §458: 0x34919 -> 0x2722E(0) on the ghost record 0
   {
    // [U6 orig] plan 109 §474: the ghost record 0 itself (a Use of actor 0) - 0x34919 not aboard, then 0x2722E(0)
    if(U6ObjListBridge::get()->use_actor_target == 0 && !obj->is_on_map())
      return u6_use_ghost_vehicle(obj);
    // [U6 orig] plan 109 §475: another vehicle - 0x2722E(r) as any boarding: 0x2C14F overwrites record 0, 0x1B26F moves it
    // from the ghost's square to r's (the skiff the party left vanishes). A ghost ship (its hulls) or a ghost holding things:
    // not translated
    Actor *g0 = actor_manager->get_actor(0);
    if(g0->get_obj_n() == OBJ_U6_SHIP || (g0->get_surrounding_obj_list() && !g0->get_surrounding_obj_list()->empty())
       || U6ObjListBridge::get()->model().first_child(0) >= 0)
      { U6ObjListBridge::get()->vehicle_untranslated("using another vehicle while record 0 is the ship / a vehicle holding things the party left (0x2722E, plan 107d)"); return false; }
   }
 ship_actor = actor_manager->get_actor(0); //get the vehicle actor.

 if(obj->is_in_inventory() || obj->is_in_container()) // [U6 orig] plan 126 G13: 0x35C56 - a held record (0x18), before 0x34919 (aboard too)
  {
   scroll->display_string("\nNot usable\n");
   return true;
  }
 // [U6 orig] plan 126 G13: 0x34980 - the solo mode first (ds:263A), before the deed and the range; no water test anywhere
 if(!player->in_party_mode())
  {
   scroll->display_string("Not in solo mode!\n");
   return true;
  }
 // [U6 orig] use_vehicle 0x34919 (FUN_2f69_5289): while in a vehicle, using ANOTHER vehicle object on
 // [U6 orig] the map switches to it (board_vehicle 0x2722E stows a skiff/raft into the new vehicle);
 // [U6 orig] using the vehicle itself disembarks: find_land(0x34854) -> leave_vehicle(1); no land and a
 // [U6 orig] ship with a skiff aboard -> leave_vehicle(0) (skiff placed here and boarded); else
 // [U6 orig] "Only next to land." (ds:264D).
 if(party->is_in_vehicle())
  {
   if(obj->is_on_map()
      && (obj->obj_n == OBJ_U6_SHIP || obj->obj_n == OBJ_U6_SKIFF || obj->obj_n == OBJ_U6_RAFT))
     return u6_vehicle_switch(obj);

   ship_actor->get_location(&lx,&ly,&lz); //retrieve actor position for land check.
   game->get_map_window()->u6_effect_centre(lx, ly); // [U6 orig] 0x349A9: find_land 0x34854 from the centre (plan 109i-41a-2)

   if(u6_vehicle_find_land(ship_actor, &lx,&ly,&lz)) //we must be next to land to disembark
      u6_vehicle_leave(ship_actor);
   else if(ship_actor->obj_n == OBJ_U6_SHIP
           && ship_actor->inventory_get_object(OBJ_U6_SKIFF, 0, OBJ_NOMATCH_QUALITY) != NULL)
     {
      if(!u6_vehicle_exit_to_skiff())
        scroll->display_string("\nOnly next to land.\n");
     }
   else
     {
      scroll->display_string("\nOnly next to land.\n");
      return true;
     }

   return true;
  }

  if(obj->is_on_map() == false)
   {
    scroll->display_string("\nNot usable\n");
    return(true);
   }

  if(obj->obj_n == OBJ_U6_SHIP) //If we are using a ship we need to use its center object.
   {
    Obj *centre = use_boat_find_center(obj); //return the center object
    if(centre == NULL)
     {
      // [U6 orig] plan 109i-42 §233: 0x34919:14's 0x2D04C keeps a part whose centre is gone (the hulls a death in the
      // walk left behind, §223); the deed (39-42) and range (46-52) tests read that part, then 0x2722E finds no 0x19C
      // its direction points at and does nothing (40) - no text
      if(obj->quality != 0 && !u6_deed_available(party, obj->quality))
       {
        scroll->display_string("\nA deed is required.\n");
        return true;
       }
      if(u6_vehicle_out_of_range(obj))
        return true;
      U6ObjListBridge::get()->vehicle_part_centre(obj);
      return true;
     }
    obj = centre;
   }

 if(obj->quality != 0 && obj->obj_n != OBJ_U6_RAFT)    //deed check (0x34A18: 0x19C / 0x19E)
   {
    // [U6 orig] plan 109 S4b(e): 0x34919:39-40 only reads the deed; nuvie's clearing of the deed / the skiff's take flag
    // moved to the boarding's commit below, on the object really deleted (a reused record keeps the vehicle object)
    if(!u6_deed_available(party, obj->quality))
      {
       scroll->display_string("\nA deed is required.\n");
       return true;
      }
   }

 if(u6_vehicle_out_of_range(obj))
    return true;
 // [U6 orig] plan 109 S15b-2 #12b: in the on-foot selector alias (2C54 == 8E50, the party on the map) 0x2722E runs
 // 0x274B5(1) on roster[count] (T: a member or record 0) before the boarding - not translated yet (b1/b2)
 if(original_active && player->u6_alias)
   {
    // [U6 orig] plan 109 S15b-2 #12b b1: T = record 0 - the aboard-switch sequence (0x274B5(1) leaves record 0 as N
    // at the centre, 0x185BE(2), the boarding); T a member (b2): not translated yet
    // plan 109 #12b b2: T a member - the same sequence on T (U6Vehicle::leave_full's sel)
    return u6_vehicle_switch(obj);
   }

 // walk to vehicle if necessary
 // [U6 orig] plan 107c: with the shadow list as the original's 0x2722E - the riders get off first (0x183B2's first
 // loop, 0x34C80) and the gathering walks the party there at once on the model (U6Gather.h), no timed walk
 // [U6 orig] plan 109i-40a: 0x2722E's party-mode reset 0x2B1AC (0x2732F) comes before 0x183B2's dismount and its
 // 0x1838C, whose egg hatching reads ds:17B6 (0x36C77) and whose walk reads the worktypes (0x2936B)
 bool reset_first = original_active && U6ObjListBridge::get()->active();
 if(reset_first) party->u6_party_mode_reset();
 // [U6 orig] plan 109i-41a-1b-3: 0x2737F/0x27396 put the centre on the vehicle before 0x183B2(2) - its dismount
 // 0x34C80 and 0x1838C read it; nothing puts the old one back (no restoring on a refused dismount either)
 if(reset_first) game->get_map_window()->u6_centre_override(true, obj->x, obj->y);
 if(!u6_party_dismount()) return true;
 if(original_active && !U6ObjListBridge::get()->active()) return true;
 if(!original_active && !u6_vehicle_cargo(obj,MapCoord(obj->x,obj->y,obj->z),false)) return true;
 if(!U6ObjListBridge::get()->active() && !party->is_at(obj->x, obj->y, obj->z))
   {
    if(!party->enter_vehicle(obj)) return true;
    return(true); // display prompt
   }

 // use it (replace ship with vehicle actor)
 // [U6 orig] plan 107: board_vehicle 0x2722E on the shadow list model first (U6Vehicle.h), then nuvie's objects
 bool translated = U6ObjListBridge::get()->vehicle_board(obj);
 if(original_active && !translated) return true;
 if(original_active && U6ObjListBridge::get()->vehicle_freed())
   return u6_board_written_out_vehicle();
 if(!original_active && !u6_vehicle_cargo(obj,MapCoord(obj->x,obj->y,obj->z),true)) return true;
 // [U6 orig] plan 109i-42 §225: the resurrection in the walk let a castle record reuse the vehicle's number - record 0
 // takes that record's word (0x2722E: objw[0] = objw[r]) and its count byte as HP (66E4[0] = 4EE4[2r]); that record is
 // deleted, the vehicle object stays where it was
 Obj *src = obj;
 if(original_active && U6ObjListBridge::get()->vehicle_reused())
   src = U6ObjListBridge::get()->vehicle_reused();
 if(src == obj && obj->quality != 0)
   {   // [U6 orig] plan 109 S4b(e): the deleted vehicle's deed and take flag (no field of record 0 keeps them; the
       // reused-record chain keeps the vehicle object with both, as the original)
    if(obj->obj_n == OBJ_U6_SKIFF)
       obj->set_ok_to_take(true);
    obj->quality = 0;
   }
 ship_actor->init_from_obj(src, ACTOR_CHANGE_BASE_OBJ_N);
 if(src != obj)
 {
   // [U6 orig] plan 109i-42 §225: record 0 is that word alone - a large body's parts are 0x1A62D's geometric pick, none on
   // the castle centre; nuvie's U6Actor::init made new body objects for such a type (no record): removed again
   std::list<Obj *> *made = ship_actor->get_surrounding_obj_list();
   if(made)
   {
     std::vector<Obj *> parts(made->begin(), made->end());
     ship_actor->unlink_surrounding_objects();
     for(size_t i = 0; i < parts.size(); i++)
       {
        obj_manager->remove_obj_from_map(parts[i]);
        delete_obj(parts[i]);
       }
   }
 }
 // [U6 orig] 0x273CB: record 0 goes to the centre - roster[0]'s square when a selected member's death in the gathering
 // ran 0x13B62 (plan 109i-42 §75); before set_actor, whose centre then follows it
 {
  int vx, vy, vz;
  if(original_active && U6ObjListBridge::get()->vehicle_record0(vx, vy, vz) && (vx != obj->x || vy != obj->y || vz != obj->z))
    ship_actor->u6_place((uint16)vx, (uint16)vy, (uint8)vz);
 }
 // [U6 orig] plan 109i-42 §223: 0x2722E leaves the hull records where they were; the ship's parts are those 0x1A62D
 // finds around record 0 (init_from_obj bound the old square's) - none when a death in the walk moved the centre
 if(original_active && ship_actor->get_obj_n() == OBJ_U6_SHIP)
   U6ObjListBridge::get()->vehicle_ship_parts();
 u6_board_vehicle_stats(ship_actor, src, !reset_first);
 if(src != obj)
   ship_actor->set_hp(src->qty & 0xFF);
 ship_actor->show(); // Swift!
 if(src != obj)
   {
    obj_manager->unlink_from_engine(src, false);     // a map or a contained record: 0x1AC65
    delete_obj(src);
   }
 else
   {
    obj_manager->remove_obj_from_map(obj);
    delete_obj(obj);
   }

 party->hide(); // set in-vehicle
 player->set_actor(ship_actor);
 if(U6ObjListBridge::get()->active()) party->get_actor(0)->u6_set_worktype_byte(WORKTYPE_U6_PLAYER); // [U6 orig] plan 112f: 0x2B1AC's 2 stays, 0x2722E writes no member's
 party->set_in_vehicle(true);
 party->u6_board_raw(); // [U6 orig] plan 109 S15a: 0x2722E:68-69 roster[count] = 0
 U6ObjListBridge::get()->vehicle_board_end();
 u6_board_view();
 // [U6 orig] plan 109i-42 §274: 0x2722E ends with 09A8 (0x274A8: the selected record now the vehicle - hornpipe for a ship)
 if(U6ObjListBridge::get()->active()) U6ObjListBridge::get()->music_select();
 return(true);
}

/* [U6 orig] plan 126 G16: 0x2737F/0x27396 put the centre 2C56/2C58 on the vehicle and 0x2722E ends with a redraw (0xE5F2) -
 * nuvie's map window follows only a step */
void U6UseCode::u6_board_view()
{
 if(U6ObjListBridge::get()->active() && player->is_mapwindow_centered())
   game->get_map_window()->centerMapOnActor(player->get_actor());
}

/* [U6 orig] board_vehicle 0x2722E: the party-mode reset 0x2B1AC (:43) comes first, then FUN_2aff_115f(0,
 * [U6 orig] roster[0]) (0x2C14F) copies the leader's record into vehicle actor 0 - obj flags, obj_n (except
 * [U6 orig] 0x177), qty/quality, status, STR, DEX, INT, magic, exp, hp, worktype, combat mode, target/follow
 * [U6 orig] and direction; movement points 0, level not copied - and board_vehicle then sets mpts = DEX,
 * [U6 orig] obj_n from the vehicle object, hp = the object's qty for every vehicle (0x273ED; skiffs and rafts
 * [U6 orig] carry qty 0, which is harmless: hits on them go to a party member, balloons ignore hits),
 * [U6 orig] alignment GOOD (status bits 5-6 = 2) and worktype 2. Only the fields nuvie's vehicle actor uses
 * [U6 orig] are copied; obj_n comes from init_from_obj at the call sites. */
void U6UseCode::u6_board_vehicle_stats(Actor *vehicle, Obj *obj, bool reset)
{
 U6ObjListBridge::get()->code_run(U6RefCode::H_SPLIT); // plan 113s S3: 0x2722E > 0x2C14F
 if(reset)
   party->u6_party_mode_reset();
 Actor *leader = party->get_actor(0);
 if(leader != NULL && leader != vehicle)
 {
   vehicle->set_strength(leader->get_strength());
   vehicle->set_dexterity(leader->get_dexterity());
   vehicle->set_intelligence(leader->get_intelligence());
   vehicle->set_magic(leader->get_magic());
   vehicle->set_exp(leader->get_exp());
   vehicle->set_combat_mode(leader->get_combat_mode());
 }
 vehicle->set_hp(obj->qty);
 vehicle->set_alignment(ACTOR_ALIGNMENT_GOOD);
 vehicle->set_moves_left(vehicle->get_dexterity());
 vehicle->set_worktype(WORKTYPE_U6_PLAYER);
}

inline Obj *U6UseCode::use_boat_find_center(Obj *obj)
{
 Obj *new_obj;
 uint16 x, y;
 uint8 ship_direction = (obj->frame_n % 8) / 2; //find the direction based on the frame_n

 if(obj->frame_n >= 8 && obj->frame_n < 16) //center obj
  return obj;

 x = obj->x;
 y = obj->y;

 if(obj->frame_n < 8) //front obj
   {
    switch(ship_direction)
      {
       case NUVIE_DIR_N : y++; break;
       case NUVIE_DIR_E : x--; break;
       case NUVIE_DIR_S : y--; break;
       case NUVIE_DIR_W : x++; break;
      }
   }
 else
   {
    if(obj->frame_n >= 16 && obj->frame_n < 24) //back obj
      {
       switch(ship_direction)
         {
          case NUVIE_DIR_N : y--; break;
          case NUVIE_DIR_E : x++; break;
          case NUVIE_DIR_S : y++; break;
          case NUVIE_DIR_W : x--; break;
         }
      }
   }

 new_obj = obj_manager->get_objBasedAt(x,y,obj->z,true);

 if(new_obj != NULL && new_obj->obj_n == OBJ_U6_SHIP)
   return new_obj;

 return NULL;
}

inline bool U6UseCode::use_boat_find_land(uint16 *x, uint16 *y, uint8 *z)
{
 if(map->is_passable(*x, *y-1, *z))  //UP
   {
    *y = *y - 1;
    return true;
   }
 if(map->is_passable(*x+1, *y, *z)) //RIGHT
   {
    *x = *x + 1;
    return true;
   }
 if(map->is_passable(*x, *y+1, *z)) //DOWN
   {
    *y = *y + 1;
    return true;
   }
 if(map->is_passable(*x-1, *y, *z)) //LEFT
   {
    *x = *x - 1;
    return true;
   }

 return false;
}

/* [U6 orig] leave_vehicle(1) 0x274B5 as used by use_vehicle 0x34919 once find_land has found an enterable
 * [U6 orig] neighbour (find_land is only a yes/no gate - the party does not go to that square):
 * [U6 orig]   the vehicle becomes an object on its own square (obj/frame word copied, qty = hp, quality 0,
 * [U6 orig]   status 1 = OK_TO_TAKE: created with 1|0x20 at 0x1A8B9, 0x20 cleared at 0x2754C), actor 0 is
 * [U6 orig]   emptied and parked, and party_teleport(2) 0x185BE puts the whole party on the vehicle's square,
 * [U6 orig]   picks the leader, runs the formation five times and sets mpts = dex (here Player::move).
 * [U6 orig]   A balloon object is turned into the folded balloon 0x1A4 (frame 0) only after that (0x349D2).
 * [U6 orig] Ship, skiff and raft tiles are forced passable (tileflag3 0x04), so the party can stand there
 * [U6 orig] and walk off; a balloon left over water leaves the leader on the water square (as in DOS). */
void U6UseCode::u6_vehicle_leave(Actor *vehicle)
{
 // plan 109 F4c-2b: 274B5's replacement vehicle create and 185BE's roster relocation with a member whose record is a map
 // object (and the free chain running on through the cut records) - not translated yet
 if(U6ObjListBridge::get()->active() && (!U6ObjListBridge::get()->f4c_actors.empty() || !U6ObjListBridge::get()->f4c_contained.empty()))
   U6ObjListBridge::get()->vehicle_untranslated("leaving the vehicle with a party member's record taken as a map object (free L F4c: 274B5 / 185BE)");
 MapCoord loc = vehicle->get_location();
 bool balloon = (vehicle->get_obj_n() == OBJ_U6_INFLATED_BALLOON);
 // [U6 orig] plan 109i-41a-1b-3: 0x274B5 reads the centre as the vehicle's square (0x274E6, 0x2758F) and writes none;
 // fix its value now - the selected actor is still actor 0, which is parked at 0,0 below before the selection changes
 if(!game->get_map_window()->u6_centre_on)
 {
   uint16 kx, ky;
   game->get_map_window()->u6_effect_centre(kx, ky);
   game->get_map_window()->u6_centre_override(true, kx, ky);
 }
 // [U6 orig] plan 107: 0x274B5(1) and 0x185BE's first loop on the shadow list model first (U6Vehicle.h); nuvie's
 // moves to those squares are then skipped there, the formation's moves are mirrored as usual
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 const bool run = bridge->vehicle_leave(); // plan 113o O2b: checked; the model's 0x274B5 runs when nuvie's party is out

 Obj *obj = vehicle->make_obj();
 obj->qty = vehicle->get_hp(); // Hull Strength
 obj->quality = 0;
 obj->status = OBJ_STATUS_OK_TO_TAKE;

 vehicle->unlink_surrounding_objects();
 vehicle->hide();
 if(!run || !bridge->wt_moved()) // (else 0x274B5's own byte write, in its place)
   vehicle->set_worktype(0);
 vehicle->obj_n = 0; //OBJ_U6_NO_VEHICLE
 vehicle->frame_n = 0;
 const uint8 mpts0 = vehicle->get_moves_left();
 vehicle->init();
 if(run) vehicle->u6_set_mpts(mpts0); // [U6 orig] 0x274B5 leaves ds:8D4A[0] alone
 vehicle->move(0,0,0,ACTOR_FORCE_MOVE);

 obj_manager->add_obj(obj, OBJ_ADD_TOP);

 if(!run) party->show();
 party->set_in_vehicle(false);
 Actor *leader = party->get_leader_actor();
 player->u6_keep_centre = true; // [U6 orig] plan 109i-41a: 0x274B5 writes no centre
 bool done = false;
 if(run)
 {
   player->set_actor(party->get_actor(0), true); // 0x2757C: 2C54 = 0 (the worktypes are 0x13B62's)
   done = bridge->vehicle_leave_end(obj, loc.x, loc.y);
   if(!done) party->show();
 }
 if(!done)
 {
   player->set_actor(leader ? leader : party->get_actor(0));
   player->move(loc.x, loc.y, loc.z, false);
 }
 player->u6_keep_centre = false;

 if(balloon)
 {
   obj->obj_n = OBJ_U6_BALLOON;
   obj->frame_n = 0;
   bridge->vehicle_folded(obj); // 34919.c 34: the record's word (plan 113o)
   game->get_view_manager()->u6_cache_count_shown(); // [U6 orig] plan 109 §513 C1a: 34919.c 35 0x1E272(E709) after 0x1A7 -> 0x1A4
   game->get_view_manager()->u6_cache_fill_shown(); // (C2a: its slots)
   game->get_view_manager()->u6_e70f_clear(); // (2b: its 0x1E272's 0x1E27E)
   if(!game->get_view_manager()->u6_latent_1df45_hang(true, "balloon")) // [U6 orig] plan 109 §513 R2b-2b3b-1b-3i: the latent state (not tested)
     game->get_view_manager()->u6_redraw_1df45_ungated(); // (C3-2: its 0x1DF45, no 04C0 test)
 }
 if(bridge->active()) bridge->music_select(); // [U6 orig] plan 109i-42 §274: 0x274B5 ends with 09A8 (0x275AD)
}

/* [U6 orig] find_land 0x34854 (FUN_2f69_51c4): can the Avatar (roster slot 0) step off the vehicle?
 * [U6 orig] Ship (0x19C): only the two squares abeam of the hull - frame bit 1 clear (heading N/S):
 * [U6 orig]   (+1,0) then (-1,0); frame bit 1 set (heading E/W): (0,+1) then (0,-1) (tables ds:1D4B/1D53,
 * [U6 orig]   ds:1D49/1D51). Other vehicles: the 8 neighbours in order N,NE,E,SE,S,SW,W,NW
 * [U6 orig]   (ds:1D49/1D51). Each square is tested with can_move_to(0x25D7F) for the Avatar, which
 * [U6 orig]   allows damaging tiles and blocks on actors. Returns the first square found. */
bool U6UseCode::u6_vehicle_find_land(Actor *vehicle, uint16 *x, uint16 *y, uint8 *z)
{
 const sint8 dx[8] = {0, 1, 1, 1, 0, -1, -1, -1};
 const sint8 dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
 Actor *avatar = party->get_actor(0);
 if(avatar == NULL)
   return use_boat_find_land(x, y, z);

 uint8 n = 8, order[8] = {0, 1, 2, 3, 4, 5, 6, 7};
 if(vehicle->obj_n == OBJ_U6_SHIP)
 {
   n = 2;
   if((vehicle->frame_n & 2) == 0) { order[0] = 2; order[1] = 6; } // E, W
   else                            { order[0] = 4; order[1] = 0; } // S, N
 }
 for(uint8 i = 0; i < n; i++)
 {
   uint16 nx = WRAPPED_COORD(*x + dx[order[i]], *z), ny = WRAPPED_COORD(*y + dy[order[i]], *z);
   U6ObjListBridge::get()->land_read(nx, ny, *z);
   if(avatar->check_move(nx, ny, *z, ACTOR_IGNORE_DANGER | ACTOR_IGNORE_PARTY_MEMBERS))
   {
     *x = nx; *y = ny;
     return true;
   }
 }
 return false;
}

/* [U6 orig] use_vehicle 0x34919 (other-vehicle branch) + board_vehicle 0x2722E while already aboard:
 * [U6 orig]   ship/skiff target with a deed number and no deed in the party -> "A deed is required."
 * [U6 orig]   (ds:2662); target not within |dx|<2,|dy|<2 of the leader -> "\n%s!\n" with message 15
 * [U6 orig]   "Out of range"; otherwise board_vehicle: leave_vehicle(1) turns the current vehicle into an
 * [U6 orig]   object at the current spot (qty = hp) and, if it is a skiff (0x19E) or raft (0x19F), that
 * [U6 orig]   object is put into the new vehicle actor's inventory (FUN_194c_20dd(0x10, 0, idx)) instead
 * [U6 orig]   of staying on the map. The party stays hidden in vehicle actor 0.
 * [U6 orig]   Like every boarding, the new vehicle actor gets the leader's stats (u6_board_vehicle_stats). */
/* [U6 orig] 0x34A62..0x34A84 (plan 109i-41a-2): with the shadow list the vehicle must be next to the centre ds:2C56/2C58
 * (|dx|, |dy| <= 1, signed, no wrap), else "\n%s!\n" with "Out of range" (ds:1F24, ds:DE2); without it nuvie's own range
 * rule (and its walk to a distant vehicle) stays. */
/* [U6 orig] plan 109 §474: 0x34919 for the ghost record 0 (the party not aboard): the solo-mode refusal (:20 / 57), the
 * deed for a skiff / ship word with a nonzero quantity high byte ds:4EE5[2r] (:39-41; a raft has none), the centre's
 * neighbour test (:44-49), then 0x2722E(0) (no water test here). nuvie: the model's board (vehicle_board_ghost), then
 * actor 0 is record 0's word 0 (hidden on its square), the party aboard it - the next turn loop finds no player (the
 * soft-lock, §218) */
bool U6UseCode::u6_use_ghost_vehicle(Obj *obj)
{
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 if(!player->in_party_mode())
   {
    scroll->display_string("Not in solo mode!\n"); // ds:263A
    return true;
   }
 const int t0 = bridge->model().objw[0] & 0x3FF;
 const uint8 deed = (uint8)((bridge->model().qty[0] >> 8) & 0xFF);
 if((t0 == 0x19C || t0 == 0x19E) && deed != 0 && !u6_deed_available(party, deed))
   {
    scroll->display_string("\nA deed is required.\n");
    return true;
   }
 if(u6_vehicle_out_of_range(obj))
   return true;
 party->u6_party_mode_reset();                                         // 0x2722E:43 0x2B1AC
 game->get_map_window()->u6_centre_override(true, obj->x, obj->y);    // 0x2737F / 0x27396: the centre on record 0
 if(!u6_party_dismount()) return true;
 if(!bridge->active()) return true;
 if(!bridge->code_run(U6RefCode::H_SPLIT)) return true;                 // plan 113s S3: 0x2C14F
 if(!bridge->vehicle_board_ghost()) return true;
 Actor *v = actor_manager->get_actor(0);
 int vx, vy, vz;
 bridge->vehicle_record0(vx, vy, vz);
 v->u6_place((uint16)vx, (uint16)vy, (uint8)vz);
 // [U6 orig] 0x2722E:52-59 (codex): 0x2C14F's leader copy, mpts = DEX, HP = qty[0] (the copied leader's count byte),
 // status (& 0x9F) | 0xC0 and WT 2 on record 0 - plain byte writes (no setter side effects on a word-0 actor)
 Actor *leader = party->get_actor(0);
 if(leader != NULL && leader != v)
 {
   v->set_strength(leader->get_strength());
   v->set_dexterity(leader->get_dexterity());
   v->set_intelligence(leader->get_intelligence());
   v->set_magic(leader->get_magic());
   v->set_exp(leader->get_exp());
   v->set_combat_mode(leader->get_combat_mode());
 }
 v->set_hp(bridge->model().qty[0] & 0xFF);
 v->set_moves_left(v->get_dexterity());
 v->u6_set_status_byte(bridge->model().astat[0]);
 if(party->u6_count() <= 16 || !bridge->wt_moved())                   // (plan 113o O5: else the run's own write, before 0x1AC65)
   v->u6_set_worktype_byte(WORKTYPE_U6_PLAYER);
 static_cast<U6Actor *>(v)->u6_set_type_keep_frame(0);                 // record 0's word 0 (0x1AC65(0))
 v->set_frame_n(0);
 v->hide();
 party->hide();
 player->set_actor(v, true);                                          // (codex: the members keep their worktypes)
 party->set_in_vehicle(true);
 party->u6_board_raw();
 bridge->vehicle_board_ghost_end();
 return true;
}

/* [U6 orig] plan 109 §512: the selected member's death in the boarding walk ran 0x13B62 with roster[0] parked on level 0xF -
 * its window wrote the vehicle's block out, so 0x2722E:56-59 gave record 0 that record's cleared word (0) and its count byte
 * as HP; the vehicle object stays in the written-out block. Record 0 is a word-0 actor on the model's centre (level 0xF: the
 * view follows the whole 2C5A word, MapWindow::u6_center_word), the party inside - no WT-2 record with a word: the turn
 * loop's soft-lock (plan 109i-42 §218) as the original */
bool U6UseCode::u6_board_written_out_vehicle()
{
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bridge->code_run(U6RefCode::H_SPLIT); // plan 113s S3: 0x2C14F
 Actor *v = actor_manager->get_actor(0);
 int vx, vy, vz;
 bridge->vehicle_record0(vx, vy, vz);
 v->u6_place((uint16)vx, (uint16)vy, (uint8)vz);
 // [U6 orig] 0x2722E:52-59: 0x2C14F's leader copy, mpts = DEX, HP = r's count byte, status (& 0x9F) | 0xC0, WT 2 - byte writes
 Actor *leader = party->get_actor(0);
 if(leader != NULL && leader != v)
 {
   v->set_strength(leader->get_strength());
   v->set_dexterity(leader->get_dexterity());
   v->set_intelligence(leader->get_intelligence());
   v->set_magic(leader->get_magic());
   v->set_exp(leader->get_exp());
   v->set_combat_mode(leader->get_combat_mode());
 }
 v->set_hp((uint8)bridge->vehicle_freed_hp());
 v->set_moves_left(v->get_dexterity());
 v->u6_set_status_byte(bridge->model().astat[0]);
 v->u6_set_worktype_byte(WORKTYPE_U6_PLAYER);
 static_cast<U6Actor *>(v)->u6_set_type_keep_frame(0);                 // record 0's word 0 (r's cleared word)
 v->set_frame_n(0);
 v->hide();
 party->hide();
 player->set_actor(v, true);
 party->set_in_vehicle(true);
 party->u6_board_raw();
 bridge->vehicle_board_end();
 if(vz <= 5)
   u6_board_view();
 else if(bridge->active())
   game->get_map_window()->u6_center_word((uint16)vx, (uint16)vy, (uint16)vz);
 return true;
}

bool U6UseCode::u6_vehicle_out_of_range(Obj *obj)
{
 if(!U6ObjListBridge::get()->active())
   return UseCode::out_of_use_range(obj, true);
 uint16 cx, cy;
 game->get_map_window()->u6_effect_centre(cx, cy);
 if(abs((int)obj->x - (int)cx) > 1 || abs((int)obj->y - (int)cy) > 1)
 {
   scroll->display_string("\nOut of range!\n");
   return true;
 }
 return false;
}

bool U6UseCode::u6_vehicle_switch(Obj *target)
{
 bool original_active = U6ObjListBridge::get()->active();
 Actor *vehicle = actor_manager->get_actor(0);
 MapCoord vloc = vehicle->get_location();
 // [U6 orig] plan 109 S15b-2 #12b b1: the on-foot alias with T = record 0 - 0x274B5(1) acts on record 0 at the frozen
 // centre (2C56 / 2C58 / 2C5A) while the party stands on the map
 const bool alias0 = original_active && player->u6_alias && player->get_actor() == vehicle && !party->is_in_vehicle();
 // [U6 orig] plan 109 S15b-2 #12b b2: T a member (roster[8E50]) - 0x274B5(1) makes T's word an object on the centre and
 // T gold (0x58) with worktype 0 (274B5:11-30); 0x185BE's party mode then makes it a follower again (WT 1)
 Actor *aliasT = (original_active && player->u6_alias && player->get_actor() != vehicle && !party->is_in_vehicle()) ? player->get_actor() : NULL;
 const uint16 alias_w0 = alias0 ? (uint16)((vehicle->get_obj_n() & 0x3FF) | (vehicle->get_frame_n() << 10))
                       : aliasT ? (uint16)((aliasT->get_obj_n() & 0x3FF) | (aliasT->get_frame_n() << 10)) : 0;
 const uint8 alias_hp = aliasT ? (uint8)(aliasT->get_hp() & 0xFF) : 0;
 if(alias0 || aliasT)
   {
    game->get_map_window()->u6_effect_centre(vloc.x, vloc.y);
    vloc.z = (uint8)U6ObjListBridge::get()->model().level;
   }

 if((target->obj_n == OBJ_U6_SHIP || target->obj_n == OBJ_U6_SKIFF) && target->quality != 0
    && !u6_deed_available(party, target->quality))
 {
   scroll->display_string("\nA deed is required.\n");
   return true;
 }
 MapCoord c = vloc;
 game->get_map_window()->u6_effect_centre(c.x, c.y); // [U6 orig] 0x34A62..0x34A84: against the centre (plan 109i-41a-2)
 if(target->z != vloc.z || abs((sint16)target->x - (sint16)c.x) >= 2
    || abs((sint16)target->y - (sint16)c.y) >= 2)
 {
   scroll->display_string("\nOut of range!\n");
   return true;
 }
 Obj *used = target;
 if(!original_active && target->obj_n == OBJ_U6_SHIP) // the active bridge returns the original centre
 {
   target = use_boat_find_center(target);
   if(target == NULL)
   {
     scroll->display_string("\nShip not usable\n");
     return true;
   }
 }
 // [U6 orig] plan 107c-2: the whole sequence on the model first (0x34919's prelude 0x1B59D(0x10, target, 0) when a
 // skiff boards a ship; 0x2722E aboard: 0x274B5(1) with the formation, the gathering, the boarding); nuvie's direct
 // handling below runs inside the transaction and its old vehicle object is bound at the end; the model is given the used part (0x2722E finds the centre)
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 // [U6 orig] plan 109i-40b: 0x2722E's party-mode reset 0x2B1AC (0x2732F) comes before 0x274B5(1) and the gathering's
 // 0x1838C (its hatching reads ds:17B6, its walk the worktypes)
 bool reset_first = original_active && bridge->active();
 if(reset_first) party->u6_party_mode_reset();
 bool translated = bridge->vehicle_switch(used, used->obj_n == OBJ_U6_SHIP && vehicle->get_obj_n() == OBJ_U6_SKIFF,&target);
 if(original_active && !translated) return true;
 if(!original_active && !u6_vehicle_cargo(target,MapCoord(target->x,target->y,target->z),true)) return true;
 // [U6 orig] plan 109 S4b(c): the castle record X that reused the target's number gives record 0 its word / count and is
 // deleted; the target keeps its deed and flags where it was (S4b(e)'s rule)
 Obj *src = (original_active && bridge->vehicle_reused()) ? bridge->vehicle_reused() : target;
 if(src == target && target->quality != 0)
 {
   if(target->obj_n == OBJ_U6_SKIFF) target->set_ok_to_take(true);
   target->quality = 0;
 }

 // [U6 orig] plan 109i-42 §224: the selected Avatar's death in the walk left nuvie's party on foot with the old skiff /
 // raft made an object already (0x274B5(1)'s state; GatherRun::death -> U6ObjListBridge::aboard_promote_leave)
 Obj *promoted_old = NULL;
 bool promoted = original_active && bridge->take_aboard_promote(&promoted_old);
 if(promoted && !promoted_old) return true;      // stopped there
 // current vehicle becomes an object (leave_vehicle(1): qty = hp, frame kept)
 Obj *old_vehicle = NULL;
 if(alias0 || aliasT)
 {
   // [U6 orig] plan 109 S15b-2 #12b b1 / b2: 0x274B5(1)'s N - T's word on entry, qty = HP[T], flags 1, on the centre
   old_vehicle = new Obj();
   old_vehicle->obj_n = alias_w0 & 0x3FF; old_vehicle->frame_n = alias_w0 >> 10;
   old_vehicle->qty = aliasT ? alias_hp : (vehicle->get_hp() & 0xFF); old_vehicle->quality = 0;
   old_vehicle->set_ok_to_take(true);
   old_vehicle->x = vloc.x; old_vehicle->y = vloc.y; old_vehicle->z = vloc.z;
 }
 else
   old_vehicle = promoted ? promoted_old : vehicle->make_obj();
 const bool alias_any = alias0 || aliasT;
 if(!promoted && !alias_any)
 {
   old_vehicle->qty = vehicle->get_hp();
   old_vehicle->quality = 0;
 }
 if(aliasT)
 {
   // [U6 orig] 274B5:28-30: T's word 0x58 (frame 0); its worktype 0 there is undone by 0x185BE's party mode (U6Gather
   // party_mode: an uncharmed follower 1) - nuvie keeps the follower's; the projection keeps sync_payload from
   // writing T's old word back into the model
   static_cast<U6Actor *>(aliasT)->u6_set_type_keep_frame(0x58);
   aliasT->set_frame_n(0);
 }
 bool stow = !alias_any && (old_vehicle->obj_n == OBJ_U6_SKIFF || old_vehicle->obj_n == OBJ_U6_RAFT);
 if(!promoted && !alias_any)
   vehicle->unlink_surrounding_objects();
 // [U6 orig] plan 109 S4b(c): L's number reused by a castle record Y: Y goes into record 0, the old skiff / raft stays on the
 // entry centre (0x274B5(1)'s square) in the written-out block
 bool left_swapped = original_active && stow && bridge->vehicle_left_stow(vehicle);
 if(left_swapped)
 {
   old_vehicle->x = vloc.x; old_vehicle->y = vloc.y; old_vehicle->z = vloc.z;
   obj_manager->add_obj(old_vehicle, OBJ_ADD_TOP);
   stow = false;
 }
 else if(!stow)
   obj_manager->add_obj(old_vehicle, OBJ_ADD_TOP);

 // board the target (same steps as the normal boarding at the end of use_boat)
 vehicle->init_from_obj(src, ACTOR_CHANGE_BASE_OBJ_N);
 // [U6 orig] plan 109i-42 §224: 0x273CB puts record 0 on the centre of that moment (the castle after the resurrection,
 // roster[0]'s square after a selected member's death); the ship's parts are 0x1A62D's pick there (§223)
 {
  int vx, vy, vz;
  if(original_active && bridge->vehicle_record0(vx, vy, vz) && (src != target || vx != target->x || vy != target->y || vz != target->z))
    vehicle->u6_place((uint16)vx, (uint16)vy, (uint8)vz);
 }
 if(original_active && vehicle->get_obj_n() == OBJ_U6_SHIP)
   bridge->vehicle_ship_parts();
 u6_board_vehicle_stats(vehicle, src, !reset_first);
 if(src != target)
   vehicle->set_hp(src->qty & 0xFF);
 vehicle->show();
 if(src != target)
 {
   obj_manager->unlink_from_engine(src, false);       // a map or a contained record: 0x1AC65
   delete_obj(src);
 }
 else
 {
   obj_manager->remove_obj_from_map(target);
   delete_obj(target);
 }

 if(stow)
   vehicle->inventory_add_object_nostack(old_vehicle);
 if(promoted || alias_any)
 {
   // the boarding's end as use_boat's: the party in the vehicle, actor 0 selected (plan 109 #12b b1 / b2: the alias too)
   party->hide();
   player->set_actor(vehicle);
   if(U6ObjListBridge::get()->active()) party->get_actor(0)->u6_set_worktype_byte(WORKTYPE_U6_PLAYER); // [U6 orig] plan 112f: 0x2B1AC's 2 stays, 0x2722E writes no member's
   party->set_in_vehicle(true);
   party->u6_board_raw(); // [U6 orig] plan 109 S15a: 0x2722E:68-69 roster[count] = 0
 }
 else
   party->u6_board_raw(); // plan 113o O2c: 0x2722E writes them at every boarding (past the 16th other variables)

 bridge->vehicle_sequence_end(old_vehicle);
 u6_board_view();
 // [U6 orig] plan 109i-42 §274: a switch is 274B5(1) (its 09A8 with the member on foot) then 2722E (its 09A8)
 if(bridge->active()) { bridge->music_select(true); bridge->music_select(); }
 return true;
}

/* [U6 orig] leave_vehicle(0) 0x274B5 (FUN_25d7_1745), reached from use_vehicle when the party uses its
 * [U6 orig] own ship, no land is adjacent and a skiff is aboard: the ship becomes an object at the current
 * [U6 orig] spot (qty = hp), the first skiff/raft in actor 0's inventory is moved to that spot and
 * [U6 orig] board_vehicle(skiff) is called at once, so the party ends up in the skiff on top of the ship. */
bool U6UseCode::u6_vehicle_exit_to_skiff()
{
 bool original_active = U6ObjListBridge::get()->active();
 Actor *vehicle = actor_manager->get_actor(0);
 MapCoord loc = vehicle->get_location();
 Obj *skiff = NULL;
 U6LList *inventory = vehicle->get_inventory_list();
 for(U6Link *link = inventory->start(); link != NULL; link = link->next)
 {
   Obj *o = (Obj *)link->data;
   if(o->obj_n == OBJ_U6_SKIFF || o->obj_n == OBJ_U6_RAFT)
   {
     skiff = o;
     break;
   }
 }
 if(skiff == NULL)
   return false;

 // [U6 orig] plan 107c-2: 0x274B5(0) and 0x2722E(skiff) on the model first, nuvie's handling inside the transaction
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bool translated = bridge->vehicle_exit_skiff(&skiff);
 if(original_active && !translated) return true; // handled refusal: keep the original prefix, no land message / fallback
 if(!original_active && !u6_vehicle_cargo(skiff,loc,true)) return true;

 vehicle->inventory_remove_obj(skiff, false);
 skiff->x = loc.x; skiff->y = loc.y; skiff->z = loc.z;

 Obj *ship = vehicle->make_obj();
 ship->qty = vehicle->get_hp(); // Hull Strength
 ship->quality = 0;
 vehicle->unlink_surrounding_objects();
 obj_manager->add_obj(ship, OBJ_ADD_TOP);

 vehicle->init_from_obj(skiff, ACTOR_CHANGE_BASE_OBJ_N);
 // [U6 orig] plan 109i-40b: with the shadow list the reset 0x2B1AC ran inside the bridge's sequence, after 0x274B5(0)'s
 // formation and before the gathering's 0x1838C (U6ObjListBridge::seq_update)
 u6_board_vehicle_stats(vehicle, skiff, !original_active);
 vehicle->show();
 delete_obj(skiff);
 party->u6_board_raw(); // plan 113o O2c
 bridge->vehicle_sequence_end(ship);
 u6_board_view();
 // [U6 orig] plan 109i-42 §274: leaving to a skiff is 274B5(0) with 2722E(skiff) inside - two 09A8 (both aboard)
 if(bridge->active()) { bridge->music_select(); bridge->music_select(); }
 return true;
}

/* construct a balloon using the balloon plans */
bool U6UseCode::use_balloon_plans(Obj *obj, UseCodeEvent ev)
{
 if(ev != USE_EVENT_USE) return false;
 scroll->display_string("\n");
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bool was_active = bridge->active();
 int missing = bridge->balloon_plans();
 const char *messages[4] = { "Missing a mammoth silk bag.\n", "Missing a balloon basket.\n",
                             "Missing a cauldron.\n", "Missing a rope.\n" };
 if(missing >= 0)
 {
    for(int i = 0; i < 4; ++i) if(missing & (1 << i)) scroll->display_string(messages[i]);
    if(!missing) scroll->display_string("Done!\n");
    return true;
 }
 if(was_active) return true; // a preflight refusal must not mutate through the compatibility path
 // [U6 orig] 0x33E83: first available owner per material, then re-search and delete the whole record.
 Actor *owners[4] = { NULL, NULL, NULL, NULL };
 missing = 0;
 for(int i = 0; i < 4; ++i)
 {
    for(int j = 0; j < party->get_party_size(); ++j)
    {
        Actor *a = party->get_actor(j);
        if(game->get_event()->u6_actor_available(a, "balloon") && a->inventory_get_object(U6Balloon::PARTS[i], 0, OBJ_NOMATCH_QUALITY))
            { owners[i] = a; break; }
    }
    if(!owners[i]) { missing |= 1 << i; scroll->display_string(messages[i]); }
 }
 if(missing) return true;
 // The original spills a deleted material's children. The compatibility path cannot preserve that list
 // order, so refuse before any deletion rather than recursively destroying the contents.
 for(int i = 0; i < 4; ++i)
 {
    Obj *part = owners[i]->inventory_get_object(U6Balloon::PARTS[i], 0, OBJ_NOMATCH_QUALITY);
    if(!part || (part->container && part->container->start())) return true;
 }
 for(int i = 0; i < 4; ++i)
 {
    Obj *part = owners[i]->inventory_get_object(U6Balloon::PARTS[i], 0, OBJ_NOMATCH_QUALITY);
    if(part) { obj_manager->unlink_from_engine(part); delete_obj(part); }
 }
 Actor *actor = player->get_actor();
 MapCoord p = actor->get_location();
 Obj *balloon = new_obj(OBJ_U6_BALLOON, 0, p.x, p.y, p.z);
 if(balloon && obj_manager->add_obj(balloon))
 {
    balloon->set_ok_to_take(true);
    balloon->status &= ~OBJ_STATUS_TEMPORARY;
    actor->set_movement_flags(actor->get_movement_flags() & 0xF7);
    scroll->display_string("Done!\n");
 }
 return true;
}

/* USE: balloon. (entire party)
 */
bool U6UseCode::use_balloon(Obj *obj, UseCodeEvent ev)
{
 bool original_active = U6ObjListBridge::get()->active();
 Actor *balloon_actor;
 MapCoord spot(0,0,0);
 uint16 lx, ly;
 uint8 lz;

 if(ev != USE_EVENT_USE)
    return(false);

 // [U6 orig] 0x35D40/0x34053 (folded) and 0x35C56/0x34919 (inflated) act for the selected actor roster[ds:2C54]
 // [U6 orig] alone - there is no "first mobile member" (plan 109i-42 §129: nuvie's party leader was NULL, a crash,
 // [U6 orig] when every member was held, asleep or paralysed). 0x35D40 reads ds:2C5A, the selected actor's layer;
 // [U6 orig] 0x35C56/0x34919 have no layer check at all - the inflated balloon's 1..4 check below is nuvie's own
 // [U6 orig] plan 109 §502: the ghost record 0 with the inflated balloon's word (the raise aboard it, §499) used as actor 0 -
 // 0x35C56 -> 0x34919 not aboard -> 0x2722E(0), as the skiff's ghost (use_boat, §474); before nuvie's own layer check
 if(obj->obj_n == OBJ_U6_INFLATED_BALLOON && U6ObjListBridge::get()->active() && U6ObjListBridge::get()->ghost0
    && U6ObjListBridge::get()->use_actor_target == 0 && !obj->is_on_map())
   return u6_use_ghost_vehicle(obj);
 spot = player->get_actor()->get_location();
 if (obj->obj_n == OBJ_U6_BALLOON && spot.z != 0 && spot.z != 5) // (0x34919 has no layer test: plan 126 G13)
 {
   scroll->display_string("\nNot usable\n");
   return(true);
 }
 
 if(obj->obj_n == OBJ_U6_BALLOON)
 {
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bool was_active = bridge->active();
    int result = bridge->balloon_inflate(obj);
    if(result >= 0)
    {
        scroll->display_string(result ? "\nDone!\n" : "\nNo room!\n");
        if(game->get_view_manager()->get_current_view() == (View *)game->get_view_manager()->get_inventory_view())
          { game->get_view_manager()->u6_cache_count_shown();
            if(game->get_view_manager()->u6_latent_1df45_hang(true, "use")) return true; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3k: that 0x1E272's 0x1DF45 in the latent state
            game->get_view_manager()->u6_e70f_1e272(); } // [U6 orig] plan 109 §513 C1a / 2b: 34053.c 44 0x1E272(E709) when 04C0 is 0x92 (the cells; no redraw - recorded)
        return true;
    }
    if(was_active || (obj->container && obj->container->start())) return true;
    // [U6 orig] 0x34053: delete the folded record, create a new permanent frame3 balloon at the selected actor.
    spot = player->get_actor()->get_location();
    obj_manager->unlink_from_engine(obj);
    delete_obj(obj);
    Obj *inflated = new_obj(OBJ_U6_INFLATED_BALLOON,3,spot.x,spot.y,spot.z);
    inflated->qty = 0; inflated->quality = 0;
    inflated->status &= ~(OBJ_STATUS_TEMPORARY | OBJ_STATUS_OK_TO_TAKE);
    obj_manager->add_obj(inflated,OBJ_ADD_TOP);
    bool placed = false;
    for(int i = 0; i < 3 && !placed; ++i) for(int j = 0; j < 3; ++j)
        if((i != 0 || j != 0) && U6Actor::u6_can_place(NULL,inflated,spot.x+i-1,spot.y+j-1,spot.z,false)) // ds:17B4 = 0 (§114-k)
        {
            obj_manager->moveto_map(inflated,MapCoord(spot.x+i-1,spot.y+j-1,spot.z));
            placed = true; break;
        }
    scroll->display_string(placed ? "\nDone!\n" : "\nNo room!\n");
    if(game->get_view_manager()->get_current_view() == (View *)game->get_view_manager()->get_inventory_view())
      { game->get_view_manager()->u6_cache_count_shown();
        if(game->get_view_manager()->u6_latent_1df45_hang(true, "use")) return true; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3k: as above
        game->get_view_manager()->u6_e70f_1e272(); } // [U6 orig] plan 109 §513 C1a / 2b: 34053.c 44 0x1E272(E709) when 04C0 is 0x92 (the cells; no redraw - recorded)
    return true;
 }

 balloon_actor = actor_manager->get_actor(0); //get the vehicle actor.

 if(obj->is_in_inventory() || obj->is_in_container()) // [U6 orig] 0x35C56
  {
   scroll->display_string("\nNot usable\n");
   return true;
  }
 if(!player->in_party_mode()) // [U6 orig] plan 126 G13: as use_boat
  {
   scroll->display_string("Not in solo mode!\n");
   return true;
  }
 // get out of balloon
 // [U6 orig] use_vehicle 0x34919: a balloon on the map used from another vehicle is boarded
 // [U6 orig] (board_vehicle 0x2722E; a skiff/raft is stowed), see u6_vehicle_switch.
 if(party->is_in_vehicle())
  {
   if(obj->is_on_map() && obj->obj_n == OBJ_U6_INFLATED_BALLOON)
     return u6_vehicle_switch(obj);

   balloon_actor->get_location(&lx,&ly,&lz); //retrieve actor position for land check.
   game->get_map_window()->u6_effect_centre(lx, ly); // [U6 orig] 0x349A9: find_land 0x34854 from the centre (plan 109i-41a-2)

   if(u6_vehicle_find_land(balloon_actor, &lx,&ly,&lz)) //we must be next to land to disembark
      u6_vehicle_leave(balloon_actor);
   else
      scroll->display_string("\nOnly next to land.\n");

   return true;
  }

  if(u6_vehicle_out_of_range(obj))
    return true;
  // [U6 orig] plan 109 S15b-2 #12b: the on-foot selector alias - 0x274B5(1) on roster[count] first (not translated yet)
  if(U6ObjListBridge::get()->active() && player->u6_alias)
    {
     // [U6 orig] plan 109 S15b-2 #12b b1 / b2 (see use_boat): T record 0 or a member
     return u6_vehicle_switch(obj);
    }
 // walk to vehicle if necessary
 // [U6 orig] plan 107c: with the shadow list as the original's 0x2722E - the riders get off first (0x183B2's first
 // loop, 0x34C80) and the gathering walks the party there at once on the model (U6Gather.h), no timed walk
 // [U6 orig] plan 109i-40a: 0x2722E's party-mode reset 0x2B1AC (0x2732F) comes before 0x183B2's dismount and its
 // 0x1838C, whose egg hatching reads ds:17B6 (0x36C77) and whose walk reads the worktypes (0x2936B)
 bool reset_first = original_active && U6ObjListBridge::get()->active();
 if(reset_first) party->u6_party_mode_reset();
 // [U6 orig] plan 109i-41a-1b-3: 0x2737F/0x27396 put the centre on the vehicle before 0x183B2(2) - its dismount
 // 0x34C80 and 0x1838C read it; nothing puts the old one back (no restoring on a refused dismount either)
 if(reset_first) game->get_map_window()->u6_centre_override(true, obj->x, obj->y);
 if(!u6_party_dismount()) return true;
 if(original_active && !U6ObjListBridge::get()->active()) return true;
 if(!original_active && !u6_vehicle_cargo(obj,MapCoord(obj->x,obj->y,obj->z),false)) return true;
 if(!U6ObjListBridge::get()->active() && !party->is_at(obj->x, obj->y, obj->z))
   {
    if(!party->enter_vehicle(obj)) return true;
    return(true); // display prompt
   }

 // use it (replace ship with vehicle actor)
 bool translated = U6ObjListBridge::get()->vehicle_board(obj); // [U6 orig] 0x2722E on the model first
 if(original_active && !translated) return true;
 if(!original_active && !u6_vehicle_cargo(obj,MapCoord(obj->x,obj->y,obj->z),true)) return true;
 balloon_actor->init_from_obj(obj, ACTOR_CHANGE_BASE_OBJ_N);
 // [U6 orig] 0x273CB: record 0 goes to the centre - the castle's when the selected Avatar was raised inside the
 // gathering (plan 109i-42 §118, as use_boat)
 {
  int vx, vy, vz;
  if(original_active && U6ObjListBridge::get()->vehicle_record0(vx, vy, vz) && (vx != obj->x || vy != obj->y || vz != obj->z))
    balloon_actor->u6_place((uint16)vx, (uint16)vy, (uint8)vz);
 }
 u6_board_vehicle_stats(balloon_actor, obj, !reset_first);
 balloon_actor->show(); // Swift!
 obj_manager->remove_obj_from_map(obj);
 delete_obj(obj);

 party->hide(); // set in-vehicle
 player->set_actor(balloon_actor);
 if(U6ObjListBridge::get()->active()) party->get_actor(0)->u6_set_worktype_byte(WORKTYPE_U6_PLAYER); // [U6 orig] plan 112f: 0x2B1AC's 2 stays, 0x2722E writes no member's
 party->set_in_vehicle(true);
 party->u6_board_raw(); // [U6 orig] plan 109 S15a: 0x2722E:68-69 roster[count] = 0
 U6ObjListBridge::get()->vehicle_board_end();
 u6_board_view();
 // [U6 orig] plan 109i-42 §274: 0x2722E ends with 09A8 (0x274A8: the selected record now the vehicle - hornpipe for a ship)
 if(U6ObjListBridge::get()->active()) U6ObjListBridge::get()->music_select();
 return(true);
}


/* [U6 orig] plan 110c-1: the actor of these handlers is 0x2F698(ds:2C54) - party member 0 aboard, else the selected
 * member (the player's actor) */
Actor *U6UseCode::u6_use_actor()
{
 return player->u6_aboard() ? party->get_actor(0) : player->get_actor(); // aboard: ds:2C54 == ds:8E50 (plan 109i-42 §214)
}

/* [U6 orig] 0x19FA2(A, t, 0): the first direct record of a of type t and quality 0 (not inside a bag; a readied one
 * counts) */
Obj *U6UseCode::u6_direct_obj(Actor *a, uint16 obj_n)
{
 U6LList *inv = a ? a->get_inventory_list() : NULL;
 for(U6Link *link = inv ? inv->start() : NULL; link != NULL; link = link->next)
   {
    Obj *o = (Obj *)link->data;
    if(o->obj_n == obj_n && o->quality == 0)
      return o;
   }
 return NULL;
}

/* using a cow fills an empty bucket in the player's inventory with milk */
bool U6UseCode::use_cow(Obj *obj, UseCodeEvent ev)
{
 if(ev != USE_EVENT_USE)
    return(false);
 return u6_make(U6Make::MAKE_COW);
}

/* using a well fills an empty bucket in the player's inventory with water */
bool U6UseCode::use_well(Obj *obj, UseCodeEvent ev)
{
 if(ev != USE_EVENT_USE)
    return(false);
 return u6_make(U6Make::MAKE_WELL);
}

// USE: replace a bucket of milk in the player's inventory with butter
bool U6UseCode::use_churn(Obj *obj, UseCodeEvent ev)
{
 if(ev != USE_EVENT_USE)
    return(false);
 return u6_make(U6Make::MAKE_CHURN);
}

// USE: fill an empty honey jar in the player's inventory
bool U6UseCode::use_beehive(Obj *obj, UseCodeEvent ev)
{
 if(ev != USE_EVENT_USE)
    return(false);
 return u6_make(U6Make::MAKE_BEEHIVE);
}

/* [U6 orig] plan 110c-1: well 0x32CF1, cow 0x32D77, churn 0x32DFD, beehive 0x32E63 (pathfinder/U6Make.h). The bucket /
 * milk / jar is a direct record of quality 0 (0x19FA2); well and cow test strength * 20 < E6F7 + E6F4 + 0x20 (0x1D998:
 * Actor::u6_inventory_load_int) and then delete the empty bucket and make a new frame-0 bucket of water / milk
 * (0x1B701: quantity word 0, flags 0x31); the churn deletes the milk and makes butter, then an empty bucket; the
 * beehive changes the jar's type in place. With the shadow the model picks the record. */
bool U6UseCode::u6_make(int kind)
{
 static const char *need_msg[4] = { "\nYou need a bucket.\n", "\nYou need a bucket.\n", "\nYou need some milk.\n", "\nYou need a honey jar.\n" };
 Actor *a = u6_use_actor();
 if(a == NULL)
   return true;
 bool heavy = false;
 if(kind == U6Make::MAKE_WELL || kind == U6Make::MAKE_COW)
    heavy = (sint16)(a->get_strength() * 20) < (sint16)(a->u6_inventory_load_int() + 0x20);
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 Obj *found = NULL;
 bool was_active = bridge->active();
 // [U6 orig] plan 109 §513 C1a: 0x32D22 / 0x32DA8 count before the bucket's deletion spills its records (make_use does both)
 const uint8 u6_pre_count = InventoryWidget::u6_count_listed(a, NULL);
 uint16 u6_pre4 = 0, u6_pre7 = 0;
 a->u6_inventory_sums(&u6_pre4, &u6_pre7); // (plan 109 §513 C1b: E6F4 / E6F7 too)
 if(bridge->make_use(kind, a, heavy, &found) < 0)
   {
    if(was_active)
       return true; // plan 109i10c: a refused active command must not mutate through compatibility code
    found = u6_direct_obj(a, U6Make::needed(kind));
   }
 if(found == NULL)
   {
    scroll->display_string(need_msg[kind]);
    return true;
   }
 if(kind == U6Make::MAKE_BEEHIVE)
   {
    found->obj_n = OBJ_U6_JAR_OF_HONEY; // the frame is kept
    scroll->display_string("\nDone\n");
    game->get_view_manager()->update();
    bridge->make_use_end(NULL, 0);
    if(game->get_view_manager()->u6_latent_1df45_hang(true, "use")) // [U6 orig] plan 109 §513 R2b-2b3b-1b-3i: a bare 0x1DF45 (its own one-row correction) in the latent state (not tested)
      return true;
    game->get_view_manager()->u6_redraw_1df45_ungated(); // [U6 orig] plan 109 §513 2b-3 / C3-2: 0x32E63 0x32EBA - 0x1DF45 with no test (the panel's own skip only)
    return true;
   }
 if(kind == U6Make::MAKE_WELL || kind == U6Make::MAKE_COW)
    game->get_view_manager()->u6_cache_set(u6_pre_count, u6_pre4, u6_pre7); // [U6 orig] plan 109 §513 C1a: 0x32D22 / 0x32DA8 0x1D998(a) once the bucket is found
 if(heavy)
   {
    scroll->display_string(kind == U6Make::MAKE_WELL ? "\nThe bucket of water is too heavy for you.\n" : "\nThe bucket of milk is too heavy for you.\n");
    return true;
   }
 const uint16 outs[2] = { (uint16)(kind == U6Make::MAKE_WELL ? OBJ_U6_BUCKET_OF_WATER : kind == U6Make::MAKE_COW ? OBJ_U6_BUCKET_OF_MILK : OBJ_U6_BUTTER), OBJ_U6_BUCKET };
 int n = kind == U6Make::MAKE_CHURN ? 2 : 1;
 if(was_active && bridge->active())
    n = bridge->make_count(); // [U6 orig] plan 109i-40d2f: the churn's bucket is missing when the pool is empty
 Obj *made[2] = { NULL, NULL };
 // [U6 orig] 0x1AC65 first moves the ingredient's direct records to the actor (the bridge did that with the shadow);
 // initially inactive compatibility cannot keep the original's order, so it refuses instead of deleting them
 if(!was_active && found->container && found->container->start())
    return true;
 destroy_obj(found, 0, false);
 for(int i = 0; i < n; i++)
   {
    Obj *o = new Obj();
    o->obj_n = outs[i];
    o->qty = 0;
    o->quality = 0;
    o->frame_n = 0;
    a->inventory_add_object_nostack(o);
    o->status |= OBJ_STATUS_TEMPORARY | OBJ_STATUS_OK_TO_TAKE;
    made[i] = o;
   }
 scroll->display_string("\nDone\n");
 game->get_view_manager()->update();
 bridge->make_use_end(made, n);
 return true;
}


/* USE: Mount or dismount from a horse. Don't allow using another horse if
 * already riding one.
 */
bool U6UseCode::use_horse(Obj *obj, UseCodeEvent ev)
{
 Actor *actor, *player_actor;
 Obj *actor_obj;

 if(ev != USE_EVENT_USE)
    return(false);

 actor = actor_manager->get_actor(obj->quality); // horse or horse with rider
 if(!actor)
   return false;

 player_actor = items.actor_ref;
 // [U6 orig] 0x34B93's messages (ds:2689 / 26B8 / 26DE) begin with a newline
 if(player_actor->get_actor_num() == U6_SHERRY_ACTOR_NUM)
   {
    scroll->display_string("\nSherry says: \"Eeek!!! I'm afraid of horses!\"\n");
    return true;
   }
 else if(player_actor->get_actor_num() == U6_BEHLEM_ACTOR_NUM)
   {
    scroll->display_string("\nBehLem says: \"Horses are for food!\"\n");
    return true;
   }
 else if(obj->obj_n == OBJ_U6_HORSE && player_actor->obj_n == OBJ_U6_HORSE_WITH_RIDER)
   {
    scroll->display_string("\nYou're already on a horse!\n");
    return true;
   }
 else if(party->is_in_vehicle())
   {
    Game::get_game()->get_event()->display_not_aboard_vehicle(false);
    return true;
   }

 U6ObjListBridge *bridge = U6ObjListBridge::get();

 //dismount from horse. revert to original actor type.
 //Add a temporary horse actor onto the map.
 if(obj->obj_n == OBJ_U6_HORSE_WITH_RIDER)
   {
    u6_dismount(actor);
    return true;
   }
 actor_obj = actor->make_obj();
 if(!actor_manager->is_temp_actor(actor))// Try to mount horse. Don't use permenant Actors eg Smith, push-me pull-you
   {
    scroll->display_string("\nNot boardable!\n");
   }
 else // mount up.
   {
    if(UseCode::out_of_use_range(obj, true))
        return true;
    // [U6 orig] 0x34B93 + 0x34AC1 (plan 108): the horse's record goes (its body record stays and becomes the rider's
    // back), the rider is relocated onto the horse's square and keeps its own record flags
    bool tr = bridge->horse_mount(player_actor, actor);
    uint8 flags = player_actor->obj_flags;
    actor_manager->clear_actor(actor); //clear the temp horse actor from the map.

    actor_obj->obj_n = OBJ_U6_HORSE_WITH_RIDER;

	player_actor->move(actor_obj->x,actor_obj->y,actor_obj->z, ACTOR_FORCE_MOVE); //this will center the map window
    // [U6 orig] plan 109i-41a: 0x34AF0/0x34AF4 write the centre = the horse's square after the relocation (0x34AD8,
    // which sees the old centre) and before the back record (0x34B17)
    game->get_map_window()->u6_centre_override(true, actor_obj->x, actor_obj->y);
    player_actor->init_from_obj(actor_obj);
    player_actor->obj_flags = flags;
    if(tr)
      bridge->horse_mount_end(player_actor);
    if(tr && bridge->active()) // [U6 orig] plan 120: 0x34B81 0x1838C on the horse's square, 0x34B86 0x12C6C
    {
      const unsigned generation = bridge->generation();
      const uint16 cx = actor_obj->x, cy = actor_obj->y; const uint8 cz = actor_obj->z;
      actor_manager->updateActors(cx, cy, cz);
      obj_manager->update(cx, cy, cz, false);
      if(bridge->active() && bridge->generation() == generation) bridge->spell_effects(3, "mount");
    }

	delete_obj(actor_obj);
   }

 return true;
}

/* [U6 orig] plan 110a: a thing used up (U6ObjListBridge::consume's rules) - with the shadow list the bridge does it,
 * else the same rule on nuvie's object (a deletion takes its contents with it, the original spills them) */
void U6UseCode::u6_consume(Obj *obj, int rule)
{
    const bool cut = U6ObjListBridge::get()->cut_rec(obj) >= 0; // (plan 112k R7: the stand-in stays, nothing of nuvie's goes)
    if(U6ObjListBridge::get()->consume(obj, rule) >= 0 || cut)
        return;
    int cnt = obj->qty & 0xFF;
    bool dec = rule == U6ObjListBridge::CONSUME_LOCKPICK ? cnt != 1
             : rule == U6ObjListBridge::CONSUME_FOOD ? (U6ObjList::Mem::stack_class(obj->obj_n) != 0 && cnt > 1)
             : rule == U6ObjListBridge::CONSUME_GEM ? cnt > 1 : false;
    if(dec)
        obj->qty = (obj->qty & 0xFF00) | ((obj->qty - 1) & 0xFF);
    else
        destroy_obj(obj, 0);
}

/* [U6 orig] plan 125: the night at an inn 0x207C8-0x20831, all before the script's next text - every member on the screen (0x1EE03) is
 * healed (0x3A0E7 without its text), 0x39231, with ds:17A1 = 1 0x13305(60) at least once and until the hour is 5, then 2A48 = 1,
 * 0x18F86 and 0x12C6C. false: nothing was slept (the shadow list is off), nuvie's own effect does it */
bool U6UseCode::u6_converse_sleep()
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    if(!b->active()) return false;
    const unsigned gen = b->generation();
    Party *p = game->get_party();
    b->sync_payload();                                     // (0x2B549 reads the records' words)
    for(int s = 0; s < p->get_party_size(); s++)
    {
        Actor *a = p->u6_slot_actor(s);
        if(a && game->get_event()->u6_actor_available(a, "inn"))
            static_cast<U6Actor *>(a)->u6_rest_heal();
    }
    if(!b->full_redraw() && (!b->active() || b->generation() != gen))
        return b->generation() != gen;                     // (another world: its night is not this one's)
    b->sched_f17a1 = 1;
    bool ok;
    do
        ok = game->get_script()->call_advance_time(60) && b->active() && b->generation() == gen;
    while(ok && game->get_clock()->get_hour() != 5);
    b->sched_f17a1 = 0;
    game->time_changed();
    if(ok)
        b->spell_effects(2, "inn");                        // 0x20821-0x2082C
    return true;
}

/* [U6 orig] the conversation opcode 0x9C HORSE (0x208A1, plan 109i-21): 0x34AC1(a, ds:2C56, ds:2C58,
 * 0x19533(0x1AF, MF & 7) = MF & 7, 0) - the buyer is relocated to the centre square (0x12F9B with its own word, the
 * bridge's mounting branch), becomes a horse with rider facing as before and gets a new back behind it; 0x1838C on the
 * centre and 0x12C6C end it (0x34B81, 0x34B86; plan 121). */
bool U6UseCode::u6_converse_horse(Actor *a)
{
    if(!a) return false;
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bool active = bridge->active(); unsigned generation = bridge->generation();
    uint16 cx, cy;
    game->get_map_window()->u6_effect_centre(cx, cy);
    uint8 z = player->get_actor()->get_z();               // ds:2C5A
    int f = a->get_movement_flags() & 7;
    bool tr = bridge->horse_converse(a, cx, cy, f);
    if(generation != bridge->generation() || (active && !tr)) return false;
    a->move(cx, cy, z, ACTOR_FORCE_MOVE);
    if(generation != bridge->generation() || (active && !bridge->active())) return false;
    game->get_map_window()->u6_centre_override(true, cx, cy);   // 0x34AF0/0x34AF4 with the centre itself (plan 109i-41a)
    // [U6 orig] plan 109i-42 §60: a buyer that already rides keeps its old back on the map, nobody's (0x34AC1 makes a
    // second one) - off the rider, and off the map while init_from_obj looks for a back to adopt, so the new one is made
    Obj *old_back = tr ? bridge->horse_converse_old_back() : NULL;
    if(old_back)
      {
       a->unlink_surrounding_objects(false);
       obj_manager->remove_obj_from_map(old_back);
      }
    Obj *o = a->make_obj();
    o->obj_n = OBJ_U6_HORSE_WITH_RIDER;
    o->frame_n = f;
    uint8 flags = a->obj_flags;
    a->init_from_obj(o);
    a->obj_flags = flags;
    delete_obj(o);
    if(old_back)
      {
       if(bridge->horse_converse_old_back_temp())
         old_back->set_temporary();   // plan 109i-42 §62: the model's record is temporary (0x1A867) - the same cleanup
       // in front of the new back on a shared square: nuvie's type search then finds the new one first, as the model's
       // list (the new record comes first, 0x1A911)
       obj_manager->add_obj(old_back);
      }
    if(tr)
        bridge->horse_converse_end(a);
    if(tr && generation == bridge->generation() && bridge->active())
    {
        actor_manager->updateActors(cx, cy, z);
        obj_manager->update(cx, cy, z, false);
        if(bridge->active() && generation == bridge->generation()) bridge->spell_effects(3, "mount");
    }
    return generation == bridge->generation() && (!active || bridge->active());
}

/* [U6 orig] 0x183B2's first loop (plan 107c): every party member riding a horse gets off (0x34C80), roster order */
bool U6UseCode::u6_party_dismount()
{
    for(int i = 0; i < party->get_party_size(); i++)
    {
        Actor *a = party->get_actor(i);
        if(a && a->get_obj_n() == OBJ_U6_HORSE_WITH_RIDER)
            if(!u6_dismount(a)) return false;
    }
    return true;
}

/* [U6 orig] 0x34C80 (plan 108; plan 108b: also from the death look 0x2B5A4): the rider's word is 0x19533(base type,
 * movement flags & 7); the horse is made by 0x363E9 at 0,0 and moved to the first square of the 3x3 around the rider
 * (x outer, y inner, no centre) where 0x25D7F lets it stand, else "No room!" and no horse. With the shadow list the
 * model chooses the square. With the shadow list 0x12C6C ends it, also after "No room!" (0x34E0C; plans 120, 121). */
bool U6UseCode::u6_dismount(Actor *actor)
{
    if(!actor || actor->get_obj_n() != OBJ_U6_HORSE_WITH_RIDER) return false;
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bool active = bridge->active(); unsigned generation = bridge->generation();
    Obj *rear = NULL;
    uint8 hz = 0;
    if(!bridge->horse_dismount_ready(actor,&rear,&hz)) return false;
    uint16 base = actor->get_u6_saved_word() & 0x3FF;
    uint8 frame = U6Horse::frame_of(base, actor->get_movement_flags() & 7);
    uint16 hx = actor->get_x(), hy = actor->get_y();
    bool room = true, rear_missing = false;
    bool tr = bridge->horse_dismount(actor, rear, base | (frame << 10), &hx, &hy, &room, &rear_missing);
    if(generation != bridge->generation() || (active && !tr)) return false;
    if(!tr) room = u6_dismount_square(actor, hz, &hx, &hy);

    U6Actor *rider = static_cast<U6Actor *>(actor);
    rider->u6_dismount_word(base | (frame << 10)); // 34D08: no clear/init, scalar/visibility/inventory are unchanged
    if(!rear) {}                                         // [U6 orig] 0x34D65 (plan 112m): no back behind it
    else if(rider->get_surrounding_obj_list())
        rider->u6_drop_bodies();
    else // a dead rider loaded without a native body owner; preflight/trial selected the same original rear
    {
        if(!obj_manager->remove_obj_from_map(rear))
        {
            bridge->hook_unsupported("dismount: could not remove the selected rear");
            if(tr) bridge->horse_dismount_end(actor,NULL);
            return false;
        }
        delete_obj(rear);
    }
    if(generation != bridge->generation()) return false;
    if(active && !bridge->active()) { if(tr) bridge->horse_dismount_end(actor,NULL); return false; }
    if(rear_missing) scroll->display_string("\nRear horse???\n");

    if(tr && bridge->dismount_omon())                    // plan 112r: the horse is made of an object record
    {
        if(!bridge->omon_dismount(actor, &room)) return false;
        if(!room) { scroll->display_string("\nNo room!\n"); if(!bridge->omon_unmake(bridge->omon_last)) return false; }
        return bridge->horse_dismount_end(actor,NULL) && generation == bridge->generation() && bridge->spell_effects(3, "dismount") && bridge->active();
    }
    if(tr && bridge->dismount_no_slot())
    {
        // [U6 orig] plan 112n: every temporary actor record is in use - 0x363E9 gives -1: no horse, and no word about it when a
        // square was free for "it"
        if(!room) scroll->display_string("\nNo room!\n");
        return bridge->horse_dismount_end(actor,NULL) && generation == bridge->generation() && bridge->spell_effects(3, "dismount") && bridge->active();
    }

    // 34D79 always constructs a horse, even if every candidate failed and it is deleted below.
    Actor *horse = NULL;
    actor_manager->u6_alloc_ungated = true; // plan 109 §513 C2a-3a: the model allocated this horse already (U6Horse::dismount)
    bool made = actor_manager->create_temp_actor(OBJ_U6_HORSE, NO_OBJ_STATUS, room ? hx : 0, room ? hy : 0, hz,
                    ACTOR_ALIGNMENT_DEFAULT, 8, &horse);
    actor_manager->u6_alloc_ungated = false;
    if(generation != bridge->generation()) return false;
    if(active && !bridge->active()) { if(tr) bridge->horse_dismount_end(actor,horse); return false; }
    if(!made || !horse)
    {
        bridge->hook_unsupported("dismount: no actual free actor for the constructed horse");
        if(tr) bridge->horse_dismount_end(actor,horse);
        return false;
    }
    if(!room)
    {
        scroll->display_string("\nNo room!\n");
        if(!actor_manager->u6_discard_dismount_horse(horse))
        {
            bridge->hook_unsupported("dismount: transient horse still owns records");
            if(tr) bridge->horse_dismount_end(actor,horse);
            return false;
        }
    }
    bool ok = !tr || bridge->horse_dismount_end(actor,horse);
    // [U6 orig] 0x34DCE's relocation of the new horse: movement flag 8, 0x12F9B (plan 109i-19)
    if(ok && tr && room && generation == bridge->generation() && bridge->active())
        ok = bridge->dismount_hazard(horse);
    if(ok && tr && generation == bridge->generation() && bridge->active())
        ok = bridge->spell_effects(3, "dismount");       // 0x34E0C
    return ok && generation == bridge->generation() && (!active || bridge->active());
}

/* [U6 orig] 0x34C80's square for the horse without the shadow list: the first of the 3x3 around the rider (x outer,
 * y inner, no centre) where a horse could stand (nuvie's check). */
bool U6UseCode::u6_dismount_square(Actor *rider, uint8 level, uint16 *x, uint16 *y)
{
    MapCoord l = rider->get_location();
    l.z = level;
    for(int i = 0; i < 3; i++)
        for(int j = 0; j < 3; j++)
        {
            if(i == 1 && j == 1)
                continue;
            uint16 nx = WRAPPED_COORD(l.x + i - 1, l.z), ny = WRAPPED_COORD(l.y + j - 1, l.z);
            if(map->is_passable(nx, ny, l.z) && !map->get_actor(nx, ny, l.z))
                { *x = nx; *y = ny; return true; }
        }
    return false;
}

bool U6UseCode::use_fan(Obj *obj, UseCodeEvent ev)
{
	uint8 wind_tbl[] = {4,5,6,7,1,2,3,0};
	uint8 wind_dir;
	Weather *weather = game->get_weather();
	scroll->display_string("\nYou feel a breeze.\n");

	wind_dir = weather->get_wind_dir();

	if(wind_dir == NUVIE_DIR_NONE)
		wind_dir = NUVIE_DIR_NW;
	
	//cycle through the wind directions.
	// [U6 orig] plan 109i-42 §31: 0x35766 writes (wind + 1) & 7 directly (no level rule), then 0x13305(0)
	weather->u6_set_wind_raw(wind_tbl[wind_dir]);
	game->get_script()->call_advance_time(0);

 return true;
}

/* USE: Sextant. Display Latitude/Longitude coords centered on LB's castle.
 */
bool U6UseCode::use_sextant(Obj *obj, UseCodeEvent ev)
{
 MapCoord location;
 char buf[18]; // "\nxxoS, xxoE\n"
 char lat, lon;
 uint16 x, y;

 if(ev != USE_EVENT_USE)
   return false;

 location = player->get_actor()->get_location();

 //only use sextant on surface level.
 if(location.z == 0)
   {
    x = location.x / 8;
    if(x > 38)
     {
      lon = 'E';
      x -= 38;
     }
    else
     {
      x = 38 - x;
      lon = 'W';
     }

    y = location.y / 8;
    if(y > 45)
     {
      lat = 'S';
      y -= 45;
     }
    else
     {
      y = 45 - y;
      lat = 'N';
     }

    sprintf(buf, "\n%d{%c, %d{%c\n", y, lat, x, lon);
    scroll->display_string(buf);
   }
 else
   scroll->display_string("\nNot usable\n");

 return(true);
}

/* [U6 orig] the staff's Use 0x35EA0 (plan 109i-42 §180): on the map "\nNot usable\n" (ds:1F13 + ds:DF2); held but not
 * readied "\nNot readied.\n" (ds:2891); readied -> 0x32BC7: the first direct child (0x19D00, any type) - none: "\nNo
 * effect\n", no sound - its quality is the spell; "With " and the syllables (ds:225D, ds:AF0 / ds:BF0), the spell routine
 * 0x25495(0, spell) (its "\n" first), and only after it returned 0x1B8B8(spell << 8 | 1, 0x150, staff) - one charge of that
 * quality under the staff (Magic::u6_staff_finish). nuvie took the first charge and deleted it before the spell, outside
 * the shadow model (which stopped it). */
bool U6UseCode::use_staff(Obj *obj, UseCodeEvent ev)
{
	 if(ev != USE_EVENT_USE)
	   return false;

	 if(obj->is_on_map())
	 {
		 scroll->display_string("\nNot usable\n");
		 return true;
	 }
	 if(obj->is_readied() == false)
	 {
		 scroll->display_string("\nNot readied.\n");
		 return true;
	 }

	 U6ObjListBridge *bridge = U6ObjListBridge::get();
	 int spell = -1, rec = -1;
	 if(bridge->active())
	 {
		 int quality = 0;
		 int k = bridge->staff_first_child(obj, &quality);
		 if(k == 0)
		 {
			 scroll->display_string("\nNo effect\n");
			 return true;
		 }
		 if(k == 1) { spell = quality; rec = bridge->obj_record(obj); }
	 }
	 if(spell < 0)
	 {
		 if(bridge->active()) return true;             // refused above with the shadow still on: nothing more
		 // no shadow: nuvie's first charge (not the original's untyped first child)
		 Obj *charge = obj->find_in_container(OBJ_U6_CHARGE, 0, OBJ_NOMATCH_QUALITY);
		 if(!charge)
		 {
			 scroll->display_string("\nNo effect\n");
			 return true;
		 }
		 spell = charge->quality;
	 }

	 Magic *magic = game->get_magic();
	 // [U6 orig] plan 109 §513 PB-4b-5c-5d-3b: a number without a spell (Enchant's list gives them) is used as any - its odd words, the
	 // spell routine's common end only, then 0x1B8B8 (from 0x80 on the charge stays)
	 if(magic->get_spell((uint8)spell) == NULL && Magic::u6_odd_words((uint8)spell) == NULL)
		 return true;                                // (no route gives these numbers: their words are not known)
	 scroll->display_string("With ");
	 magic->display_spell_incantation((uint8)spell);
	 scroll->display_string("\n");
	 // [U6 orig] plan 109 §513 PB-4b-5a: 0x32BC7 -> 0x25495 runs with Use's ds:0492 - 0 when Use's read ended with no cursor (the idle
	 // focus 0 + the icon, or its cursor hidden by ESC / space, then a mouse pick: no mouse code writes 0492); endAction kept it
	 magic->u6_staff_stage(obj->get_actor_holding_obj(), obj, rec, (uint8)spell, game->get_event()->u6_use_first_hidden);
	 game->get_event()->cast_spell_directly((uint8)spell);
	 magic->u6_staff_unstage();
	 return true;
}

/* Pass: Allow normal move if player's Quest Flag is set.
 */
bool U6UseCode::pass_quest_barrier(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_PASS)
        if(player->get_quest_flag() == 0)
        {
            // block everyone, only print message when player attempts to pass
            if(items.actor_ref == player->get_actor())
                scroll->message("\n\"Thou art not upon a Sacred Quest!\n"
                                "Passage denied!\"\n\n");
            return(false);
        }
    return(true);
}


/* [U6 orig] plan 137: 0x17A13 / 0x17A68 - '&' prints nothing and turns ds:04A3 over; while it is set and the word ds:2CA8 (Gargish learned) is 0,
 * no character is printed or acted on: what stands between two '&' is the meaning of the Gargish in front of it */
static std::string u6_meaning_known(const std::string &s, bool learned)
{
    std::string shown;
    bool hidden = false;
    for(size_t i = 0; i < s.length(); i++)
        if(s[i] == '&')
            hidden = !hidden;
        else if(!hidden || learned)
            shown += s[i];
    return shown;
}

/* [U6 orig] 0x2FE1F: the text `quality' of book.dat read from `obj' (NULL: a record without an object of nuvie's); true when it went to the scroll */
bool U6UseCode::u6_read_text(int quality, Obj *obj)
{
    char *data;
    bool scrolled = true;
    // [U6 orig] plan 109i-42 �272: 0x2FE1F - 091A(0), the word at 2 * (quality - 1) of book.dat is the offset,
    // 0x2800 bytes from there into ds:4D50 (up to the file's end), then 09A8
    std::string printed;
    if(U6ObjListBridge::get()->active())
    {
        U6ObjListBridge::get()->song_request(0);
        U6ObjListBridge::get()->book_load(quality);
        if(U6DrvBlock::on())
        {   // [U6 orig] plan 115a: the first printed character's colours can land in the text (0x17C83 reads it as it prints)
            U6DrvBlock::text(0x48);
            for(uint32 i = 0; U6ObjListBridge::get()->buf4d50_known(i) && U6ObjListBridge::get()->buf4d50()[i]; i++) printed += (char)U6ObjListBridge::get()->buf4d50()[i];
            U6ObjListBridge::get()->b4d50_book = true;
        }
        U6ObjListBridge::get()->music_select();
    }
    scroll->display_string("\n\n");
    if((data = game->get_book()->get_book_data(quality - 1)))
    {
             if(!printed.empty()) { char *with = strdup(printed.c_str()); if(with) { free(data); data = with; } } // (its end can be overwritten: on into the next book)
             std::string text; // plan 137: the text in the language of the configuration (never for one the original's bugs changed: other bytes)
             const bool lang = game->get_lang_catalog() && !U6DrvBlock::on() && game->get_lang_catalog()->book(quality, data, text);
             const std::string english = u6_meaning_known(data, player->get_gargish_flag() != 0);
             text = u6_meaning_known(text, player->get_gargish_flag() != 0);
             bool using_gump = obj && game->is_using_text_gumps();
             if(using_gump)
             {
                 switch(obj->obj_n)
                 {
                     case OBJ_U6_BOOK:
                     case OBJ_U6_PICTURE:
                     case OBJ_U6_SCROLL:
                     case OBJ_U6_GRAVE:
                     case OBJ_U6_CROSS: // wooden cross used as grave marker (text like grave)
                     case OBJ_U6_BALLOON_PLANS:
                     case OBJ_U6_BOOK_OF_CIRCLES:
                     case OBJ_U6_CODEX:
                         game->get_view_manager()->open_scroll_gump(english.c_str(),english.length(),lang ? &text : NULL);
                         break;
                     case OBJ_U6_SIGN:
                         if(english.length() > 20 || (lang && !game->is_new_style())) // (plan 137: the sign's own font has English letters only) FIXME sign text needs to fit on multiple lines
                         {
                             using_gump = false;
                             break;
                         }
                         game->get_view_manager()->open_sign_gump(english.c_str(),english.length()); break;
                     case OBJ_U6_SIGN_ARROW:

                     default:
                        using_gump = false;
                 }
             }
             if(!using_gump)
             {
            	 scroll->set_autobreak(true);
            	 if(!lang || game->is_new_style() || !scroll->display_utf8(text, english.c_str()))
            	   scroll->display_english(english); //normal font
             }
             scrolled = !using_gump;
             free(data);
    }
    return scrolled;
}

/* [U6 orig] plan 124: the rest of Look 0x302F7 after the name, weight, damage and armour (0x3069B ..). Returns 1 when a text was
 * read (no search follows), 2 when the line is ended and the search 0x30031 follows, 0 when the caller ends it with ".\n" first.
 *  - a type of ds:1CDA (book, book of circles, scroll, balloon plans, codex; on the map only within 1 of roster[2C54] on both
 *    axes: 0x2FD67) or ds:1CE4 (sign, sign arrow, picture, cross, tombstone; at any distance): on the map every record of the picked square
 *    B6AF / B6B1 with a text byte (4EE5) in the list's order, else its own: ":" before the first, 0x2FE1F for each; then LF
 *  - a clock, a sundial from 5 to 19 o'clock: the time */
int U6UseCode::u6_look_rest(Obj *obj)
{
    const uint16 t = obj->obj_n;
    const bool moved = game->get_event()->u6_look_first != NULL; // (the picked thing's type, a sign's, decides the list and the time)
    if(!moved && t == OBJ_U6_SPELLBOOK && game->get_event()->u6_spellbook_opens(obj))
    {
        if(scroll->u6_window_style()) return 3;            // [U6 orig] plan 128: 0x307B0 opens the list on the unfinished line
        scroll->display_string("\n");
        return 1;
    }
    GameClock *clock = game->get_clock();
    if(!moved && (t == OBJ_U6_CLOCK || (t == OBJ_U6_SUNDIAL && clock->get_hour() > 4 && clock->get_hour() < 20)))
    {
        scroll->display_string("\n\nThe time is ");
        scroll->display_string(clock->get_time_string());
        scroll->display_string("\n");
        MsgScroll::u6_number(clock->get_minute()); // [U6 orig] 0x3092C..0x30988: "%d:%02d", the minutes last (plan 109i-39)
        return 2;
    }
    const bool first_class = t == OBJ_U6_BOOK || t == OBJ_U6_BOOK_OF_CIRCLES || t == OBJ_U6_SCROLL || t == OBJ_U6_BALLOON_PLANS || t == OBJ_U6_CODEX;
    if(!first_class && t != OBJ_U6_SIGN && t != OBJ_U6_SIGN_ARROW && t != OBJ_U6_PICTURE && t != OBJ_U6_CROSS && t != OBJ_U6_TOMBSTONE)
        return 0;
    const InterfaceType interface = game->get_map_window()->get_interface();
    if(first_class && obj->is_on_map() && interface == INTERFACE_NORMAL)
    {
        // [U6 orig] plan 109i-42 �217b: |X - X(sel)| > 1 or |Y - Y(sel)| > 1 (0x3C3B:000C, signed 16-bit, no wrap)
        int sel_x, sel_y;
        game->get_event()->u6_selected_xy(&sel_x, &sel_y);
        if(U6Combat::abs16((int)obj->x - sel_x) > 1 || U6Combat::abs16((int)obj->y - sel_y) > 1)
            return 0;
    }
    if((t == OBJ_U6_BOOK || t == OBJ_U6_SCROLL) && !obj->is_in_inventory() && interface == INTERFACE_FULLSCREEN
       && !game->get_map_window()->can_get_obj(player->get_actor(), obj))
        return 0;                                          // (nuvie's own interface: out of reach)
    std::vector<std::pair<int, Obj *> > texts;
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    if(obj->is_on_map() && bridge->active())
    {
        const MapCoord at = game->get_event()->u6_look_at;
        std::vector<int> recs = bridge->square_records(at.x, at.y);
        for(size_t i = 0; i < recs.size(); i++)
            if(bridge->record_quality(recs[i]))
                texts.push_back(std::make_pair(bridge->record_quality(recs[i]), recs[i] >= 0x100 ? bridge->command_obj(recs[i]) : (Obj *)NULL));
    }
    else if(obj->quality)
        texts.push_back(std::make_pair((int)obj->quality, obj));
    if(!texts.empty())
        scroll->display_string(":");
    bool scrolled = texts.empty();
    for(size_t i = 0; i < texts.size(); i++)
        scrolled |= u6_read_text(texts[i].first, texts[i].second);
    if(scrolled)
        scroll->display_string(texts.empty() ? "\n" : "\n\t"); // '\t' = auto break off.
    return texts.empty() ? 2 : scroll->u6_window_style() ? 3 : 1; // (3, plan 128: 0x14627's own "\n" comes with the prompt, after the turn)
}


/* PASS: if not in party mode, say that you cannot enter and do normal move
 * else walk all party members to cave, give dungeon name, and move to dungeon
 */
/* [U6 orig] plan 109i-42-2b-2: 0x275BD after a successful step (0x27D61) with the shadow list - the first red gate or
 * cave / hole on the centre square in record order (a blue gate first: plan 109i-42-2b-3, nuvie's own PASS until then):
 * a cave / hole: Shamino's hint (actor 3 in the party and alive, within 6 of the centre, quality 1..20); not in party
 * mode: "You must be in party mode to enter."; else the level change 0x186DE (the ladder's rule, the object as the
 * entrance). A red gate: quality 0 -> 0x18668(1) on the centre, else the table ds:171C/174E/1780 (12..14 are 0,0,0) and
 * 0x377C8. Returns true when the party was moved (plan 109i-42 §37: the step's update already ran before it).
 * [U6 orig] plan 109i-42-2b-3: a blue gate 0x55 (0x27620..0x276D5): not in party mode the same message; at 0:00..0:09
 * 0x18668(1) to (0x18, 0x1D, 1), 0x3773A(8) (stones.m) and 0x13305(10); else the moon whose position byte (2CC7 / 2CC9)
 * is nearer 7 - on a tie 2CC6 when (minute < 30) == (2CC7 < 2CC9), unsigned - and 0x1887A with its phase. */
bool U6UseCode::u6_step_handler(Actor *selected)
{
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 unsigned generation = bridge->generation();
 if(!bridge->active() || player->u6_aboard() || party->is_in_combat_mode()) // S15b-2a: 0x275D4 at 2C54 == 8E50
   return false;
 uint16 cx, cy;
 game->get_map_window()->u6_effect_centre(cx, cy);
 uint16 cz = bridge->movement_level(selected, selected->get_z());
 int rec;
 int kind = bridge->step_scan(cx, cy, cz, selected->get_actor_num(), &rec);
 if(kind <= 0)
   return false;
 int q = bridge->record_quality(rec);
 if(kind == 3)
   {
    Actor *sh = actor_manager->get_actor(3);
    uint8 st = sh ? sh->u6_status_byte() : 0;
    if((st & 0x80) && !(st & 0x10) && q >= 1 && q <= 20
       && abs((int)sh->get_x() - (int)cx) < 6 && abs((int)sh->get_y() - (int)cy) < 6)
      {
       scroll->display_string("Shamino says, \"This is the ");
       scroll->display_string(q < 8 ? "dungeon " : (q > 8 && q < 12) ? "shrine of " : "");
       scroll->display_string(u6_dungeons[q]);
       scroll->display_string(".\"\n");
      }
   }
 if(!player->in_party_mode())
   {
    scroll->display_string("You must be in party mode to enter.\n");
    return false;
   }
 if(kind == 1)
   {
    GameClock *clock = game->get_clock();
    int hour = clock->get_hour(), minute = clock->get_minute();
    if(hour == 0 && minute < 10)
      {
       bool done = bridge->teleport_wrapper(1, 0x18, 0x1D, 1, -1, -1, true);
       if(generation != bridge->generation() || !bridge->active()) return true;
       if(!done)
         return bridge->tele_started;
       // 0x3773A(8): the song stones.m (nuvie restarts it even when it is playing)
       bridge->song_request(8); // [U6 orig] plan 109i-42 §274: 0x27658 - 28C0 and the shared buffer
       game->get_sound_manager()->musicPlay("stones.m", 0);
       // 0x13305(10), only after a teleport that was done
       if(game->get_script()->call_advance_time(10))
         game->time_changed();
       return true;
      }
    int p = bridge->moon[1], q = bridge->moon[3];
    int d = abs(7 - p) - abs(7 - q);
    int phase = d < 0 ? bridge->moon[0] : d > 0 ? bridge->moon[2]
              : (((minute < 30) == (p < q)) ? bridge->moon[0] : bridge->moon[2]);
    bool done = bridge->gate_travel(phase);
    if(generation != bridge->generation() || !bridge->active()) return true;
    return done || bridge->tele_started;
   }
 if(kind == 2)
   {
    int dx = cx, dy = cy, dz = cz;
    if(q != 0)
      {
       if(q > 25)
         { bridge->stop("red gate: a quality past the original's table (0x27705)"); return false; }
       dx = red_moongate_tbl[q].x; dy = red_moongate_tbl[q].y; dz = red_moongate_tbl[q].z;
      }
    bool done = bridge->teleport_wrapper(1, dx, dy, dz, -1, -1, true);
    if(generation != bridge->generation() || !bridge->active()) return true;
    if(done || bridge->tele_started)
      {
       if(q != 0)
         party->u6_music_377c8(); // [U6 orig] 0x377C8
       return true;
      }
    return false;
   }
 // a cave / hole: 0x186DE with the ladder's direction rule (its word is never 0x531) and conversion
 int ex = bridge->record_x(rec), ey = bridge->record_y(rec), oz = cz;
 int si = (oz != 0 && oz == 5) ? -1 : 1;
 int nz = oz + si, nx = ex, ny = ey;
 if(oz == 0 && nz == 1)
   { nx = ((ex >> 2) & 0xF8) + (ex & 7); ny = ((ey >> 2) & 0xF8) + (ey & 7); }
 bool refresh = nz == 0 || nz == 5 || (nz == 1 && si == 1) || (nz == 4 && si == -1);
 bool done = bridge->teleport_wrapper(2, nx, ny, nz, ex, ey, refresh, si, bridge->record_quality(rec));
 if(generation != bridge->generation() || !bridge->active()) return true;
 if(done || bridge->tele_started)
   {
    party->u6_music_377c8(); // [U6 orig] 0x377C8 (0x1886F)
    return true;
   }
 return false;
}

bool U6UseCode::enter_dungeon(Obj *obj, UseCodeEvent ev)
{
    // [U6 orig] plan 109i-42-2b-2: with the shadow list a step onto a cave / hole is 0x275BD after the step
    // (Player::moveRelative -> u6_step_handler); the move itself does nothing here, for any actor
    if(ev == USE_EVENT_PASS && U6ObjListBridge::get()->active() && !party->is_in_vehicle())
        return true;
    if(!party->contains_actor(items.actor_ref))
        return false;

    const char *prefix = "", *dungeon_name = "";
    uint16 x = obj->x, y = obj->y;
    uint8 z = obj->z;

    if(party->is_in_vehicle()) //don't enter if in a balloon.
      return true;
      
    if(!player->in_party_mode())
    {
        scroll->display_string("\n\nNot in solo mode.\n");
        return(true);
    }

    if(ev == USE_EVENT_USE && UseCode::out_of_use_range(obj, true))
        return true;

    if(obj->quality < 21)
        dungeon_name = (char *)u6_dungeons[obj->quality];
    if(obj->quality >= 1 && obj->quality <= 7)
        prefix = "dungeon ";
    else if(obj->quality >= 9 && obj->quality <= 11)
        prefix = "shrine of ";
    else
        prefix = "";

    // [U6 orig] plan 109i-41a: the walk's 0x27849 -> 0x186DE writes the centre = the entrance's square before its
    // gathering 0x183B2 dismounts the riders
    if((ev == USE_EVENT_PASS || ev == USE_EVENT_USE) && items.actor_ref == player->get_actor() && !party->get_autowalk())
    {
        // [U6 orig] plan 109 §497 (codex): 0x186DE:8 resets the party mode in combat (0x2B1AC) before the centre (as the ladder)
        if(party->is_in_combat_mode())
            party->u6_party_mode_reset();
        game->get_map_window()->u6_centre_override(true, obj->x, obj->y);
    }
    if(!party->dismount_from_horses()) return true;

    // don't activate if autowalking from linking exit
    if((ev == USE_EVENT_PASS || ev == USE_EVENT_USE) && items.actor_ref == player->get_actor() && !party->get_autowalk())
    {
        ActorManager *actor_manager = Game::get_game()->get_actor_manager();
        if(obj->quality != 0 && party->contains_actor(3) && actor_manager->get_actor(3)->is_alive())
        {
            // scroll->printf("%s says, \"This is the %s%s.\"\n\n",blah->name, prefix, dungeon_name);
            scroll->display_string("Shamino says, \"This is the ");
            scroll->display_string(prefix);
            scroll->display_string(dungeon_name);
            scroll->display_string(".\"\n");
            scroll->command_prompt();
        }
        MapCoord entrance(x, y, z);
        // going down
        if(z == 0) // from surface, do superchunk translation
        {
            x = (x & 0x07) | (x >> 2 & 0xF8);
            y = (y & 0x07) | (y >> 2 & 0xF8);
        }
        if(z < 5)
          z += 1;
        else
          z -= 1;

        MapCoord exit(x, y, z);
//        if(obj->obj_n == OBJ_U6_HOLE) // fall down hole faster
//            party->walk(&entrance, &exit, 100);
//        else
//            party->walk(&entrance, &exit);
        party->walk(&entrance, &exit, 100, true);   // [U6 orig] 0x275BD -> 0x186DE (plan 109 §497)
        if(U6ObjListBridge::get()->active())         // (without the shadow list 0x186DE's 0x39255 decides it)
            game->get_weather()->set_wind_dir(NUVIE_DIR_NONE);
        return(true);
    }
    else if((ev == USE_EVENT_PASS || ev == USE_EVENT_USE) && party->get_autowalk()) // party can use now
        return(true);
    return(false);
}

bool U6UseCode::enter_moongate(Obj *obj, UseCodeEvent ev)
{
 /* shared between blue and red gates */
/* PASS: if not in party mode, say that you cannot enter and do normal move
 * else walk all party members to moongate and teleport.
 */
    uint16 x = obj->x, y = obj->y;
    uint8 z = obj->z;
    MapCoord exit(0,0,0);

    if(party->is_in_vehicle())
      return true;
    // [U6 orig] plan 109i-42-2b-2: a red gate is 0x275BD after the step with the shadow list (u6_step_handler)
    // [U6 orig] plan 109i-42-2b-3: a blue gate too
    if(ev == USE_EVENT_PASS && (obj->obj_n == OBJ_U6_RED_GATE || obj->obj_n == OBJ_U6_MOONGATE) && U6ObjListBridge::get()->active())
      return true;
    if(items.mapcoord_ref->x != x)
      return true; // don't step onto the left tile of a moongate

    if(!player->in_party_mode())
    {
        scroll->display_string("\nYou must be in party mode to enter.\n");
        scroll->command_prompt();
        return(true);
    }

    // don't activate if autowalking from linking exit
    if(ev == USE_EVENT_PASS && items.actor_ref == player->get_actor() && !party->get_autowalk())
    {
	if (obj->obj_n == OBJ_U6_RED_GATE ) 
	{
	  if(obj->quality > 25)
	  {
	    DEBUG(0,LEVEL_ERROR,"invalid moongate destination %d\n",obj->quality);
	    return false;
	  }
	  if(!party->has_obj(87, 0, false)) // make sure orb of moons is in party inventory
	  {
	  	scroll->display_string("\nYou forgot the Orb of the Moons!\n");
	  	return true;
	  }
	  if((obj->quality > 0 && obj->quality < 12) ||
	      (obj->quality > 14 && obj->quality < 26) ) //positions 0, 12, 13 and 14 go nowhere.
	  {
	    x = red_moongate_tbl[obj->quality].x; // set our moongate destination from the lookup table.
	    y = red_moongate_tbl[obj->quality].y;
	    z = red_moongate_tbl[obj->quality].z;
	  }
	  exit=MapCoord(x,y,z);
	} 
	else if (obj->obj_n == OBJ_U6_MOONGATE )
	{ 
	  // FIXME: Duplication from PartyView, this ought to be separated
	  /* we don't care if the moons are in the sky, 
	   * (to make permanent moongates work)
	   * if the moongate is there, it goes somewhere
	   */
	  Weather *weather = game->get_weather();
	  GameClock *clock = Game::get_game()->get_clock();
	  uint8 day=clock->get_day();
	  uint8 hour=clock->get_hour();
	  uint8 phaseTrammel=uint8(nearbyint((day-1)/TRAMMEL_PHASE)) % 8;
	  sint8 phaseb = (day-1) % uint8(nearbyint(FELUCCA_PHASE*8)) - 1;
	  uint8 phaseFelucca = (phaseb >= 0) ? phaseb : 0;
	  uint8 posTrammel = ((hour + 1) + 3*phaseTrammel) % 24;
	  uint8 posFelucca = ((hour - 1) + 3*phaseFelucca) % 24;
	  uint8 absTrammel=abs(posTrammel-12);
	  uint8 absFelucca=abs(posFelucca-12);
	  if (absTrammel<absFelucca) 
	  {
	    // Trammel wins. 
	    exit=weather->get_moonstone(8-phaseTrammel);
	  }
	  else
	  {
	    // Feluccality!
	    exit=weather->get_moonstone(8-phaseFelucca);
	  }
	  if (exit.x==0&&exit.y==0&&exit.z==0)
	  {
	    exit=MapCoord(x,y,z); // stay put.
	  }
	}
	party->walk(obj, &exit);
        return(true);
    }
    else if(ev == USE_EVENT_PASS && party->get_autowalk()) // party can use now
        if(party->contains_actor(items.actor_ref))
            return(true);
    return(true);
}


/* USE: Light powder keg if unlit
 * MESSAGE: Timed: Explode; Effect complete: delete powder keg
 */
bool U6UseCode::use_powder_keg(Obj *obj, UseCodeEvent ev)
{
	if(ev == USE_EVENT_USE)
	{
		U6ObjListBridge *b=U6ObjListBridge::get();
		if(b->effects_frame_refused()) return false;
		unsigned gen=b->generation();bool active=b->active();
		if(!game->get_script()->call_use_keg(obj) || b->effects_frame_refused()
		   || gen!=b->generation() || (active && !b->active()))
		{ b->effects_note_refused();return false; }
	}
	return true;
}


/* Use: Fire! (block input, start cannonball anim, release input on hit)
 * Message: Effect complete. Return to prompt.
 * Move: Change direction if necessary
 */
bool U6UseCode::use_cannon(Obj *obj, UseCodeEvent ev)
{
    MapCoord *mapcoord_ref = items.mapcoord_ref;

    if(ev == USE_EVENT_USE)
    {
        U6ObjListBridge *b=U6ObjListBridge::get();
        if(b->effects_frame_refused()) return false;
        const unsigned gen=b->generation();const bool active=b->active();
        scroll->display_string("\nFire!\n");
        MapCoord target;
        int aim=b->cannon_aim(obj,&target.x,&target.y,&target.z);
        if(aim<0 || b->effects_frame_refused() || gen!=b->generation() || (active && !b->active()))
        { b->effects_note_refused();return false; }
        // [U6 orig] plan 109 §513 F3: 0x3316F's los runs its flight's own effects (1297E(0), 36E85(u, 5), the palette ticks,
        // OFF, 0x12C6C) before 0x33174 - before the explosion / hit suffix (CannonballEffect)
        if(aim>0 && (!b->flight_effects("cannon") || gen!=b->generation() || !b->active()))
        { b->effects_note_refused();return false; }
// FIXME: new UseCodeEffect(obj, cannonballtile, dir) // sets WAIT mode
        new CannonballEffect(obj,-1,aim>0 ? &target : NULL); // sets WAIT mode
        // Note: waits for effect to complete and sends MESG_EFFECT_COMPLETE
        return(false);
    }
    else if(ev == USE_EVENT_MESSAGE)
    {
        if(*items.msg_ref == MESG_EFFECT_COMPLETE)
        {
            scroll->command_prompt();
        }
        return(true);
    }
    else if(ev == USE_EVENT_MOVE)
    {
        // allow normal move
        if((obj->frame_n == 0 && mapcoord_ref->sy < 0)
           || (obj->frame_n == 1 && mapcoord_ref->sx > 0)
           || (obj->frame_n == 2 && mapcoord_ref->sy > 0)
           || (obj->frame_n == 3 && mapcoord_ref->sx < 0))
            return(true);
        else // aim cannon in new direction
        {
            if(mapcoord_ref->sy < 0)
                obj->frame_n = 0;
            else if(mapcoord_ref->sy > 0)
                obj->frame_n = 2;
            else if(mapcoord_ref->sx < 0)
                obj->frame_n = 3;
            else if(mapcoord_ref->sx > 0)
                obj->frame_n = 1;
            return(false);
        }
    }
    return(false);
}


/* USE: Open spellbook for casting, if equipped.
 * LOOK: Open for spell inspection.
 */
bool U6UseCode::use_spellbook(Obj *obj, UseCodeEvent ev)
{
  if(ev == USE_EVENT_USE)
  {
    Game::get_game()->get_event()->endAction(); // FIXME: this should call Magic directly
    Game::get_game()->get_event()->newAction(CAST_MODE);
    if(obj->is_readied()) 
    {
      /* TODO open spellbook for casting */

    }
  }
  else
    if(ev == USE_EVENT_LOOK)
  {
      // [U6 orig] plan 109i-42 §217b: a refused spellbook (Event::u6_spellbook_opens) - 0x302F7 prints ".\n" at 0x30993 and
      // calls 0x30031, which never searches type 0x39: no usecode look (look_obj prints ".\n"; U6Search gives nothing)
      if(!game->get_event()->u6_spellbook_opens(obj))
          return false;
      scroll->display_string("\n");
    /* TODO open spellbook for reading */

  }
  return(true);
}

/* Use: Light torch if readied or on the ground.
 * Ready: Get a torch from a stack and equip it.
 * Unready: Unlight torch.
 * Get: Equip torch if lit
 * Drop: Unlight torch
 */
bool U6UseCode::torch(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_USE)
        return u6_use_torch(obj);
    else if(ev == USE_EVENT_READY)
    {
        if(obj->is_readied()) // remove
        {
            if(obj->frame_n == 1)
            {
                extinguish_torch(obj);
                return(false); // destroyed
            }
        }
        else // equip (get one from the stack)
        {
            if(obj->qty > 1 && obj->frame_n == 0) // don't change the quantity of lit torches
            {
                Obj *torch = obj_manager->get_obj_from_stack(obj, obj->qty - 1);
                assert(torch != obj); // got a new object from the obj stack
                if(obj->is_in_container())
                    obj_manager->moveto_container(torch, obj->get_container_obj(), false);
                else if(obj->is_in_inventory()) // keep extras in inventory
                {
                    actor_manager->get_actor_holding_obj(torch)->inventory_add_object_nostack(torch);
                }
            }
        }
        return(true); // equip or remove to inventory
    }
    else if(ev == USE_EVENT_GET)
    {
        if(obj->frame_n == 0) // unlit: may get normally
            return(true);
        toggle_frame(obj); // unlight
        obj->qty=1;
        obj_manager->remove_obj_from_map(obj); // add to inventory and USE
        items.actor_ref->inventory_add_object(obj); // will unstack in USE
        scroll->display_string("\n");
        torch(obj, USE_EVENT_USE);
        return(false); // ready or not, handled by usecode
    }
    else if(ev == USE_EVENT_DROP)
    {
        if(obj->frame_n == 0) // unlit: normal drop
            return(true);
        extinguish_torch(obj);
        return(false); // destroyed
    }

    return(true);
}

/* [U6 orig] plan 110b: the torch Use 0x32661 (pathfinder/U6Torch.h). The viewed member (ds:04B3) is the inventory
 * view's party member and its cached hands ds:E6E8 / ds:E6EE are that member's two readied hands.
 *   lit (status 0x80): deleted wherever it is, then "A torch burned out.";
 *   both hands of the viewed member taken: "No free hand to hold the torch." (also for a torch on the map);
 *   count > 1: one is split off - on the map a torch of r's quality and frame on its square (flags 0x20), elsewhere a
 *   readied frame-0 torch of quality 0 for the viewed member (0x1A968 - the original gives it no cached hand);
 *   a single unlit torch is readied by its holder (the original changes its state only); with the holder's hands
 *   full it is readied without a slot and the slots follow 0x1DA30 (plan 109i-42 §153); one inside a container stays
 *   there, lit, in the original's state 0x18 under the container (plan 109i-42 §198; nuvie keeps it contained);
 *   the lit one: frame 1, lit, count 0xC8, "Torch is lit." (always). */
bool U6UseCode::u6_use_torch(Obj *obj)
{
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    ViewManager *vm = game->get_view_manager();
    InventoryView *iv = vm ? vm->get_inventory_view() : NULL;
    uint8 slot = iv ? iv->get_party_member_num() : 0;
    Actor *viewed = party->get_actor(slot);
    if(viewed == NULL)
    {
        slot = 0;
        viewed = party->get_actor(0);
    }
    bool shown = iv && vm->get_current_view() == (View *)iv;
    // [U6 orig] plan 109 §513 3c-2a: the hand cache ds:E6E8 / E6EE is 0x1DA30's of the drawn root E709 (0x1E2B5:
    // E70D ? E70D : roster[04B3]) - with Pickpocket's target shown, that actor's hands; the split torch still goes to
    // roster[04B3] (0x194C:14A8). (Not modelled: a Ready / Unready since reloads the member's cache, 0x1E988 -> 0x1E272)
    Actor *hands = viewed;
    if(shown && iv->u6_e70d_shown() && vm->u6_e70d_actor())
        hands = vm->u6_e70d_actor();
    bool arm = hands && hands->inventory_get_readied_object(ACTOR_ARM) != NULL;
    // a two-handed object holds the other hand too (the original's ds:E6EE = 1, plan 109i-42 §153)
    bool arm2 = hands && (hands->inventory_get_readied_object(ACTOR_ARM_2) != NULL || hands->is_double_handed_obj_readied());
    const bool slots = vm && vm->u6_slots_live();
    if(slots) // [U6 orig] plan 109 §513 C2a: 0x326A6 reads the cache itself (its last fill: E709, or roster[04B3] after a Ready)
      { arm = vm->u6_cache_slot(2) != 0; arm2 = vm->u6_cache_slot(5) != 0; }
    uint8 count = obj->qty & 0xFF;
    const bool cut = bridge->cut_rec(obj) >= 0;              // plan 112k R7: a torch outside the main list
    bridge->torch_use(obj, slot, shown, arm, arm2);

    if(obj->is_lit())                                       // 0x3267E-0x326A3
    {
        if(!cut) destroy_obj(obj, 0, false);
        scroll->display_string("\nA torch burned out.\n");
        game->get_map_window()->updateBlacking();
        bridge->torch_use_end(NULL);
        return true;
    }
    if(arm && arm2)                                         // 0x326A6-0x326C0
    {
        scroll->display_string("\nNo free hand to hold the torch.\n");
        bridge->torch_use_end(NULL);
        game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x32661's tail (04C0 0x92) -> 0x1DF45
        return true;
    }
    Obj *torch = obj;
    if(count > 1)                                           // 0x326C3-0x3278A
    {
        torch = new Obj();
        torch->obj_n = OBJ_U6_TORCH;
        torch->qty = 1;
        if(obj->is_on_map())
        {
            torch->frame_n = obj->frame_n;
            torch->quality = obj->quality;
            torch->x = obj->x; torch->y = obj->y; torch->z = obj->z;
            torch->status = OBJ_STATUS_TEMPORARY;
            obj_manager->add_obj(torch, OBJ_ADD_TOP);
        }
        else
        {
            torch->frame_n = 0;
            torch->quality = 0;
            viewed->inventory_add_object_nostack(torch);
            if(!viewed->add_readied_object(torch))
                torch->readied(); // [U6 orig] plan 109 §513 3c-2a: 0x1A968 readies it (0x18) whatever the member's hands hold
            if(viewed->has_slotless_readied())
                viewed->rebuild_readied_slots(); // 0x1DA30: the slots follow the record order (plan 109i-42 §153)
            torch->status |= OBJ_STATUS_TEMPORARY;
        }
        obj->qty = count - 1;
    }
    else if(obj->is_in_container())
    {
        // [U6 orig] plan 109i-42 §198: 0x327B0-0x327CB give a single torch in a container state 0x18 with its parent
        // unchanged - it is lit where it is (not taken out, no hand, no light: 0x13305 walks an actor's direct records
        // only); the grid 0x1DF45 does not show it until 0x1BA62 writes its block out (state 8 after the re-read)
        if(slots) // [U6 orig] plan 109 §513 C2a: 32661.c 33-38 - the record takes E6E8 when it is empty, else E6EE
          {
           int rec = U6ObjListBridge::get()->obj_record(obj);
           if(vm->u6_cache_slot(2) == 0) vm->u6_cache_set_slot(2, rec); else vm->u6_cache_set_slot(5, rec);
          }
        if(vm) vm->u6_cache_count_member(); // [U6 orig] plan 109 §513 C1a: 0x327D8 0x1D998(roster[04B3]) in this state branch only
    }
    else if(!obj->is_on_map() && !obj->is_readied())        // 0x3278D-0x327D8 (see above for the differences)
    {
        Actor *a = obj->is_in_inventory() ? actor_manager->get_actor_holding_obj(obj) : player->get_actor();
        bool direct = obj->is_in_inventory() && !obj->is_in_container();
        if(!a->add_readied_object(obj))
        {
            if(!direct)
            {
                scroll->display_string("\nNo free hand to hold the torch.\n");
                bridge->torch_use_end(NULL);
                game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x32661's tail
                return true;
            }
            // [U6 orig] plan 109i-42 §153: 0x327B0-0x327CB readies the holder's record in place whatever its hands hold
            obj->readied();
        }
        if(a->has_slotless_readied())
            a->rebuild_readied_slots();                     // 0x1DA30: a later hand object can hide it
        if(slots) // [U6 orig] plan 109 §513 C2a: 32661.c 33-38 - the record takes E6E8 when it is empty, else E6EE
          {
           int rec = U6ObjListBridge::get()->obj_record(obj);
           if(vm->u6_cache_slot(2) == 0) vm->u6_cache_set_slot(2, rec); else vm->u6_cache_set_slot(5, rec);
          }
        if(vm) vm->u6_cache_count_member(); // [U6 orig] plan 109 §513 C1a: 0x327D8 0x1D998(roster[04B3]) (32661.c 29-40)
    }
    torch->frame_n = 1;                                     // 0x327DD-0x32813
    torch->status |= OBJ_STATUS_LIT;
    torch->qty = 0xc8; //torch duration. updated in lua advance_time()
    if(torch->is_readied() && !(cut && torch == obj))       // (0x13305 walks the member's records: it does not find a cut one)
        actor_manager->get_actor_holding_obj(torch)->add_light(TORCH_LIGHT_LEVEL);
    game->get_map_window()->updateBlacking();
    bridge->torch_use_end(torch);
    // [U6 orig] plan 123: 0x32806 0x13305(0) - a time step of no turns (its draws, the wind, the party's lit torches, the
    // light level), then the text; it can delete a party member's spent torch: obj and torch are not read after it
    game->get_script()->call_advance_time(0);
    scroll->display_string("\nTorch is lit.\n");
    game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x32661's tail (04C0 0x92) -> 0x1DF45
    return true;
}

/* Torches disappear when extinguished. */
void U6UseCode::extinguish_torch(Obj *obj)
{
    assert(obj->frame_n == 1);
    if(U6ObjListBridge::get()->cut_rec(obj) >= 0) // [U6 orig] plan 112k R7: 0x1E8B6 on a record outside the main list
    {
        scroll->display_string("\nA torch burned out.\n");
        U6ObjListBridge::get()->cut_delete(obj);
        game->get_map_window()->updateBlacking();
        return;
    }

//  handled by Actor::inventory_remove_obj()
//    if(obj->is_in_inventory_old())
//        actor_manager->get_actor_holding_obj(obj)->subtract_light(TORCH_LIGHT_LEVEL);
    if(obj->is_readied())
    {
        Actor *owner = actor_manager->get_actor_holding_obj(obj);
        if((owner->is_in_party() || owner == player->get_actor()) && owner->is_alive()) 
        {
            if(owner->get_hp() == 0) // Avatar during Kal Lor item removal
            {
                owner->remove_readied_object(obj, false);
                party->subtract_light_source();
                game->get_map_window()->updateBlacking();
                return;
            }
        }
        else // don't extinguish on death or leaving the party
        {
            game->get_map_window()->updateBlacking(); // might need this on death
            return;
        }
    }

    scroll->display_string("\nA torch burned out.\n");
    destroy_obj(obj, 0, false);
    game->get_map_window()->updateBlacking();
}

void U6UseCode::light_torch(Obj *obj)
{
    assert(obj->qty == 1);
    assert(obj->frame_n == 0);
    assert(obj->is_readied() || obj->is_on_map());
    toggle_frame(obj); // light
    obj->status |= OBJ_STATUS_LIT;
    Actor *owner = NULL;
    if(obj->is_readied())
    {
        owner= actor_manager->get_actor_holding_obj(obj);
        owner->add_light(TORCH_LIGHT_LEVEL);
    }

    obj->qty = 0xc8; //torch duration. updated in lua advance_time()
    if(!owner || owner->is_in_party() || owner == player->get_actor())
        scroll->display_string("\nTorch is lit.\n");
    game->get_map_window()->updateBlacking();
}

/* [U6 orig] plan 109: a chest opened in an inventory / container window (0x1595D): frame & 2 (locked) is not opened
 * (the windows' frame & 2 check), frame 1 with a direct trap 0x151 / 0x16 sets it off (0x31F33 with the viewed party
 * member), the chest's frame and contents stay; frame 0 sets nothing off. */
bool U6UseCode::window_open_trap(Obj *container_obj, Actor *viewer)
{
    if(container_obj->obj_n != OBJ_U6_CHEST || container_obj->frame_n != 1)
        return false;
    return u6_trap(container_obj, viewer) > 0;
}

bool U6UseCode::process_effects(Obj *container_obj, Actor *actor)
{
 Obj *temp_obj;
 U6Link *obj_link, *temp_link;

 /* Test whether this object has items inside it. */
 if(container_obj->container != NULL)
    {
     for(obj_link = container_obj->container->start(); obj_link != NULL; ) // (the chain order: plan 109 §513 R2b-2c-5 S1a - it
       {                                                                    // walked from the end of the reversed loaded list)
        temp_obj = (Obj*)obj_link->data;

        if(temp_obj->obj_n == OBJ_U6_EFFECT)
          {
           temp_link = obj_link->next;
           game->get_script()->call_actor_use_effect(temp_obj, actor); //Note this call unlinks the effect object.
           obj_link = temp_link;
          }
        else
           obj_link = obj_link->next;
      }
    }

 return true;
}

/* Use: Display Peer effect, showing a map of the area around the player.
   Message: Delete 1 gem. */
bool U6UseCode::use_peer_gem(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_MESSAGE && *items.msg_ref == MESG_EFFECT_COMPLETE)
    {
        u6_consume(obj, U6ObjListBridge::CONSUME_GEM);   // [U6 orig] 0x3282F: - 1 when more than one, else deleted (plan 110a)
        game->get_view_manager()->u6_redraw_1df45(); // [U6 orig] plan 109 §513 2b-3: 0x3282F then 04C0 0x92 -> 0x1DF45
        scroll->command_prompt();
        return true;
    }

    if(ev != USE_EVENT_USE)
        return true;

    uint16 x, y;
    uint8 z;
    player->get_location(&x, &y, &z);
    game->get_event()->close_gumps();
    new PeerEffect(x-(x%8)-18,y-(y%8)-18,z, obj); // wrap to chunk boundary,
                                                  // and center in 11x11 MapWindow
    return false; // no prompt
}

/* Ready: Apply ring's status effect to actor.
   Unready: Cancel status effect. */
bool U6UseCode::magic_ring(Obj *obj, UseCodeEvent ev)
{
    Actor *actor = obj->get_actor_holding_obj();
    if(!actor)
        actor = player->get_actor();
    if(actor->inventory_get_readied_object(ACTOR_HAND) != NULL
       && actor->inventory_get_readied_object(ACTOR_HAND) != obj
       && actor->inventory_get_readied_object(ACTOR_HAND_2) != NULL
       && actor->inventory_get_readied_object(ACTOR_HAND_2) != obj)
        return true;
    if(obj == unready_fx_obj && obj->is_readied())   // F-fade-c2a: 0x1E937 done at the command's place (A0AB &= 0xFD, the fade)
    {
        unready_fx_obj = NULL;
        if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST unready usecode skipped type %x\n", (unsigned)obj->obj_n);
        return true;
    }
    uint8 num_readied = actor->count_readied_objects(obj->obj_n, 0);
//    if(obj->obj_n == OBJ_U6_REGENERATION_RING)
//        actor_manager->get_actor_holding_obj(obj)->??? no visual effect
//    if(obj->obj_n == OBJ_U6_PROTECTION_RING)
//        actor_manager->get_actor_holding_obj(obj)->??? no visual effect
    if(obj->obj_n == OBJ_U6_INVISIBILITY_RING)
        actor->set_invisible((obj->is_readied()&&num_readied==1)?false:true);
    return true; // do normal ready/unready
}

Obj *U6UseCode::unready_fx_obj = NULL;

bool U6UseCode::storm_cloak(Obj *obj, UseCodeEvent ev)
{
    if(obj == unready_fx_obj && obj->is_readied())   // F-fade-c2a: 0x1E937 done at the command's place (2C69 = 0, the fade)
    {
        unready_fx_obj = NULL;
        if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST unready usecode skipped type %x\n", (unsigned)obj->obj_n);
        return true;
    }
    Actor *actor = obj->get_actor_holding_obj();
    // [U6 orig] plan 109i-42 §202: the unready effect 0x1E937 (ds:2C69 = 0, the fade 0x37940) runs only from the commands
    // Unready 0x1E988 / Pickpocket 0x24235 / Drop 0x30B6A / Move 0x3151B; the death 0x2C2E5 -> 0x2B5A4 -> 0x1AFFA moves the
    // cloak into the corpse and leaves the storm timer (0x13305 counts it down by the minutes). The holder is dead then
    // (u6_dies / die set it before the move): no effect
    if(actor && !actor->is_alive())
        return true;
    if(!actor)
        actor = player->get_actor();
    if(actor->inventory_get_readied_object(ACTOR_BODY) != NULL
       && actor->inventory_get_readied_object(ACTOR_BODY) != obj)
        return true;

    AsyncEffect *e = new AsyncEffect(new TileBlackFadeEffect(actor, 9, 20)); //FIXME hardcoded values.
	e->run();

    if(obj->is_readied() == false)
    {
    	Game::get_game()->get_clock()->set_timer(GAMECLOCK_TIMER_U6_STORM, 0x14);
    }
    else
    {
    	Game::get_game()->get_clock()->set_timer(GAMECLOCK_TIMER_U6_STORM, 0);
    }

    return true;
}

/* Unready/Drop/Move: Don't allow removal. */
bool U6UseCode::amulet_of_submission(Obj *obj, UseCodeEvent ev)
{
    if(obj->is_readied())
    {
        // [U6 orig] plan 109i-42 §201: the text (ds:1464 through ds:0DF4) is printed only by commands - 0x1E8B6 from
        // Unready 0x1E988 / Pickpocket 0x24235 / Drop 0x30B6A / Move 0x3151B, and 0x3151B itself; a death moves the
        // amulet into the corpse silently (0x1AFFA -> 0x1B59D(8) with ds:065A set). The holder is dead then (u6_dies /
        // die set it before the move): no text, the veto unchanged (a forced removal does not read it)
        Actor *holder = obj->get_actor_holding_obj();
        if(ev == USE_EVENT_READY && holder && !holder->is_alive())
            return false;
        scroll->display_string("\nMagical energy prevents you from removing the amulet.\n");
        return false;
    }
    return true;
}

/* Use: Learn Gargish! */
bool U6UseCode::gargish_vocabulary(Obj *obj, UseCodeEvent ev)
{
    if(ev == USE_EVENT_USE)
    {
        scroll->display_string("\n");
        scroll->display_string("You study the scroll!\n");
        player->set_gargish_flag(true);
    }
    return true;
}

bool U6UseCode::cannot_unready(Obj *obj)
{
	if(!obj->is_readied())
		return false;
	if(obj->obj_n == OBJ_U6_AMULET_OF_SUBMISSION
	   || (obj->obj_n == OBJ_U6_TORCH && obj->frame_n == 1))
		return true;

	return false;
}
bool U6UseCode::use_harpsichord(Obj *obj, UseCodeEvent ev) {
  if(ev == USE_EVENT_SEARCH) {
    return search_container(obj);
  }
  return play_instrument(obj, ev);
}
