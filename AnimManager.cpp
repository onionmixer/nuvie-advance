#include <cmath>
#include <vector>
#include "SDL.h"
#include "nuvieDefs.h"
#include "U6misc.h"

#include "Font.h"
#include "FontManager.h"
#include "Actor.h"
#include "ActorManager.h"
#include "Game.h"
#include "Map.h"
#include "MapWindow.h"
#include "ObjManager.h"
#include "TileManager.h"
#include "Screen.h"
#include "Script.h"
#include "SoundManager.h"
#include "AnimManager.h"
#include "U6ObjListBridge.h"
#include "U6DirtyRect.h"

#define MESG_ANIM_HIT_WORLD ANIM_CB_HIT_WORLD
#define MESG_ANIM_HIT       ANIM_CB_HIT
#define MESG_ANIM_DONE      ANIM_CB_DONE

static float get_relative_degrees(sint16 sx, sint16 sy, float angle_up = 0);
struct tossanim_tile_shifts_s tossanim_tile_shifts[] = {
    { TILE_U6_BOLT, 4 },
    { TILE_U6_ARROW, 4 },
    { 0, 0} }; // end-list pointer


/* Convert a non-normalized relative direction (difference) from any center
 * point to degrees, where direction 0,-1 (up) is `angle_up' degrees.
 * Returns the angle.
 * FIXME: this should only be a few lines
 */
static float get_relative_degrees(sint16 sx, sint16 sy, float angle_up)
{
    float angle = 0;
    uint16 x = abs(sx), y = abs(sy);

    if(sx > 0 && sy < 0)
        angle = (x > y) ? 68 : (y > x) ? 23 : 45;
    else if(sx > 0 && sy == 0)
        angle = 90;
    else if(sx > 0 && sy > 0)
        angle = (x > y) ? 113 : (y > x) ? 158 : 125;
    else if(sx == 0 && sy > 0)
        angle = 180;
    else if(sx < 0 && sy > 0)
        angle = (x > y) ? 248 : (y > x) ? 203 : 225;
    else if(sx < 0 && sy == 0)
        angle = 270;
    else if(sx < 0 && sy < 0)
        angle = (x > y) ? 293 : (y > x) ? 338 : 315;
    // (sx == 0 && sy < 0) = 0

    angle += angle_up;
    if(angle >= 360)
        angle -= 360;
    return(angle);
}


AnimManager::AnimManager(sint16 x, sint16 y, Screen *screen, SDL_Rect *clipto)
                        : next_id(0), update_depth(0)
{
        map_window = Game::get_game()->get_map_window();
        tile_pitch = 16;

        viewsurf = screen;
        if(clipto)
            viewport = *clipto;

        mapwindow_x_offset = x;
        mapwindow_y_offset = y;
}


/* Returns an iterator to the animation with requested id_n.
 */
AnimIterator AnimManager::get_anim_iterator(uint32 anim_id)
{
        AnimIterator i = anim_list.begin();
        while(i != anim_list.end())
        {
            if((*i)->id_n == anim_id)
                return(i);
            ++i;
        }
        return(anim_list.end());
}


/* Returns animation with requested id_n.
 */
NuvieAnim *AnimManager::get_anim(uint32 anim_id)
{
        AnimIterator i = get_anim_iterator(anim_id);
        if(i != anim_list.end())
            return(*i);
        return(NULL);
}


/* Update all animations. Plan 123: a callback of the animation being updated can come back here through the frames it runs
 * (a cannon ball that hits a person: the flash of the hit). Only the outermost update removes the finished ones - the one
 * whose update is still on the stack is among them - and a finished one is not updated again until then.
 */
void AnimManager::update()
{
        struct Depth { unsigned &d; Depth(unsigned &n) : d(n) { ++d; } ~Depth() { --d; } } depth(update_depth);
        U6ObjListBridge *b=U6ObjListBridge::get();
        bool u6=Game::get_game()->get_game_type()==NUVIE_GAME_U6;
        unsigned gen=b->generation(); bool active=b->active(),guarded=b->effect_busy();
        AnimIterator i = anim_list.begin();
        while(i != anim_list.end())
        {
            if(u6 && b->effects_frame_refused()) return;
            if(!(*i)->cancelled && (*i)->running) (*i)->updated = (*i)->update();
            if(u6 && guarded && (gen!=b->generation() || (active && !b->active()))) b->effects_note_refused();
            if(u6 && b->effects_frame_refused()) return;
            ++i;
        }

        if(update_depth > 1) return;
        // remove completed animations
        i = anim_list.begin();
        while(i != anim_list.end())
            if(!(*i)->running)
            {
                destroy_anim(*i);
                i = anim_list.begin();
            }
            else ++i;
}

void AnimManager::cancel_for(CallBack *target)
{
        for(AnimIterator i=anim_list.begin(); i!=anim_list.end(); ++i)
            if((*i)->get_target()==target) (*i)->cancel();
}

/* Draw all animations that have been updated.
 */
void AnimManager::display(bool top_anims)
{
        const bool front = map_window->u6_over_light(); // (those have their own pass, display_front)
        AnimIterator i = anim_list.begin();
        while(i != anim_list.end())
        {
            if(!(front && (*i)->u6_front()) && !(*i)->cancelled && (*i)->running
               && ((*i)->top_anim ? top_anims && !map_window->is_plain_picture() : (*i)->updated)) // plan 139: a notice stays over every drawing of the map, not only the first one after an update; no copy of the map has it
            {
                (*i)->display();
                (*i)->updated = false;
            }
            ++i;
        }
}

void AnimManager::display_front()
{
        for(AnimIterator i = anim_list.begin(); i != anim_list.end(); ++i)
            if((*i)->u6_front() && !(*i)->cancelled && (*i)->running && (*i)->updated)
            {
                (*i)->display();
                (*i)->updated = false;
            }
}


/* Add animation pointer to managed list.
 * Returns id_n of new animation for future reference.
 */
sint32 AnimManager::new_anim(NuvieAnim *new_anim)
{
        if(new_anim)
        {
            new_anim->id_n = next_id++;
            new_anim->anim_manager = this;
            anim_list.push_back(new_anim);
            new_anim->start();
            return((uint32)new_anim->id_n);
        }
        DEBUG(0,LEVEL_ERROR,"Anim: tried to add NULL anim\n");
        return(-1);
}


/* Delete all animations.
 */
void AnimManager::destroy_all()
{
    while(!anim_list.empty())
        if(!destroy_anim(*anim_list.begin()))
            break;
}


/* Delete an animation.
 */
bool AnimManager::destroy_anim(uint32 anim_id)
{
        return(destroy_anim(get_anim(anim_id)));
}


/* Delete an animation.
 */
bool AnimManager::destroy_anim(NuvieAnim *anim_pt)
{
        AnimIterator i = get_anim_iterator(anim_pt->id_n);
        if(i != anim_list.end())
        {
//            (*i)->message(MESG_ANIM_DONE); // FIXME: for now Anims send this for various reasons
            if((*i)->safe_to_delete)
                delete *i;
            anim_list.erase(i);
            return(true);
        }
        DEBUG(0,LEVEL_ERROR,"Anim: error deleting %d\n", anim_pt->id_n);
        return(false);
}


/* Draw tile on viewsurf at x,y.
 */
