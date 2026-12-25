#include <cassert>
#include "nuvieDefs.h"

#include "Game.h"
#include "Actor.h"
#include "MapWindow.h"
#include "Map.h"
#include "Party.h"
#include "Event.h"
#include "UseCode.h"
#include "U6objects.h"
#include "U6WorkTypes.h"
#include "U6LList.h"
#include "MsgScroll.h"
#include "GameClock.h"
#include "CommandBar.h"
#include "ViewManager.h"
#include "PartyView.h"
#include "ActorManager.h"
// FIXME: effects use timers, not the other way around (make a movement effect?)
#include "EffectManager.h"
#include "Effect.h"

#include "U6Actor.h"
#include "TimedEvent.h"
#include "U6ObjListBridge.h"
#include "Script.h"
#include "ObjManager.h"
#include "EggManager.h"

#define MESG_TIMED CB_TIMED

/* Activate all events for the current time, deleting those that have fired
 * and are of no more use. Repeated timers are requeued.
 */
void TimeQueue::call_timers(uint32 now)
{
    while(!empty() && call_timer(now))
    {

    }
}


/* Add new timed event to queue, which will activate `event' when time is
 * `evtime'.
 */
void TimeQueue::add_timer(TimedEvent *tevent)
{
    std::list<TimedEvent *>::iterator t;
    if(tq.empty())
    {
        tq.push_front(tevent);
        return;
    }
    // in case it's already queued, remove the earlier instance(s)
    remove_timer(tevent);
    // add after events with earlier/equal time
    t = tq.begin();
    while(t != tq.end() && (*t)->time <= tevent->time) t++;
    tq.insert(t, tevent);
}


/* Remove timed event from queue.
 */
void TimeQueue::remove_timer(TimedEvent *tevent)
{
    std::list<TimedEvent *>::iterator t;
    t = tq.begin();
    while(t != tq.end())
      {
        if(*t == tevent)
        {
            t = tq.erase(t);
        }
        else ++t; // this deletes all duplicates
      }
}


/* Remove and return timed event at front of queue, or NULL if empty.
 */
TimedEvent *TimeQueue::pop_timer()
{
    TimedEvent *first = NULL;
    if(!empty())
    {
        first = tq.front();
        tq.pop_front(); // remove it
    }
    return(first);
}


/* Call timed event at front of queue, whose time is <= `now'.
 * Returns true if an event handler was called. (false if time isn't up yet)
 */
bool TimeQueue::call_timer(uint32 now)
{
    if(empty())
        return(false);
    TimedEvent *tevent = tq.front();
    if(tevent->defunct)
    {
        assert(pop_timer() == tevent);
        delete_timer(tevent);
        return(false);
    }
    if(tevent->time > now)
        return(false);

    //dequeue event here
    pop_timer(); // remove timer in case we have recursion in the timed() call.

    tevent->timed(now); // fire

    //re-queue if repeating timer.

    if(tevent->repeat_count != 0) // repeat! same delay, add time
    {
        // use updated time so it isn't repeated too soon
        tevent->set_time();
//            tevent->time = clock->get_ticks() + tevent->delay;
//            tevent->time = now + tevent->delay;
        add_timer(tevent);
        if(tevent->repeat_count > 0) // don't reduce count if infinite (-1)
            --tevent->repeat_count;
    }
    else
        delete_timer(tevent); // if not repeated, safe to delete

    return(true);
}


/* Delete a timer, if its can_delete flag is true. Remove from the queue first!
 */
bool TimeQueue::delete_timer(TimedEvent *tevent)
{
    if(tevent->tq_can_delete) {
        delete tevent;
        return true;
    }

    return false;
}


/* Accepts delay, immediate toggle(false), and realtime switch(true). It must
 * be queued afterwards to start.
 */
TimedEvent::TimedEvent(uint32 reltime, bool immediate, bool realtime)
            : delay(reltime), repeat_count(0), ignore_pause(false),
              real_time(realtime), tq_can_delete(true), defunct(false)
{
    tq = NULL;

    if(immediate) // start now (useful if repeat is true)
        time = 0;
    else
        set_time();
}


/* Add myself to the TimeQueue.
 */
void TimedEvent::queue()
{
    Event *event = Game::get_game()->get_event();
    if(tq == NULL)
    {
        if(real_time)
            tq = event->get_time_queue();
        else
            tq = event->get_game_time_queue();
        tq->add_timer(this);
    }
}


/* Remove myself from the TimeQueue.
 */
void TimedEvent::dequeue()
{
    if(tq)
    {
        tq->remove_timer(this);
        tq = NULL;
    }
}


/* Add delay to current time and set absolute time.
 */
void TimedEvent::set_time()
{
    GameClock *clock = Game::get_game()->get_clock();
    time = delay + (real_time ? clock->get_ticks()
                              : clock->get_game_ticks());

}


/*** TimedPartyMove ***/

/* Party movement to/from dungeon or moongate, with a certain number of
 * milliseconds between each step.
 */
TimedPartyMove::TimedPartyMove(MapCoord *d, MapCoord *t, uint32 step_delay)
                              : TimedEvent(step_delay, true)
{
    init(d, t, NULL);
}

/* Movement through temporary moongate.
 */
TimedPartyMove::TimedPartyMove(MapCoord *d, MapCoord *t, Obj *use_obj, uint32 step_delay)
                              : TimedEvent(step_delay, true)
{
    init(d, t, use_obj);
}

TimedPartyMove::TimedPartyMove(uint32 step_delay)
                              : TimedEvent(step_delay, true)
{
    map_window = NULL;
    party = NULL;
    dest = NULL;
    target = NULL;
    moongate = NULL;
    actor_to_hide = NULL;
    moves_left = 0;
    wait_for_effect = 0;
    falling_in = false;
    u6_post_user_pause = false;
    u6_initial_walk_pause = false;
    u6_level_change = false;
    u6_orig_done = false;
}

TimedPartyMove::~TimedPartyMove()
{
    Game *game = Game::get_game();
    if(game->get_game_type()==NUVIE_GAME_U6)
    {
        if(game->get_effect_manager()) game->get_effect_manager()->unwatch_effect(this);
        game->u6_effect_pause(this,PAUSE_ANIMS,false);
        if(u6_post_user_pause) game->u6_effect_user_pause(this,false);
        if(u6_initial_walk_pause)
        {
            game->u6_effect_pause(this,PAUSE_WORLD,false);
            game->u6_effect_user_pause(this,false);
        }
    }
    delete dest;
    delete target;
}

// This native lease is separate from the original gather/teleport algorithm.
void TimedPartyMove::acquire_walk_pause()
{
    Game *game = Game::get_game();
    if(game->get_game_type()==NUVIE_GAME_U6)
    {
        if(u6_initial_walk_pause) return;
        game->u6_effect_pause(this,PAUSE_WORLD,true);
        game->u6_effect_user_pause(this,true);
        u6_initial_walk_pause = true;
    }
    else
    {
        game->pause_world();
        game->pause_user();
    }
}

/* Set destination.
 */
void TimedPartyMove::init(MapCoord *d, MapCoord *t, Obj *use_obj)
{
    map_window = Game::get_game()->get_map_window();
    party = Game::get_game()->get_party();
    target = NULL;
    moves_left = party->get_party_size() * 2; // step timeout
    wait_for_effect = 0;
    actor_to_hide = NULL;
    falling_in = false;
    u6_post_user_pause = false;
    u6_initial_walk_pause = false;
    u6_level_change = false;
    u6_orig_done = false;

    dest = new MapCoord(*d);
    if(t)
        target = new MapCoord(*t);
    moongate = use_obj;

    queue(); // start
}

