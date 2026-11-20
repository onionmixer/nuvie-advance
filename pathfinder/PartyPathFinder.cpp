#include <cassert>
#include <vector>
#include "U6misc.h"
#include "Game.h"
#include "Map.h"
#include "Script.h"
#include "Actor.h"
#include "U6Actor.h"
#include "ActorManager.h"
#include "U6objects.h"
#include "U6WorkTypes.h"
#include "Party.h"
#include "SeekPath.h"
#include "ActorPathFinder.h"
#include "PartyPathFinder.h"
#include "U6Formation.h"
#include "U6ObjListBridge.h"

using std::vector;

PartyPathFinder::PartyPathFinder(Party *p)
{
    assert(p);
    party = p;
}

PartyPathFinder::~PartyPathFinder()
{

}

/* True if a member's target and leader are in roughly the same direction. */
bool PartyPathFinder::is_behind_target(uint32 member_num)
{
    if(get_leader() < 0)
        return false;
    uint8 ldir = get_member(get_leader()).actor->get_direction(); // leader direciton
    MapCoord from = party->get_location(member_num);
    MapCoord to = party->get_formation_coords(member_num); // target
    sint8 to_x = to.x-from.x, to_y = to.y-from.y;
    return(  ((ldir == NUVIE_DIR_N && to_y < 0)
           || (ldir == NUVIE_DIR_S && to_y > 0)
           || (ldir == NUVIE_DIR_E && to_x > 0)
           || (ldir == NUVIE_DIR_W && to_x < 0)));
}

bool PartyPathFinder::is_at_target(uint32 p)
{
    MapCoord target_loc = party->get_formation_coords(p);
    MapCoord member_loc = party->get_location(p);
    return(target_loc == member_loc);
}

/* Is anyone in front of `member_num' adjacent to `from'?
 * (is_contiguous(member, member_loc) == "is member adjacent to another member
 * whose following position is lower-numbered?") */
bool PartyPathFinder::is_contiguous(uint32 member_num, MapCoord from)
{
    for(uint32 q = 0; q < member_num; q++) // check lower-numbered members
    {
    	Actor *actor = get_member(q).actor;
        if(actor && actor->is_immobile() == true) continue;

        MapCoord loc = party->get_location(q);
        if(from.distance(loc) <= 1)
            return true;
    }
    return false;
}

/* Is member adjacent to another member whose following position is lower-numbered? */
bool PartyPathFinder::is_contiguous(uint32 member_num)
{
    MapCoord member_loc = party->get_location(member_num);
    return(is_contiguous(member_num, member_loc));
}

/* Returns in rel_x and rel_y the direction a character needs to move to get
 * closer to their target. */
void PartyPathFinder::get_target_dir(uint32 p, sint8 &rel_x, sint8 &rel_y)
{
    MapCoord leader_loc = party->get_leader_location();
    MapCoord target_loc = party->get_formation_coords(p);
    MapCoord member_loc = party->get_location(p);

    rel_x = get_wrapped_rel_dir(target_loc.x,member_loc.x, target_loc.z);
    rel_y = get_wrapped_rel_dir(target_loc.y,member_loc.y, target_loc.z);
}

/* Returns in vec_x and vec_y the last direction the leader moved in. It's
 * derived from his facing direction so it's not as precise as get_last_move(). */
void PartyPathFinder::get_forward_dir(sint8 &vec_x, sint8 &vec_y)
{
//    get_last_move(vec_x, vec_y);
    vec_x=0; vec_y=0;
    uint8 dir = (get_leader()>=0)?get_member(get_leader()).actor->get_direction():NUVIE_DIR_N;
    if(dir == NUVIE_DIR_N)      { vec_x = 0; vec_y = -1; }
    else if(dir == NUVIE_DIR_S) { vec_x = 0; vec_y = 1; }
    else if(dir == NUVIE_DIR_E) { vec_x = 1; vec_y = 0; }
    else if(dir == NUVIE_DIR_W) { vec_x = -1; vec_y = 0; }
}

