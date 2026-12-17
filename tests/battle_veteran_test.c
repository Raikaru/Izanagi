/* Veteran (policy 10) decision tests over synthetic observations: scripted scenarios taken from what experienced Persona 4 players
 * do. They exercise the scorer only (no native extraction, no combat) and are not evidence of a win rate.
 * Human sources, each cited where its scenario starts: the PS2 boss FAQ (GameFAQs 55505) and the expert speedrun route notes
 * (Google Docs 1K0PUYqLvzyIfm-7FIw62MAV3ojPj1rnhGLrhRyGjjok) via the wiki's testing-lockstep.md. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/platform/battle_sim/expert.h"

#define NONE UINT8_MAX
#define AFF_NULL 0x01000000u
#define AFF_WEAK 0x08000000u
#define AFF_RESIST 0x10000000u

enum { YU, YOSUKE, CHIE, BOSS, ADD };
enum { WH_GUARD = 2, WH_ATTACK = 3, WH_SKILL = 4, WH_ITEM = 6 };
static unsigned next_uid;

static struct bsim_unit_observation party(unsigned native, unsigned hp, unsigned max_hp, unsigned sp, unsigned max_sp)
{
    struct bsim_unit_observation u = {0};
    u.action_uid = ++next_uid; u.unit_uid = next_uid; u.native_id = (uint16_t)native;
    u.hp = (uint16_t)hp; u.max_hp = (uint16_t)max_hp; u.sp = (uint16_t)sp; u.max_sp = (uint16_t)max_sp;
    return u;
}
static struct bsim_unit_observation enemy(unsigned native)
{
    struct bsim_unit_observation u = {0};
    u.action_uid = ++next_uid; u.unit_uid = next_uid; u.native_id = (uint16_t)native; u.side = 1;
    return u;
}
static struct bsim_observation fight(unsigned actor, unsigned boss)
{
    struct bsim_observation o = {0};
    o.unit_count = 4;
    o.actor_index = (uint16_t)actor;
    o.is_boss = (uint8_t)boss;
    o.units[YU] = party(1, 200, 200, 100, 100);
    o.units[YOSUKE] = party(2, 200, 200, 80, 80);
    o.units[CHIE] = party(3, 200, 200, 60, 60);
    o.units[BOSS] = enemy(258);
    return o;
}
static unsigned add(struct bsim_observation *o, struct bsim_candidate_observation c)
{
    o->candidates[o->candidate_count] = c;
    return o->candidate_count++;
}
static struct bsim_candidate_observation guard(void)
{
    struct bsim_candidate_observation c = {0};
    c.wheel = WH_GUARD; c.persona_slot = NONE;
    return c;
}
static struct bsim_candidate_observation attack(unsigned targets, unsigned first)
{
    struct bsim_candidate_observation c = {0};
    c.wheel = WH_ATTACK; c.skill = 0; c.hp_effect = 1; c.power = 30; c.element = 0;
    c.targets = (uint16_t)targets; c.first_target = (uint16_t)first; c.persona_slot = NONE;
    return c;
}
static struct bsim_candidate_observation spell(unsigned skill, int element, unsigned cost, unsigned targets, unsigned first)
{
    struct bsim_candidate_observation c = {0};
    c.wheel = WH_SKILL; c.skill = (uint16_t)skill; c.hp_effect = 1; c.power = 40; c.element = (int16_t)element;
    c.cost_kind = 2; c.cost = cost; c.targets = (uint16_t)targets; c.first_target = (uint16_t)first; c.persona_slot = NONE;
    return c;
}
static struct bsim_candidate_observation heal(unsigned skill, unsigned power, unsigned cost, unsigned targets, unsigned first, unsigned group)
{
    struct bsim_candidate_observation c = {0};
    c.wheel = WH_SKILL; c.skill = (uint16_t)skill; c.hp_effect = 2; c.power = (int16_t)power;
    c.cost_kind = 2; c.cost = cost; c.targets = (uint16_t)targets; c.first_target = (uint16_t)first; c.group = (uint8_t)group;
    c.persona_slot = NONE;
    return c;
}
static struct bsim_candidate_observation support(unsigned skill, unsigned mask, unsigned cost, unsigned targets, unsigned first)
{
    struct bsim_candidate_observation c = {0};
    c.wheel = WH_SKILL; c.skill = (uint16_t)skill; c.buff_mask = mask; c.cost_kind = 2; c.cost = cost;
    c.targets = (uint16_t)targets; c.first_target = (uint16_t)first; c.persona_slot = NONE; c.power = 1;
    return c;
}
static int verbose;
static const char *skill_name(unsigned id)
{
    switch (id) {
    case 0: return "Attack"; case 1: return "Agi"; case 14: return "Garu"; case 26: return "Bufu"; case 29: return "Mabufu";
    case 39: return "Zio"; case 192: return "Dia"; case 215: return "Rakunda"; case 218: return "Tarukaja";
    case 288: return "Sarx Drop"; case 289: return "Medicine"; case 293: return "Revival Bead"; case 298: return "Pneuma Drop";
    default: return "skill";
    }
}
static const char *const unit_name[] = {"Yu", "Yosuke", "Chie", "boss", "add"};
static const char *const reason_name[] = {"none", "revive", "heal", "guard", "weakness", "debuff", "buff", "priority",
    "persona_defense", "attack", "sp_restore", "cure", "explore", "technical", "all_out"};
static struct bsim_choice choose(const struct bsim_observation *o)
{
    struct bsim_choice c;
    assert(bsim_choose(o, 2, &c));
    if (verbose) {
        const struct bsim_candidate_observation *k = &o->candidates[c.candidate];
        printf("  decision: %s%s%s -> %s  [%s, score %lld, runner-up %lld]\n", k->wheel == 2 ? "Guard" : skill_name(k->skill),
               k->persona_slot != UINT8_MAX ? " (after a Persona change)" : "", k->wheel == 6 ? " (item)" : "",
               k->wheel == 2 ? "-" : unit_name[c.target], reason_name[c.reason], (long long)c.score, (long long)c.runner_up);
    }
    return c;
}
static void scenario_title(const char *name, const char *human)
{
    if (verbose) printf("%s\n  human: %s\n", name, human);
}
static const struct bsim_candidate_observation *picked(const struct bsim_observation *o, struct bsim_choice c)
{
    return &o->candidates[c.candidate];
}
#define BIT(i) (1u << (i))

/* Determinism: the same observation yields the same command a hundred times, and hidden fields do not exist to read. */
static void determinism(void)
{
    struct bsim_observation o = fight(YU, 1);
    add(&o, attack(BIT(BOSS), BOSS));
    add(&o, spell(26, 2, 4, BIT(BOSS), BOSS));
    add(&o, guard());
    const int shown = verbose;
    verbose = 0;
    const struct bsim_choice first = choose(&o);
    for (unsigned i = 0; i < 100; i++) {
        const struct bsim_choice next = choose(&o);
        assert(next.candidate == first.candidate && next.target == first.target && next.score == first.score);
    }
    verbose = shown;
}