void AnimManager::drawTile(Tile *tile, uint16 x, uint16 y)
{
    viewsurf->blit(mapwindow_x_offset+x, mapwindow_y_offset+y, tile->data, 8, tile_pitch, tile_pitch, 16,
                   tile->transparent, &viewport);
}

void AnimManager::drawText(Font *font, const char *text, uint16 x, uint16 y, bool utf8)
{
	if(utf8)
		font->drawUtf8(viewsurf, text, mapwindow_x_offset+x, mapwindow_y_offset+y, font->getDefaultColor());
	else
	font->drawString(viewsurf, text, mapwindow_x_offset+x, mapwindow_y_offset+y);
}

/* Draw tile on viewsurf at map location wx,wy (offset by add_x,add_y).
 */
void AnimManager::drawTileAtWorldCoords(Tile *tile, uint16 wx, uint16 wy,
                                                    uint16 add_x, uint16 add_y)
{
    sint16 cur_x = map_window->cur_x;
    sint16 cur_y = map_window->cur_y;
    drawTile(tile, ((wx - cur_x) * tile_pitch) + add_x,
                   ((wy - cur_y) * tile_pitch) + add_y);
}


/*** NuvieAnim ***/
NuvieAnim::NuvieAnim()
{
    cancelled = false;
    anim_manager = NULL;

    id_n = 0;

    vel_x = vel_y = 0;
    px = py = 0;

    safe_to_delete = true;
    updated = true;
    running = true;

    last_move_time = SDL_GetTicks();
    paused = false;
    top_anim = false;
}


NuvieAnim::~NuvieAnim()
{

}


/* Set velocity (x,y) for moving towards a target at distance (xdir,ydir).
 */
void NuvieAnim::set_velocity_for_speed(sint16 xdir, sint16 ydir, uint32 spd)
{
    uint16 max_dist, min_dist;
    uint16 xdist = abs(xdir), ydist = abs(ydir);
    sint32 xvel = spd, yvel = spd;

    if(xdir == 0 || ydir == 0)
    {
        if(xdir == 0) xvel = 0;
        if(ydir == 0) yvel = 0;
    }
    else if(xdist > ydist) // MAX_DIR = xdir
    {
        max_dist = xdist;
        min_dist = ydist;
        yvel = xvel / (max_dist / min_dist); // max_vel/min_vel = max_dir/min_dir
    }
    else // MAX_DIR = ydir
    {
        min_dist = xdist;
        max_dist = ydist;
        xvel = yvel / (max_dist / min_dist);
    }
    set_velocity((xdir == 0) ? 0 : (xdir > 0) ? xvel : -xvel,
                 (ydir == 0) ? 0 : (ydir > 0) ? yvel : -yvel);
}


/* Move per velocity.
 */
void NuvieAnim::update_position()
{
    uint32 this_time = SDL_GetTicks();

    if(this_time - last_move_time >= 100) // only move every 10th sec
    {
        sint32 vel_x_incr = vel_x / 10, vel_y_incr = vel_y / 10;
        if(vel_x && !vel_x_incr) // move even if fps was < 10
            vel_x_incr = (vel_x < 0) ? -1 : 1;
        if(vel_y && !vel_y_incr)
            vel_y_incr = (vel_y < 0) ? -1 : 1;

        shift(vel_x_incr, vel_y_incr);
        last_move_time = this_time;
    }
}


/*** TileAnim ***/
TileAnim::TileAnim()
{
    map_window = Game::get_game()->get_map_window();
    tx = ty = px = py = 0;
}


TileAnim::~TileAnim()
{
    while(tiles.size())
        remove_tile();
}


/* Find a tile in the animation and return its id or list position.
 * Returns -1 if it isn't found.
 */
sint32 TileAnim::get_tile_id(PositionedTile *find_tile)
{
    uint32 tile_count = tiles.size();
    for(uint32 t = 0; t < tile_count; t++)
        if(find_tile == tiles[t])
            return(t);
    return(-1);
}


/* Display ordered tile list.
 */
void TileAnim::display()
{
    uint32 tcount = tiles.size();
    for(sint32 t = (tcount-1); t >= 0; t--)
        anim_manager->drawTileAtWorldCoords(tiles[t]->tile,
                                            tx+tiles[t]->pos_x,ty+tiles[t]->pos_y,
                                            px+tiles[t]->px, py+tiles[t]->py);
}


/* Add tile to list for this Anim, relative to the Anim coordinates.
 */
PositionedTile *TileAnim::add_tile(Tile *tile, sint16 x, sint16 y,
                                   uint16 add_x, uint16 add_y)
{
    PositionedTile *new_tile = new PositionedTile;
    new_tile->tile = tile;
    new_tile->pos_x = x;
    new_tile->pos_y = y;
    new_tile->px = add_x;
    new_tile->py = add_y;
    tiles.insert(tiles.begin(), new_tile);
    return(new_tile);
}


/* Remove tile from list position `i'. (default = last added)
 */
void TileAnim::remove_tile(uint32 i)
{
    if(i < tiles.size())
    {
        //vector<PositionedTile*>::iterator ti = &tiles[i];
        std::vector<PositionedTile*>::iterator ti = tiles.begin();
        for(uint32 j = 0; j < i; j++)
            ti++;

        delete *ti;
        tiles.erase(ti);
    }
}

void TileAnim::remove_tile(PositionedTile *p_tile)
{
    std::vector<PositionedTile*>::iterator ti = tiles.begin();
    for(;ti != tiles.end();ti++)
    {
        if(*ti == p_tile)
        {
        	delete *ti;
        	tiles.erase(ti);
        	break;
        }
    }

    return;
}


/* Move tile(s) by the pixel, in direction sx,sy.
 */
void TileAnim::shift(sint32 sx, sint32 sy)
{
    uint8 tile_pitch = anim_manager->get_tile_pitch();
    uint32 total_px = (tx * tile_pitch) + px, total_py = (ty * tile_pitch) + py;
    total_px += sx;
    total_py += sy;
    move(total_px / tile_pitch, total_py / tile_pitch,
         total_px % tile_pitch, total_py % tile_pitch);
}


/* Move a tile by the pixel, relative to the animation, in direction sx,sy.
 */
void TileAnim::shift_tile(uint32 ptile_num, sint32 sx, sint32 sy)
{
    if(tiles.size() <= ptile_num)
        return;

    uint8 tile_pitch = anim_manager->get_tile_pitch();
    uint16 tx = tiles[ptile_num]->pos_x, ty = tiles[ptile_num]->pos_y;
    uint16 px = tiles[ptile_num]->px, py = tiles[ptile_num]->py;
    uint32 total_px = (tx * tile_pitch) + px, total_py = (ty * tile_pitch) + py;
    total_px += sx;
    total_py += sy;
    // move
    tiles[ptile_num]->pos_x = total_px / tile_pitch;
    tiles[ptile_num]->pos_y = total_py / tile_pitch;
    tiles[ptile_num]->px = total_px % tile_pitch;
    tiles[ptile_num]->py = total_py % tile_pitch;
}

void TileAnim::move_tile(PositionedTile *ptile, uint32 x, uint32 y)
{
	uint8 tile_pitch = anim_manager->get_tile_pitch();

	ptile->pos_x = x / tile_pitch;
	ptile->pos_y = y / tile_pitch;
	ptile->px = x % tile_pitch;
	ptile->py = y % tile_pitch;
}

/*** HitAnim ***/

