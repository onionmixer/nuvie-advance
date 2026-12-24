#ifndef __U6Formation_h__
#define __U6Formation_h__
/* [U6 orig] Pure port of the Ultima VI party formation routine (game.exe 0x26F03, FUN_25d7_1193)
 * and its contact test (0x26DC6, FUN_25d7_1056). Header-only and free of engine types so the same
 * code runs inside nuvie (pathfinder/PartyPathFinder.cpp) and in the standalone harness
 * tests/engine/u6_formation_harness.cpp, which is compared against the Python model
 * tools/compare/u6_party_formation_sim.py. See reverse/notes/party-follow.md, docs/plan/20.
 *
 * Direction codes are the original ones: 0 N, 1 NE, 2 E, 3 SE, 4 S, 5 SW, 6 W, 7 NW.
 * Coordinates are raw (unwrapped) like the original's 16-bit arithmetic; the caller wraps when
 * it applies a move to the map. */
#include <stdint.h>
#include <stdlib.h>
#include <vector>

namespace U6Formation {

static const int8_t DIR_DX[8] = {0, 1, 1, 1, 0, -1, -1, -1};          // ds:1A2
static const int8_t DIR_DY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};          // ds:1AA
// ds:17B8 (sideways, + = right when facing N) and, 11 bytes on, ds:17C3 (+ = behind): plan 112t: a slot past the tenth (a party made larger)
// reads on in the data segment (0x26F03 tests nothing)
static const int8_t FORM_DS[11 + 64] = {
	0, -1, 1, 0, -2, 2, -1, 1, -3, 3, 0, 0, 1, 1, 2, 2, 2, 3, 3, 3, 3, 1, 8, 32, 16,
	24, 26, 10, 34, 18, 20, 28, 12, 36, 38, 22, 30, 14, 32, 16, -128, 64, 114, 24, 121, 24, -127, 24, -119, 24,
	-113, 24, -104, 24, -98, 24, -89, 24, -85, 24, -77, 24, -69, 24, -59, 24, -45, 24, -35, 24, -24, 24, -12, 24, 1 };
// plan 113k: further on (64 participants and more) the bytes of GAME.EXE, which the bridge hands over
inline int (*&form_past())(int) { static int (*f)(int) = NULL; return f; }
static inline int form_byte(int i) { return i < (int)sizeof(FORM_DS) ? FORM_DS[i] : form_past() ? (int8_t)form_past()(i) : 0; }
static inline int form_side(int i) { return form_byte(i); }
static inline int form_back(int i) { return form_byte(11 + i); }
static const uint16_t OBJ_MOUSE = 0x162;
static const uint16_t OBJ_HORSE_WITH_RIDER = 0x1AF;

struct Member
{
    int16_t x, y;
    uint16_t obj_n;
    uint8_t frame_n;
    bool eligible; // worktype FOLLOW, same level, alive, awake, not paralysed, not held by a corpser
};

struct Move
{
    int member;   // index into the members vector
    int pass;     // 0 or 1
    int dir;      // original direction code
    int16_t nx, ny;
};

/* Callbacks into the world. member indices refer to the members vector handed to run(). */
struct Env
{
    virtual ~Env() {}
    virtual bool can_move_to(int member, int16_t x, int16_t y) = 0; // 0x25D7F for a party member (damaging allowed)
    virtual bool is_damaging(int16_t x, int16_t y) = 0;             // tileflag1 bit 3 of the map tile or an object there
    virtual bool apply_move(int member, int dir, int16_t nx, int16_t ny) = 0; // perform it; false if refused
    virtual void member_done(int member, int pass) = 0;              // mpts restore + subtract_movement_pts(5)
    /* [U6 orig] participation test, asked once per member per pass in the original order (0x26F03:50:
     * same level, FOLLOW, corpser escape roll 0x26D19, then dead/asleep/paralysed/held). The engine
     * saves the member's movement points here for member_done. Default: the static flag. */
    virtual bool eligible(int member, int pass, const Member &m) { return m.eligible; }
    /* [U6 orig] plan 107c-2: the original reads every square and word from the records each time; a caller whose
     * apply_move can change more than the square (a horse's facing moves its head) refreshes the member here. */
    virtual void refresh(int member, Member &m) { (void)member; (void)m; }
    /* plan 109 §373: two members are the same actor (a member twice in the roster, 0x1EF66) - the original reads the
     * actor's square afresh (ds:6828), so a move updates every copy */
    virtual bool same_actor(int a, int b) { (void)a; (void)b; return false; }
    /* plan 109i-34: nuvie's shadow refused a step of the participation test (the corpser escape's hit) - the run
     * ends there, before the member's member_done and every later member or pass (no original counterpart) */
    virtual bool aborted() { return false; }
    /* plan 109i-42 §68: the original's roster cursor (0x26FA9 / 0x26FB4 / 0x2720A: every pass walks roster[idx] for
     * idx < ds:8E50, both read afresh each turn). A member's death in a relocation (0x271DD's 0x1B578 -> 0x12F9B ->
     * 0x2C4F1 compaction) shifts the roster under the cursor. skip: the member at this place in the snapshot is not
     * roster[idx] now (it died, or the shift passed over it) - not visited; visit: it is, at participant slot `slot`
     * (ds:EBD5's index, written before the tests at 0x26FBE). Defaults: the snapshot order (nuvie's own formations). */
    virtual void pass_begin(int pass) { (void)pass; }
    virtual bool skip(int member, int slot) { (void)member; (void)slot; return false; }
    virtual void visit(int member, int slot) { (void)member; (void)slot; }
    virtual void pass_done(int pass, int slot) { (void)pass; (void)slot; }
};