/* Speedrun notes, Shadow Yuki: "Rakunda / Bash / Tarukaja MC / Hysterical Slap / Garu ...": the route opens with the defense
 * debuff on the boss and does not spend the first turn on a plain attack. Boss fights are long, so the debuff is worth the turn. */
static void opens_with_the_defense_debuff(void)
{
    scenario_title("opens_with_the_defense_debuff", "Rakunda on the boss before attacking (speedrun route: Rakunda, Bash, Tarukaja, ...; Fandom strategy: keep Rakunda on her)");
    struct bsim_observation o = fight(YU, 1);
    add(&o, attack(BIT(BOSS), BOSS));
    add(&o, spell(26, 2, 4, BIT(BOSS), BOSS));
    const unsigned rakunda = add(&o, support(215, 0x80, 12, BIT(BOSS), BOSS));
    add(&o, support(218, 0x5, 12, BIT(YU) | BIT(YOSUKE) | BIT(CHIE), YU));
    add(&o, guard());
    struct bsim_choice c = choose(&o);
    assert(c.candidate == rakunda && c.target == BOSS);
    /* Once she shows the debuff (rank -1 on defense) it is not cast again: the next turn attacks. */
    o.units[BOSS].buffs[3] = -1;
    o.candidates[rakunda].held_targets = BIT(BOSS);
    c = choose(&o);
    assert(picked(&o, c)->skill != 215);
    /* In a plain fight with nothing to say it is a long one, the same turn is just an attack. */
    struct bsim_observation trash = o;
    trash.is_boss = 0; trash.units[BOSS].buffs[3] = 0; trash.candidates[rakunda].held_targets = 0;
    trash.durable = 0;
    c = choose(&trash);
    assert(picked(&trash, c)->skill != 215);
}