/* Party movement to/from dungeon or to moongate. Repeated until everyone has
 * entered, then the entire party is moved to the destination, and this waits
 * until the visual effects complete.
 */
void TimedPartyMove::timed(uint32 evtime)
{
    if(wait_for_effect != 0) // ignores "falling_in"
    {
        repeat(); // repeat once more (callback() must call stop())
        return;
    }
    stop(); // cancelled further down with repeat(), if still moving

    if(moves_left)
    {
        if(((falling_in == false) && move_party())
           || ((falling_in == true) && fall_in()))
            repeat(); // still moving
    }
    else // timed out, make sure nobody is walking
        for(uint32 m = 0; m < party->get_party_size(); m++)
            party->get_actor(m)->delete_pathfinder();

    // NOTE: set by repeat() or stop()
    if(repeat_count == 0) // everyone is in position
    {
        if(falling_in == false) // change location, get in formation
        {
            change_location(); // fade map, move and show party
            party->stop_walking(true,u6_initial_walk_pause ? this : NULL); // return control (and change viewpoint)
            u6_initial_walk_pause = false;

            // wait for effect or line up now; Party called unpause_user()
            if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
            {
                Game::get_game()->u6_effect_user_pause(this,true);
                u6_post_user_pause = true;
            }
            else Game::get_game()->pause_user();
            if(wait_for_effect == 0)
            {
                delay = 50; set_time(); // fall-in as fast as possible (but visibly)
                moves_left = party->get_party_size() - 1; // followers
                falling_in = true;
            }
            repeat(); // don't stop yet!
        }
        else // already changed location
        {
            if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
            {
                if(u6_post_user_pause) Game::get_game()->u6_effect_user_pause(this,false);
                u6_post_user_pause = false;
            }
            else Game::get_game()->unpause_user();
            stop_timer(); // done
        }
    }
    if(moves_left > 0)
        --moves_left;
}

/* Assume the teleport-effect is complete. (don't bother checking msg)
 */
uint16 TimedPartyMove::callback(uint16 msg, CallBack *caller, void *data)
{
    if(wait_for_effect == 1) // map-change
    {
        wait_for_effect = 0;
        if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
            Game::get_game()->u6_effect_pause(this,PAUSE_ANIMS,false);
        else Game::get_game()->unpause_anims();

        delay = 50; set_time(); // fall-in as fast as possible (but visibly)
        moves_left = party->get_party_size() - 1; // followers
        falling_in = true;
    }
    else if(wait_for_effect == 2) // vanish
    {
        wait_for_effect = 0;
        if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
            Game::get_game()->u6_effect_pause(this,PAUSE_ANIMS,false);
        else Game::get_game()->unpause_anims();
//        move_party();
    }
    return(0);
}

/* Returns true if people are still walking.
 */
bool TimedPartyMove::move_party()
{
    bool moving = false; // moving or waiting
    Actor *used_gate = NULL; // someone just stepped into the gate (for effect)

    if(actor_to_hide)
    {
        hide_actor(actor_to_hide);
        moving = true; // allow at least one more tick so we see last actor hide
    }
    actor_to_hide = NULL;

    for(uint32 a = 0; a < party->get_party_size(); a++)
    {
        Actor *person = party->get_actor(a);

        if(person->is_visible())
        {
            MapCoord loc(person->get_location());
            bool really_visible = map_window->in_window(loc.x, loc.y, loc.z);

            if(a == 0) // FIXME: should be done automatically, but world is frozen
                map_window->centerMapOnActor(person);

            if(loc != *dest && really_visible)
            {
                // nobody has just used the gate (who may still be vanishing)
                if(!used_gate || loc.distance(*dest) > 1) // or we aren't close to gate yet
                {
                    if(!person->get_pathfinder())
                        person->pathfind_to(*dest); // start (or continue) going to gate
                    person->update(); // ActorManager is paused
                    loc = person->get_location(); // don't use the old location
                }
                else
                    person->delete_pathfinder(); // wait for whoever is at gate
            }
            if(loc == *dest // actor may have just arrived this turn
               || !really_visible)
            {
                person->delete_pathfinder();
                if(moongate) used_gate = person; // hide after this turn
                else if(!actor_to_hide) actor_to_hide = person; // hide before next turn
            }
            moving = true; // even if at gate, might not be hidden yet
        }
    }

    if(used_gate) // wait until now (instead of in loop) so others can catch up before effect
        hide_actor(used_gate);
    return(moving);
}

/* Start a visual effect and hide the party member.
 */
void TimedPartyMove::hide_actor(Actor *person)
{
    EffectManager *effect_mgr = Game::get_game()->get_effect_manager();
    if(wait_for_effect != 2)
    {
        if(moongate) // vanish
        {
            effect_mgr->watch_effect(this, new VanishEffect()); // wait for callback
            wait_for_effect = 2;
            delay = 1; set_time(); // effect will be longer than original delay
        }
        person->hide();
        // [U6 orig] plan 109 §496: without the shadow list the member that reached the centre goes to (centre, 0xF) as
        // 0x183B2's walk does (183B2.c:40); the destination is 0x185BE's, after the update there (Player::move)
        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !U6ObjListBridge::get()->active())
        {
            person->u6_place(dest->x, dest->y, 0xF);
            return;
        }
        U6StepDamageOff no_step_damage; // [U6 orig] 0x184A5-0x184BD: the vanishing relocation with ds:06E6 = 0 (plan 109i-16)
        person->move(target->x,target->y,target->z);
    }
}

/* Start a visual effect and move the party to the target.
 */
void TimedPartyMove::change_location()
{
    EffectManager *effect_mgr = Game::get_game()->get_effect_manager();
    SDL_Surface *mapwindow_capture = NULL;
    if(wait_for_effect != 1)
    {
        bool is_moongate = moongate != NULL;
        if(moongate&&moongate->obj_n==OBJ_U6_RED_GATE) // leave blue moongates
        {
            // get image before deleting moongate
            mapwindow_capture = map_window->get_sdl_surface();
            // must delete moongate here because dest may be the same as target...
            // remove moongate before moving so the tempobj cleanup doesn't bite us
            Game::get_game()->get_obj_manager()->remove_obj_from_map(moongate);
            delete_obj(moongate);
        }

        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !U6ObjListBridge::get()->active())
        {
            // [U6 orig] plan 109 §496-497 (codex): a walker the timed walk did not get to the centre (its time ran out) is
            // parked by 0x183B2's last loop too; then 0x18668(1) (a moongate, Gate Travel) or 0x186DE (a ladder / cave:
            // si the level step, the strip only when refresh); 0x185BE shows the living members and forms them (no fall-in)
            for(uint32 m = 0; m < party->get_party_size(); m++)
            {
                Actor *a = party->get_actor(m);
                if(a->get_z() != 0xF && a->is_alive())
                    { a->hide(); a->u6_place(dest->x, dest->y, 0xF); }
            }
            Player *player = Game::get_game()->get_player();
            if(!u6_level_change)
            {
                // [U6 orig] 0x18668 (18668.c:10): a red gate 0x54 on the centre is deleted (0x19C67 / 0x1AC65) - Gate Travel
                // too (a red moongate walk deleted its own gate above)
                ObjManager *om = Game::get_game()->get_obj_manager();
                Obj *rg = om->get_obj_of_type_from_location(OBJ_U6_RED_GATE, dest->x, dest->y, dest->z);
                if(rg)
                    om->u6_delete_obj_spill(rg);
                player->move(target->x, target->y, target->z, true);
            }
            else
            {
                const int si = (int)target->z - (int)dest->z, nz = target->z;
                const bool refresh = nz == 0 || nz == 5 || (nz == 1 && si == 1) || (nz == 4 && si == -1);
                player->u6_level_change_unshadowed(target->x, target->y, target->z, refresh);
            }
            u6_orig_done = true;
        }
        else if(is_moongate)
            Game::get_game()->get_player()->move(target->x, target->y, target->z, true);
        else
        {
            // [U6 orig] plan 109i-41a: the level change 0x186DE (0x1876A..0x1881A; between dungeon levels the
            // entrance stays) and the teleport 0x18668 (0x18693) write the destination as the centre before the
            // party's relocation 0x185BE
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                map_window->u6_centre_override(true, target->x, target->y);
            party->move(target->x, target->y, target->z);
        }
        if(!u6_orig_done)
            party->show(); // unhide everyone

        Game::get_game()->get_view_manager()->update(); // we do this to update party view sun moon display if visible.

        if(mapwindow_capture) // could check this or moongate again
        {
            // start fade-to
            effect_mgr->watch_effect(this, /* call me */
                                     new FadeEffect(FADE_PIXELATED, FADE_OUT, mapwindow_capture));
            SDL_FreeSurface(mapwindow_capture);

            if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
                Game::get_game()->u6_effect_pause(this,PAUSE_ANIMS,true);
            else Game::get_game()->pause_anims();
            wait_for_effect = 1;
        }
    }
}