/* Returns in vec_x and vec_y the last direction the leader moved in. */
void PartyPathFinder::get_last_move(sint8 &vec_x, sint8 &vec_y)
{
    MapCoord leader_loc = party->get_leader_location();

    vec_x = get_wrapped_rel_dir(leader_loc.x,party->prev_leader_x, leader_loc.z);
    vec_y = get_wrapped_rel_dir(leader_loc.y,party->prev_leader_y, leader_loc.z);
}

/* Returns true if the leader moved before the last call to follow(). */
bool PartyPathFinder::leader_moved()
{
    MapCoord leader_loc = party->get_leader_location();
    return(  (leader_loc.x-party->prev_leader_x)
           ||(leader_loc.y-party->prev_leader_y));
}

/* Returns true if the leader moved far enough away from follower to pull him. */
bool PartyPathFinder::leader_moved_away(uint32 p)
{
    MapCoord leader_loc = party->get_leader_location();
    MapCoord target_loc = party->get_formation_coords(p);
    MapCoord member_loc = party->get_location(p);
    return(leader_loc.distance(member_loc) > leader_loc.distance(target_loc));
}

/* Compares leader position with last known position. */
bool PartyPathFinder::leader_moved_diagonally()
{
    MapCoord leader_loc = party->get_leader_location();
    return(party->prev_leader_x != leader_loc.x
           && party->prev_leader_y != leader_loc.y);
}

bool PartyPathFinder::follow_passA(uint32 p)
{
    bool contiguous = is_contiguous(p);
    bool try_again = false;
    sint8 vec_x=0, vec_y=0; // previous direction of party leader's movement
    sint8 rel_x=0, rel_y=0; // direction to target

    get_target_dir(p, rel_x, rel_y);
    if(contiguous)
    {
        if(is_at_target(p))
            return true;

        // Move towards target, and see if we get to try again.
        // If you always get an extra move, distant followers move towards the
        // leader instead of forward. Only get an extra move if we stopped, or
        // blocked square is in the same direction the leader moved.
        get_last_move(vec_x, vec_y);
        if(!leader_moved() && !try_moving_to_target(p))
            try_again = true;
        else if(leader_moved() && leader_moved_away(p) && !try_moving_to_target(p))
            if(is_behind_target(p))
                try_again = true;
    }
    else
    {
        if(!move_member(p, rel_x, rel_y))
            try_again = true;
    }

    // get another move chance here
    if(try_again)
    {
        MapCoord target_loc = party->get_formation_coords(p);
        if(!try_all_directions(p, target_loc)) // turn towards target
        {
            if(contiguous)
                return false;
            if(!move_member(p, rel_x, rel_y, true)) // allow non-contiguous moves
                return false;
        }
    }
    return true;
}

bool PartyPathFinder::follow_passB(uint32 p)
{
    if(is_contiguous(p))
    {
        if(is_at_target(p))
            return true;

        if(leader_moved_away(p)) // only move if leader walked away from us
        {
            // move forward (direction leader moved) if target is ahead of us
            if(leader_moved() && is_behind_target(p))
                try_moving_forward(p);
            if(leader_moved_diagonally()) // extra move
                try_moving_sideways(p);
        }
    }
    else
    {
        if(!try_moving_forward(p))
        {
            sint8 vec_x, vec_y;
            get_forward_dir(vec_x, vec_y);
            MapCoord member_loc = party->get_location(p);
            MapCoord forward_loc = member_loc.abs_coords(vec_x, vec_y);
            try_all_directions(p, forward_loc); // turn towards forward
        }
    }

    if(!is_contiguous(p)) // critical; still not contiguous
        if(!try_moving_to_leader(p, true))
            return false;

    return true;
}

/* Follower moves up, down, left, or right. (to intercept a target who moved
 * diagonally) Returns true if the character moved. */
bool PartyPathFinder::try_moving_sideways(uint32 p)
{
    // prefer movement towards target direction
    sint8 rel_x, rel_y;
    get_target_dir(p, rel_x, rel_y);
    if(!move_member(p, rel_x, 0)) // try two directions
        if(!move_member(p, 0, rel_y))
            return false;
    return true;
}