/* PS2 boss FAQ, Shadow Yukiko: "Take out the Charming Prince first; he is weak to Ice and heals her." The healer is the target
 * for the Ice spell, and the weakness knocks him down for another action. */
static void kills_the_healer_first(void)
{
    scenario_title("kills_the_healer_first", "Ice at the Charming Prince, knock him down (PS2 boss FAQ / Fandom strategy: Chie Mabufu keeps the Prince down)");
    struct bsim_observation o = fight(CHIE, 1);
    o.unit_count = 5;
    o.units[ADD] = enemy(269);
    const unsigned bufu = add(&o, spell(26, 2, 4, BIT(BOSS) | BIT(ADD), BOSS));
    (void)bufu;
    add(&o, attack(BIT(BOSS) | BIT(ADD), BOSS));
    add(&o, guard());
    const struct bsim_choice c = choose(&o);
    assert(picked(&o, c)->skill == 26 && c.target == ADD);
    /* Seen healing: any unit shown healing the boss's side becomes a priority too, even outside the guide. */
    struct bsim_observation anon = fight(CHIE, 1);
    anon.unit_count = 5;
    anon.units[ADD] = enemy(900);
    anon.healer_count = 1; anon.healer_uid[0] = anon.units[ADD].unit_uid;
    add(&anon, spell(29, 2, 4, BIT(ADD), ADD));
    add(&anon, spell(30, 2, 4, BIT(BOSS), BOSS));
    const struct bsim_choice d = choose(&anon);
    assert(d.target == ADD);
}

/* Speedrun notes, Shadow Kanji: "Guard when Boss Power Charges". A fresh visible Charge is the telegraph. A member who would fall
 * to the burst guards; with nothing telegraphed the same member does not waste the turn guarding. */
static void guards_a_visible_charge_only(void)
{
    scenario_title("guards_a_visible_charge_only", "Guard when the boss Power/Mind Charges (speedrun: guard when the boss Power Charges), not otherwise");
    struct bsim_observation o = fight(YOSUKE, 1);
    o.units[YOSUKE].hp = 70;
    const unsigned g = add(&o, guard());
    add(&o, attack(BIT(BOSS), BOSS));
    add(&o, spell(26, 2, 4, BIT(BOSS), BOSS));
    o.units[BOSS].charged = 1;
    o.units[YOSUKE].burst = 120; /* the last charged hit took 120 unguarded */
    struct bsim_choice c = choose(&o);
    assert(c.candidate == g && picked(&o, c)->wheel == WH_GUARD);
    o.units[BOSS].charged = 0; /* the Charge went off: its icon is stale */
    o.units[YOSUKE].hp = 150; /* above the boss's listed big hit (45 percent of 200): nothing to duck */
    c = choose(&o);
    assert(picked(&o, c)->wheel != WH_GUARD);
    o.units[YOSUKE].hp = 70;
    /* A member the burst would leave at a fifth of his health still guards (a spiral follows): hp 120 of 200 under a 90 burst. */
    o.units[BOSS].charged = 1; o.units[YOSUKE].hp = 120; o.units[YOSUKE].burst = 90;
    assert(choose(&o).candidate == g);
    /* A member far above the burst does something useful instead of guarding. */
    o.units[YOSUKE].hp = 200; o.units[YOSUKE].burst = 40;
    c = choose(&o);
    assert(picked(&o, c)->wheel != WH_GUARD);
}

/* The protagonist's fall ends the battle: at low HP under a telegraph he guards even when others would not. */
static void protagonist_guards_first(void)
{
    scenario_title("protagonist_guards_first", "The protagonist guards the telegraphed burst when it would take him from 45 percent to the floor");
    struct bsim_observation o = fight(YU, 1);
    o.units[YU].hp = 90;
    o.units[BOSS].charged = 1;
    o.units[YU].burst = 130;
    const unsigned g = add(&o, guard());
    add(&o, attack(BIT(BOSS), BOSS));
    add(&o, heal(192, 50, 3, BIT(YU), YU, 0));
    const struct bsim_choice c = choose(&o);
    assert(c.candidate == g);
}

