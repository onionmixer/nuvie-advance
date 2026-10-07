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
 * Tables from game.exe (ds=0x3D85): direction vectors ds:1A2/1AA (0 N,1 NE,2 E,3 SE,4 S,5 SW,6 W,7 NW),
 * formation offsets per participant index ds:17B8 (sideways, + = right when facing north) and
 * ds:17C3 (behind). Target = leader rotated by the leader's 4-way facing:
 *   tx = lx - dx*BACK[idx] - dy*SIDE[idx];  ty = ly + dx*SIDE[idx] - dy*BACK[idx]  (0x26F03:44-47)
 * idx counts only participating followers (roster order), so a sleeping member in front does not
 * leave a hole. For a party of 3..8 this equals nuvie's PARTY_FORM_STANDARD table. */
static const sint8 u6_form_side[11] = {0, -1, 1, 0, -2, 2, -1, 1, -3, 3, 0}; // ds:17B8
static const sint8 u6_form_back[11] = {0, 1, 1, 2, 2, 2, 3, 3, 3, 3, 1};     // ds:17C3
static const sint8 u6_dir_dx[8] = {0, 1, 1, 1, 0, -1, -1, -1};                // ds:1A2
static const sint8 u6_dir_dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};                // ds:1AA

MapCoord PartyPathFinder::u6_formation_target(Actor *leader, uint8 dir4, uint8 idx)
{
    if(idx > 10)
        idx = 10;
    MapCoord ll = leader->get_location();
    sint16 dx = u6_dir_dx[dir4 & 7], dy = u6_dir_dy[dir4 & 7];
    sint16 tx = (sint16)ll.x - dx * u6_form_back[idx] - dy * u6_form_side[idx];
    sint16 ty = (sint16)ll.y + dx * u6_form_side[idx] - dy * u6_form_back[idx];
    return MapCoord(WRAPPED_COORD(tx, ll.z), WRAPPED_COORD(ty, ll.z), ll.z);
}

/* [U6 orig] formation_contact 0x26DC6 (FUN_25d7_1056): lst[0..idx-1] are the leader and the earlier
 * participants. Returns 0 if (x,y) exactly overlaps one of them (mice excepted on either side) or
 * touches none of them, 1 if it is within |dx|<2,|dy|<2 of one. A horse with rider also counts the
 * square at (horse - facing vector) as its body. Exact overlap wins over any contact found before. */
int PartyPathFinder::u6_formation_contact(std::vector<Actor *> &lst, uint8 idx, uint16 x, uint16 y)
{
    bool self_not_mouse = (lst[idx]->get_obj_n() != OBJ_U6_MOUSE);
    int res = 0;
    for(uint8 q = 0; q < idx; q++)
    {
        Actor *m = lst[q];
        MapCoord ml = m->get_location();
        sint16 ddx = (sint16)ml.x - (sint16)x, ddy = (sint16)ml.y - (sint16)y;
        bool m_not_mouse = (m->get_obj_n() != OBJ_U6_MOUSE);
        if(ddx == 0 && ddy == 0 && m_not_mouse && self_not_mouse)
            return 0;
        if(ddx > -2 && ddx < 2 && ddy > -2 && ddy < 2)
            res = 1;
        if(m->get_obj_n() == OBJ_U6_HORSE_WITH_RIDER)
        {
            uint8 fd = m->get_frame_n() & 6; // (objword >> 10) & 6
            sint16 hx = u6_dir_dx[fd], hy = u6_dir_dy[fd];
            if(ddx == hx && ddy == hy && m_not_mouse && self_not_mouse)
                return 0;
            if(ddx - hx > -2 && ddx - hx < 2 && ddy - hy > -2 && ddy - hy < 2)
                res = 1;
        }
    }
    return res;
}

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

/* [U6 orig] party_formation(teleport, leader) 0x26F03. Called by the original after every
 * successful player step (teleport = 0) and five times after a party teleport (teleport = 1, 0x185BE).
 * Participants: worktype FOLLOW (1), on the leader's level, alive, awake, not paralysed, not held by
 * a corpser. (The original also runs the corpser escape roll here, 0x26D19; nuvie does that in
 * actor.lua when time advances.) Movement points: the move itself is free (mpts restored), then
 * subtract_movement_pts(5) per pass (actor.lua keeps the horse / timer modifiers). */