/* Construct TimedEvent with effect duration as time.
 */
HitAnim::HitAnim(MapCoord *loc)
{
    hit_actor = NULL;
    shown = false;
    shown_at = 0;
    add_tile(map_window->get_tile_manager()->get_tile(257), // U6 HIT_EFFECT
             0, 0);
    move(loc->x, loc->y);
}


HitAnim::HitAnim(Actor *actor)
{
    hit_actor = actor;
    shown = false;
    shown_at = 0;
    add_tile(map_window->get_tile_manager()->get_tile(257), // U6 HIT_EFFECT
             0, 0);
    MapCoord loc = hit_actor->get_location();
    move(loc.x, loc.y);
}


/* Keep effect over actor. */
bool HitAnim::update()
{
    if(hit_actor)
    {
        MapCoord loc = hit_actor->get_location();
        move(loc.x, loc.y);
    }
    return(true);
}

/* [U6 orig] plan 126 3-B: 0x2C20F shows the picture, then its sound (0x36E85's 4, 157000 cycles of the 3000 a ms: 52 ms) holds the
 * game; the next screen is without it */
void HitAnim::start()
{
	start_timer(Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? 52 : 300);
}

void HitAnim::display()
{
	// [U6 orig] plan 126 3-B: 0x1C93C puts no tile in a black cell
	const int col = tx - map_window->get_cur_x(), row = ty - map_window->get_cur_y();
	if(!map_window->u6_over_light() || (col >= 0 && col < 11 && row >= 0 && row < 11 && !map_window->tile_is_black(tx, ty)
	                                    && anim_manager->get_surface()->selftest_light(col, row) != 0))
		TileAnim::display();
	if(!shown && timer && Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	{
		stop_timer(); // (from its first frame on)
		start();
		shown_at = SDL_GetTicks();
	}
	shown = true;
}

uint16 HitAnim::callback(uint16 msg, CallBack *caller, void *msg_data)
{
	if(msg == MESG_TIMED)
	{
		if(!shown && Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		{
			shown = true; // (once more, no longer: a map window that is not drawn)
			return 0;
		}
		if(getenv("U6_SHOTS")) fprintf(stderr, "SELFTEST FLASH %d ms\n", (int)(SDL_GetTicks() - shown_at));
		U6ObjListBridge::selftest_shot("hit");
		message(MESG_ANIM_DONE);
		stop();
	}

	return(0);
}


/*** TextAnim ***/

TextAnim::TextAnim(std::string t, MapCoord loc, uint32 dur, bool is_utf8)
{
	utf8 = is_utf8;
	px = loc.x;
	py = loc.y;
	duration = dur;
	font = Game::get_game()->get_font_manager()->get_conv_font();
	text = t;
	top_anim = true;
}

TextAnim::~TextAnim()
{

}

void TextAnim::display()
{
	if(is_paused())
		return;

	anim_manager->drawText(font, text.c_str(), px, py, utf8);
}

uint16 TextAnim::callback(uint16 msg, CallBack *caller, void *msg_data)
{
	if(msg == MESG_TIMED)
	{
		message(MESG_ANIM_DONE);
		stop();
	}

	return(0);
}

/*** TossAnim ***/
TossAnim::TossAnim(Tile *tile, const MapCoord &start, const MapCoord &stop, uint16 pixels_per_sec, uint8 stop_flags)
{
    // [U6 orig] plan 109 §513 E2c-a: its 0x37CBD / 0x38C40 counterpart draws into the dirty rect - unless it is the visual
    // of the flight just modelled (F3: the cannonball, tile 0x18F, cannon -> the stop square: the token)
    u6_shown = U6DirtyRect::projectile_visual(tile ? tile->tile_num : 0, start.x, start.y, 1, &stop.x, &stop.y);
    tile_center = 0;
    actor_manager = Game::get_game()->get_actor_manager();
    obj_manager = Game::get_game()->get_obj_manager();
    map = Game::get_game()->get_game_map();

    init(tile, 0, start, stop, pixels_per_sec, stop_flags);
}
TossAnim::TossAnim(Obj *obj, uint16 degrees, const MapCoord &start, const MapCoord &stop, uint16 pixels_per_sec, uint8 stop_flags)
{
    U6DirtyRect::unknown(); // [U6 orig] plan 109 §513 E2c-a: its 0x37CBD / 0x38C40 counterpart draws into the dirty rect
    u6_shown = false;
    tile_center = 0;
    actor_manager = Game::get_game()->get_actor_manager();
    obj_manager = Game::get_game()->get_obj_manager();
    map = Game::get_game()->get_game_map();

    init(obj_manager->get_obj_tile(obj->obj_n, obj->frame_n), degrees,
         start, stop, pixels_per_sec, stop_flags);
}

TossAnim::~TossAnim()
{
    map_window->u6_cursor_whole();
    if(running)
    {
        DEBUG(0,LEVEL_WARNING,"deleting active TossAnim!\n");
        stop();
    }

    delete src;
    delete target;
    delete toss_tile;
}

void TossAnim::init(Tile *tile, uint16 degrees, const MapCoord &start, const MapCoord &stop, uint16 pixels_per_sec, uint8 stop_flags)
{
    src = new MapCoord(start);
    target = new MapCoord(stop);
    blocking = stop_flags;
    speed = pixels_per_sec;
    map_window->get_level(&mapwindow_level);

    TileManager *tile_mgr = Game::get_game()->get_tile_manager();
    MapCoord direction; // relative direction from->to
    direction.sx = target->x - src->x;
    direction.sy = target->y - src->y;
    toss_tile = tile_mgr->get_rotated_tile(tile, get_relative_degrees(direction.sx,direction.sy,degrees));

    // these are set in start()
    start_px = start_py = target_px = target_py = 0;
    tanS = 0;
    old_relpos = 0;
    x_left = 0; y_left = 0;
    x_dist = 0; y_dist = 0;
}


/* Start tile at source. Get a tangent for velocity. */
void TossAnim::start()
{
    uint8 pitch = anim_manager->get_tile_pitch(); // AnimManager not set until start
    tile_center = (pitch / 2) - 1;

    add_tile(toss_tile, 0, 0);
    move(src->x, src->y);

    // pixel-line movement constants
    start_px = src->x * pitch;
    start_py = src->y * pitch;
    target_px = target->x * pitch;
    target_py = target->y * pitch;
    x_dist = abs(sint32(target_px-start_px));
    y_dist = abs(sint32(target_py-start_py));
    if(x_dist) // will move in X direction (and possibly diagonally)
        tanS = float(sint32(target_py-start_py)) / sint32(target_px-start_px);
//DEBUG(0,LEVEL_DEBUGGING,"start: tanS = %d / %d = %f\n", target_py-start_py, target_px-start_px, tanS);
    Game::get_game()->dont_wait_for_interval();

// adjust tile appearance but not anim location
    uint16 t = 0;
    while(tossanim_tile_shifts[t].tile_num != 0)
    {
        if(tossanim_tile_shifts[t].tile_num == toss_tile->tile_num)
        {
            sint8 shift = tossanim_tile_shifts[t].shift;
            if(sint32(target_px-start_px) < 0) // going left
                shift_tile(0,0,-shift);
            if(sint32(target_px-start_px) > 0) // going right
                shift_tile(0,0,shift);
            if(sint32(target_py-start_py) < 0) // going up
                shift_tile(0,shift,0);
            if(sint32(target_py-start_py) > 0) // going down
                shift_tile(0,-shift,0);
        }
        ++t;
    }
}


/* Return to normal Event timing.
 */
void TossAnim::stop()
{
    if(running) // were stop() called twice, Event might start waiting even when more animations are left
    {
        TileAnim::stop();
        Game::get_game()->wait_for_interval();
    }
}


/* Returns location of tile biased by movement. If moving left or up, the
 * center of the tile must be left or above the center of its location.
 */
MapCoord TossAnim::get_location()
{
    MapCoord loc(tx, ty, 0);
    if(src->x > target->x) // moving left
    {
        if(px > 0) loc.x += 1;
    }
    if(src->y > target->y) // moving up
    {
        if(px > 0) loc.y += 1;
    }
    return(loc);
}


/* Slide tile. Check map for interception. (stop if hit target)
 * Possible things to hit are actors and objects. Possible locations to hit are
 * boundary tiles (blocking) and the target.
 */
bool TossAnim::update()
{
    uint32 moves_left = 0;
    if(!running || is_paused())
    	return true;

    do // move (no more than) one tile at a time, and check for intercept
    {
        MapCoord old_loc = get_location(); // record old location
        moves_left = update_position(anim_manager->get_tile_pitch()); /** MOVE **/
        MapCoord new_loc = get_location();

        // test the current location, check for intercept
        if(new_loc != old_loc)
        {
//DEBUG(0,LEVEL_DEBUGGING,"Toss: %x,%x,%x->%x,%x,%x\n",old_loc.x,old_loc.y,old_loc.z,new_loc.x,new_loc.y,new_loc.z);
            // hit actor or object? (can be one or the other)
            Actor *hitActor = actor_manager->get_actor(new_loc.x, new_loc.y, mapwindow_level);
            Obj *hitObj = obj_manager->get_obj(new_loc.x, new_loc.y, mapwindow_level);

            // blocking tile
            if(!map->is_passable(new_loc.x, new_loc.y, mapwindow_level))
            {
                if(!hitActor) // NOTE: no effect if actor is also at location
                    hit_blocking(MapCoord(new_loc.x, new_loc.y, mapwindow_level));
                else
                    stop(); // this mimics U6 in appearance and results in no effect
            }
            else if(hitActor)
                hit_actor(hitActor);
            else if(hitObj)
                hit_object(hitObj);

            if(running) // one of the interceptors could have stopped us
            {
                // target (mandatory stop)
                if(new_loc.x == target->x && new_loc.y == target->y)
                    hit_target();
                else if(new_loc.distance(*src) > src->distance(*target))
                {   // overshot target (move and stop)
                    DEBUG(0,LEVEL_WARNING,"TossAnim missed the target\n");
                    move(target->x, target->y);
                    hit_target();
                }
            }
        }
    } while(running && moves_left > 0);
    return(true);
}

void TossAnim::display()
{
	if(is_paused() || u6_shown)
		return;

	TileAnim::display();
	u6_flight_square();
}

void ProjectileAnim::display()
{
	if(u6_shown)
		return;
	TileAnim::display();
	u6_flight_square();
}

// the square around the tiles just drawn (MapWindow::u6_flight_over)
void TileAnim::u6_flight_square()
{
	int x0 = 0x7fff, y0 = 0x7fff, x1 = -0x7fff, y1 = -0x7fff;
	for(size_t i = 0; i < tiles.size(); i++)
	{
		const int x = (tx + tiles[i]->pos_x - map_window->get_cur_x()) * 16 + (int)(px + tiles[i]->px);
		const int y = (ty + tiles[i]->pos_y - map_window->get_cur_y()) * 16 + (int)(py + tiles[i]->py);
		map_window->u6_flight_dry(tiles[i]->tile->data, x, y);
		x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + 16); y1 = std::max(y1, y + 16);
	}
	map_window->u6_flight_rect(x0, y0, x1, y1);
	map_window->u6_flight_over(x0, y0, x1, y1);
	U6ObjListBridge::selftest_shot("old"); // (test only)
}

void TossAnim::hit_target()
{
    assert(running == true);

    stop();
    message(MESG_ANIM_DONE, NULL);
}

void TossAnim::hit_object(Obj *obj)
{
    assert(running == true);

    MapEntity obj_ent(obj);
    if(blocking & TOSS_TO_OBJECT)
        message(MESG_ANIM_HIT, &obj_ent);
}

void TossAnim::hit_actor(Actor *actor)
{
    assert(running == true);

    MapEntity actor_ent(actor);
    if(blocking & TOSS_TO_ACTOR)
        message(MESG_ANIM_HIT, &actor_ent);
}

void TossAnim::hit_blocking(MapCoord obj_loc)
{
    assert(running == true);

    if(blocking & TOSS_TO_BLOCKING)
        message(MESG_ANIM_HIT_WORLD, &obj_loc);
}


/* Get velocity from tangent & speed, and move the tile.
 * FIXME: for diagonal movement the speed is only applied to X-axis, which is modified for Y-axis (so some tosses look faster than others)
 */
uint32 TossAnim::update_position(uint32 max_move)
{
    uint32 ms_passed = 0;
    uint32 fraction = divide_time(SDL_GetTicks(), last_move_time, &ms_passed);
    if(u6_shown) fraction = 1;

    /* get number of moves(pixels) this fraction, and movement direction */
    uint32 moves_left = 0;
    float moves = (float)speed / (fraction > 0 ? fraction : 1);
    if(moves > max_move) // WARNING: this drops the decimal value, but it doesn't matter if moving more than 16px per call (also I'm not even saving the remainder now)
    {
        moves_left = (uint32)floorf(moves) - max_move;
        moves = max_move;
    }
    sint8 xdir = (start_px == target_px) ? 0 : (start_px < target_px) ? 1 : -1;
    sint8 ydir = (start_py == target_py) ? 0 : (start_py < target_py) ? 1 : -1;
    sint32 x_move = (uint32)floorf(moves) * xdir; // modifies per direction
    sint32 y_move = (uint32)floorf(moves) * ydir;

    // collect the remainder (amount of movement less than 1)
    accumulate_moves(moves, x_move, y_move, xdir, ydir);
//DEBUG(0,LEVEL_DEBUGGING,"(%d) moves:%f x_move:%d y_move:%d x_left:%f y_left:%f\n",ms_passed,moves,x_move,y_move,x_left,y_left);
    // too slow for movement, just return
    if(x_move == 0 && y_move == 0)
        return(moves_left);

    if(x_move != 0)
    {
        if(x_dist >= y_dist) // Y=X*tangent
        {
            uint32 xpos = tx * 16 + px; // pixel location
            sint32 relx = (xpos + x_move) - start_px; // new relative position
            sint32 rely = (uint32)roundf(relx * tanS);
            shift(x_move, rely - old_relpos); // **MOVE**
            old_relpos = rely;
        }
        else // X=Y/tangent
        {
            uint32 ypos = ty * 16 + py; // pixel location
            sint32 rely = (ypos + y_move) - start_py; // new relative position
            sint32 relx = (uint32)roundf(rely / tanS);
            shift(relx - old_relpos, y_move); // **MOVE**
            old_relpos = relx;
        }
    }
    else // only moving along Y
        shift(0, y_move); // **MOVE**
    return(moves_left);
}


/* Update x_left/y_left from incremental moves adding the decimal of
 * moves to them. If any integer value has been collected, move it to
 * the passed x_move/y_move references.
 */
void TossAnim::accumulate_moves(float moves, sint32 &x_move, sint32 &y_move, sint8 xdir, sint8 ydir)
{
    x_left += (float)moves - (uint32)floorf(moves); // get decimal component
    y_left += (float)moves - (uint32)floorf(moves);
    if(x_left >= 1.0)
    {
        x_move += (uint32)floorf(x_left) * xdir; // add integer to movement
        x_left -= (uint32)floorf(x_left); // remove from collection
    }
    if(y_left >= 1.0)
    {
        y_move += (uint32)floorf(y_left) * ydir; // add integer to movement
        y_left -= (uint32)floorf(y_left); // remove from collection
    }
}


/*** ExplosiveAnim ***/
ExplosiveAnim::ExplosiveAnim(MapCoord *start, uint32 size)
{
    U6DirtyRect::unknown(); // [U6 orig] plan 109 §513 E2c-a: its 0x37CBD / 0x38C40 counterpart draws into the dirty rect
    exploding_tile_num = 393; // U6 FIREBALL_EFFECT

    center = *start;
    radius = size;
}


/* Delete the rotated tileset.
 */
ExplosiveAnim::~ExplosiveAnim()
{
// removed - this is deleted in TileAnim
//    for(uint32 i = 0; i < tiles.size(); i++)
//        delete tiles[i]->tile;
}


/* Set up how many fireballs shoot out and in what directions. Start them at
 * the center.
 */
void ExplosiveAnim::start()
{
    TileManager *tile_manager = map_window->get_tile_manager();
    sint32 s = 8; // how many pixels each new fireball is from the previous

    move(center.x, center.y);
    flame.resize(radius * 5);

    for(uint32 t = 0; t < flame.size(); t++)
    {
        flame[t].travelled = 0;
        flame[t].tile = add_tile(tile_manager->get_tile(exploding_tile_num), 0, 0);

        uint8 dir = (t < 8) ? t : NUVIE_RAND() % 8;
        switch(dir)
        {
            case NUVIE_DIR_N:
                flame[t].direction = MapCoord(0, -s);
                break;
            case NUVIE_DIR_NE:
                flame[t].direction = MapCoord(s, -s);
                break;
            case NUVIE_DIR_E:
                flame[t].direction = MapCoord(s, 0);
                break;
            case NUVIE_DIR_SE:
                flame[t].direction = MapCoord(s, s);
                break;
            case NUVIE_DIR_S:
                flame[t].direction = MapCoord(0, s);
                break;
            case NUVIE_DIR_SW:
                flame[t].direction = MapCoord(-s, s);
                break;
            case NUVIE_DIR_W:
                flame[t].direction = MapCoord(-s, 0);
                break;
            case NUVIE_DIR_NW:
                flame[t].direction = MapCoord(-s, -s);
        }
        if(t >= 8) // after the cardinals, randomly alter direction
        {
            flame[t].direction.sx += ((NUVIE_RAND() % 7) - 3);
            flame[t].direction.sy += ((NUVIE_RAND() % 7) - 3);
        }

        // rotate sprite
        if(!(flame[t].direction.sx == 0 && flame[t].direction.sy == 0))
        {
            Tile *rot_tile = NULL;
            rot_tile = tile_manager->get_rotated_tile(flame[t].tile->tile,
                                                      get_relative_degrees(flame[t].direction.sx, flame[t].direction.sy));
            flame[t].tile->tile = rot_tile;
        }
    }

    // start timer: larger explosions are faster
    uint32 delay;
    if(radius <= 3)
        delay = 15;
    else if(radius <= 5)
        delay = 5;
    else
        delay = 4;
    start_timer(delay);
}


/* On TIMED: Expand explosion. End when explosion is finished.
 */
uint16 ExplosiveAnim::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    bool animating = false; // true = still exploding
    uint32 flame_size = flame.size();

    if(msg != MESG_TIMED)
        return(0);

    for(uint32 t = 0; t < flame_size; t++) // update each line of fire
    {
        uint32 r = radius;
        if((r > 1) && flame[t].direction.sx && flame[t].direction.sy) // diagonal
            r -= 1;
        if(flame[t].travelled < r) // keep exploding; add another fireball
        {
            flame[t].tile = add_tile(flame[t].tile->tile,
                                     flame[t].tile->pos_x, flame[t].tile->pos_y,
                                     flame[t].tile->px, flame[t].tile->py);
            shift_tile(0, flame[t].direction.sx, flame[t].direction.sy);
            flame[t].travelled++; // flame travel distance from center
            animating = true;
        }
    }

    if(!animating) // all flames stopped moving, so we're done
    {
        message(MESG_ANIM_DONE); // FIXME: in the future make all Anims send when deleted
        stop();
    }
    return(0);
}