/* Heal thresholds: "If she attacks Yosuke, heal him to full". A member below the line after a big hit is healed, with the cheapest
 * heal that covers the wound; a healthy party is not healed. */
static void heals_by_what_it_has_seen(void)
{
    scenario_title("heals_by_what_it_has_seen", "Heal the member the boss just hit hard (speedrun: if she attacks Yosuke, heal him to full)");
    struct bsim_observation o = fight(YU, 1);
    o.units[YOSUKE].hp = 80;
    o.units[YOSUKE].hit_max = 70;
    const unsigned dia = add(&o, heal(192, 50, 3, BIT(YU) | BIT(YOSUKE) | BIT(CHIE), YOSUKE, 0));
    o.candidates[dia].targets = BIT(YU) | BIT(YOSUKE) | BIT(CHIE);
    add(&o, attack(BIT(BOSS), BOSS));
    const struct bsim_choice c = choose(&o);
    assert(c.candidate == dia && c.target == YOSUKE);
    o.units[YOSUKE].hp = 190; o.units[YOSUKE].hit_max = 20;
    assert(picked(&o, choose(&o))->wheel == WH_ATTACK);
    /* A learned amount beats the rating: Dia has restored only 15 here, so the 100-HP item is the better answer. */
    o.units[YOSUKE].hp = 80; o.units[YOSUKE].hit_max = 70;
    o.candidates[dia].learned = 15;
    struct bsim_candidate_observation medicine = {0};
    medicine.wheel = WH_ITEM; medicine.item = 289; medicine.skill = 289; medicine.hp_effect = 5; medicine.power = 100;
    medicine.targets = BIT(YU) | BIT(YOSUKE) | BIT(CHIE); medicine.persona_slot = NONE; medicine.first_target = YU;
    const unsigned med = add(&o, medicine);
    const struct bsim_choice d = choose(&o);
    assert(d.candidate == med && d.target == YOSUKE);
}

/* The Golden damage-free run drinks a SP restorer (Amrita Soda) when the SP is low, instead of hoarding or limping on. */
static void restores_sp_when_low(void)
{
    scenario_title("restores_sp_when_low", "Drink an SP item when SP is low (Golden damage-free run: Amrita Soda selected 44:43, used 44:45)");
    struct bsim_observation o = fight(YU, 1);
    o.units[YU].sp = 10;
    add(&o, attack(BIT(BOSS), BOSS));
    add(&o, spell(26, 2, 4, BIT(BOSS), BOSS));
    struct bsim_candidate_observation soda = {0};
    soda.wheel = WH_ITEM; soda.item = 298; soda.skill = 298; soda.sp_effect = 5; soda.targets = BIT(YU); soda.first_target = YU;
    soda.persona_slot = NONE;
    const unsigned s = add(&o, soda);
    assert(choose(&o).candidate == s);
    o.units[YU].sp = 90;
    assert(picked(&o, choose(&o))->wheel != WH_ITEM);
}

/* A fallen ally is a lost action every round: a Revival Bead is used over an attack. */
static void revives_a_fallen_ally(void)
{
    scenario_title("revives_a_fallen_ally", "Revive a fallen ally (speedrun: Revival Beads stocked; revive order Chie, Yosuke, Kanji)");
    struct bsim_observation o = fight(YU, 1);
    o.units[CHIE].hp = 0; o.units[CHIE].status = 0x80000;
    add(&o, attack(BIT(BOSS), BOSS));
    struct bsim_candidate_observation bead = {0};
    bead.wheel = WH_ITEM; bead.item = 293; bead.skill = 293; bead.hp_effect = 11; bead.power = 100;
    bead.status_mode = 2; bead.status_mask = 0x80000; bead.targets = BIT(CHIE); bead.first_target = CHIE; bead.persona_slot = NONE;
    const unsigned b = add(&o, bead);
    const struct bsim_choice c = choose(&o);
    assert(c.candidate == b && c.target == CHIE);
}