/* Formation target of participant idx (0x26F03:44-47). */
inline void target(const Member &leader, uint8_t dir4, int idx, int16_t &tx, int16_t &ty)
{
    int16_t dx = DIR_DX[dir4 & 7], dy = DIR_DY[dir4 & 7];
    tx = (int16_t)(leader.x - dx * form_back(idx) - dy * form_side(idx));
    ty = (int16_t)(leader.y + dx * form_side(idx) - dy * form_back(idx));
}

/* 0x26DC6: lst[0..idx-1] are the earlier participants (leader first), lst[idx] the member tested.
 * 0 = exact overlap with an earlier participant (mice excepted on either side) or no contact,
 * 1 = within |dx|<2,|dy|<2 of one. Horse with rider: second body square at (horse - facing vector). */
inline int contact(const std::vector<Member> &members, const std::vector<int> &lst, int idx, int16_t x, int16_t y)
{
    bool self_not_mouse = members[lst[idx]].obj_n != OBJ_MOUSE;
    int res = 0;
    for(int q = 0; q < idx; q++)
    {
        const Member &m = members[lst[q]];
        int16_t ddx = (int16_t)(m.x - x), ddy = (int16_t)(m.y - y);
        bool m_not_mouse = m.obj_n != OBJ_MOUSE;
        if(ddx == 0 && ddy == 0 && m_not_mouse && self_not_mouse)
            return 0;
        if(ddx > -2 && ddx < 2 && ddy > -2 && ddy < 2)
            res = 1;
        if(m.obj_n == OBJ_HORSE_WITH_RIDER)
        {
            uint8_t fd = m.frame_n & 6; // (objword >> 10) & 6
            int16_t hx = DIR_DX[fd], hy = DIR_DY[fd];
            if(ddx == hx && ddy == hy && m_not_mouse && self_not_mouse)
                return 0;
            if(ddx - hx > -2 && ddx - hx < 2 && ddy - hy > -2 && ddy - hy < 2)
                res = 1;
        }
    }
    return res;
}

/* party_formation(teleport, leader). members[0] is the leader, members[1..] the followers in roster
 * order. Positions are updated in place as moves are applied (the original moves the actor at once,
 * so later participants see the new square). Returns the moves made. */
inline std::vector<Move> run(std::vector<Member> &members, uint8_t dir4, bool teleport, Env &env)
{
    std::vector<Move> moves;
    if(members.empty())
        return moves;
    dir4 &= 6;
    for(int pass = 0; pass < 2; pass++)
    {
        std::vector<int> lst;
        lst.push_back(0);
        env.pass_begin(pass);
        for(int p = 1; p < (int)members.size(); p++)
        {
            Member &m = members[p];
            int idx = (int)lst.size();
            if(env.skip(p, idx))
                continue;
            env.visit(p, idx);
            int16_t tx, ty;
            target(members[0], dir4, idx, tx, ty);
            bool in = env.eligible(p, pass, m);
            if(env.aborted())
                return moves;
            if(!in)
                continue;
            lst.push_back(p);
            int at = contact(members, lst, idx, m.x, m.y);
            int32_t dot = (int32_t)(tx - m.x) * DIR_DX[dir4] + (int32_t)(ty - m.y) * DIR_DY[dir4];
            bool do_move = (at == 0)
                           || (pass == 1 && ((teleport && (tx != m.x || ty != m.y))
                                             || (!teleport && dot > 0)));
            if(do_move)
            {
                int best = -1, best_score = 0;
                for(int d = 0; d < 8; d++)
                {
                    int16_t nx = (int16_t)(m.x + DIR_DX[d]), ny = (int16_t)(m.y + DIR_DY[d]);
                    if(!env.can_move_to(p, nx, ny))
                        continue;
                    int score;
                    if(!env.is_damaging(nx, ny))
                        score = 0x100;
                    else
                    {
                        if(at != 0)
                            continue; // a follower in contact never steps onto a damaging square
                        score = 0x80;
                    }
                    if(contact(members, lst, idx, nx, ny) == 0)
                    {
                        if(at != 0)
                            score = 0; // never break contact
                    }
                    else
                        score += 0x100;
                    score -= abs(nx - tx) + abs(ny - ty);
                    if(score > best_score) // strict: ties keep the first direction (N first, clockwise)
                    {
                        best = d;
                        best_score = score;
                    }
                }
                if(best >= 0)
                {
                    int16_t nx = (int16_t)(m.x + DIR_DX[best]), ny = (int16_t)(m.y + DIR_DY[best]);
                    bool applied = env.apply_move(p, best, nx, ny);
                    if(env.aborted())             // plan 109i-42 §120: nothing after a stop / reset inside the move
                        return moves;
                    if(applied)
                    {
                        m.x = nx; m.y = ny;
                        env.refresh(p, m);
                        for(int q = 0; q < (int)members.size(); q++)   // (§373: the other roster copies of this actor)
                            if(q != p && env.same_actor(p, q))
                                { members[q].x = m.x; members[q].y = m.y; members[q].obj_n = m.obj_n; members[q].frame_n = m.frame_n; }
                        Move mv = {p, pass, best, nx, ny};
                        moves.push_back(mv);
                    }
                }
            }
            env.member_done(p, pass);
        }
        env.pass_done(pass, (int)lst.size());
    }
    return moves;
}

} // namespace U6Formation
#endif