/* Check map for interception with any flames. Stop exploding in direction of
 * a blocked tile. Hit actors & volatile objects (powder kegs).
 */
bool ExplosiveAnim::update()
{
    Map *map = Game::get_game()->get_game_map();
    uint8 mapwindow_level;
    LineTestResult lt;

    map_window->get_level(&mapwindow_level);
    for(uint32 t = 0; t < flame.size(); t++) // update each line of fire
    {
        if(flame[t].direction.sx == 0 && flame[t].direction.sy == 0)
            continue; // not moving; check next flames
        // (absolute) location of last fireball (the one that matters)
        MapCoord edge(flame[t].tile->pos_x + center.x,
                      flame[t].tile->pos_y + center.y, mapwindow_level);
        uint16 edge_px = flame[t].tile->px; // pixel offset
        uint16 edge_py = flame[t].tile->py;
        // effective edge is location of the CENTER of this fireball/tile, if it
        // is moving down or right, but I'm not sure why direction affects it
        if(flame[t].direction.sx > 0 && edge_px >= 8) edge.x += 1;
        if(flame[t].direction.sy > 0 && edge_py >= 8) edge.y += 1;

        if(map->lineTest(center.x, center.y, edge.x, edge.y, mapwindow_level,
                         LT_HitActors, lt, 1)
           && !already_hit(MapEntity(lt.hitActor)))
            hit_actor(lt.hitActor);
        else if(map->lineTest(center.x, center.y, edge.x, edge.y, mapwindow_level,
                              LT_HitObjects, lt, 1)
                && !already_hit(MapEntity(lt.hitObj)))
            hit_object(lt.hitObj);

        // stop in this direction
        // [U6 orig] explosion_footprint 0x38962 runs 16 rays through projectile_engine 0x37CBD (range 3),
        // [U6 orig] whose path stops on entering a tile whose map tile has the missile-boundary flag
        // [U6 orig] (tileflag2 & 0x20) - unless the tile is adjacent to the centre and is a window
        // [U6 orig] (tileflag2 & 0x08) - or that holds an object whose tile is a missile boundary
        // [U6 orig] (2x2 covering offsets, Map::u6_obj_missile_boundary_at). No forced-passable exception.
        // Other games keep nuvie's boundary test.
        bool stop_here;
        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
        {
            Tile *edge_tile = map->get_tile(edge.x, edge.y, mapwindow_level, true);
            bool adjacent = abs((sint16)edge.x - (sint16)center.x) < 2 && abs((sint16)edge.y - (sint16)center.y) < 2;
            stop_here = ((edge_tile->flags2 & TILEFLAG_MISSILE_BOUNDARY) && !(adjacent && (edge_tile->flags2 & TILEFLAG_WINDOW)))
                        || map->u6_obj_missile_boundary_at(edge.x, edge.y, mapwindow_level);
        }
        else
            stop_here = map->is_boundary(edge.x, edge.y, mapwindow_level);
        if(stop_here && edge != center)
            flame[t].direction.sx = flame[t].direction.sy = 0;
//        get_shifted_location(edge.x, edge.y, edge_px, edge_py,
//                             flame[t].direction.sx, flame[t].direction.sy);
//        if(map->lineTest(center.x, center.y, edge.x, edge.y, mapwindow_level,
//                         LT_HitUnpassable, lt, 1))
//            flame[t].direction.sx = flame[t].direction.sy = 0;
    }

    return(true);
}