/* Follower tries moving towards the leader, and then towards each adjacent
 * direction if necessary. Returns true if the character moved. */
bool PartyPathFinder::try_moving_to_leader(uint32 p, bool ignore_position)
{
    // move towards leader (allow non-contiguous moves)
    sint8 rel_x, rel_y;
    get_target_dir(p, rel_x, rel_y);
    if(move_member(p, rel_x, rel_y, ignore_position, true, false))
        return true;
    DirFinder::get_adjacent_dir(rel_x, rel_y, -1);
    if(move_member(p, rel_x, rel_y, ignore_position, true, false))
        return true;
    DirFinder::get_adjacent_dir(rel_x, rel_y, 2);
    if(move_member(p, rel_x, rel_y, ignore_position, true, false))
        return true;
    return false;
}

/* Try moving in a forward direction. (direction leader moved) */
bool PartyPathFinder::try_moving_forward(uint32 p)
{
    sint8 vec_x=0, vec_y=0;
    get_forward_dir(vec_x, vec_y);
    if(!move_member(p, vec_x, vec_y))
        return false;
    return true;
}

/* Follower moves in the direction of their target, trying both adjacent
 * directions if necessary.
 * Returns true if character moved, or doesn't need to. Returns false if he stil
 * needs to try to move. */
bool PartyPathFinder::try_moving_to_target(uint32 p, bool avoid_damage_tiles)
{
    sint8 rel_x, rel_y;
    get_target_dir(p, rel_x, rel_y);
    if(!move_member(p, rel_x, rel_y, false, false)) // don't ignore position, don't bump other followers
    {
      sint8 leader = get_leader();
      if(leader >= 0)
      {
        // try both adjacent directions, first the one which is
        // perpendicular to the leader's facing direction
        uint8 ldir = get_member(leader).actor->get_direction();
        sint8 dx = (ldir==NUVIE_DIR_W)?-1:(ldir==NUVIE_DIR_E)?1:0;
        sint8 dy = (ldir==NUVIE_DIR_N)?-1:(ldir==NUVIE_DIR_S)?1:0;
        sint8 relx2 = rel_x, rely2 = rel_y; // adjacent directions, counter-clockwise
        sint8 relx3 = rel_x, rely3 = rel_y; // clockwise
        DirFinder::get_adjacent_dir(relx2, rely2, -1);
        DirFinder::get_adjacent_dir(relx3, rely3, 1);
        if(!(abs(relx2) == abs(dy) && abs(rely2) == abs(dx)))
        {
            // first isn't perpendicular; swap directions
            DirFinder::get_adjacent_dir(relx2, rely2, 2); // becomes clockwise
            DirFinder::get_adjacent_dir(relx3, rely3, -2); // counter-clockwise
        }
        if(!move_member(p, relx2, rely2))
            if(!move_member(p, relx3, rely3))
            {
                // this makes Iolo (follower 3) try to move around other party
                // members when leader changes direction and they
                // block him
                return false;
            }
      }
    }
    return true;
}

/* Follower p will try moving in every direction, first towards the leader, and
 * then in a circular order starting with the direction closest to target_loc.
 * Returns true if character moved. */
