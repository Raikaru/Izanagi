//! Veteran (party policy 10): an experienced Persona 4 player's turn, scored from the copied observation only.
//!
//! What it may know, and where each fact comes from (every one is something a player sees or has learned):
//!  - the party's HP/SP/ailments/buff ranks and Persona menu (stats, skills, the affinity panel);
//!  - enemy KO/Down/Technical icons, buff ranks and the public Charge state;
//!  - outcomes it has watched: WEAK / absorbed / nulled hits, which enemy healed, what each heal restored, the elements of the
//!    moves an enemy announced, how hard enemy hits (and charged bursts) landed on each member, who guarded;
//!  - boss encounters only (`is_boss`, which the presentation tells a player): the boss GUIDE table below, which is guide-level
//!    knowledge of a published walkthrough (the PS2 boss FAQ and the expert speedrun notes cited in the wiki) and is labelled as such.
//! It never reads an enemy's HP, hidden affinity table, AI script or the random stream; the observation has no field for them.
//! Free Persona changes (the command panel reopens) are scored together with the skills of the Persona they would bring.
const std = @import("std");
const c = @import("c_bindings");
const Observation = c.struct_bsim_observation;
const Unit = c.struct_bsim_unit_observation;
const Candidate = c.struct_bsim_candidate_observation;
const Persona = c.struct_bsim_persona_observation;
const Choice = c.struct_bsim_choice;

// enum bsim_reason (expert.h)
const R_NONE: u16 = 0;
const R_REVIVE: u16 = 1;
const R_HEAL: u16 = 2;
const R_GUARD: u16 = 3;
const R_WEAKNESS: u16 = 4;
const R_DEBUFF: u16 = 5;
const R_BUFF: u16 = 6;
const R_PRIORITY: u16 = 7;
const R_PERSONA: u16 = 8;
const R_ATTACK: u16 = 9;
const R_SP: u16 = 10;
const R_CURE: u16 = 11;
const R_EXPLORE: u16 = 12;
const R_TECHNICAL: u16 = 13;
const R_ALLOUT: u16 = 14;

const AFF_NULL: u32 = 0x01000000;
const AFF_REPEL: u32 = 0x02000000;
const AFF_DRAIN: u32 = 0x04000000;
const AFF_WEAK: u32 = 0x08000000;
const AFF_RESIST: u32 = 0x10000000;

const KO: u32 = 0x80000;
const DOWN: u32 = 0x100000;

/// Boss GUIDE: what a published walkthrough tells a player before the fight (elements the boss and its adds attack with,
/// weaknesses, and who to kill first). Bit n = retail element n (0 phys, 1 fire, 2 ice, 3 elec, 4 wind). Sources: PS2 boss guide
/// (GameFAQs 55505) and the expert speedrun route notes (Shadow Yukiko: Rakunda first, Prince is weak to Ice and heals her;
/// Shadow Kanji: guard his Power Charge, switch to an Elec-resistant Persona for Fanatical Spark; Avenger Knight: physical).
/// Observed outcomes always override these; an enemy that is not listed is judged from what it shows.
/// burst: the share of a member's max HP (percent) the boss's big hit takes when it lands unguarded, as the guides and the traces agree on it.
const Guide = struct { id: u16, weak: u8, elems: u8, kill_first: bool, fear_combo: bool = false, burst: u8 = 0, resist: u8 = 0 };
const GUIDE = [_]Guide{
    .{ .id = 258, .weak = 0, .elems = 0b00011, .kill_first = false, .fear_combo = true, .burst = 45 }, // Shadow Yukiko: Fire magic (Agi, Burn to Ashes), fangs; Shivering Rondo hits a Fearful member (Terror Voice)
    .{ .id = 269, .weak = 0b00100, .elems = 0b00001, .kill_first = true }, // Charming Prince: weak to Ice, heals her (Diarama)
    .{ .id = 310, .weak = 0, .elems = 0b00001, .kill_first = false, .burst = 50, .resist = 0b00001 }, // Avenger Knight: Skewer, Gale Slash after Power Charge; armoured: physical skills barely scratch him, so spells do the work
    .{ .id = 259, .weak = 0, .elems = 0b01001, .kill_first = false, .burst = 50 }, // Shadow Kanji: Power Charge strikes, Fanatical Spark (Elec)
    .{ .id = 272, .weak = 0, .elems = 0b00010, .kill_first = true }, // Nice Guy: supports Kanji; take it out early
    .{ .id = 273, .weak = 0, .elems = 0b00001, .kill_first = false }, // Tough Guy
};
fn guideOf(id: u16) ?Guide {
    for (GUIDE) |g| {
        if (g.id == id) return g;
    }
    return null;
}