/* Returns true if the explosion has already the particular thing this MapEntity
 * points to. (and shouldn't hit it again)
 */
bool ExplosiveAnim::already_hit(MapEntity ent)
{
    for(uint32 e = 0; e < hit_items.size(); e++)
        if(hit_items[e].entity_type == ent.entity_type)
            if(hit_items[e].data == ent.data)
                return(true);
    return(false);
}


/* Also adds object to hit_items list for already_hit() to check. */
void ExplosiveAnim::hit_object(Obj *obj)
{
    if(!running)
        return;
    MapEntity obj_ent(obj);
    hit_items.push_back(obj_ent);
    message(MESG_ANIM_HIT, &obj_ent);
}


/* Also adds actor to hit_items list for already_hit() to check. */
void ExplosiveAnim::hit_actor(Actor *actor)
{
    if(!running)
        return;
    MapEntity actor_ent(actor);
    hit_items.push_back(actor_ent);
    message(MESG_ANIM_HIT, &actor_ent);
}


/* Get the location something on the map would be at were it
 * shifted by sx,sy pixels from x,y+px,py.
 * FIXME: duplicated code
 */
void ExplosiveAnim::get_shifted_location(uint16 &x, uint16 &y, uint16 &px, uint16 &py, uint32 sx, uint32 sy)
{
    uint8 tile_pitch = anim_manager->get_tile_pitch();
    uint32 total_px = (x * tile_pitch) + px, total_py = (y * tile_pitch) + py;
    total_px += sx;
    total_py += sy;

    x = total_px / tile_pitch;
    y = total_py / tile_pitch;
    px = total_px % tile_pitch;
    px = total_py % tile_pitch;
}