bool PartyPathFinder::try_all_directions(uint32 p, MapCoord target_loc)
{
    MapCoord leader_loc = party->get_leader_location();
    MapCoord member_loc = party->get_location(p);
    sint8 to_leader_x = get_wrapped_rel_dir(leader_loc.x,member_loc.x, leader_loc.z);
    sint8 to_leader_y = get_wrapped_rel_dir(leader_loc.y,member_loc.y, leader_loc.z);
    // rotate direction, towards target
    sint8 rot = DirFinder::get_turn_towards_dir(to_leader_x,to_leader_y,
                                              sint8(target_loc.x-member_loc.x),
                                              sint8(target_loc.y-member_loc.y));
    if(rot == 0) rot = 1; // default clockwise

    // check all directions, first only those adjacent to the real target
    MapCoord real_target = party->get_formation_coords(p);
    for(uint32 dir=0; dir<8; dir++)
    {
        MapCoord dest = member_loc.abs_coords(to_leader_x, to_leader_y);
        if(dest.distance(real_target) == 1 && move_member(p, to_leader_x, to_leader_y))
            return true;
        DirFinder::get_adjacent_dir(to_leader_x, to_leader_y, rot);
    }
    // this time, don't allow any moves that take us further from the leader
    // than our target position is (unless we're already that far away)
    for(uint32 dir=0; dir<8; dir++)
    {
        MapCoord dest = member_loc.abs_coords(to_leader_x, to_leader_y);
        if((dest.distance(leader_loc) <= real_target.distance(leader_loc)
            || dest.distance(leader_loc) <= member_loc.distance(leader_loc))
           && move_member(p, to_leader_x, to_leader_y))
            return true;
        DirFinder::get_adjacent_dir(to_leader_x, to_leader_y, rot);
    }
    // now try any move possible (don't bother if already contiguous)
    if(!is_contiguous(p))
        for(uint32 dir=0; dir<8; dir++)
        {
            MapCoord dest = member_loc.abs_coords(to_leader_x, to_leader_y);
            if(move_member(p, to_leader_x, to_leader_y))
                return true;
            DirFinder::get_adjacent_dir(to_leader_x, to_leader_y, rot);
        }
    return false;
}

/* Returns a list(vector) of all locations adjacent to 'center', sorted by their
 * distance to 'target'. (near to far)
 */
vector<MapCoord>
PartyPathFinder::get_neighbor_tiles(MapCoord &center, MapCoord &target)
{
    sint8 rel_x = get_wrapped_rel_dir(target.x,center.x,target.z);
    sint8 rel_y = get_wrapped_rel_dir(target.y,center.y,target.z);
    vector<MapCoord> neighbors;
    for(uint32 dir=0; dir<8; dir++)
    {
        MapCoord this_square = center.abs_coords(rel_x, rel_y); // initial square in first iteration
        vector<MapCoord>::iterator i = neighbors.begin();
        uint32 sorted=0;
        for(; sorted<neighbors.size(); sorted++,i++)
        {
            MapCoord check_square = neighbors[sorted];
            if(target.distance(this_square) < target.distance(check_square)
               && !party->is_anyone_at(check_square)) // exclude squares with any other party member from being at the front of the list
            {
                neighbors.insert(i, this_square);
                break;
            }
        }
        if(sorted == neighbors.size()) // place before end of the list
            neighbors.insert(neighbors.end(), this_square);
        DirFinder::get_adjacent_dir(rel_x, rel_y, 1);
    }
    return neighbors;
}

/* This is like Actor::push_actor and exchanges positions with an actor, or
 * moves them to a neighboring location. This method doesn't move the original
 * "bumper" actor. When exchanging positions, the bumped character loses their
 * turn.
 * Characters can only be "bumped" within one move of their ORIGINAL square. It
 * is illegal to bump someone into a CRITICAL or IMPOSSIBLE state.
 * Returns true if the party member moved successfully.
 */
bool PartyPathFinder::bump_member(uint32 bumped_member_num, uint32 member_num)
{
    if(member_num >= party->get_party_size())
        return false;
    Actor *actor = get_member(bumped_member_num).actor;
    if(actor->is_immobile())
    	return false;
    Actor *push_actor = get_member(member_num).actor;
    MapCoord bump_from = party->get_location(bumped_member_num);
    MapCoord bump_target = party->get_formation_coords(bumped_member_num); // initial direction
    MapCoord member_loc = party->get_location(member_num);
    sint8 to_member_x = get_wrapped_rel_dir(member_loc.x,bump_from.x,member_loc.z); // to push_actor
    sint8 to_member_y = get_wrapped_rel_dir(member_loc.y,bump_from.y,member_loc.z);

    // sort neighboring squares by distance to target (closest first)
    vector<MapCoord> neighbors;
    if(bump_target != bump_from)
        neighbors = get_neighbor_tiles(bump_from, bump_target);
    else // sort by distance to leader
    {
        MapCoord leader_loc = party->get_leader_location();
        neighbors = get_neighbor_tiles(bump_from, leader_loc);
    }

    for(uint32 dir=0; dir<8; dir++)
    {
        sint8 rel_x = get_wrapped_rel_dir(neighbors[dir].x,bump_from.x, bump_from.z);
        sint8 rel_y = get_wrapped_rel_dir(neighbors[dir].y,bump_from.y, bump_from.z);
        // Since this direction is blocked, it will only be at the end of the
        // sorted list.
        if(rel_x == to_member_x && rel_y == to_member_y)
        {
            // Use special push() that ignores actors, and reduces moves left.
            actor->push(push_actor, ACTOR_PUSH_HERE);
            return true;
        }
        else if(move_member(bumped_member_num, rel_x, rel_y))
        {
            // Reduce moves left so actor can't move (or get pushed) again.
            actor->set_moves_left(0);
            return true;
        }
    }
    return false;
}