fn percent(n: u32, d: u32) u32 {
    return if (d == 0) 0 else if (n >= d) 100 else n * 100 / d;
}
fn permille(n: u32, d: u32) i64 {
    return if (d == 0) 0 else if (n >= d) 1000 else @divTrunc(@as(i64, n) * 1000, @as(i64, d));
}
fn bit(index: usize) u16 {
    return @as(u16, 1) << @as(u4, @intCast(index));
}
fn elementBit(element: i16) u32 {
    return @as(u32, 1) << @as(u5, @intCast(element));
}
fn damaging(e: u8) bool {
    return e == 1 or e == 4 or e == 8 or e == 10 or e == 12 or e == 13 or e == 14;
}
fn healing(e: u8) bool {
    return e == 2 or e == 5 or e == 7 or e == 9 or e == 11 or e == 15;
}

const Ctx = struct {
    o: *const Observation,
    actor: *const Unit,
    boss: bool,
    /// The boss GUIDE (and the party guide) is in play: a boss fight, and not a first attempt (options.first_attempt: no walkthrough read).
    guide: bool,
    long_fight: bool,
    charged_any: bool,
    enemies_alive: u32,
    threat: u32,
    /// The elements the visible Charge will go off with: Power Charge is physical, Mind Charge is magic, the rest of the enemy's kit is not it.
    burst_threat: u32,
    healer_alive: bool,
    /// A boss whose guide says Fear is the setup for its big single hit (Shadow Yukiko: Terror Voice, then Shivering Rondo on the Fearful).
    fear_combo: bool,
    /// The largest guide burst of a boss still standing (percent of a member's max HP); 0 when none is listed.
    guide_burst: u32,
    sp_pct: u32,
    reserve: u32,
    allout_pending: bool,
    /// Damage per point of skill power this member watched each element do (permille); 0 until one of that element has been cast.
    elem_rate: [32]i64,
};