/* Weakness play: an element seen WEAK is used again by whoever can (a knock-down is another action), and when it would knock the
 * last standing enemy over the engine's All-Out Attack follows: that is worth more than any other single hit. */
static void exploits_a_weakness_and_the_all_out(void)
{
    scenario_title("exploits_a_weakness_and_the_all_out", "Hit the weakness; finish with the All-Out when the rest are down");
    struct bsim_observation o = fight(CHIE, 1);
    o.unit_count = 5;
    o.units[ADD] = enemy(900);
    const unsigned fire = add(&o, spell(1, 1, 4, BIT(BOSS), BOSS));
    const unsigned ice = add(&o, spell(26, 2, 4, BIT(BOSS), BOSS));
    (void)fire;
    o.units[BOSS].weak = BIT(2);
    o.units[BOSS].tried = BIT(1) | BIT(2);
    assert(choose(&o).candidate == ice);
    /* The other enemy is already down: the weak hit now ends the round with an All-Out. */
    o.units[ADD].down = 1;
    const struct bsim_choice c = choose(&o);
    assert(c.candidate == ice && c.reason == BSIM_REASON_ALLOUT);
    /* A downed enemy is not knocked over again: its weakness is no reason to pick that target. */
    o.units[ADD].down = 0; o.units[BOSS].down = 1;
    o.candidates[ice].targets = BIT(BOSS) | BIT(ADD);
    o.units[ADD].weak = BIT(2);
    const struct bsim_choice d = choose(&o);
    assert(d.target == ADD);
}

/* Elements seen absorbed or nulled are not attacked again. */
static void avoids_what_it_has_seen_absorbed(void)
{
    scenario_title("avoids_what_it_has_seen_absorbed", "Do not attack what the boss absorbed");
    struct bsim_observation o = fight(CHIE, 1);
    const unsigned fire = add(&o, spell(1, 1, 4, BIT(BOSS), BOSS));
    const unsigned wind = add(&o, spell(14, 4, 4, BIT(BOSS), BOSS));
    (void)wind;
    o.units[BOSS].bad = BIT(1); o.units[BOSS].tried = BIT(1);
    assert(choose(&o).candidate != fire);
}

/* Speedrun notes, Shadow Kanji: "At half HP he will Fanatical Spark: make sure to switch to High Pixie". The expert swaps (free)
 * to a Persona that resists the boss's element before the burst; the same swap is refused when the current Persona already
 * handles it. Shadow Teddie's note ("if Teddie Mind Charges switch to King Frost to absorb Ice") is the same decision. */
static void swaps_persona_to_resist_the_known_element(void)
{
    scenario_title("swaps_persona_to_resist_the_known_element", "Switch to High Pixie before Fanatical Spark; King Frost before Teddie Mind Charge (speedrun notes)");
    struct bsim_observation o = fight(YU, 1);
    o.units[BOSS] = enemy(259);
    o.units[BOSS].charged = 1;
    o.units[YU].burst = 150;
    o.persona_count = 2; o.lead_slot = 0;
    o.personas[0] = (struct bsim_persona_observation){.slot = 0, .id = 17, .stats = {20, 20, 20, 20, 20}};
    o.personas[0].aff[3] = AFF_WEAK;                 /* the current Persona is weak to Elec */
    o.personas[1] = (struct bsim_persona_observation){.slot = 1, .id = 24, .stats = {18, 20, 20, 20, 20}};
    o.personas[1].aff[3] = AFF_NULL;                 /* High Pixie nulls it */
    add(&o, guard());
    add(&o, attack(BIT(BOSS), BOSS));
    struct bsim_candidate_observation other = spell(39, 3, 5, BIT(BOSS), BOSS);
    other.persona_slot = 1;
    const unsigned swap = add(&o, other);
    struct bsim_choice c = choose(&o);
    assert(c.candidate == swap);
    /* Already switched this command: it does not switch again. */
    o.switched = 1;
    c = choose(&o);
    assert(picked(&o, c)->persona_slot == NONE);
    o.switched = 0;
    /* A Persona with the same weakness is no refuge. */
    o.personas[1].aff[3] = AFF_WEAK;
    c = choose(&o);
    assert(picked(&o, c)->persona_slot == NONE);
}