/*** ProjectileAnim ***/
ProjectileAnim::ProjectileAnim(uint16 tileNum, MapCoord *start, vector<MapCoord> target, uint8 animSpeed, bool leaveTrail, uint16 initialTileRotation, uint16 rotationAmount, uint8 src_y_offset)
{
    // [U6 orig] plan 109 §513 E2c: its 0x37CBD counterpart draws into the dirty rect - unless it is the visual of the drawn
    // los path just modelled (E2c-b1 token: the same tile, start and single stop square)
    // (F2c: several targets = the triple crossbow's n rays, kept when they are the modelled flight's ends in order)
    {
        uint16 vx[3] = { 0, 0, 0 }, vy[3] = { 0, 0, 0 };
        const int vn = target.size() <= 3 ? (int)target.size() : -1;
        for(int i = 0; i < vn; ++i) { vx[i] = target[i].x; vy[i] = target[i].y; }
        u6_shown = U6DirtyRect::projectile_visual(tileNum, start->x, start->y, vn, vx, vy);
    }
    tile_num = tileNum; //382; // U6 FIREBALL_EFFECT
    src_tile_y_offset = src_y_offset;
    src = *start;
    line.resize(target.size());

    for(uint16 i=0;i<line.size();i++)
    {
    	line[i].target = target[i];
    	line[i].lineWalker = new U6LineWalker(src.x*16,src.y*16,target[i].x*16, target[i].y*16);
    	line[i].rotation = initialTileRotation;
    	line[i].rotation_amount = rotationAmount;
    }

    stopped_count = 0;

    speed = animSpeed;
    if(speed==0)
    	speed = 1;

    leaveTrailFlag = leaveTrail;
}


/* Delete the rotated tileset.
 */
ProjectileAnim::~ProjectileAnim()
{
    map_window->u6_cursor_whole();

    for(uint32 i = 0; i < line.size(); i++)
    {
        delete line[i].lineWalker;
        delete line[i].p_tile->tile; //because we made a new rotated tile.
    }
}


/* Set up how many fireballs shoot out and in what directions. Start them at
 * the center.
 */
void ProjectileAnim::start()
{
    TileManager *tile_manager = map_window->get_tile_manager();
    Tile *t = tile_manager->get_tile(tile_num);

    move(0, 0);

    for(uint16 i=0;i<line.size();i++)
    {
    	uint32 x, y;
    	line[i].lineWalker->next(&x, &y);
    	line[i].current_deg = get_relative_degrees(line[i].target.x - src.x, line[i].target.y - src.y) - line[i].rotation;
    	if(line[i].current_deg < 0)
    		line[i].current_deg += 360;

    	line[i].p_tile = add_tile(tile_manager->get_rotated_tile(t, line[i].current_deg, src_tile_y_offset), x/16, y/16, x%16, y%16);
    	line[i].update_idx = 0;
    	line[i].isRunning = true;
    }
}



/* Check map for interception with any flames. Stop exploding in direction of
 * a blocked tile. Hit actors & volatile objects (powder kegs).
 */
bool ProjectileAnim::update()
{
    bool more;
    do more = u6_step(); while(u6_shown && running && !is_paused() && stopped_count < line.size());
    return more;
}

bool ProjectileAnim::u6_step()
{
    TileManager *tile_manager = map_window->get_tile_manager();
	Map *map = Game::get_game()->get_game_map();
	uint8 level;
    LineTestResult lt;

	map_window->get_level(&level);

	for(uint16 i =0; i < line.size(); i++)
	{
		if(line[i].isRunning)
		{
			uint32 x, y;
			bool canContinue = false;
			//printf("step. speed=%d, time=%d\n",speed,SDL_GetTicks());
			for(uint16 j = 0; j < speed*2; j++)
			{
				canContinue = line[i].lineWalker->next(&x, &y);
				if(!canContinue)//FIXME explosion boundary checks. || map->is_boundary((x + 10)/16,(y + 10)/16,level))
				{
					canContinue = false;
					break;
				}
			}

			if(line[i].rotation_amount != 0)
			{
				line[i].current_deg += line[i].rotation_amount;
				if(line[i].current_deg >= 360)
					line[i].current_deg -= 360;

				tile_manager->get_rotated_tile(tile_manager->get_tile(tile_num), line[i].p_tile->tile, line[i].current_deg);
			}

			if(leaveTrailFlag == true)
			{
				add_tile(line[i].p_tile->tile, x/16, y/16, x%16, y%16);
			}
			else
			{
				move_tile(line[i].p_tile, x, y);
			}

	        if(map->testIntersection(x/16, y/16, level, LT_HitActors, lt)
	           && !already_hit(MapEntity(lt.hitActor)))
	            hit_entity(MapEntity(lt.hitActor));
	        else if(map->testIntersection(x/16, y/16, level, LT_HitObjects, lt)
	                && !already_hit(MapEntity(lt.hitObj)))
	            hit_entity(MapEntity(lt.hitObj));

			if(canContinue == false)
			{
				line[i].isRunning = false;
				stopped_count++;
			}
		}

	}

	if(stopped_count == line.size())
	{
		message(MESG_ANIM_DONE);
		stop();
	}

    return(true);
}