fn partyUnit(u: *const Unit) bool {
    return u.side == 0 and u.native_id >= 1 and u.native_id <= 10;
}
fn enemyAlive(u: *const Unit) bool {
    return u.side == 1 and u.status & KO == 0;
}
/// The elements (bit n = retail element n) this member's Status menu marks with `flags`.
fn affMask(aff: [8]u32, flags: u32) u32 {
    var m: u32 = 0;
    var e: u5 = 0;
    while (e < 8) : (e += 1) {
        if (aff[e] & flags != 0) m |= @as(u32, 1) << e;
    }
    return m;
}
/// Party GUIDE: what the Status menu and the walkthroughs already tell a player about a member ("protect Chie from Agi and Burn to
/// Ashes": Chie is weak to Fire; the first Agi on her shows it in the trace too). Hits that showed WEAK are added from memory by the policy.
fn partyGuideWeak(id: u16) u32 {
    return if (id == 3) 0b00010 else 0;
}
fn activeThreat(ctx: *const Ctx) u32 {
    return if (ctx.charged_any and ctx.burst_threat != 0) ctx.burst_threat else ctx.threat;
}
fn weakToThreat(ctx: *const Ctx, u: *const Unit) bool {
    return activeThreat(ctx) & (affMask(u.aff, AFF_WEAK) | if (ctx.guide) partyGuideWeak(u.native_id) else 0) != 0;
}
fn estBurst(ctx: *const Ctx, u: *const Unit) u32 {
    // A hit already watched is the best guide, with a cushion for a member the element knocks over (the last one may have been guarded).
    if (u.burst != 0) return if (weakToThreat(ctx, u)) @as(u32, u.burst) * 14 / 10 else u.burst;
    // A charged hit is the big one: before one has been seen, a boss's is taken as three fifths of a member's health, another enemy's as two fifths.
    const pct: u32 = if (ctx.boss) 60 else 40;
    var burst = @as(u32, u.max_hp) * pct / 100;
    // Before any burst has been seen, the Status menu says how it will land: weak members take half again, immune ones almost nothing.
    if (activeThreat(ctx) != 0) {
        const t = activeThreat(ctx) & ~@as(u32, 0x20);
        if (weakToThreat(ctx, u)) {
            burst = burst * 17 / 10;
        } else if (t & ~affMask(u.aff, AFF_NULL | AFF_REPEL | AFF_DRAIN) == 0) {
            burst = burst / 10;
        } else if (t & ~affMask(u.aff, AFF_NULL | AFF_REPEL | AFF_DRAIN | AFF_RESIST) == 0) {
            burst = burst / 2;
        }
    }
    return burst;
}
/// HP share (per mille) at or under which this member wants healing: the protagonist's death ends the battle, so he is kept higher.
fn healThreshold(ctx: *const Ctx, u: *const Unit) i64 {
    var thr: i64 = if (u.native_id == 1) 620 else 450;
    if (u.hit_max != 0) {
        const hit = permille(@as(u32, u.hit_max) * 115 / 100, u.max_hp);
        if (hit > thr) thr = hit;
    }
    if (ctx.charged_any) {
        const burst = permille(estBurst(ctx, u), u.max_hp) + 100;
        if (burst > thr) thr = burst;
    }
    if (weakToThreat(ctx, u)) thr += 250; // a member the enemy's element knocks over needs a bigger cushion
    return if (thr > 900) 900 else thr;
}
fn healAmount(cand: *const Candidate, u: *const Unit) u32 {
    if (cand.learned != 0) return cand.learned;
    const power: u32 = if (cand.power > 0) @intCast(cand.power) else 0;
    return switch (cand.hp_effect) {
        5 => power,
        11 => @as(u32, u.max_hp) * power / 100,
        else => power * 11 / 10 + 2,
    };
}
fn weakOf(ctx: *const Ctx, u: *const Unit) u32 {
    var w = u.weak;
    if (ctx.guide) {
        if (guideOf(u.native_id)) |g| w |= g.weak;
    }
    return w;
}
fn priorityTarget(ctx: *const Ctx, u: *const Unit) bool {
    if (ctx.guide) {
        if (guideOf(u.native_id)) |g| {
            if (g.kill_first) return true;
        }
    }
    var i: usize = 0;
    while (i < ctx.o.healer_count) : (i += 1) {
        if (u.unit_uid == ctx.o.healer_uid[i]) return true;
    }
    return false;
}

/// One buff/debuff bit: rank slot k = bit / 2 (0 attack, 1 magic, 2 accuracy, 3 defense, 4 evasion); an even bit raises, an odd bit lowers.
fn rankSlot(b: u5) usize {
    return @intCast(b / 2);
}

const Part = struct { value: i64 = 0, reason: u16 = R_NONE, best: i64 = 0 };
fn add(p: *Part, amount: i64, reason: u16) void {
    p.value += amount;
    if (amount > p.best) {
        p.best = amount;
        p.reason = reason;
    }
}

