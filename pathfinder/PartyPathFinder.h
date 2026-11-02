#include "Party.h"
#include "Map.h"

/* PartyPathFinder moves the entire party at once.
 * FIXME: Move to target if one square away and unblocked. Shamino isn't in the
 * correct square after moving through a doorway.
 * FIXME: Perhaps is_contiguous() should require everyone in front of a follower
 * to also be contiguous. If more than one followers are lost, they stay
 * together more than look for the leader.
 * FIXME: When walking along the wall, the last follower doesn't move up when
 * there is a closer free square. (it sometimes behaves the same way in U6)
 * FIXME: If a higher-number follower is closer to the leader than a lower-numbered
 * one, the one with higher priority bumps him out of the way, and he loses a
 * move. This causes him to become non-contiguous. Followers should NEVER be
 * moved to non-contiguous squares. Strangely, this only happens when moving in
 * certain directions. (disable SEEK mode to check)
 * FIXME: When changing directions, followers on opposite sides of the party
 * (perpendicular to the forward direction) shouldn't exchange positions until
 * the leader stops.
 *
 * [U6 orig] The FIXMEs above describe the heuristic follow_passA/B algorithm, which U6 no longer
 * [U6 orig] uses: Party::follow runs u6_follow(), a port of the original party_formation routine
 * [U6 orig] (game.exe 0x26F03, FUN_25d7_1193; see reverse/notes/party-follow.md, docs/plan/20).
 * [U6 orig] Original behaviour: two passes; pass 0 moves only followers that are not in contact
 * [U6 orig] with an earlier formation member, pass 1 also moves contiguous followers whose target
 * [U6 orig] lies ahead (dot product with the leader's facing > 0); each move picks the best of the
 * [U6 orig] 8 neighbours by score (contact +0x100, damaging tile 0x80, -manhattan distance to the
 * [U6 orig] formation target); followers pass through / may overlap each other (no bumping) and
 * [U6 orig] never move sideways; nothing happens when the leader passes a turn.
 */

#define AVOID_DAMAGE_TILES true

class PartyPathFinder
{
    Party *party; // friend
public:
    PartyPathFinder(Party *p);
    ~PartyPathFinder();

    bool follow_passA(uint32 p); // returns true if party member p moved
    bool follow_passB(uint32 p);
    bool u6_follow(bool teleport, bool deduct_mpts, bool corpser_checks = true, Actor *anchor = NULL); // original 0x26F03 formation (anchor NULL: the leader)
    bool u6_follow_refused = false; // plan 109i-34: the last u6_follow ended at a refused corpser escape hit
    void seek_leader(uint32 p);
    void end_seek(uint32 p);

    bool move_member(uint32 member_num, sint16 relx, sint16 rely, bool ignore_position=false, bool can_bump=true, bool avoid_danger_tiles=true);
    bool bump_member(uint32 bumped_member_num, uint32 member_num);

    bool is_seeking(uint32 member_num) { return(get_member(member_num).actor->get_pathfinder() != 0); }
    bool is_contiguous(uint32 member_num, MapCoord from);
    bool is_contiguous(uint32 member_num);
    bool is_behind_target(uint32 member_num);
    bool is_at_target(uint32 p);
    void get_target_dir(uint32 p, sint8 &rel_x, sint8 &rel_y);
    void get_forward_dir(sint8 &vec_x, sint8 &vec_y);
    void get_last_move(sint8 &vec_x, sint8 &vec_y);

protected:
public:
    bool u6_can_move_to(Actor *mover, Actor *leader, uint16 x, uint16 y, uint8 z); // 0x25D7F for a party member
protected:

    bool try_moving_to_leader(uint32 p, bool ignore_position);
    bool try_moving_forward(uint32 p);
    bool try_moving_to_target(uint32 p, bool avoid_damage_tiles=false);
    bool try_all_directions(uint32 p, MapCoord target_loc);
    bool try_moving_sideways(uint32 p);

    bool leader_moved_away(uint32 p);
    bool leader_moved_diagonally();
    bool leader_moved();

    std::vector<MapCoord> get_neighbor_tiles(MapCoord &center, MapCoord &target);

    // use party
    struct PartyMember get_member(uint32 p) { return(party->member[p]); }
    sint8 get_leader() { return(party->get_leader()); }
};