/* Also adds actor/object to hit_items list for already_hit() to check. */
void ProjectileAnim::hit_entity(MapEntity entity)
{
    if(!running)
        return;
    hit_items.push_back(entity);
    message(MESG_ANIM_HIT, &entity);
}

/* Returns true if the explosion has already the particular thing this MapEntity
 * points to. (and shouldn't hit it again)
 */
bool ProjectileAnim::already_hit(MapEntity ent)
{
    for(uint32 e = 0; e < hit_items.size(); e++)
        if(hit_items[e].entity_type == ent.entity_type)
            if(hit_items[e].data == ent.data)
                return(true);
    return(false);
}

/*** WingAnim ***/
WingAnim::WingAnim(MapCoord t)
{
	TileManager *tile_manager = map_window->get_tile_manager();

	p_tile_top = NULL;
	p_tile_bottom = NULL;
	target = t;
	y = target.y*16;

	uint16 mx, my, win_w, win_h;
	map_window->get_pos(&mx, &my);
	map_window->get_windowSize(&win_w, &win_h);

	uint16 off_x;

	off_x = target.x - mx;

	if(off_x <=  win_w / 2)
	{
		//right, left
		finish_x = (mx-1)*16;
		x_inc = -4;
		x = (mx + win_w + 1) * 16;
		wing_top[0] = tile_manager->get_tile(1792+32+6);
		wing_top[1] = tile_manager->get_tile(1792+32+7);

		wing_bottom[0] = tile_manager->get_tile(1792+24+6);
		wing_bottom[1] = tile_manager->get_tile(1792+24+7);
	}
	else
	{
		//left, right
		finish_x = (mx+win_w+1)*16;
		x_inc = 4;
		x = (mx-1)*16;
		wing_top[0] = tile_manager->get_tile(1792+24+2);
		wing_top[1] = tile_manager->get_tile(1792+24+3);

		wing_bottom[0] = tile_manager->get_tile(1792+32+2);
		wing_bottom[1] = tile_manager->get_tile(1792+32+3);
	}

	unpause();
}


WingAnim::~WingAnim()
{

}


void WingAnim::start()
{
	move(0, 0);

	p_tile_top = add_tile(wing_top[0], x/16, (y-16)/16, x%16, (y-16)%16);
	p_tile_bottom = add_tile(wing_bottom[0], x/16, y/16, x%16, y%16);
}



bool WingAnim::update()
{
	if(is_paused())
		return true;

	x += x_inc;

	if(x == finish_x || Game::get_game()->get_script()->call_is_avatar_dead())
	{
		message(MESG_ANIM_DONE);
		stop();
		return true;
	}

	move_tile(p_tile_top, x, y-16);
	move_tile(p_tile_bottom, x, y);

	if(x == target.x*16)
	{
		pause(); //we pause our anim here to avoid recursion from the hit effect called by our effect class parent.
		message(MESG_ANIM_HIT);
		if(cancelled) return true;
		unpause();
	}

	if(x%16 == 0) //flap wings.
	{
		if(p_tile_top->tile == wing_top[0])
		{
			p_tile_top->tile = wing_top[1];
			p_tile_bottom->tile = wing_bottom[1];
		}
		else
		{
			p_tile_top->tile = wing_top[0];
			p_tile_bottom->tile = wing_bottom[0];
		}
	}

	return(true);
}

HailstormAnim::HailstormAnim(MapCoord t)
{
	U6DirtyRect::unknown(); // [U6 orig] plan 109 §513 E2c-a: its 0x37CBD / 0x38C40 counterpart draws into the dirty rect
	target = t;
	hailstone_tile = Game::get_game()->get_tile_manager()->get_tile(0x18e); //hailstone tile.

	num_active = 0;
	for(int i=0; i < HAILSTORM_ANIM_MAX_STONES; i++)
	{
		hailstones[i].length_left = 0;
		hailstones[i].p_tile = NULL;
	}

	model = Game::get_game()->get_game_type()==NUVIE_GAME_U6 && U6ObjListBridge::get()->active();
	if(model) {
		struct R : public U6HailStorm::Host {
			int random(int a, int b) { return U6ObjListBridge::get()->hail_random(a, b); }
			bool hits(int, int, bool &) { return false; }
			bool sound(uint16) { return false; }
			void view(int &vx, int &vy) { vx = vy = 0; }
		} r;
		storm.begin(r);                          // [U6 orig] 0x38C40: n = R(10, 0x1E)
		num_hailstones_left = 0;
		rect_touches = U6DirtyRect::touches(); // F8b: after the unknown() above
	} else
	num_hailstones_left = (NUVIE_RAND()%20) + 10;

	unpause();
}

/* [U6 orig] plan 109 §513 F8a: four 0x38C40 iterations per update (one draw phase); each landing's records < 0x100 hit
 * through MESG_ANIM_HIT (the effect's callback: no flash, a refusal cancels), `cancelled` tested after each; the
 * stones drawn at their current pixels; after the loop the 0x12C6C. A refusal stops the storm (the rect stays UNKNOWN). */
bool HailstormAnim::update_model()
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	struct H : public U6HailStorm::Host {
		HailstormAnim *anim; U6ObjListBridge *b; bool gone;
		int random(int a, int c) { return b->hail_random(a, c); }
		bool hits(int tx, int ty, bool &hit)
		{
			for(int r = b->hail_first(tx, ty); ; r = b->hail_next()) {
				if(r == -2) { b->effects_note_refused(); return false; }
				if(r < 0) return true;
				if(r >= 0x100) continue;
				hit = true;
				Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)r);
				anim->message(MESG_ANIM_HIT, a);
				if(anim->cancelled) { gone = true; return false; }
				anim->storm.hit_drawn(*this);      // F8b: its draw and 0x37A0F
			}
		}
		bool sound(uint16 v) { return b->hail_sound(v); }
		void view(int &vx, int &vy)
		{
			uint16 x = 0, y = 0; Game::get_game()->get_map_window()->u6_effect_centre(x, y); vx = x; vy = y;
		}
	} h;
	h.anim = this; h.b = b; h.gone = false;
	pause();
	bool ok = true;
	for(int k = 0; k < 4 && ok && !storm.done; ++k)
		ok = storm.step(h, target.x, target.y);
	if(h.gone) return true;                  // cancelled inside a hit: as the old path, nothing more
	unpause();
	for(int i = 0; i < HAILSTORM_ANIM_MAX_STONES && i < 6; i++) {
		if(storm.cx[i] >= 0) {
			if(hailstones[i].p_tile == NULL)
				hailstones[i].p_tile = add_tile(hailstone_tile, storm.cx[i] / 16, storm.cy[i] / 16, storm.cx[i] % 16, storm.cy[i] % 16);
			else
				move_tile(hailstones[i].p_tile, storm.cx[i], storm.cy[i]);
		} else if(hailstones[i].p_tile != NULL) {
			remove_tile(hailstones[i].p_tile);
			hailstones[i].p_tile = NULL;
		}
	}
	if(!ok) { b->effects_note_refused(); message(MESG_ANIM_DONE); stop(); return true; }
	if(Game::get_game()->get_script()->call_is_avatar_dead()) { message(MESG_ANIM_DONE); stop(); return true; }
	if(storm.done) {
		/* [U6 orig] plan 109 §513 F8b: the storm's own words ECBC..ECC2 - kept only when nothing touched the rect state
		 * since its start (a hit's call tree can reach 37CBD in the original: then UNKNOWN) */
		if(U6DirtyRect::touches() == rect_touches) {
			U6DirtyRect::state() = U6DirtyRect::KNOWN;
			for(int i = 0; i < 4; ++i) U6DirtyRect::known_words()[i] = (uint16)storm.r[i];
		} else
			U6DirtyRect::unknown();
		if(getenv("U6_EFFECTS_TRACE"))
		{
			uint16 vx = 0, vy = 0; Game::get_game()->get_map_window()->u6_effect_centre(vx, vy);
			fprintf(stderr, "U6EFFECTS hailrect %d %d %d %d state %u centre %u,%u\n", storm.r[0], storm.r[1], storm.r[2], storm.r[3],
			        (unsigned)U6DirtyRect::state(), vx, vy);
		}
		if(!b->hail_finish()) b->effects_note_refused();
		message(MESG_ANIM_DONE);
		stop();
	}
	return true;
}