/// What this candidate is worth against one enemy (side 1) unit.
fn enemyValue(ctx: *const Ctx, cand: *const Candidate, ci: usize, u: *const Unit, ti: usize, p: *Part) void {
    _ = ci;
    const o = ctx.o;
    // Technical window: an ailment to land, and the element that pairs with an ailment it already shows.
    var technical: i64 = 0;
    const ailments: u32 = if (cand.status_mode == 1) cand.status_mask & 0x1e else 0;
    if (ailments != 0 and u.status & ailments == 0) {
        // An ailment seen landing is worth another try, but not forever: two casts that did not stick end the window.
        if (u.vulnerable & ailments != 0) technical += (if (u.probed2 & ailments != 0) @as(i64, 300) else 2600) else if (u.probed2 & ailments == 0) technical += 500;
    }
    const paired = [_]u32{ 0, 2, 4, 8, 16 };
    if (damaging(cand.hp_effect) and cand.element >= 1 and cand.element <= 4 and
        u.status & paired[@intCast(cand.element)] != 0 and weakOf(ctx, u) & elementBit(cand.element) == 0) technical += 1500;
    if (technical != 0) add(p, technical, R_TECHNICAL);
    if (damaging(cand.hp_effect)) {
        const power: i64 = if (cand.power > 0) cand.power else 0;
        // The damage number a player saw this member's last cast of the skill do (a weakness hit counted at two thirds) outranks the skill's rating.
        // What this skill is expected to do: the number seen, else the element's rate (a player who watched a physical hit do 3 does not expect more of another one).
        var seen: i64 = cand.learned;
        if (seen == 0 and power > 0 and cand.element >= 0 and cand.element < 32) seen = @divTrunc(ctx.elem_rate[@intCast(cand.element)] * power, 1000);
        var base: i64 = if (seen != 0) @min(@as(i64, 300) + 7 * seen, 2500) else 400 + 6 * power;
        // The guide names the elements a boss shrugs off: a skill of that element is not worth a turn while any other attack is.
        if (ctx.guide and cand.element >= 0 and cand.element < 8) {
            if (guideOf(u.native_id)) |g| {
                if ((g.resist & (@as(u8, 1) << @as(u3, @intCast(cand.element)))) != 0) base = @min(base, 150);
            }
        }
        var mult: i64 = 1000;
        var reason: u16 = R_ATTACK;
        var knock: i64 = 0;
        if (cand.element >= 0 and cand.element < 32) {
            const mask = elementBit(cand.element);
            if (weakOf(ctx, u) & mask != 0) {
                if (u.down == 0) {
                    mult = 1800;
                    knock = 900; // a knock-down is another action for the party (One More)
                    reason = R_WEAKNESS;
                    // The last standing enemy goes down: the All-Out Attack.
                    if (ctx.allout_pending) {
                        knock += 2500;
                        reason = R_ALLOUT;
                    }
                }
            } else if (u.bad & mask != 0) {
                add(p, -base, R_NONE);
                return;
            } else if (u.tried & mask == 0) {
                knock = 120; // learn the element once
                reason = R_EXPLORE;
            }
        }
        var v = @divTrunc(base * mult, 1000) + knock;
        if (priorityTarget(ctx, u)) {
            v = v * 2;
            if (reason == R_ATTACK) reason = R_PRIORITY;
        } else if (ctx.healer_alive) {
            v = @divTrunc(v * 55, 100); // hurting the boss while its healer stands is wasted: it is healed back
        }
        if (u.unit_uid == o.focus_uid) v += @divTrunc(v * 15, 100);
        add(p, v, reason);
        return;
    }
    // Debuffs on an enemy.
    if (cand.buff_mask != 0 and cand.held_targets & bit(ti) == 0) {
        var v: i64 = 0;
        var b: u5 = 0;
        while (b < 10) : (b += 1) {
            if (cand.buff_mask & (@as(u32, 1) << b) == 0) continue;
            const k = rankSlot(b);
            if (b % 2 == 0) {
                v -= 2000; // never raise an enemy
            } else if (u.buffs[k] > -1 and ctx.long_fight) {
                v += switch (k) {
                    3 => @as(i64, 1500), // Rakunda: everyone hits harder for the next turns
                    0, 1 => @as(i64, 700), // Tarunda / Matarunda: the burst and the swings shrink
                    else => @as(i64, 120),
                };
            }
        }
        if (v != 0) add(p, v, R_DEBUFF);
        return;
    }
    // Dekaja: strips the enemy's raised ranks.
    if (cand.buff_mask & 0x1000 != 0) {
        var v: i64 = 0;
        for (u.buffs, 0..) |r, k| {
            if (r <= 0) continue;
            v += switch (k) {
                0, 1, 3 => @as(i64, 350),
                else => @as(i64, 100),
            };
        }
        if (v != 0) add(p, v, R_BUFF);
    }
}