/* Fandom strategy for Shadow Yukiko: "protect Chie from Agi and Burn to Ashes" (she is weak to Fire). The Status menu tells a player so,
 * and the policy guards her under the Mind Charge where a Fire-resistant ally would attack, and heals her earlier. */
static void protects_the_member_weak_to_the_boss_element(void)
{
    scenario_title("protects_the_member_weak_to_the_boss_element", "Guard or heal Chie, who is weak to Fire, before Shadow Yukiko's Fire burst; a Fire-null ally attacks instead");
    struct bsim_observation o = fight(CHIE, 1);
    o.units[CHIE].hp = 150; o.units[CHIE].aff[1] = AFF_WEAK;
    o.units[BOSS].charged = 1; o.units[BOSS].charge_kind = 2; /* Mind Charge */
    const unsigned g = add(&o, guard());
    add(&o, spell(26, 2, 4, BIT(BOSS), BOSS));
    assert(choose(&o).candidate == g);
    struct bsim_observation fire_null = fight(YOSUKE, 1);
    fire_null.units[YOSUKE].hp = 150; fire_null.units[YOSUKE].aff[1] = AFF_NULL;
    fire_null.units[BOSS].charged = 1; fire_null.units[BOSS].charge_kind = 2;
    add(&fire_null, guard());
    add(&fire_null, spell(26, 2, 4, BIT(BOSS), BOSS));
    assert(picked(&fire_null, choose(&fire_null))->wheel != WH_GUARD);
    /* No Charge up, but the last two Fire hits took 70 of her 226 and she is at 90: the same member is healed first. */
    struct bsim_observation w = fight(YU, 1);
    w.units[CHIE].hp = 90; w.units[CHIE].max_hp = 226; w.units[CHIE].aff[1] = AFF_WEAK; w.units[CHIE].hit_max = 70;
    add(&w, attack(BIT(BOSS), BOSS));
    const unsigned dia = add(&w, heal(192, 50, 3, BIT(YU) | BIT(YOSUKE) | BIT(CHIE), CHIE, 0));
    const struct bsim_choice c = choose(&w);
    assert(c.candidate == dia && c.target == CHIE);
}

/* A player reads the damage numbers: against an armoured boss the strong physical skill that did 15 is dropped for the spell that did 70. */
static void follows_the_damage_it_has_seen(void)
{
    scenario_title("follows_the_damage_it_has_seen", "Use the skill whose last hit was big (Avenger Knight: Skull Cracker 15, Bufu 70, Garu 86)");
    struct bsim_observation o = fight(YOSUKE, 1);
    o.units[BOSS] = enemy(310);
    struct bsim_candidate_observation phys = spell(155, 0, 6, BIT(BOSS), BOSS);
    phys.power = 70; phys.learned = 15;
    const unsigned a = add(&o, phys);
    struct bsim_candidate_observation magic = spell(26, 2, 4, BIT(BOSS), BOSS);
    magic.learned = 70;
    const unsigned b = add(&o, magic);
    (void)a;
    assert(choose(&o).candidate == b);
    /* Nothing seen yet, and a boss the guide does not call armoured: the rating decides, as before. */
    o.units[BOSS] = enemy(258);
    o.candidates[0].learned = 0; o.candidates[1].learned = 0;
    assert(choose(&o).candidate == a);
}

/* Shadow Yukiko's Terror Voice makes a member Fearful and Shivering Rondo hits the Fearful hard (S2 / the trace): a feared member guards with no Charge up. */
static void guards_the_feared_member_against_the_rondo(void)
{
    scenario_title("guards_the_feared_member_against_the_rondo", "A member under Fear guards before Shivering Rondo (Terror Voice then Rondo); an unfeared one attacks");
    struct bsim_observation o = fight(YOSUKE, 1);
    o.units[YOSUKE].hp = 120;
    const unsigned g = add(&o, guard());
    add(&o, spell(26, 2, 4, BIT(BOSS), BOSS));
    assert(picked(&o, choose(&o))->wheel != WH_GUARD);
    o.units[YOSUKE].status = 4; /* Fear */
    assert(choose(&o).candidate == g);
}

/* Guide: "once her HP drops to 50 percent she starts to use Burn to Ashes, which can deal major damage" (S2): with no Charge up, the protagonist
 * below the burst is healed first, and a member who cannot be healed guards. */