/* "Try a move", only if target is contiguous. */
bool PartyPathFinder::move_member(uint32 member_num, sint16 relx, sint16 rely, bool ignore_position, bool can_bump, bool avoid_danger_tiles)
{
    /**Do not call with relx and rely set to 0.**/
    if(relx == 0 && rely == 0)
        return true;
    MapCoord member_loc = party->get_location(member_num);
    MapCoord target(member_loc);
    target = member_loc.abs_coords(relx, rely);
    Actor *actor = get_member(member_num).actor;
    ActorMoveFlags flags = ACTOR_IGNORE_MOVES;
    if(!avoid_danger_tiles)
    	flags = flags | ACTOR_IGNORE_DANGER;

    if(is_contiguous(member_num, target) || ignore_position)
    {
        if(actor->move(target.x, target.y, target.z, flags))
        {
            actor->set_direction(relx, rely);
            return true;
        }
        if(actor->get_error()->err == ACTOR_BLOCKED_BY_ACTOR)
        {
            Actor *blocking_actor = actor->get_error()->blocking_actor;
            sint8 blocking_member_num = -1;
            if(blocking_actor)
                blocking_member_num = party->get_member_num(blocking_actor);
            if(blocking_member_num < sint32(member_num))
                return false; // blocked by an actor not in the party
            if(bump_member(uint32(blocking_member_num), member_num)
               && actor->move(target.x, target.y, target.z, flags|ACTOR_IGNORE_MOVES))
            {
                actor->set_direction(relx, rely);
                return true;
            }
        }
    }
    return false; // target is not contiguous, or move is blocked
}

/* ---- [U6 orig] party_formation 0x26F03 (FUN_25d7_1193) ------------------------------------
 * The algorithm itself lives in pathfinder/U6Formation.h (header-only, shared with the standalone
 * harness tests/engine/u6_formation_harness.cpp that is compared against the Python model). This
 * file only binds it to nuvie's actors, map and movement points. */

/* [U6 orig] can_move_to 0x25D7F as seen from a party member during the formation update: terrain and
 * objects as usual (damaging tiles allowed, scored by the caller), then every actor on the square:
 * the leader blocks; another party member that is alive, awake, not paralysed and not swallowed by
 * a corpser is ignored (0x25D7F:145, global 3F002 is normally 1) - so followers may overlap; any
 * other actor blocks unless it can be walked over (small creatures). */
bool PartyPathFinder::u6_can_move_to(Actor *mover, Actor *leader, uint16 x, uint16 y, uint8 z)
{
    if(!mover->check_move(x, y, z, ACTOR_IGNORE_DANGER | ACTOR_IGNORE_OTHERS))
        return false;
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(uint16 i = 0; i < ACTORMANAGER_MAX_ACTORS; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(a == NULL || a == mover || a->get_obj_n() == 0)
            continue;
        MapCoord al = a->get_location();
        if(al.x != x || al.y != y || al.z != z)
            continue;
        if(a == leader)
            return false;
        if(a->is_in_party() && a->is_alive() && !a->is_sleeping() && !a->is_paralyzed()
           && !((U6Actor *)a)->get_corpser_flag())
            continue;
        if(a->can_be_passed(mover))
            continue;
        return false;
    }
    return true;
}