/// What clearing this ally's lowered ranks is worth: a lowered defense is dangerous, lowered attack costs a fifth of his damage for three turns.
fn loweredRanks(u: *const Unit) i64 {
    var v: i64 = 0;
    for (u.buffs, 0..) |r, k| {
        if (r >= 0) continue;
        v += switch (k) {
            3 => @as(i64, 300),
            0, 1 => @as(i64, 170),
            else => @as(i64, 40),
        };
    }
    return v;
}

/// What this candidate is worth for one party unit.
fn partyValue(ctx: *const Ctx, cand: *const Candidate, u: *const Unit, ti: usize, p: *Part) void {
    if (!partyUnit(u)) return;
    if (damaging(cand.hp_effect)) {
        add(p, -20000, R_NONE);
        return;
    }
    const removes = cand.status_mode == 2;
    if (u.hp == 0) {
        if (removes and cand.status_mask & KO != 0) {
            // A fallen ally is a lost action every round, and he cannot be guarded or healed.
            add(p, if (u.native_id == 1) 9000 else 3600, R_REVIVE);
        }
        return;
    }
    if (healing(cand.hp_effect)) {
        const amount = healAmount(cand, u);
        const missing: u32 = if (u.max_hp > u.hp) @as(u32, u.max_hp) - u.hp else 0;
        const useful: u32 = if (amount < missing) amount else missing;
        const hp_pm = permille(u.hp, u.max_hp);
        const thr = healThreshold(ctx, u);
        var v: i64 = 0;
        if (hp_pm <= thr) {
            v = @divTrunc(@as(i64, useful) * 3000, @max(@as(i64, u.max_hp), 1));
            var hit: u32 = if (u.hit_max != 0) u.hit_max else @as(u32, u.max_hp) / 4;
            if (weakToThreat(ctx, u)) hit = hit * 14 / 10;
            // The guide says how hard the boss's big hit lands: a member under it is one hit from the floor even with no Charge up.
            if (ctx.guide_burst != 0) hit = @max(hit, @as(u32, u.max_hp) * ctx.guide_burst / 100);
            if (ctx.charged_any) {
                const guarded_burst = estBurst(ctx, u) / 2;
                if (guarded_burst > hit) hit = guarded_burst;
            }
            if (u.hp <= hit) v += 3000; // the next hit could end him
            if (u.native_id == 1) v = @divTrunc(v * 13, 10);
            // A heal far beyond the wound is a waste of a turn and of SP.
            if (missing != 0 and amount > missing * 22 / 10) v = @divTrunc(v * 70, 100);
        } else if (hp_pm <= thr + 150) {
            v = @divTrunc(@as(i64, useful) * 700, @max(@as(i64, u.max_hp), 1));
        }
        if (v > 0) add(p, v, R_HEAL);
        return;
    }
    if (removes and u.status & cand.status_mask != 0 and cand.status_mask & KO == 0) {
        add(p, 1800, R_CURE);
        return;
    }
    if (healing(cand.sp_effect)) {
        const sp = percent(u.sp, u.max_sp);
        if (u.max_sp != 0 and sp < 35) {
            var v: i64 = @as(i64, 35 - sp) * 45;
            if (u.native_id == 1) v = @divTrunc(v * 14, 10);
            if (ctx.long_fight) v = @divTrunc(v * 12, 10);
            add(p, v, R_SP);
        }
        return;
    }
    if (cand.buff_mask != 0 and cand.held_targets & bit(ti) == 0) {
        var v: i64 = 0;
        var b: u5 = 0;
        while (b < 10) : (b += 1) {
            if (cand.buff_mask & (@as(u32, 1) << b) == 0) continue;
            const k = rankSlot(b);
            if (b % 2 == 1) continue; // a debuff on an ally is never wanted
            if (u.buffs[k] >= 1) continue;
            if (!ctx.long_fight) continue;
            v += switch (k) {
                0, 1 => @as(i64, 380),
                3 => if (ctx.charged_any) @as(i64, 500) else @as(i64, 260),
                else => @as(i64, 60),
            };
        }
        // Dekunda: lifts the ranks lowered on allies.
        if (cand.buff_mask & 0x2000 != 0) v += loweredRanks(u);
        if (v != 0) add(p, v, R_BUFF);
    } else if (cand.buff_mask & 0x2000 != 0) {
        const v = loweredRanks(u);
        if (v != 0) add(p, v, R_BUFF);
    }
}