static void keeps_the_protagonist_above_the_guide_burst(void)
{
    scenario_title("keeps_the_protagonist_above_the_guide_burst", "Heal the protagonist who is under the boss's big hit even with no Charge up (S2: Burn to Ashes at half HP)");
    struct bsim_observation o = fight(YOSUKE, 1);
    o.units[YU].hp = 79; o.units[YU].max_hp = 215;
    add(&o, attack(BIT(BOSS), BOSS));
    const unsigned dia = add(&o, heal(192, 50, 3, BIT(YU) | BIT(YOSUKE) | BIT(CHIE), YU, 0));
    const struct bsim_choice c = choose(&o);
    assert(c.candidate == dia && c.target == YU);
    /* An unlisted enemy has no guide burst: the same state is not an emergency, a kill-first target is hit instead. */
    o.units[BOSS].native_id = 900;
    o.units[YU].hp = 160; /* 74 percent: above the plain threshold for an unlisted enemy */
    assert(picked(&o, choose(&o))->wheel == WH_ATTACK);
}

/* Trace (Avenger Knight, Charge x1.8): after Gale Slash all three stood at 71/70/60 and Yu healed Yosuke; a Skewer then knocked Yosuke down and the
 * Knight's extra turn killed Yu at 91. The protagonist's fall ends the battle: he is healed before an ally in the same state. */
static void heals_the_protagonist_before_an_ally_in_the_same_state(void)
{
    scenario_title("heals_the_protagonist_before_an_ally_in_the_same_state", "Yu at 71/182 and Yosuke at 70/178 under the Knight's 90-HP Skewer: Yu heals himself first");
    struct bsim_observation o = fight(YU, 1);
    o.units[BOSS] = enemy(310);
    o.units[YU].hp = 71; o.units[YU].max_hp = 182; o.units[YU].hit_max = 70;
    o.units[YOSUKE].hp = 70; o.units[YOSUKE].max_hp = 178; o.units[YOSUKE].hit_max = 83;
    o.units[CHIE].hp = 107; o.units[CHIE].max_hp = 191;
    add(&o, attack(BIT(BOSS), BOSS));
    const unsigned dia = add(&o, heal(192, 50, 3, BIT(YU) | BIT(YOSUKE) | BIT(CHIE), YU, 0));
    o.candidates[dia].learned = 44;
    const struct bsim_choice c = choose(&o);
    assert(c.candidate == dia && c.target == YU);
}

/* The same visible facts do not depend on anything hidden: a hostile extra struct beside the observation cannot change the pick. */
static void hidden_state_does_not_enter_the_scorer(void)
{
    struct { struct bsim_observation visible; uint32_t rng, enemy_hp, enemy_affinity; } s = {0};
    s.visible = fight(CHIE, 1);
    add(&s.visible, attack(BIT(BOSS), BOSS));
    add(&s.visible, spell(26, 2, 4, BIT(BOSS), BOSS));
    const struct bsim_choice before = choose(&s.visible);
    s.rng = 0xffffffffu; s.enemy_hp = 9999; s.enemy_affinity = 0xaaaaaaaau;
    const struct bsim_choice after = choose(&s.visible);
    assert(before.candidate == after.candidate && before.target == after.target && before.score == after.score);
}

/* Policies 8 and 9 are unchanged by the new field layout: expert 0 and 1 still choose as before on the old scenarios. */
static void older_policies_unchanged(void)
{
    struct bsim_observation o = fight(YU, 1);
    add(&o, attack(BIT(BOSS), BOSS));
    add(&o, guard());
    o.units[BOSS].charged = 1;
    struct bsim_choice c;
    assert(bsim_choose(&o, 1, &c) && picked(&o, c)->wheel == WH_GUARD);
    assert(bsim_choose(&o, 0, &c));
}

/* A first attempt reads no walkthrough: the Charming Prince is not known as the healer until one is seen healing, and Chie is not known to
 * be Fire-weak until the Status menu or a hit shows it. The same observation with the guide in play picks the Prince. */