/* Pass a few times so everyone in the party can get into formation.
 * Returns true if party needs to move more to get into formation. */
bool TimedPartyMove::fall_in()
{
    if(u6_orig_done)
        return false;   // plan 109 §496-497: 0x185BE's five formations were the original's
    bool not_in_position = false; // assume false until someone checks true
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
        party->u6_formation_step(true); // original algorithm in teleport mode: closes in on all targets
    else
        party->follow(0, 0);
    for(uint8 p = 1; p < party->get_party_size(); p++)
    {
        Actor *follower = party->get_actor(p);
        MapCoord at = follower->get_location(),
                 desired = party->get_formation_coords(p);
        follower->update();
        if(at != desired)
            not_in_position = true;
    }
    return(not_in_position);
}


/*** TimedPartyMoveToVehicle ***/


/* Party movement to vehicle. Second target is unused.
 */
TimedPartyMoveToVehicle::TimedPartyMoveToVehicle(MapCoord *d, Obj *obj,
                                                 uint32 step_delay)
: TimedPartyMove(d, NULL, step_delay)
{
    ship_obj = obj;
}


/* Repeat until everyone is in the boat, then start it up.
 */
void TimedPartyMoveToVehicle::timed(uint32 evtime)
{
    stop(); // cancelled further down with repeat(), if still moving
    for(uint32 a = 0; a < party->get_party_size(); a++)
    {
        Actor *person = party->get_actor(a);
        MapCoord loc(person->get_location());
        // not at boat location
        if(loc != *dest)
        {
            // offscreen (or timed out), teleport to target
            MapWindow *map_window = Game::get_game()->get_map_window();
            if(!map_window->in_window(loc.x, loc.y, loc.z) || moves_left == 0)
                person->move(dest->x, dest->y, dest->z, ACTOR_FORCE_MOVE);
            else // keep walking
                person->pathfind_to(*dest);
            person->update();
            repeat(); // repeat once more
        }
        else // at destination
        {
            person->delete_pathfinder();
            person->hide(); // set in-vehicle
        }
    }

    if(repeat_count == 0) // everyone is in the boat
    {
        Game::get_game()->get_usecode()->use_obj(ship_obj);
        party->stop_walking(false,u6_initial_walk_pause ? this : NULL); // return control to player
        u6_initial_walk_pause = false;
    }
    if(moves_left > 0)
        --moves_left;
}


/* Dump one item at a time out of a container, and print it's name to MsgScroll.
 */
TimedContainerSearch::TimedContainerSearch(Obj *obj) : TimedEvent(500, TIMER_DELAYED)
{
    Game *game = Game::get_game();
    scroll = game->get_scroll();
    uc = game->get_usecode();
    om = game->get_obj_manager();

    container_obj = obj;
    prev_obj = NULL;

    //game->set_pause_flags((GamePauseState)(game->get_pause_flags() | PAUSE_USER));
    game->pause_user();
    queue(); // start
}


void TimedContainerSearch::timed(uint32 evtime)
{
    prev_obj = uc->get_obj_from_container(container_obj);
    if(prev_obj)
    {
        scroll->display_string(om->look_obj(prev_obj, true));
        // (plan 109 §513 R2b-2c-5 S1a: U6 pops from the start - get_obj_from_container)
        const bool fwd = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
        U6Link *rest = fwd ? container_obj->container->start() : container_obj->container->end();
        if(rest) // more objects left
            scroll->display_string((fwd ? rest->next : rest->prev)
                                   ? ", " : ", and ");
        repeat();
    }
    else
    {
        Game::get_game()->unpause_user();
        stop();
    }
}



/*** TimedCallback ***/
TimedCallback::TimedCallback(CallBack *t, void *d, uint32 wait_time, bool repeat)
                            : TimedEvent(wait_time, TIMER_DELAYED, TIMER_REALTIME)
{
    set_target(t);
    set_user_data(d);
    repeat_count = repeat ? -1 : 0;

    queue(); // start
}


void TimedCallback::timed(uint32 evtime)
{
    if(callback_target)
        message(MESG_TIMED, &evtime);
    else
        stop();
}


GameTimedCallback::GameTimedCallback(CallBack *t, void *d, uint32 wait_time, bool repeating)
                                    : TimedCallback(t, d, wait_time, repeating)
{
    // re-queue timer using game ticks
    dequeue();
    real_time = TIMER_GAMETIME;
    set_time();// change to game time
    queue(); // start
}



/*** TimedAdvance: Advance game time by rate until hours has passed. **/
#define TIMEADVANCE_PER_SECOND 1000 /* frequency of timer calls */
TimedAdvance::TimedAdvance(uint8 hours, uint16 r)
                          : TimedCallback(NULL, NULL, 1000/TIMEADVANCE_PER_SECOND, true),
                            clock(Game::get_game()->get_clock()),
                            minutes_this_hour(0), minutes(0)
{
    init(hours * 60, r);
}


/* Advance to time indicated by timestring, of the format "HH:MM".
 */
TimedAdvance::TimedAdvance(std::string timestring, uint16 r)
                          : TimedCallback(NULL, NULL, 1000/TIMEADVANCE_PER_SECOND, true),
                            clock(Game::get_game()->get_clock()),
                            minutes_this_hour(0), minutes(0)
{
    uint8 hour = 0, minute = 0;

    get_time_from_string(hour, minute, timestring); // set stop time

    // set number of hours and minutes to advance
    uint16 advance_h = (clock->get_hour() == hour) ? 24
                       : (clock->get_hour() < hour) ? (hour-clock->get_hour())
                       : (24-(clock->get_hour()-hour));
    uint16 advance_m;
    if(clock->get_minute()<=minute)
        advance_m = minute - clock->get_minute();
    else
    {
        advance_m = (60 - (clock->get_minute()-minute));
        if(advance_h > 0)
            advance_h -= 1;
        else
            advance_h = 23;
    }
    // go
    init((advance_h * 60) + advance_m, r);
}