fn guardValue(ctx: *const Ctx, p: *Part) void {
    const a = ctx.actor;
    const feared = ctx.fear_combo and a.status & 4 != 0;
    if (ctx.charged_any or feared) {
        const burst = estBurst(ctx, a);
        const hp: u32 = a.hp;
        // The cushion a member needs left after the burst: a third of his health, or two of the ordinary hits seen on him (the boss follows a burst with
        // single hits and a knock-down gives it another turn: a member left at a fifth of his HP is as good as down).
        const floor: u32 = @max(@as(u32, a.max_hp) * 35 / 100, @as(u32, a.hit_max) * 2);
        // A hit lands harder than the last one watched (crits, a different move): the protagonist, whose fall ends the battle, keeps a wider margin.
        const risk: u32 = burst * (if (a.native_id == 1) @as(u32, 17) else 13) / 10;
        if (hp > risk + floor) {
            add(p, 300, R_GUARD); // a healthy member can spend the telegraph turn on something useful
            return;
        }
        var v: i64 = @divTrunc(@as(i64, burst / 2) * 3000, @max(@as(i64, a.max_hp), 1));
        if (hp > risk / 2) {
            v += 6000; // guarding is the difference between standing and falling, or between a healthy party and a spiral
        } else {
            v += 4500; // even guarded it may not hold, but guarding still beats spending the turn on an attack
        }
        add(p, v, R_GUARD);
        return;
    }
    // Nothing is telegraphed: a very weak member, or one the enemy's element knocks over, still ducks the next big hit.
    var hit: u32 = if (a.hit_max != 0) a.hit_max else 0;
    if (weakToThreat(ctx, a)) {
        if (hit == 0) hit = @as(u32, a.max_hp) / 4;
        hit = hit * 17 / 10;
    }
    if (ctx.guide_burst != 0) hit = @max(hit, @as(u32, a.max_hp) * ctx.guide_burst / 100);
    if (hit != 0 and a.hp <= hit) add(p, 1500, R_GUARD) else add(p, 10, R_GUARD);
}

fn affinityScore(ctx: *const Ctx, aff: [8]u32) i64 {
    var sum: i64 = 0;
    var e: u5 = 0;
    while (e < 8) : (e += 1) {
        if (e == 5) continue;
        if (ctx.threat & (@as(u32, 1) << e) == 0) continue;
        const w = aff[e];
        if (w & (AFF_NULL | AFF_REPEL | AFF_DRAIN) != 0) sum += 3 else if (w & AFF_RESIST != 0) sum += 2 else if (w & AFF_WEAK != 0) sum -= 4;
    }
    const scale: i64 = if (ctx.charged_any) 700 else if (ctx.boss) 260 else 110;
    return sum * scale;
}