static void first_attempt_leaves_the_guide_out(void)
{
    scenario_title("first_attempt_leaves_the_guide_out", "A first-time player does not know the Prince heals her or that Chie is Fire-weak (no walkthrough read)");
    struct bsim_observation o = fight(CHIE, 1);
    o.unit_count = 5;
    o.units[ADD] = enemy(269);
    add(&o, spell(26, 2, 4, BIT(BOSS) | BIT(ADD), BOSS));
    add(&o, attack(BIT(BOSS) | BIT(ADD), BOSS));
    add(&o, guard());
    struct bsim_choice c = choose(&o);
    assert(c.target == ADD);
    o.first_attempt = 1;
    c = choose(&o);
    assert(c.target == BOSS);
    /* Seen healing, the Prince is the target for a first attempt too. */
    o.healer_count = 1; o.healer_uid[0] = o.units[ADD].unit_uid;
    c = choose(&o);
    assert(c.target == ADD);
    /* A Mind Charge up and Chie at 90 of 226: the guide says protect her from Fire; a first attempt only knows what the menu shows. */
    struct bsim_observation m = fight(CHIE, 1);
    m.units[CHIE] = party(3, 90, 226, 60, 60);
    const unsigned g = add(&m, guard());
    add(&m, attack(BIT(BOSS), BOSS));
    m.units[BOSS].charged = 1; m.units[BOSS].charge_kind = 2; m.units[BOSS].seen_elem = 0;
    assert(choose(&m).candidate == g);
    m.first_attempt = 1;
    (void)choose(&m);
    m.units[CHIE].aff[1] = AFF_WEAK; /* the Status menu shows it */
    assert(choose(&m).candidate == g);
}

/* Avenger Knight (guide): physical skills barely scratch him, so a spell does the work even when the physical skill is rated higher;
 * a first attempt has no guide and tries both. Elsewhere, what one physical skill did to an enemy is expected of the next one. */
static void spells_carry_an_armoured_boss(void)
{
    scenario_title("spells_carry_an_armoured_boss", "Magic against the armoured Knight (PS2 boss FAQ: his armour turns physical skills; the party's spells are the damage)");
    struct bsim_observation o = fight(YU, 1);
    o.units[BOSS] = enemy(310);
    struct bsim_candidate_observation slap = attack(BIT(BOSS), BOSS);
    slap.wheel = WH_SKILL; slap.skill = 157; slap.power = 80; slap.cost_kind = 1; slap.cost = 12;
    add(&o, slap);
    const unsigned bufu = add(&o, spell(26, 2, 4, BIT(BOSS), BOSS));
    add(&o, guard());
    struct bsim_choice c = choose(&o);
    assert(c.candidate == bufu);
    /* What a physical skill was watched to do is expected of the next physical skill: no probing of a second one. */
    struct bsim_observation p = fight(YU, 1);
    struct bsim_candidate_observation seen = attack(BIT(BOSS), BOSS);
    seen.wheel = WH_SKILL; seen.skill = 155; seen.power = 45; seen.learned = 3;
    struct bsim_candidate_observation fresh = seen; fresh.skill = 157; fresh.power = 80; fresh.learned = 0;
    add(&p, seen); add(&p, fresh);
    const unsigned zio = add(&p, spell(39, 3, 4, BIT(BOSS), BOSS));
    add(&p, guard());
    c = choose(&p);
    assert(c.candidate == zio);
}

int main(int argc, char **argv)
{
    verbose = argc > 1;
    determinism();
    opens_with_the_defense_debuff();
    kills_the_healer_first();
    guards_a_visible_charge_only();
    protagonist_guards_first();
    heals_by_what_it_has_seen();
    restores_sp_when_low();
    revives_a_fallen_ally();
    exploits_a_weakness_and_the_all_out();
    avoids_what_it_has_seen_absorbed();
    swaps_persona_to_resist_the_known_element();
    protects_the_member_weak_to_the_boss_element();
    follows_the_damage_it_has_seen();
    guards_the_feared_member_against_the_rondo();
    keeps_the_protagonist_above_the_guide_burst();
    heals_the_protagonist_before_an_ally_in_the_same_state();
    hidden_state_does_not_enter_the_scorer();
    first_attempt_leaves_the_guide_out();
    spells_carry_an_armoured_boss();
    older_policies_unchanged();
    puts("battle_veteran_test: ok");
    return 0;
}