/* Set time advance.
 */
void TimedAdvance::init(uint16 min, uint16 r)
{
    advance = min;
    rate = r;
    prev_evtime = clock->get_ticks();
    DEBUG(0,LEVEL_DEBUGGING,"TimedAdvance(): %02d:%02d + %02d:%02d (rate=%d)\n",
       clock->get_hour(), clock->get_minute(), advance/60, advance%60, rate);
}


/* Advance game time by rate each second. Timer is stopped after after the time
 * has been advanced as requested.
 */
void TimedAdvance::timed(uint32 evtime)
{
    uint32 milliseconds = (evtime - prev_evtime) > 0 ? (evtime - prev_evtime) : 1;
    uint32 fraction = 1000 / milliseconds; // % of second
    uint32 minutes_per_fraction = rate / (fraction > 0 ? fraction : 1);
    bool hour_passed = false; // another hour has passed
    prev_evtime = evtime;

    for(uint32 m = 0; m < minutes_per_fraction; m++)
    {
        clock->inc_minute();
        if(!advance_owned()) return; // plan 109i-42 §114-e: the hour's weather Lua replaced the native world
        minutes += 1;
        if(++minutes_this_hour > 59)
        {
            minutes_this_hour = 0;
            hour_passed = true;
        }
        if(time_passed())
            break;
    }
    Game::get_game()->time_changed();

    if(hour_passed && callback_target) // another hour has passed
        message(MESG_TIMED, &evtime);

    if(time_passed())
    {
        DEBUG(0,LEVEL_DEBUGGING,"~TimedAdvance(): now %02d:%02d\n", clock->get_hour(), clock->get_minute());
        if(callback_target && !hour_passed) // make sure to call target
            message(MESG_TIMED, &evtime);
        stop(); // done
    }
}


/* Returns true when the requested amount of time has passed.
 */
bool TimedAdvance::time_passed()
{
    return(minutes >= advance);
}


/* Set hour and minute from "HH:MM" string.
 */
void TimedAdvance::get_time_from_string(uint8 &hour, uint8 &minute, std::string timestring)
{
    char *hour_s = NULL, *minute_s = NULL;
    hour_s = strdup(timestring.c_str());
    for(uint32 c = 0; c < strlen(hour_s); c++)
        if(hour_s[c] == ':') // get minutes
        {
            minute_s = strdup(&hour_s[c + 1]);
            hour_s[c] = '\0';
            break;
        }

    if(hour_s)
    {
        hour = strtol(hour_s, NULL, 10);
        free(hour_s);
    }
    if(minute_s)
    {
        minute = strtol(minute_s, NULL, 10);
        free(minute_s);
    }
}


// [U6 orig] ds:2CFA: the direction each party slot faces at the camp (0x3A1DD; slots as in move_party's positions)
static const sint8 u6_camp_dir[8] = { 4, 0, 6, 2, 4, 0, 6, 2 };

// plan 113o O3 (self-tests only): the scene's Lua writes down the tables at a phase of the rest; the texts the rest prints
static void u6_rest_phase(const char *at, int v = 0)
{
    if(getenv("U6_SELFTEST")) Game::get_game()->get_script()->call_selftest_rest(at, v);
}

static void u6_rest_say(const std::string &s)
{
    if(getenv("U6_SELFTEST"))
    {
        fprintf(stderr, "SELFTEST RSAY ");
        for(size_t i = 0; i < s.size(); i++) fprintf(stderr, "%02x", (uint8)s[i]);
        fprintf(stderr, "\n");
    }
    Game::get_game()->get_scroll()->display_string(s);
}

TimedRestGather::TimedRestGather(uint16 x, uint16 y, bool follow_before)
                                 : TimedPartyMove(50)
{
    MapCoord center = MapCoord(x, y);
    init(&center, 0, 0); // set dest to campfire location
    Game::get_game()->get_map_window()->updateAmbience();
    // [U6 orig] plan 109i-43-1: with the shadow list the passes are the original's (nobody is moved off the campfire first)
    u6_shadow = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active();
    u6_generation = U6ObjListBridge::get()->generation();
    u6_user_pause = u6_shadow; u6_follow_before = follow_before; u6_finished = false;
    if(u6_user_pause)
    {
        Game::get_game()->u6_effect_user_pause(this,true);
        Game::get_game()->get_event()->u6_claim_rest_gather(this);
        delay = 1; // [U6 orig] plan 113d: a pass lasts its 0x12C6C's one tick (rest_frame), nothing else
    }
    u6_rounds = 20;
    u6_z = Game::get_game()->get_player()->get_actor()->get_z();
    u6_cx = x; u6_cy = y;
    if(!u6_shadow)
        check_campfire();
}

TimedRestGather::~TimedRestGather()
{
    Game *game = Game::get_game();
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST rest gather retire: same-generation %d owned-input %d\n",u6_generation == U6ObjListBridge::get()->generation(),u6_user_pause);
    if(u6_user_pause) game->u6_effect_user_pause(this,false);
    bool cancel = u6_shadow && !u6_finished && u6_generation == U6ObjListBridge::get()->generation();
    bool owned = game->get_event()->u6_release_rest_gather(this,cancel);
    if(cancel && owned)
    {
        // Return input/following without starting another update, rest, music or
        // time advance. A replacement owns its own camera/Event state.
        game->get_player()->set_mapwindow_centered(u6_follow_before,false);
    }
}

/* Repeat until everyone is in the circle. */
void TimedRestGather::timed(uint32 evtime)
{
    stop(); // cancelled further down with repeat(), if still moving

    // [U6 orig] plan 109i-43-1: one pass 0x3A48B..0x3A4E6 per tick - every slot's 0x29317 toward the centre + ds:2CEA /
    // 2CF2 (0x263D4 to ds:2CFA when no step), 0x1CB82, 0x12C6C; again while someone stepped and fewer than 20 passes ran
    if(u6_shadow)
    {
        U6ObjListBridge *b = U6ObjListBridge::get();
        if(u6_generation != b->generation() || !b->active() || !Game::get_game()->get_event()->u6_owns_rest_gather(this)) return;
        // [U6 orig] plan 109i-42 §75: the centre the last pass left (a selected member's death there ran 0x13B62)
        int z = u6_z;
        u6_rest_phase("G0");
        int r = b->active() ? b->rest_gather_round(u6_cx, u6_cy, z) : -1;
        if(b->active()) u6_rest_phase("G1", r);
        u6_z = (uint8)z;                               // plan 109i-42 §117: a resurrection in the pass moved it
        if(u6_generation != b->generation() || !b->active() || r < 0 || !Game::get_game()->get_event()->u6_owns_rest_gather(this)) return;
        if(r >= 0 && !b->rest_frame())
            r = -1;
        if(u6_generation != b->generation() || !b->active() || r < 0 || !Game::get_game()->get_event()->u6_owns_rest_gather(this)) return;
        if(r == 1 && --u6_rounds != 0)
        {
            repeat();
            return;
        }
        // Successful gathering hands the input pause to the rest phase: the shadow TimedRest takes its own lease
        // before this one is returned (plan 109i-42 §114-e); a legacy TimedRest inherits one legacy pause.
        if(!Game::get_game()->get_event()->u6_release_rest_gather(this,false)) return;
        u6_finished = true;
        if(!b->active())
            Game::get_game()->pause_user();
        Game::get_game()->get_event()->rest();
        Game::get_game()->u6_effect_user_pause(this,false); u6_user_pause = false;
        return;
    }

    if(moves_left)
    {
        if(move_party())
            repeat(); // still moving
    }
    else // timed out, make sure nobody is walking
        for(uint32 m = 0; m < party->get_party_size(); m++)
            party->get_actor(m)->delete_pathfinder();

    if(repeat_count == 0)
    {
    	check_campfire();
        Game::get_game()->get_event()->rest();
    }

    if(moves_left > 0)
        --moves_left;
}