fn personaOf(o: *const Observation, slot: u8) ?*const Persona {
    for (0..o.persona_count) |i| {
        if (o.personas[i].slot == slot) return &o.personas[i];
    }
    return null;
}

pub fn choose(o: *const Observation, out: [*c]Choice) c_int {
    const actor = &o.units[o.actor_index];
    var ctx = Ctx{
        .o = o,
        .actor = actor,
        .boss = o.is_boss != 0,
        .guide = o.is_boss != 0 and o.first_attempt == 0,
        .long_fight = o.is_boss != 0 or o.durable != 0,
        .charged_any = false,
        .enemies_alive = 0,
        .threat = 0,
        .burst_threat = 0,
        .healer_alive = false,
        .fear_combo = false,
        .guide_burst = 0,
        .sp_pct = percent(actor.sp, actor.max_sp),
        .reserve = 0,
        .allout_pending = false,
        .elem_rate = @as([32]i64, @splat(0)),
    };
    var up_enemies: u32 = 0;
    for (0..o.unit_count) |i| {
        const u = &o.units[i];
        if (!enemyAlive(u)) continue;
        ctx.enemies_alive += 1;
        if (u.charged != 0) ctx.charged_any = true;
        var elems: u32 = u.seen_elem;
        if (ctx.guide) {
            if (guideOf(u.native_id)) |g| elems |= g.elems;
        }
        ctx.threat |= elems;
        if (u.charged != 0) {
            ctx.burst_threat |= switch (u.charge_kind) {
                1 => @as(u32, 1),
                2 => elems & ~@as(u32, 1),
                else => elems,
            };
        }
        if (priorityTarget(&ctx, u)) ctx.healer_alive = true;
        if (ctx.guide) {
            if (guideOf(u.native_id)) |g| {
                if (g.fear_combo) ctx.fear_combo = true;
                if (g.burst > ctx.guide_burst) ctx.guide_burst = g.burst;
            }
        }
        if (u.down == 0) up_enemies += 1;
    }
    ctx.allout_pending = up_enemies == 1 and ctx.enemies_alive >= 2;
    {
        var sum = @as([32]i64, @splat(0));
        var cnt = @as([32]i64, @splat(0));
        for (0..o.candidate_count) |ci| {
            const cand = &o.candidates[ci];
            if (!damaging(cand.hp_effect) or cand.learned == 0 or cand.power <= 0 or cand.element < 0 or cand.element >= 32) continue;
            const e: usize = @intCast(cand.element);
            sum[e] += @divTrunc(@as(i64, cand.learned) * 1000, cand.power);
            cnt[e] += 1;
        }
        for (0..32) |e| ctx.elem_rate[e] = if (cnt[e] != 0) @divTrunc(sum[e], cnt[e]) else 0;
    }
    // SP kept back for the heals this member can cast.
    var cheapest: u32 = std.math.maxInt(u32);
    for (0..o.candidate_count) |ci| {
        const cand = &o.candidates[ci];
        if (cand.persona_slot != 255 or cand.cost_kind != 2 or !healing(cand.hp_effect)) continue;
        if (cand.cost < cheapest) cheapest = cand.cost;
    }
    if (cheapest != std.math.maxInt(u32)) ctx.reserve = cheapest * 2;

    const lead = personaOf(o, @intCast(o.lead_slot));
    const lead_def: i64 = if (lead) |l| affinityScore(&ctx, l.aff) else 0;

    var best = Choice{ .score = std.math.minInt(i64), .candidate = 0, .target = 0, .reason = R_NONE, .runner_up = std.math.minInt(i64) };
    // Pass 0 scores what the current Persona offers; pass 1 the skills of the other Personas. The change itself is free, so a Persona that
    // is better defended can be taken for whatever the best action then is (Guard included), not only for its own skill.
    var base_best: i64 = 0;
    for (0..2) |pass| {
    if (pass == 1) base_best = if (best.score == std.math.minInt(i64)) 0 else best.score;
    for (0..o.candidate_count) |ci| {
        const cand = &o.candidates[ci];
        const is_persona = cand.persona_slot != 255;
        if (is_persona != (pass == 1)) continue;
        if (is_persona and o.switched != 0) continue;
        // Cost of the turn: SP priced by how little the member has, items by scarcity, HP only when healthy.
        var penalty: i64 = 0;
        if (cand.cost_kind == 2) {
            // SP is the budget for the whole fight: a spell that spends more of it than the job needs (a spread where one target mattered) is
            // priced steeply once a member is under 60 percent.
            const rate: i64 = if (ctx.sp_pct >= 60) 12 else if (ctx.sp_pct >= 30) 40 else 90;
            penalty += @as(i64, cand.cost) * rate;
            if (!healing(cand.hp_effect) and actor.sp >= cand.cost and actor.sp - cand.cost < ctx.reserve) penalty += 500;
        } else if (cand.cost_kind == 1) {
            penalty += @as(i64, cand.cost) * 8;
            if (permille(actor.hp, actor.max_hp) < 700) penalty += 2000;
        }
        if (cand.wheel == 6) penalty += 120;
        var persona_bonus: i64 = 0;
        var ratio: i64 = 1000;
        if (is_persona) {
            penalty += 80;
            if (personaOf(o, cand.persona_slot)) |pp| {
                persona_bonus = affinityScore(&ctx, pp.aff) - lead_def;
                if (lead) |l| {
                    if (damaging(cand.hp_effect)) {
                        const idx: usize = if (cand.element == 0) 0 else 1;
                        const mine: i64 = if (l.stats[idx] > 0) l.stats[idx] else 1;
                        ratio = @divTrunc(@as(i64, pp.stats[idx]) * 1000, mine);
                        if (ratio < 600) ratio = 600;
                        if (ratio > 1500) ratio = 1500;
                    }
                }
            }
        }
        if (cand.wheel == 2) {
            var gp = Part{};
            guardValue(&ctx, &gp);
            const score = gp.value;
            consider(&best, score, gp.reason, ci, o.actor_index);
            continue;
        }
        for (0..o.unit_count) |ti| {
            if (cand.targets & bit(ti) == 0) continue;
            if (cand.group != 0 and ti != cand.first_target) continue;
            var part = Part{};
            for (0..o.unit_count) |j| {
                if (cand.targets & bit(j) == 0) continue;
                if (cand.group == 0 and j != ti) continue;
                const u = &o.units[j];
                if (u.side == 1) {
                    if (!enemyAlive(u)) continue;
                    enemyValue(&ctx, cand, ci, u, j, &part);
                } else partyValue(&ctx, cand, u, j, &part);
            }
            var value = part.value;
            if (is_persona and damaging(cand.hp_effect)) value = @divTrunc(value * ratio, 1000);
            var reason = part.reason;
            if (is_persona) {
                if (persona_bonus >= 200 and base_best > value) value = base_best;
                value += persona_bonus;
                if (persona_bonus >= 500 and part.value < persona_bonus) reason = R_PERSONA;
            }
            // A spread that also hits a member's ally is never worth it; a group heal that heals nobody is worth the penalty only.
            consider(&best, value - penalty, reason, ci, ti);
        }
    }
    }
    if (best.score == std.math.minInt(i64)) return 0;
    out[0] = best;
    return 1;
}

fn consider(best: *Choice, score: i64, reason: u16, ci: usize, ti: usize) void {
    const cand_changes = best.score == std.math.minInt(i64) or score > best.score;
    if (cand_changes) {
        best.runner_up = best.score;
        best.* = Choice{ .score = score, .candidate = @intCast(ci), .target = @intCast(ti), .reason = reason, .runner_up = best.runner_up };
    } else if (score > best.runner_up) {
        best.runner_up = score;
    }
}