namespace {
struct NuvieFormationEnv : public U6Formation::Env
{
    PartyPathFinder *pf;
    std::vector<Actor *> actors; // same order as the members vector
    uint16 level;
    bool deduct_mpts;
    bool corpser_checks; // false for nuvie's cut-scene fall_in (no original counterpart)
    std::vector<sint8> saved_mpts;
    Map *map;
    Script *script;
    bool moved_any;
    bool abort = false;
    bool aborted() { return abort; }
    // plan 109i-42 §120: a hazard's Lua inside a move (or the corpser escape) can stop or reset the bridge - the formation
    // ends there (no facing, no movement points, no later member on a replaced world)
    U6ObjListBridge *bridge = NULL;
    unsigned gen0 = 0;
    bool active0 = false;
    bool lost() { return bridge->generation() != gen0 || (active0 && !bridge->active()); }

    bool can_move_to(int member, int16_t x, int16_t y)
    {
        return pf->u6_can_move_to(actors[member], actors[0], WRAPPED_COORD(x, level), WRAPPED_COORD(y, level), level);
    }
    bool is_damaging(int16_t x, int16_t y)
    {
        return map->is_damaging(WRAPPED_COORD(x, level), WRAPPED_COORD(y, level), level);
    }
    bool apply_move(int member, int dir, int16_t nx, int16_t ny)
    {
        // the original does not check the result of move_actor; nuvie's move can still refuse
        // (usecode passcode) - then the follower simply stays for this pass.
        // [U6 orig] 0x26F03:103-106: ds:17A3 = 1 and the facing 0x263D4 to the chosen direction follow the relocation
        // [U6 orig] whatever its result (plan 102a)
        Actor *m = actors[member];
        bool moved = m->move(WRAPPED_COORD(nx, level), WRAPPED_COORD(ny, level), level,
                             ACTOR_IGNORE_MOVES | ACTOR_IGNORE_DANGER | ACTOR_IGNORE_OTHERS);
        bridge->selftest_player_phase("formation-move-after");
        if(lost())
            { abort = true; return false; }
        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
            static_cast<U6Actor *>(m)->u6_face((sint8)dir, true);
        if(lost())
            { abort = true; return false; }
        else if(moved)
            m->set_direction(U6Formation::DIR_DX[dir], U6Formation::DIR_DY[dir]);
        if(!moved)
            return false;
        moved_any = true;
        return true;
    }
    /* [U6 orig] 0x26F03:50: same level -> FOLLOW -> corpser escape 0x26D19 (rand(1,30) < str_adj escapes,
     * otherwise damage rand(1,15) and mpts 0; Lua actor_corpser_regurgitation is the same roll) -> not
     * dead/asleep/paralysed (status & 0x16) -> not held (movement flags & 0x10). The movement points are
     * saved after this test, every pass (0x26F03:61), and restored in member_done. */
    bool eligible(int member, int pass, const U6Formation::Member &fm)
    {
        Actor *m = actors[member];
        if(m->get_location().z != level || m->get_worktype() != WORKTYPE_U6_IN_PARTY)
            return false;
        // plan 109i-34: a refused hit of the escape roll (actor_hit false) ends the formation here
        if(((U6Actor *)m)->get_corpser_flag() && corpser_checks && !script->call_actor_corpser_regurgitation(m))
            { abort = true; return false; }
        if(lost())
            { abort = true; return false; }
        if(!m->is_alive() || m->is_sleeping() || m->is_paralyzed() || ((U6Actor *)m)->get_corpser_flag())
            return false;
        saved_mpts[member] = m->get_moves_left();
        return true;
    }
    bool same_actor(int a, int b) { return actors[a] == actors[b]; }
    void member_done(int member, int pass)
    {
        Actor *m = actors[member];
        m->set_moves_left(saved_mpts[member]); // the move itself is free
        if(deduct_mpts)
            script->call_actor_subtract_movement_points(m, 5); // once per pass, modifiers in actor.lua
    }
};
}