void TimedRestGather::check_campfire()
{
	ActorManager *actor_manager = Game::get_game()->get_actor_manager();
    for(sint32 a = 0; a < party->get_party_size(); a++)
    {
    	Actor *actor = party->get_actor(a);
    	MapCoord loc = actor->get_location();
    	if(loc.x == dest->x && loc.y == dest->y)
    	{
    		for(int x=0; x<3; x++)
    			for(int y=0; y<3; y++)
    			{
    				if(x == 1 && y == 1)
    					continue;
    				if(actor_manager->get_actor(dest->x + x-1, dest->y + y-1, loc.z) == NULL)
    				{
    					actor->move(dest->x + x-1, dest->y + y-1, loc.z);

    				}
    			}

    	}
		if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && a < 8)
			static_cast<U6Actor *>(actor)->u6_face(u6_camp_dir[a], false); // [U6 orig] ds:2CFA (plan 102b)
		else
			actor->face_location(dest->x,dest->y);
    }
}

bool TimedRestGather::move_party()
{
    bool moving = false; // moving or waiting
    const sint16 positions[3*3] =
    {
        7, 0, 4, // list of party members arranged by location
        3,-1, 2, // campfire is at positions[1][1]
        5, 1, 6
    };

    // check everyone in party because they might not be in the positions list
    for(sint32 a = 0; a < party->get_party_size(); a++)
    {
        for(int x=0; x<3; x++)
            for(int y=0; y<3; y++)
                if(positions[x+y*3] == a)
                {
                    Actor *actor = party->get_actor(a);
                    MapCoord loc = actor->get_location();
                    MapCoord actor_dest(dest->x + x-1, dest->y + y-1, loc.z);
                    if(actor_dest == loc)
                    {
                        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                            static_cast<U6Actor *>(actor)->u6_face(u6_camp_dir[a], false); // [U6 orig] ds:2CFA (plan 102b)
                        else
                            actor->face_location(dest->x,dest->y); // look at camp
                        actor->delete_pathfinder();
                    }
                    else
                    {
                        moving = true; // still moving to circle
                        if(actor->get_pathfinder() == 0)
                            actor->pathfind_to(actor_dest.x, actor_dest.y);
                        actor->set_moves_left(actor->get_dexterity());
                        actor->update(); // ActorManager is paused
                    }
                    x=3;y=3; break; // break to first loop
                }
    }
    return moving;
}

TimedRest::TimedRest(uint8 hours, Actor *who_will_guard, Obj *campfire_obj)
                    : TimedAdvance(hours, 80), party(Game::get_game()->get_party()),
                      scroll(Game::get_game()->get_scroll()), sleeping(0),
                      print_message(0)
{
    Game *game = Game::get_game();
    lookout = who_will_guard;
    campfire = campfire_obj;
    number_that_had_food = 0;
    rest_hours = hours;
    ambushed = 0;
    first_without_food = -1;
    u6_shadow = game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active();
    u6_si = 0;
    u6_guard_wt = 0;
    // plan 109i-42 §114-e: the native world, the bridge model and Event's rest-timer slot this rest owns
    U6ObjListBridge::CallOwner owner(U6ObjListBridge::get());
    u6_epoch = owner.epoch; u6_root = owner.root;
    u6_world = game->get_actor_manager()->u6_native_generation;
    u6_retired = false;
    u6_lease = u6_shadow;          // TimedRestGather returns its own lease after this one is taken
    u6_legacy_pause = !u6_shadow;  // Party::rest_gather / TimedRestGather took a legacy pause_user()
    u6_campfire_token = campfire ? game->get_egg_manager()->watch_object(campfire) : 0;
    u6_slept = u6_synced = false;
    u6_sleep_clock = 0;
    game->get_event()->u6_claim_rest_timer(this);
    if(u6_lease)
        game->u6_effect_user_pause(this, true);
}

/* plan 109i-42 §114-e: the rest still owns its native world and REST_MODE (not U6: always) */
bool TimedRest::u6_owned()
{
    Game *game = Game::get_game();
    if(game->get_game_type() != NUVIE_GAME_U6)
        return true;
    return !u6_retired && game->get_actor_manager()->u6_native_generation == u6_world
           && game->get_event()->u6_owns_rest_timer(this);
}

bool TimedRest::u6_shadow_ok()
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    U6ObjListBridge::CallOwner now(b);
    return u6_owned() && now.epoch == u6_epoch && now.root == u6_root && b->active();
}