HailstormAnim::~HailstormAnim()
{ }

void HailstormAnim::start()
{
	move(0, 0);
}

bool HailstormAnim::update()
{
	if(is_paused())
		return true;
	if(model)
		return update_model();

	if(num_active < 6 && num_hailstones_left > 0)
	{
		if(NUVIE_RAND()%2 == 0)
		{
		  sint8 ret = find_free_hailstone();
		  if(ret >= 0)
		  {
        const uint8 idx = (uint8)ret;

        hailstones[idx].x = target.x * 16 + (NUVIE_RAND()%30) + (NUVIE_RAND()%30) - 23 - 52;
        hailstones[idx].y = target.y * 16 + (NUVIE_RAND()%30) + (NUVIE_RAND()%30) - 23 - 52;

        hailstones[idx].p_tile = add_tile(hailstone_tile, hailstones[idx].x/16, hailstones[idx].y/16, hailstones[idx].x%16, hailstones[idx].y%16);
        hailstones[idx].length_left = 52;
        num_hailstones_left--;
        num_active++;
		  }
		}
	}

	// [U6 orig] hail routine 0x38C40 plays ONE sound per step (0x38C40:149): noise if a stone struck an
	// [U6 orig] actor this step, else the crackle if a stone landed, else nothing.
	uint16 step_sfx = NUVIE_SFX_NONE;
	for(int i = 0;i < HAILSTORM_ANIM_MAX_STONES; i++)
	{
		if(hailstones[i].length_left > 0)
		{
			hailstones[i].x+=4;
			hailstones[i].y+=4;
			move_tile(hailstones[i].p_tile, hailstones[i].x, hailstones[i].y);
			hailstones[i].length_left-=4;

			if(hailstones[i].length_left == 0)
			{
				num_active--;
				remove_tile(hailstones[i].p_tile);
				hailstones[i].p_tile = NULL;

				uint8 z = 0;
				map_window->get_level(&z);
				Actor *actor = Game::get_game()->get_actor_manager()->get_actor(hailstones[i].x/16, hailstones[i].y/16, z);
				if(actor)
				{
					step_sfx = NUVIE_SFX_HAIL_HIT_ACTOR; // [U6 orig] 0x38C40:123 - an actor hit this step wins
					pause();
					message(MESG_ANIM_HIT, actor);
					if(cancelled) return true;
					unpause();
					if(Game::get_game()->get_script()->call_is_avatar_dead()) {
						message(MESG_ANIM_DONE);
						stop();
						return true;
					}
				}
				else if(step_sfx == NUVIE_SFX_NONE)
				{
					step_sfx = NUVIE_SFX_HAIL_STONE; // [U6 orig] 0x38C40:114 - a stone landed this step
				}
			}
		}
	}

	if(step_sfx != NUVIE_SFX_NONE)
		Game::get_game()->get_sound_manager()->playSfx(step_sfx);

	if(num_active == 0 && num_hailstones_left == 0)
	{
		message(MESG_ANIM_DONE);
		stop();
	}

	return true;
}

sint8 HailstormAnim::find_free_hailstone()
{
	for(int i=0;i < HAILSTORM_ANIM_MAX_STONES; i++)
	{
		if(hailstones[i].length_left == 0)
			return i;
	}

	return -1;
}

TileFadeAnim::TileFadeAnim(MapCoord *loc, Tile *from, Tile *to, uint16 speed)
{
	init(speed);

	if(from != NULL)
	{
		anim_tile = new Tile(*from);
	}
	else
	{
		anim_tile = new Tile();
		memset(anim_tile->data, 0xff, TILE_DATA_SIZE);
	}

	anim_tile->transparent = true;

	if(to == NULL)
	{
		to_tile = new Tile();
		to_tile->transparent = true;
		memset(to_tile->data, 0xff, TILE_DATA_SIZE);
		should_delete_to_tile = true;
	}
	else
	{
		to_tile = to;
	}

	add_tile(anim_tile, 0, 0);
	move(loc->x, loc->y);
}

TileFadeAnim::TileFadeAnim(MapCoord *loc, Tile *from, uint8 color_from, uint8 color_to, bool reverse, uint16 speed)
{
	init(speed);

	if(reverse)
	{
		to_tile = from;
		anim_tile = new Tile(*from);
		for(int i=0;i<TILE_DATA_SIZE;i++)
		{
			if(anim_tile->data[i] == color_from)
				anim_tile->data[i] = color_to;
		}
	}
	else
	{
		to_tile = new Tile(*from);
		should_delete_to_tile = true;
		for(int i=0;i<TILE_DATA_SIZE;i++)
		{
			if(to_tile->data[i] == color_from)
				to_tile->data[i] = color_to;
		}

		anim_tile = new Tile(*from);
	}

	add_tile(anim_tile, 0, 0);
	move(loc->x, loc->y);
}

TileFadeAnim::~TileFadeAnim()
{
	delete anim_tile; //FIXME do we need to unlink from anim manager here!

	if(should_delete_to_tile)
		delete to_tile;
}

void TileFadeAnim::init(uint16 speed)
{
	pixels_per_update = speed;
	pixel_count = 0;
	memset(mask, 0, 256);
	should_delete_to_tile = false;
}

bool TileFadeAnim::update()
{
	for(int i=0;i<pixels_per_update && pixel_count < TILE_DATA_SIZE;)
	{
		const bool u6 = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
		uint8 idx;
		if(u6)
			idx = output_random.next(TILE_DATA_SIZE - 1); // (each pixel once in 256 draws)
		else
		{
			uint16 x = NUVIE_RAND()%TILE_WIDTH,
			       y = NUVIE_RAND()%TILE_HEIGHT;
			idx = y * TILE_WIDTH + x;
		}

		if(mask[idx] == 0)
		{
			anim_tile->data[idx] = to_tile->data[idx];
			mask[idx] = 1;
			pixel_count++;
			i++;
		}
	}

	if(pixel_count == TILE_DATA_SIZE)
	{
		stop();
		message(MESG_ANIM_DONE);
	}

	return true;
}