/* [U6 orig] party_formation(teleport, leader) 0x26F03. Called by the original after every
 * successful player step (teleport = 0) and five times after a party teleport (teleport = 1, 0x185BE).
 * Participants: worktype FOLLOW (1), on the leader's level, alive, awake, not paralysed, not held by
 * a corpser. (The original also runs the corpser escape roll here, 0x26D19; nuvie does that in
 * actor.lua when time advances.) Movement points: the move itself is free (mpts restored), then
 * subtract_movement_pts(5) per pass (actor.lua keeps the horse / timer modifiers). */
bool PartyPathFinder::u6_follow(bool teleport, bool deduct_mpts, bool corpser_checks, Actor *anchor)
{
    // [U6 orig] 0x2787E passes the actor that stepped (roster[2C54], 2787E:123) as 0x26F03's anchor; other callers the leader
    sint8 leader_num = anchor ? party->get_member_num(anchor) : get_leader();
    u6_follow_refused = false;
    if(leader_num < 0)
        return false;
    Actor *leader = get_member(leader_num).actor;
    MapCoord ll = leader->get_location();
    // [U6 orig] 0x26F03:33-37: leaders with obj 0x178..0x19A (humans) or 0x16B (gargoyle) take the
    // [U6 orig] direction from the frame bits ((frame_n >> 1) & 6, the raw expression - nuvie's gargoyle has
    // [U6 orig] three frames per direction, so get_direction() would differ); other objects (a mounted Avatar,
    // [U6 orig] 0x1AF) use the last step direction (movement flags & 6). A 4-way code N0 E2 S4 W6.
    uint16 lobj = leader->get_obj_n();
    uint8 dir4;
    if((lobj >= 0x178 && lobj <= 0x19A) || lobj == 0x16B)
        dir4 = (leader->get_frame_n() >> 1) & 6;
    else
        dir4 = leader->get_u6_move_dir() & 6;

    NuvieFormationEnv env;
    env.pf = this;
    env.level = U6ObjListBridge::get()->movement_level(leader, ll.z);
    env.deduct_mpts = deduct_mpts;
    env.corpser_checks = corpser_checks;
    env.map = Game::get_game()->get_game_map();
    env.script = Game::get_game()->get_script();
    env.moved_any = false;
    env.bridge = U6ObjListBridge::get();
    env.gen0 = env.bridge->generation();
    env.active0 = env.bridge->active();

    std::vector<U6Formation::Member> members;
    U6Formation::Member lm = {(int16_t)ll.x, (int16_t)ll.y, leader->get_obj_n(), leader->get_frame_n(), true};
    members.push_back(lm);
    env.actors.push_back(leader);
    env.saved_mpts.push_back(leader->get_moves_left());
    for(uint32 p = 0; p < party->get_party_size(); p++)
    {
        Actor *m = get_member(p).actor;
        if(m == leader)
            continue;
        MapCoord mloc = m->get_location();
        U6Formation::Member fm;
        fm.x = (int16_t)mloc.x; fm.y = (int16_t)mloc.y;
        fm.obj_n = m->get_obj_n(); fm.frame_n = m->get_frame_n();
        fm.eligible = (mloc.z == env.level && m->get_worktype() == WORKTYPE_U6_IN_PARTY && m->is_alive()
                       && !m->is_sleeping() && !m->is_paralyzed() && !((U6Actor *)m)->get_corpser_flag());
        members.push_back(fm);
        env.actors.push_back(m);
        env.saved_mpts.push_back(m->get_moves_left());
    }

    U6Formation::run(members, dir4, teleport, env);
    u6_follow_refused = env.abort;
    if(env.abort && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST formation: a refused corpser escape hit ended the run\n");
    return env.moved_any && !env.abort;
}

/* Use a better pathfinder to search for the leader. */
void PartyPathFinder::seek_leader(uint32 p)
{
    Actor *actor = get_member(p).actor;
    MapCoord leader_loc = party->get_leader_location();
    ActorPathFinder *df = actor->get_pathfinder();
    if(!df)
    {
        df = new ActorPathFinder(actor, leader_loc);
        actor->set_pathfinder(df, new SeekPath);
    }
    else if(leader_moved()) // update target
        df->set_goal(leader_loc);
}

void PartyPathFinder::end_seek(uint32 p)
{
    get_member(p).actor->delete_pathfinder();
}