/* After a callback: true when the rest lost its world - it is retired (no further world access) */
bool TimedRest::u6_lost()
{
    if(u6_owned())
        return false;
    if(!u6_retired && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST rest timer retire: step %d sleeping %d\n", (int)u6_si, (int)sleeping);
    u6_retired = true;
    stop();
    return true;
}

bool TimedRest::u6_campfire_alive()
{
    if(Game::get_game()->get_game_type() != NUVIE_GAME_U6)
        return campfire != 0;
    return campfire && Game::get_game()->get_egg_manager()->object_alive(campfire, u6_campfire_token);
}

/* The rest's input: its own lease, or the one legacy pause it inherited - each released once */
void TimedRest::u6_release_input()
{
    Game *game = Game::get_game();
    if(u6_lease)
    {
        u6_lease = false;
        game->u6_effect_user_pause(this, false);
    }
    if(u6_legacy_pause)
    {
        u6_legacy_pause = false;
        game->unpause_user();
    }
}

/* This is the only place we know that the TimedAdvance has completed. */
TimedRest::~TimedRest()
{
    Game *game = Game::get_game();
    // plan 109i-42 §114-e: a retired rest returns its input lease (or inherited pause) and its watch only - the
    // campfire, party, camera, Event and bridge rest_owner belong to whatever world or rest replaced it
    if(!u6_owned())
    {
        u6_release_input();
        if(u6_campfire_token) game->get_egg_manager()->unwatch_object(campfire, u6_campfire_token);
        game->get_event()->u6_release_rest_timer(this);
        return;
    }
    if(u6_shadow && sleeping && u6_shadow_ok())
    {
        u6_end();
        if(u6_owned())
            U6ObjListBridge::get()->rest_end();
        u6_release_input();
        if(u6_campfire_token) game->get_egg_manager()->unwatch_object(campfire, u6_campfire_token);
        game->get_event()->u6_release_rest_timer(this);
        return;
    }
    U6ObjListBridge::get()->rest_end();
    if(u6_campfire_alive())
        campfire->frame_n = 0; // extinguish campfire

    // [U6 orig] cmd_rest 0x3A1DD:242-248: heal only when hours > 3, the rest counter (objlist 0x1BF2) is 0 and
    // [U6 orig] no ambush happened; members with roster index below the first one without food, guard excluded;
    // [U6 orig] FUN_39c8_0467 (0x3A0E7): diff = max-hp (1 -> 2), heal = rand(0..diff/2) + diff/2 (inclusive),
    // [U6 orig] clamped to max, and the member's magic is set to its maximum even when hp was full. Then every
    // [U6 orig] member gets moves = dex; an ambush without a guard leaves the sleepers asleep (status |= 4).
    bool u6 = (game->get_game_type() == NUVIE_GAME_U6);
    bool can_heal = (game->get_clock()->get_rest_counter() == 0); //only heal once every 12 hours.
    if(u6 && (rest_hours <= 3 || ambushed != 0))
        can_heal = false;
    sint16 heal_limit = u6 ? (first_without_food < 0 ? (sint16)party->get_party_size() : first_without_food)
                           : (sint16)number_that_had_food;
    bool lost = false;

    for(int s=0; s<party->get_party_size() && !lost; s++)
    {
    	Actor *actor = party->get_actor(s);

        if(can_heal && (u6 ? actor != lookout : actor->is_sleeping()) && s < heal_limit)
        {
        	//heal actors.
        	uint8 hp_diff = actor->get_maxhp() - actor->get_hp();
        	if(hp_diff > 0)
        	{
        		if(hp_diff == 1)
        			hp_diff = 2;

        		uint16 heal = u6 ? (U6ObjListBridge::code_rand() % (hp_diff/2 + 1) + hp_diff/2) : (U6ObjListBridge::code_rand()%(hp_diff/2) + hp_diff/2);
        		uint16 new_hp = actor->get_hp() + heal;
        		if(new_hp > actor->get_maxhp())
        			new_hp = actor->get_maxhp();
        		actor->set_hp((uint8)new_hp);
        		scroll->display_fmt_string("%s has healed.\n", actor->get_name());
        	}
        	if(u6)
        	{
        		uint8 max_magic = actor->get_maxmagic(); // Lua actor_get_max_magic_points
        		if((lost = !u6_owned()))
        			break;
        		actor->set_magic(max_magic);
        	}
        }
        party->get_actor(s)->revert_worktype(); // "wake up"
        if((lost = !u6_owned()))
            break;
        if(u6)
        {
            actor->set_moves_left(actor->get_dexterity()); // [U6 orig] 0x3A1DD:235-237
            if(ambushed == 2 && actor != lookout)
                actor->set_asleep(true); // [U6 orig] 0x3A1DD:228-231: nobody kept watch, the sleepers stay asleep
        }
    }

    if(!lost && can_heal)
    	game->get_clock()->set_rest_counter(12); //don't heal by resting for another 12 hours.

    // [U6 orig] plan 109i-41a: 0x3A867/0x3A889 - the rest's end sets the centre to the selected actor's square
    if(!lost && u6)
        game->get_map_window()->u6_centre_override(false);
    if(!lost)
        game->get_player()->set_mapwindow_centered(true); // updateActors + ObjManager::update (eggs, weather Lua)
    lost = lost || !u6_owned();
    u6_release_input();
    if(u6_campfire_token) game->get_egg_manager()->unwatch_object(campfire, u6_campfire_token);
    if(!lost)
    {
        game->get_event()->u6_rest_song_end(); // [U6 orig] plan 109i-42 §274: 0x142F8
        game->get_event()->endAction(true); // exit Rest mode
    }
    else
        game->get_event()->u6_rest_song = false;   // the world was replaced: its load did its own 09A8
    game->get_event()->u6_release_rest_timer(this);
}

/* [U6 orig] plan 109i-43-2: the meal on the shadow list - "\nMealtime!\n" (ds:2E14), the first musician 0x182 plays
 * (0x3A503..0x3A560), 0x1CB82 (0x3A56C, which picks the tune ds:28BB), 28BA = 0; then one loop tick per call: every 4th
 * tick roster slot si/4 eats (0x39D14, " has food." / " has no food."), 033E = 1 and 0x12C6C (the musician's tune moves
 * 28BA on); the loop runs while 28BA != 0 (0x3A5FD..0x3A612) - without a playing musician only slot 0 eats. */
void TimedRest::u6_meal(uint32 evtime)
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    prev_evtime = evtime; // [U6 orig] plan 113d: each round lasts its 0x12C6C's one tick (rest_tick), "Mealtime!" comes at once
    if(!u6_shadow_ok())
    {
        u6_shadow = false;
        sleeping = true;
        sleep();
        return;
    }
    if(print_message == 0)
    {
        scroll->display_string("\nMealtime!\n");
        u6_rest_phase("B0");
        bard_play(false);
        u6_rest_phase("B1");
        if(!b->effect_render(false) || u6_lost())
            return;
        b->rest_meal_begin();
        u6_si = 0;
        print_message = 1;
        return;
    }
    sint32 n = party->get_party_size();
    if((u6_si & 3) == 0 && u6_si / 4 < n)
    {
        sint16 k = u6_si / 4;
        u6_rest_say(party->u6_slot_name(k));
        int r = b->rest_eat(k);
        if(u6_lost())
            return;
        if(r < 0)
        {
            scroll->display_string("\n"); // the shadow list stopped: nuvie's own rest goes on to the sleep
            sleeping = true;
            sleep();
            return;
        }
        if(r == 1)
            u6_rest_say(" has food.\n");
        else
        {
            u6_rest_say(" has no food.\n");
            if(first_without_food < 0)
                first_without_food = k;
        }
    }
    if(u6_shadow_ok())
        b->rest_tick();
    if(u6_lost()) // the tick's screen dispatch can draw Lua-backed views
        return;
    u6_si++;
    u6_rest_phase("MT", b->rest_tune_position());
    if(u6_shadow_ok() && b->rest_tune_position() != 0)
        return;
    // [U6 orig] 0x3A615..0x3A620: the count at the meal's end when everyone had food
    u6_heal_limit = first_without_food < 0 ? (sint16)party->get_party_size() : first_without_food;
    u6_rest_phase("M1", u6_heal_limit);
    Game::get_game()->get_view_manager()->u6_redraw_1df45("rest"); // [U6 orig] plan 109 §513 2b-3: 0x3A1DD after the meal loop (0x92)
    sleeping = true;
    if(u6_shadow_ok())
        u6_sleep();
    else
        sleep();
}

/* [U6 orig] plan 109i-43-3: after the meal (0x3A623.. 0x1DF45 is screen only) the first playing musician back to 0x182
 * and its facing; every non-guard 0x2B5A4 (the look only), the guard " stands guard while the party rests." (ds:2D0E +
 * name + ds:2E4B); 0x1CB82; the guard's worktype kept and set to 0xC (0x3A6D1..0x3A6EE) */
void TimedRest::u6_sleep()
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    GameClock *clock = Game::get_game()->get_clock();
    u6_slept = true; // plan 109i-42 §114-e: the clock a legacy fallback measures its elapsed rest from
    u6_sleep_clock = clock->get_hour() * 60 + clock->get_minute();
    u6_rest_phase("S0", lookout ? lookout->get_actor_num() : 0x100);
    // (plan 113o O3: the roster is read in every turn - past the 21st slot the turns before can have changed the byte)
    for(int i = 0; i < party->get_party_size() && u6_shadow_ok(); i++)
    {
        U6Actor *bard = static_cast<U6Actor *>(party->u6_slot_actor(i));
        if(!bard || !u6_shadow_ok())
            break;
        if(bard->get_obj_n() == OBJ_U6_MUSICIAN_PLAYING)
        {
            bard->u6_set_type_keep_frame(OBJ_U6_MUSICIAN);
            bard->u6_face(b->rest_table(2, i), false, false, true);
            break;
        }
    }
    for(int i = 0; i < party->get_party_size() && u6_shadow_ok(); i++)
    {
        Actor *actor = party->u6_slot_actor(i);
        if(!actor || !u6_shadow_ok())
            break;
        if(actor == lookout)
        {
            u6_rest_say("\n");
            u6_rest_say(party->u6_slot_name(i));
            u6_rest_say(" stands guard while the party rests.\n");
        }
        else
            static_cast<U6Actor *>(actor)->u6_rest_look(); // a dead member's look can construct (Lua actor_init)
        if(u6_lost())
            return;
    }
    if(u6_shadow_ok())
        b->effect_render(false);
    if(u6_lost())
        return;
    if(lookout)
    {
        u6_guard_wt = lookout->get_worktype();
        lookout->u6_set_worktype_byte(0x0C);
    }
    u6_rest_phase("S1", u6_guard_wt);
    u6_si = 0;
}