bool PartyPathFinder::u6_follow(bool teleport, bool deduct_mpts)
{
    sint8 leader_num = get_leader();
    if(leader_num < 0)
        return false;
    Actor *leader = get_member(leader_num).actor;
    uint8 level = leader->get_location().z;
    // [U6 orig] human leaders take the direction from the facing frame ((frame>>1)&6 = facing*2);
    // other objects use the last move direction & 6. Either way a 4-way direction code N0 E2 S4 W6.
    sint8 odir = get_original_dir_code(leader->get_direction());
    uint8 dir4 = (odir < 0) ? 0 : ((uint8)odir & 6);
    Map *map = Game::get_game()->get_game_map();
    Script *script = Game::get_game()->get_script();
    bool moved_any = false;

    for(int pass = 0; pass < 2; pass++)
    {
        std::vector<Actor *> lst;
        lst.push_back(leader);
        for(uint32 p = 0; p < party->get_party_size(); p++)
        {
            Actor *m = get_member(p).actor;
            if(m == leader)
                continue;
            uint8 idx = (uint8)lst.size();
            MapCoord tgt = u6_formation_target(leader, dir4, idx);
            MapCoord ml = m->get_location();
            if(ml.z != level || m->get_worktype() != WORKTYPE_U6_IN_PARTY || !m->is_alive()
               || m->is_sleeping() || m->is_paralyzed() || ((U6Actor *)m)->get_corpser_flag())
                continue;
            lst.push_back(m);
            sint8 saved_mpts = m->get_moves_left();
            int at = u6_formation_contact(lst, idx, ml.x, ml.y);
            sint32 dot = (sint32)((sint16)tgt.x - (sint16)ml.x) * u6_dir_dx[dir4]
                       + (sint32)((sint16)tgt.y - (sint16)ml.y) * u6_dir_dy[dir4];
            bool do_move = (at == 0)
                           || (pass == 1 && ((teleport && (tgt.x != ml.x || tgt.y != ml.y))
                                             || (!teleport && dot > 0)));
            if(do_move)
            {
                int best = -1, best_score = 0;
                for(int d = 0; d < 8; d++)
                {
                    uint16 nx = WRAPPED_COORD((sint16)ml.x + u6_dir_dx[d], level);
                    uint16 ny = WRAPPED_COORD((sint16)ml.y + u6_dir_dy[d], level);
                    if(!u6_can_move_to(m, leader, nx, ny, level))
                        continue;
                    int score;
                    if(!map->is_damaging(nx, ny, level))
                        score = 0x100;
                    else
                    {
                        if(at != 0)
                            continue; // a follower in contact never steps onto a damaging square
                        score = 0x80;
                    }
                    if(u6_formation_contact(lst, idx, nx, ny) == 0)
                    {
                        if(at != 0)
                            score = 0; // never break contact
                    }
                    else
                        score += 0x100;
                    score -= abs((sint16)nx - (sint16)tgt.x) + abs((sint16)ny - (sint16)tgt.y);
                    if(score > best_score) // strictly greater: ties keep the first direction (N first, clockwise)
                    {
                        best = d;
                        best_score = score;
                    }
                }
                if(best >= 0)
                {
                    uint16 nx = WRAPPED_COORD((sint16)ml.x + u6_dir_dx[best], level);
                    uint16 ny = WRAPPED_COORD((sint16)ml.y + u6_dir_dy[best], level);
                    // the original does not check the result of move_actor; nuvie's move can still refuse
                    // (usecode passcode) - then the follower simply stays for this pass.
                    if(m->move(nx, ny, level, ACTOR_IGNORE_MOVES | ACTOR_IGNORE_DANGER | ACTOR_IGNORE_OTHERS))
                    {
                        m->set_direction(u6_dir_dx[best], u6_dir_dy[best]);
                        moved_any = true;
                    }
                }
            }
            m->set_moves_left(saved_mpts);
            if(deduct_mpts)
                script->call_actor_subtract_movement_points(m, 5);
        }
    }
    return moved_any;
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