/* [U6 orig] plan 109i-43-3: one 10-minute step i (0x3A6F7..0x3A771): the guard's 0x29BDA, 0x13305(10) (Lua
 * advance_time), 0x1CB82, 033E = 1 + 0x12C6C; when (i & 5) == 0 rand(1, 0x40) == 1 and 0x39F89 places an ambush: a guard
 * hears it ("\nYou hear something!\n", 1), else 2 - the rest ends either way; after hours * 6 steps it ends */
void TimedRest::u6_step(uint32 evtime)
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    prev_evtime = evtime; // [U6 orig] plan 113d: a step lasts its 0x12C6C's one tick (rest_tick)
    Script *script = Game::get_game()->get_script();
    // plan 109i-42 §114-e: after each Lua call - another world retires this rest; the same world with the shadow
    // list stopped goes on with nuvie's own rest from the next tick (timed); a false result otherwise ends the rest
    bool ok = !lookout || script->call_u6_rest_guard_turn(lookout);
    if(u6_lost() || !u6_shadow_ok())
        return;
    if(!ok)
        { stop(); return; }
    ok = script->call_advance_time(10);
    if(u6_lost() || !u6_shadow_ok())
        return;
    if(!ok)
        { stop(); return; }
    Game::get_game()->time_changed();
    if(u6_shadow_ok())
        b->effect_render(false);
    if(u6_shadow_ok())
        b->rest_tick();
    if(u6_lost() || !u6_shadow_ok())
        return;
    // U6_REST_FORCE_AMBUSH=<step> (self-tests only): that step's roll counts as 1 - the number is still drawn
    static const char *force = getenv("U6_SELFTEST") ? getenv("U6_REST_FORCE_AMBUSH") : NULL;
    bool roll = false;
    if((u6_si & 5) == 0)
        roll = (U6ObjListBridge::code_rand() % 64) == 0 || (force && atoi(force) == (int)u6_si);
    if(force && atoi(force) < 0)
        roll = false; // U6_REST_FORCE_AMBUSH=-1: never (the number is still drawn)
    bool ambush = roll && party->u6_rest_ambush(); // false also when its constructor was cancelled
    if(roll && (u6_lost() || (!ambush && !u6_shadow_ok())))
        return;
    if(ambush)
    {
        if(lookout)
        {
            scroll->display_string("\nYou hear something!\n");
            ambushed = 1;
        }
        else
            ambushed = 2;
        stop();
        return;
    }
    u6_si++;
    if(u6_si >= rest_hours * 6)
        stop();
}

/* [U6 orig] plan 109i-43-4: the rest's end 0x3A781..0x3A8AE in the original's order - the campfire's frame 0, 0x1CB82;
 * every member: no ambush without a guard -> a non-guard takes its saved word ds:8C30 back (no asleep bit is cleared),
 * else status |= 4; mpts = DEX; the guard's worktype back; 4 hours or more, ds:2C4B == 0 and no ambush -> 0x3A0E7 for the
 * members before the first without food, the guard left out, and 2C4B = 12; the centre = the selected actor, 0x1CB82,
 * 0x1838C, 0x12C6C */
void TimedRest::u6_end()
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    Game *game = Game::get_game();
    // plan 109i-42 §117: by the record number, also when nuvie's campfire is gone (a resurrection's cleanup)
    if(b->rest_campfire_out())
        b->effect_render(false);
    u6_rest_phase("E0", ambushed);
    // (plan 113o O3: 0x3A79F..0x3A7F2 read the roster again for the points - the word written can have changed the slot's byte)
    for(int s = 0; s < party->get_party_size() && u6_shadow_ok(); s++)
    {
        Actor *actor = party->u6_slot_actor(s);
        if(!actor || !u6_shadow_ok())
            break;
        if(ambushed < 2)
        {
            if(actor != lookout)
                static_cast<U6Actor *>(actor)->u6_restore_base_obj();
        }
        else
        {
            actor->u6_set_status_byte(actor->u6_status_byte() | 4);
            b->model().astat[actor->get_actor_num()] = actor->u6_status_byte();
        }
        actor = party->u6_slot_actor(s);
        if(!actor || !u6_shadow_ok())
            break;
        actor->u6_set_mpts(actor->get_dexterity());
    }
    if(lookout)
        lookout->u6_set_worktype_byte(u6_guard_wt);
    GameClock *clock = game->get_clock();
    if(rest_hours >= 4 && clock->get_rest_counter() == 0 && ambushed == 0)
    {
        if(b->active())
            b->sync_payload();                              // (the words below)
        for(int s = 0; s < u6_heal_limit; s++)
        {
            Actor *actor = party->u6_slot_actor(s);
            const int raw = actor || !b->active() ? -1 : b->ds_get(0x3533 + s);   // (the limit of the meal's end: a slot behind the count now)
            if(raw >= 0)
                actor = game->get_actor_manager()->get_actor((uint8)raw);
            if(!actor)
                break;
            if(actor == lookout)
                continue;
            // [U6 orig] 0x3A0E7: a signed difference (more points than the maximum: a negative one, drawn as it is)
            const int max_hp = actor->get_maxhp();
            int hp_diff = max_hp - actor->get_hp();
            if(hp_diff != 0)
            {
                if(hp_diff == 1)
                    hp_diff = 2;
                const int half = hp_diff / 2, lo = half < 0 ? half : 0, hi = half < 0 ? 0 : half;
                const int drawn = lo + U6ObjListBridge::code_rand() % (hi - lo + 1), new_hp = actor->get_hp() + drawn + half;
                if(getenv("U6_SELFTEST")) fprintf(stderr, "SELFTEST RHEAL %d %d %d\n", lo, hi, drawn);
                actor->set_hp((uint8)(new_hp < max_hp ? new_hp : max_hp));
                u6_rest_say(party->u6_slot_name(s));
                u6_rest_say(" has healed.\n");
            }
            // [U6 orig] 0x2B549: by the word as it is now (a roster pulled past the 21st slot writes over words) - not nuvie's base type
            const int wa = 0x3548 + 2 * actor->get_actor_num();
            const uint16 t = b->active() ? (b->ds_get(wa) | b->ds_get(wa + 1) << 8) & 0x3FF : actor->get_base_obj_n(); const uint8 intl = actor->get_intelligence();
            actor->set_magic((uint8)(t == 0x19A ? intl * 2 : t == 0x17A ? intl : t == 0x179 || t == 0x182 ? intl / 2 : 0));
        }
        clock->set_rest_counter(12);
    }
    u6_rest_phase("E1", clock->get_rest_counter());
    game->get_map_window()->u6_centre_override(false);
    if(b->active())
        b->effect_render(false);
    MapCoord l = game->get_player()->get_actor()->get_location();
    game->get_obj_manager()->update(l.x, l.y, l.z); // 0x3A891 0x1838C (eggs, weather Lua)
    if(!u6_owned()) // another world: none of the rest's end belongs to it; the same world goes on natively
        return;
    if(b->active())
        b->rest_tick(false); // [U6 orig] plan 109 S6-0: 0x3A896's 0x12C6C, no 0x114D0 after it
    if(!u6_owned())
        return;
    game->get_player()->set_mapwindow_centered(true);
    if(!u6_owned())
        return;
    u6_release_input();
    game->get_event()->u6_rest_song_end(); // [U6 orig] plan 109i-42 §274: 0x142F8
    game->get_event()->endAction(true); // exit Rest mode
}

void TimedRest::timed(uint32 evtime)
{
    if(u6_lost())
        return;
    if(u6_shadow && sleeping == false)
    {
        u6_meal(evtime);
        return;
    }
    if(u6_shadow && u6_shadow_ok())
    {
        u6_step(evtime);
        return;
    }
    // plan 109i-42 §114-e: the same world after the shadow list stopped during its sleep - nuvie's rest takes over the
    // elapsed clock (a rest is at most 9 hours, so the minutes of the day are unambiguous; Lua's time-stop steps
    // that did not move the clock are counted as not yet rested - a compatibility approximation)
    if(u6_slept && !u6_synced)
    {
        GameClock *clock = Game::get_game()->get_clock();
        uint16 now = clock->get_hour() * 60 + clock->get_minute();
        set_minutes_advanced((uint16)((now + 1440 - u6_sleep_clock) % 1440));
        u6_synced = true;
        prev_evtime = evtime;
        if(time_passed())
            { stop(); return; }
        return;
    }
    if(sleeping == false) // mealtime
    {
        if(evtime-prev_evtime > 500) // print the next message
        {
            prev_evtime = evtime; // normally set by TimedAdvance::timed()

            if(print_message == 0)
                bard_play(); // Iolo plays a tune.
            else if(print_message <= party->get_party_size())
            {
                eat(party->get_actor(print_message-1), print_message-1); // print each person's message
                if(u6_lost())
                    return;
            }
            else
            {
                Game::get_game()->get_view_manager()->u6_redraw_1df45("rest"); // [U6 orig] plan 109 §513 2b-3: 0x3A1DD after the meal loop
                sleeping = true; // finished eating
                sleep();
            }
            ++print_message;
        }
    }
    else // sleeping
    {
        uint16 steps_before = minutes / 10;
        TimedAdvance::timed(evtime);
        if(u6_lost())
            return;
        for(int s=0; s<party->get_party_size(); s++)
            party->get_actor(s)->update_time(); // checks status effects

        // [U6 orig] cmd_rest 0x3A1DD:192-214: the rest runs in 10-minute steps it = 0..hours*6-1; after each step
        // [U6 orig] with (it & 5) == 0, rand(1..64) == 1 and a successful ambush (Party::u6_rest_ambush) the rest
        // [U6 orig] ends: "You hear something." when a guard is awake (local_6 = 1), otherwise the party sleeps on
        // [U6 orig] (local_6 = 2). TimedAdvance batches several minutes per call, so every 10-minute boundary k
        // [U6 orig] crossed by this call is tested as step it = k - 1 (the minutes already advanced past the
        // [U6 orig] ambush boundary in the same batch are a small approximation).
        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && ambushed == 0)
        {
            uint16 steps_after = minutes / 10;
            for(uint16 k = steps_before + 1; k <= steps_after && ambushed == 0; k++)
            {
                uint16 it = k - 1;
                bool ambush = (it & 5) == 0 && (U6ObjListBridge::code_rand() % 64) == 0 && party->u6_rest_ambush();
                if(u6_lost())
                    return;
                if(ambush)
                {
                    if(lookout)
                    {
                        scroll->display_string("\nYou hear something.\n");
                        ambushed = 1;
                    }
                    else
                        ambushed = 2;
                    stop();
                }
            }
        }
    }
}

/* Check if party has any food, and consume it, allowing the actor to heal. */
void TimedRest::eat(Actor *actor, uint8 member_num)
{
    Obj *food = actor->inventory_get_food(); // search actor's inventory first
    if(!food)
        food = party->get_food();

    if(food)
    {
        scroll->display_fmt_string("%s has food.\n", actor->get_name());
        Game::get_game()->get_usecode()->destroy_obj(food, 1);
        number_that_had_food++;
    }
    else
    {
        scroll->display_fmt_string("%s has no food.\n", actor->get_name());
        if(first_without_food < 0)
            first_without_food = member_num; // [U6 orig] 0x3A1DD:150-152 local_10: first member without food
    }
}

/* Look for a bard in the party and have them play a tune. */
void TimedRest::bard_play(bool header)
{
    if(header)
        scroll->display_string("Mealtime!\n");
    const bool shadow = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active();
    for(int b=0; b<party->get_party_size(); b++)
    {
        Actor *bard = party->u6_slot_actor(b);
        if(!bard)
            break;
        if(bard->get_obj_n() == OBJ_U6_MUSICIAN)
        {
            if(shadow)
            {   // (plan 113o O3: any slot; the name is ds:3236 + 14 * b, printed after the turn)
                static_cast<U6Actor *>(bard)->u6_set_type_keep_frame(OBJ_U6_MUSICIAN_PLAYING);
                static_cast<U6Actor *>(bard)->u6_face(U6ObjListBridge::get()->rest_table(2, b), false, false, true);
                u6_rest_say(party->u6_slot_name(b));
                u6_rest_say(" plays a tune.\n");
                break;
            }
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && b < 8)
            {
                // [U6 orig] 0x3A1DD: the word becomes (w & 0xFC00) + 0x188 (the frame kept), then the facing to ds:2CFA[b]
                static_cast<U6Actor *>(bard)->u6_set_type_keep_frame(OBJ_U6_MUSICIAN_PLAYING);
                static_cast<U6Actor *>(bard)->u6_face(u6_camp_dir[b], false);
            }
            else
                bard->morph(OBJ_U6_MUSICIAN_PLAYING);
            scroll->display_fmt_string("%s plays a tune.\n", bard->get_name());
            break;
        }
    }
}

/* Start sleeping until the requested time. One person can stand guard. */
void TimedRest::sleep()
{
    // FIXME: changing to SLEEP worktype should automatically do this
    for(int b=0; b<party->get_party_size(); b++)
        if(party->get_actor(b)->get_obj_n() == OBJ_U6_MUSICIAN_PLAYING)
        {
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && b < 8)
            {
                // [U6 orig] 0x3A1DD: back to (w & 0xFC00) + 0x182, then the facing to ds:2CFA[b]
                static_cast<U6Actor *>(party->get_actor(b))->u6_set_type_keep_frame(OBJ_U6_MUSICIAN);
                static_cast<U6Actor *>(party->get_actor(b))->u6_face(u6_camp_dir[b], false);
            }
            else
                party->get_actor(b)->morph(OBJ_U6_MUSICIAN);
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                break; // [U6 orig] 0x3A1DD:167-173 restores only the first playing musician
        }

    for(int s=0; s<party->get_party_size(); s++)
    {
        Actor *actor = party->get_actor(s);
        if(actor == lookout)
        {
            actor->set_worktype(WORKTYPE_U6_LOOKOUT);
            scroll->display_fmt_string("\n%s stands guard while the party rests.\n", actor->get_name());
        }
        else
        {
            actor->set_worktype(WORKTYPE_U6_SLEEP);
        }
    }
}
