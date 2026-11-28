// SPDX-License-Identifier: Apache-2.0
/* Nebula Raiders gameplay model: a swaying alien formation whose members peel
 * off in looping dives. Pure C, fixed 30 Hz ticks, no drawing or hardware. All
 * mutable state lives in the instance so replays are deterministic. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "include/app_game.h"

#define PI_F 3.14159265f

enum {
    START_LIVES = 3,
    MAX_LIVES = 6,
    BONUS_LIFE_FIRST = 7000,
    BONUS_LIFE_STEP = 15000,
    RESPAWN_DELAY = 60,        /* Minimum ticks between death and respawn. */
    RESPAWN_GIVE_UP = 180,     /* Respawn even if divers are still out. */
    INVULNERABLE_TICKS = 60,
    BANNER_TICKS = 75,
    GAME_OVER_LOCK = 45,       /* Ignore taps briefly so a death tap does not restart. */
    FLASH_TICKS = 6,
    SWAY_PERIOD = 240,
    PEEL_TICKS = 24,           /* Looping climb before the attack run. */
    POPUP_TICKS = 36,
    MAX_DIVERS = 6,
    LAST_STAND_ALIENS = 5,     /* At or below this count, everyone dives. */
};

static const float SLOT_DX = 46.0f;
static const float SLOT_DY = 36.0f;
static const float FORMATION_TOP = 80.0f;
static const float SWAY_AMPLITUDE = 54.0f;
static const float PLAYER_BOTTOM_GAP = 58.0f;
static const float PLAYER_EDGE = 22.0f;
static const float PLAYER_SPEED = 13.0f;
static const float SHOT_SPEED = 15.0f;
static const float ALIEN_HALF_W = 15.0f;
static const float ALIEN_HALF_H = 12.0f;
static const float PLAYER_HALF_W = 14.0f;
static const float PLAYER_HALF_H = 11.0f;
static const float ENTRY_SPEED = 6.5f;
static const float RETURN_SPEED = 4.5f;
static const float PEEL_TURN = 0.135f;   /* Radians per tick; ~PI over PEEL_TICKS. */

/* Formation roster: row, first column and count per row. */
static const struct {
    uint8_t kind, first_col, count;
} k_rows[APP_GAME_FORMATION_ROWS] = {
    {APP_GAME_ALIEN_ORB, 2, 4},
    {APP_GAME_ALIEN_MANTIS, 1, 6},
    {APP_GAME_ALIEN_WASP, 0, 8},
    {APP_GAME_ALIEN_WASP, 0, 8},
};

/* Points: [kind][0] in formation, [kind][1] while diving. */
static const uint16_t k_points[3][2] = {{30, 60}, {50, 100}, {80, 200}};

typedef enum {
    DIVE_PEEL = 0,
    DIVE_ATTACK,
    DIVE_ESCORT,
} dive_stage_t;

typedef struct {
    float heading, speed;     /* Radians (screen axes) and pixels per tick. */
    float off_x, off_y;       /* Escort offset from leader. */
    float aim_off;            /* Horizontal miss offset from the player, pixels. */
    uint16_t timer;           /* Stage ticks, or entry delay while ENTERING. */
    uint16_t shot_cd;
    uint8_t stage;            /* dive_stage_t */
    int8_t turn;              /* Peel direction, -1 or +1. */
    int8_t leader;            /* Orb index while escorting, else -1. */
    uint8_t shots_left;
    uint8_t col, row;
} alien_ai_t;

struct app_game {
    app_game_config_t config;
    app_game_snapshot_t input;
    app_game_world_t world;
    alien_ai_t ai[APP_GAME_MAX_ALIENS];
    uint32_t rng;
    uint32_t next_bonus;
    uint16_t dive_timer;
    uint16_t respawn_timer;
    bool press_latched;       /* Press edge seen since the last tick. */
    float target_x;
};

/* ---- helpers ---------------------------------------------------------- */

static uint32_t rng_next(app_game_handle_t g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static uint32_t rng_below(app_game_handle_t g, uint32_t n)
{
    return n ? rng_next(g) % n : 0;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static float wrap_angle(float a)
{
    while (a > PI_F) {
        a -= 2.0f * PI_F;
    }
    while (a < -PI_F) {
        a += 2.0f * PI_F;
    }
    return a;
}

static void slot_position(const app_game_handle_t g, int i, float *x, float *y)
{
    const float centre = g->config.width * 0.5f;
    *x = centre + ((float)g->ai[i].col - (APP_GAME_FORMATION_COLS - 1) * 0.5f) * SLOT_DX
         + g->world.formation_dx;
    *y = FORMATION_TOP + (float)g->ai[i].row * SLOT_DY;
}

static void spawn_particles(app_game_handle_t g, float x, float y, int count,
                            uint8_t color, float speed)
{
    app_game_world_t *w = &g->world;
    for (int i = 0, made = 0; i < APP_GAME_MAX_PARTICLES && made < count; ++i) {
        app_game_particle_t *p = &w->particles[i];
        if (p->life) {
            continue;
        }
        const float angle = (float)rng_below(g, 628) * 0.01f;
        const float mag = speed * (0.3f + (float)rng_below(g, 100) * 0.007f);
        *p = (app_game_particle_t) {
            x, y, cosf(angle) * mag, sinf(angle) * mag,
            (uint8_t)(14 + rng_below(g, 14)), color
        };
        ++made;
    }
}

static void spawn_popup(app_game_handle_t g, float x, float y, uint16_t points)
{
    for (int i = 0; i < APP_GAME_MAX_POPUPS; ++i) {
        if (!g->world.popups[i].life) {
            g->world.popups[i] = (app_game_popup_t) {x, y, points, POPUP_TICKS};
            return;
        }
    }
}

static void add_score(app_game_handle_t g, uint32_t points)
{
    app_game_world_t *w = &g->world;
    w->score += points;
    if (w->score > w->hi_score) {
        w->hi_score = w->score;
    }
    if (w->score >= g->next_bonus) {
        g->next_bonus += BONUS_LIFE_STEP;
        if (w->lives < MAX_LIVES) {
            ++w->lives;
        }
    }
}

static int count_mode(const app_game_handle_t g, app_game_alien_mode_t mode)
{
    int n = 0;
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        n += g->world.aliens[i].mode == mode;
    }
    return n;
}

static void clear_projectiles(app_game_handle_t g)
{
    g->world.shot.active = false;
    memset(g->world.bolts, 0, sizeof(g->world.bolts));
}

/* ---- waves and phases ------------------------------------------------- */

static void spawn_wave(app_game_handle_t g, uint16_t base_delay)
{
    app_game_world_t *w = &g->world;
    int i = 0;
    for (int row = 0; row < APP_GAME_FORMATION_ROWS; ++row) {
        for (int k = 0; k < k_rows[row].count; ++k, ++i) {
            alien_ai_t *ai = &g->ai[i];
            memset(ai, 0, sizeof(*ai));
            ai->col = (uint8_t)(k_rows[row].first_col + k);
            ai->row = (uint8_t)row;
            ai->leader = -1;
            /* Bottom rows arrive first, alternating sides, in a short stream. */
            ai->timer = (uint16_t)(base_delay + (APP_GAME_FORMATION_ROWS - 1 - row) * 14 + k * 3);
            float sx, sy;
            slot_position(g, i, &sx, &sy);
            const bool left = ai->col < APP_GAME_FORMATION_COLS / 2;
            w->aliens[i] = (app_game_alien_t) {
                .x = sx + (left ? -170.0f : 170.0f),
                .y = -40.0f - (float)row * 12.0f,
                .kind = k_rows[row].kind,
                .mode = APP_GAME_ALIEN_ENTERING,
                .hp = k_rows[row].kind == APP_GAME_ALIEN_ORB ? 2 : 1,
            };
        }
    }
    w->aliens_left = (uint8_t)i;
    w->banner = BANNER_TICKS;
    g->dive_timer = 60;
}

static void respawn_player(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    w->player_x = g->config.width * 0.5f;
    w->player_y = g->config.height - PLAYER_BOTTOM_GAP;
    w->player_alive = true;
    w->invulnerable = INVULNERABLE_TICKS;
    g->target_x = w->player_x;
    g->respawn_timer = 0;
}

static void set_phase(app_game_handle_t g, app_game_phase_t phase)
{
    g->world.phase = phase;
    g->world.phase_ticks = 0;
}

static void start_game(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    const uint32_t hi = w->hi_score;
    const uint32_t tick = w->tick;
    memset(w, 0, sizeof(*w));
    w->hi_score = hi;
    w->tick = tick;
    w->paused = g->input.paused;
    w->lives = START_LIVES;
    w->wave = 1;
    g->next_bonus = BONUS_LIFE_FIRST;
    /* Seed from the start tick so each game differs yet replays stay exact. */
    g->rng = 0xA5C3u ^ (tick * 2654435761u);
    respawn_player(g);
    w->invulnerable = 0;
    spawn_wave(g, 20);
    set_phase(g, APP_GAME_PHASE_PLAYING);
}

static void kill_player(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    w->player_alive = false;
    if (w->lives) {
        --w->lives;
    }
    g->respawn_timer = 0;
    spawn_particles(g, w->player_x, w->player_y, 40, 3, 5.5f);
    spawn_particles(g, w->player_x, w->player_y, 20, 0, 3.0f);
}

/* ---- aliens ----------------------------------------------------------- */

static void kill_alien(app_game_handle_t g, int i)
{
    app_game_alien_t *a = &g->world.aliens[i];
    const bool diving = a->mode == APP_GAME_ALIEN_DIVING;
    const uint16_t points = k_points[a->kind][diving];
    a->mode = APP_GAME_ALIEN_DEAD;
    a->hp = 0;
    --g->world.aliens_left;
    add_score(g, points);
    spawn_particles(g, a->x, a->y, 18, (uint8_t)(1 + a->kind), 4.5f);
    spawn_particles(g, a->x, a->y, 6, 0, 2.0f);
    if (diving) {
        spawn_popup(g, a->x, a->y, points);
    }
}

static void hit_alien(app_game_handle_t g, int i)
{
    app_game_alien_t *a = &g->world.aliens[i];
    a->flash = FLASH_TICKS;
    if (a->hp > 1) {
        --a->hp;
        add_score(g, 10);
        spawn_particles(g, a->x, a->y, 6, 4, 2.5f);
        return;
    }
    kill_alien(g, i);
}

static bool fly_to(app_game_alien_t *a, float tx, float ty, float speed)
{
    const float dx = tx - a->x;
    const float dy = ty - a->y;
    const float dist = sqrtf(dx * dx + dy * dy);
    if (dist <= speed) {
        a->x = tx;
        a->y = ty;
        return true;
    }
    a->x += dx / dist * speed;
    a->y += dy / dist * speed;
    return false;
}

static void begin_dive(app_game_handle_t g, int i, int leader)
{
    app_game_alien_t *a = &g->world.aliens[i];
    alien_ai_t *ai = &g->ai[i];
    const uint8_t wave = g->world.wave;
    a->mode = APP_GAME_ALIEN_DIVING;
    ai->timer = 0;
    ai->heading = -PI_F * 0.5f;
    ai->speed = 3.5f;
    ai->turn = a->x < g->config.width * 0.5f ? -1 : 1;
    ai->shots_left = (uint8_t)(1 + (wave > 6 ? 3 : wave / 2));
    ai->shot_cd = (uint16_t)(12 + rng_below(g, 20));
    ai->leader = (int8_t)leader;
    /* Divers aim near, not at, the ship; later waves aim tighter. */
    const int spread = wave > 8 ? 30 : 70 - wave * 5;
    ai->aim_off = (float)((int)rng_below(g, (uint32_t)(spread * 2 + 1)) - spread);
    ai->stage = leader >= 0 ? DIVE_ESCORT : DIVE_PEEL;
    if (leader >= 0) {
        const app_game_alien_t *l = &g->world.aliens[leader];
        ai->off_x = clampf(a->x - l->x, -34.0f, 34.0f);
        ai->off_y = 22.0f;
    }
}

static void alien_fire(app_game_handle_t g, const app_game_alien_t *a)
{
    const app_game_world_t *w = &g->world;
    for (int b = 0; b < APP_GAME_MAX_BOLTS; ++b) {
        app_game_bolt_t *bolt = &g->world.bolts[b];
        if (bolt->active) {
            continue;
        }
        const float vy = clampf(4.5f + w->wave * 0.25f, 4.5f, 7.5f);
        const float ticks = (w->player_y - a->y) / vy;
        const float vx = ticks > 1.0f ? clampf((w->player_x - a->x) / ticks, -1.6f, 1.6f) : 0.0f;
        *bolt = (app_game_bolt_t) {a->x, a->y + ALIEN_HALF_H, vx, vy, true};
        return;
    }
}

static void update_dive(app_game_handle_t g, int i)
{
    app_game_world_t *w = &g->world;
    app_game_alien_t *a = &w->aliens[i];
    alien_ai_t *ai = &g->ai[i];
    const float max_speed = clampf(4.4f + w->wave * 0.3f, 4.4f, 8.0f);

    if (ai->stage == DIVE_ESCORT) {
        const app_game_alien_t *l = &w->aliens[ai->leader];
        if (l->mode != APP_GAME_ALIEN_DIVING) {
            /* Leader lost: break off into an independent attack run. */
            ai->stage = DIVE_ATTACK;
            ai->heading = PI_F * 0.5f;
            ai->speed = g->ai[ai->leader].speed;
            ai->leader = -1;
        } else {
            a->x += (l->x + ai->off_x - a->x) * 0.35f;
            a->y += (l->y + ai->off_y - a->y) * 0.35f;
        }
    }
    if (ai->stage == DIVE_PEEL) {
        ai->heading = wrap_angle(ai->heading + PEEL_TURN * (float)ai->turn);
        if (++ai->timer >= PEEL_TICKS) {
            ai->stage = DIVE_ATTACK;
        }
    } else if (ai->stage == DIVE_ATTACK) {
        /* Commit to the line well above the ship so a dodge can work. */
        if (a->y < w->player_y - 150.0f) {
            float desired = atan2f(w->player_y - a->y, w->player_x + ai->aim_off - a->x);
            desired = clampf(desired, PI_F * 0.22f, PI_F * 0.78f);
            const float diff = wrap_angle(desired - ai->heading);
            const float rate = 0.035f + w->wave * 0.004f;
            ai->heading = wrap_angle(ai->heading + clampf(diff, -rate, rate));
        }
        ai->speed = ai->speed < max_speed ? ai->speed + 0.12f : max_speed;
    }
    if (ai->stage != DIVE_ESCORT) {
        a->x += cosf(ai->heading) * ai->speed;
        a->y += sinf(ai->heading) * ai->speed;
    }

    if (ai->shot_cd) {
        --ai->shot_cd;
    } else if (ai->shots_left && w->player_alive && a->y > 120.0f &&
               a->y < w->player_y - 140.0f) {
        alien_fire(g, a);
        --ai->shots_left;
        ai->shot_cd = (uint16_t)(14 + rng_below(g, 10));
    }

    if (a->y > g->config.height + 30.0f || a->x < -60.0f || a->x > g->config.width + 60.0f) {
        float sx, sy;
        slot_position(g, i, &sx, &sy);
        a->mode = APP_GAME_ALIEN_RETURNING;
        a->x = sx;
        a->y = -30.0f;
    }
}

static void schedule_dives(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    if (!w->player_alive || w->banner || count_mode(g, APP_GAME_ALIEN_ENTERING)) {
        return;
    }
    if (g->dive_timer) {
        --g->dive_timer;
        return;
    }
    const bool last_stand = w->aliens_left <= LAST_STAND_ALIENS;
    int max_divers = 2 + w->wave / 2;
    max_divers = max_divers > MAX_DIVERS ? MAX_DIVERS : max_divers;
    if (last_stand) {
        max_divers = w->aliens_left;
    }
    const int base = 70 - 6 * (w->wave > 8 ? 8 : w->wave);
    g->dive_timer = (uint16_t)(last_stand ? 12 + rng_below(g, 12) : base + rng_below(g, 40));
    if (count_mode(g, APP_GAME_ALIEN_DIVING) >= max_divers) {
        return;
    }

    int candidates[APP_GAME_MAX_ALIENS];
    int n = 0;
    int orbs[4];
    int n_orbs = 0;
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        if (w->aliens[i].mode != APP_GAME_ALIEN_FORMATION) {
            continue;
        }
        candidates[n++] = i;
        if (w->aliens[i].kind == APP_GAME_ALIEN_ORB && n_orbs < 4) {
            orbs[n_orbs++] = i;
        }
    }
    if (!n) {
        return;
    }
    if (n_orbs && rng_below(g, 100) < 30) {
        /* Orb raid: up to two neighbouring mantises fly escort. */
        const int leader = orbs[rng_below(g, (uint32_t)n_orbs)];
        begin_dive(g, leader, -1);
        int escorts = 0;
        for (int i = 0; i < APP_GAME_MAX_ALIENS && escorts < 2; ++i) {
            const int dc = (int)g->ai[i].col - (int)g->ai[leader].col;
            if (w->aliens[i].mode == APP_GAME_ALIEN_FORMATION &&
                    w->aliens[i].kind == APP_GAME_ALIEN_MANTIS && dc >= -1 && dc <= 1) {
                begin_dive(g, i, leader);
                ++escorts;
            }
        }
        return;
    }
    begin_dive(g, candidates[rng_below(g, (uint32_t)n)], -1);
}

static void update_aliens(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    w->formation_dx = SWAY_AMPLITUDE * sinf(2.0f * PI_F * (float)(w->tick % SWAY_PERIOD) / SWAY_PERIOD);
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        app_game_alien_t *a = &w->aliens[i];
        if (a->mode == APP_GAME_ALIEN_DEAD) {
            continue;
        }
        if (a->flash) {
            --a->flash;
        }
        float sx, sy;
        slot_position(g, i, &sx, &sy);
        switch (a->mode) {
        case APP_GAME_ALIEN_FORMATION:
            a->x = sx;
            a->y = sy;
            break;
        case APP_GAME_ALIEN_ENTERING:
            if (g->ai[i].timer) {
                --g->ai[i].timer;
            } else if (fly_to(a, sx, sy, ENTRY_SPEED)) {
                a->mode = APP_GAME_ALIEN_FORMATION;
            }
            break;
        case APP_GAME_ALIEN_RETURNING:
            if (fly_to(a, sx, sy, RETURN_SPEED)) {
                a->mode = APP_GAME_ALIEN_FORMATION;
            }
            break;
        case APP_GAME_ALIEN_DIVING:
            update_dive(g, i);
            break;
        default:
            break;
        }
    }
    schedule_dives(g);
}

/* ---- player, shots and collisions ------------------------------------ */

static bool overlap(float ax, float ay, float ahw, float ahh,
                    float bx, float by, float bhw, float bhh)
{
    return fabsf(ax - bx) < ahw + bhw && fabsf(ay - by) < ahh + bhh;
}

static void update_player(app_game_handle_t g, bool fire)
{
    app_game_world_t *w = &g->world;
    if (w->player_alive) {
        if (g->input.pointer_down) {
            g->target_x = (float)g->input.pointer_x;
        }
        const float dx = clampf(g->target_x - w->player_x, -PLAYER_SPEED, PLAYER_SPEED);
        w->player_x = clampf(w->player_x + dx, PLAYER_EDGE, g->config.width - PLAYER_EDGE);
        if (w->invulnerable) {
            --w->invulnerable;
        }
        if (fire && !w->shot.active) {
            w->shot = (app_game_bolt_t) {w->player_x, w->player_y - 16.0f, 0.0f, -SHOT_SPEED, true};
        }
        return;
    }
    ++g->respawn_timer;
    if (!w->lives) {
        if (g->respawn_timer >= RESPAWN_DELAY) {
            set_phase(g, APP_GAME_PHASE_GAME_OVER);
        }
        return;
    }
    const bool skies_clear = !count_mode(g, APP_GAME_ALIEN_DIVING);
    if (g->respawn_timer >= RESPAWN_GIVE_UP ||
            (g->respawn_timer >= RESPAWN_DELAY && skies_clear)) {
        respawn_player(g);
    }
}

static void update_shot(app_game_handle_t g)
{
    app_game_bolt_t *s = &g->world.shot;
    if (!s->active) {
        return;
    }
    s->y += s->vy;
    if (s->y < -12.0f) {
        s->active = false;
        return;
    }
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        const app_game_alien_t *a = &g->world.aliens[i];
        if (a->mode == APP_GAME_ALIEN_DEAD || a->y < 0.0f) {
            continue;
        }
        /* Shot box is swept over its travel so fast shots cannot tunnel. */
        if (overlap(s->x, s->y + 8.0f, 2.0f, 10.0f, a->x, a->y, ALIEN_HALF_W, ALIEN_HALF_H)) {
            s->active = false;
            hit_alien(g, i);
            return;
        }
    }
}

static void update_bolts(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    const bool vulnerable = w->player_alive && !w->invulnerable;
    for (int b = 0; b < APP_GAME_MAX_BOLTS; ++b) {
        app_game_bolt_t *bolt = &w->bolts[b];
        if (!bolt->active) {
            continue;
        }
        bolt->x += bolt->vx;
        bolt->y += bolt->vy;
        if (bolt->y > g->config.height + 10.0f) {
            bolt->active = false;
        } else if (vulnerable && overlap(bolt->x, bolt->y, 2.0f, 5.0f, w->player_x, w->player_y,
                                         PLAYER_HALF_W, PLAYER_HALF_H)) {
            bolt->active = false;
            kill_player(g);
            return;
        }
    }
    if (!vulnerable) {
        return;
    }
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        const app_game_alien_t *a = &w->aliens[i];
        if (a->mode == APP_GAME_ALIEN_DIVING &&
                overlap(a->x, a->y, ALIEN_HALF_W - 2.0f, ALIEN_HALF_H - 2.0f,
                        w->player_x, w->player_y, PLAYER_HALF_W, PLAYER_HALF_H)) {
            kill_alien(g, i);
            kill_player(g);
            return;
        }
    }
}

static void update_effects(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    for (int i = 0; i < APP_GAME_MAX_PARTICLES; ++i) {
        app_game_particle_t *p = &w->particles[i];
        if (p->life) {
            p->x += p->vx;
            p->y += p->vy;
            p->vx *= 0.94f;
            p->vy *= 0.94f;
            --p->life;
        }
    }
    for (int i = 0; i < APP_GAME_MAX_POPUPS; ++i) {
        app_game_popup_t *p = &w->popups[i];
        if (p->life) {
            p->y -= 0.7f;
            --p->life;
        }
    }
}

static void update_playing(app_game_handle_t g, bool press)
{
    app_game_world_t *w = &g->world;
    if (w->banner) {
        --w->banner;
    }
    update_player(g, g->input.pointer_down || press);
    update_shot(g);
    update_aliens(g);
    update_bolts(g);
    if (w->phase == APP_GAME_PHASE_PLAYING && !w->aliens_left) {
        if (w->wave < 255) {
            ++w->wave;
        }
        clear_projectiles(g);
        spawn_wave(g, 40);
    }
}

/* ---- public API ------------------------------------------------------- */

app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *ret_handle)
{
    if (!ret_handle) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    *ret_handle = NULL;
    if (!config || !config->width || !config->height) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    app_game_handle_t game = calloc(1, sizeof(*game));
    if (!game) {
        return APP_GAME_NO_MEMORY;
    }
    game->config = *config;
    app_game_reset(game);
    *ret_handle = game;
    return APP_GAME_OK;
}

void app_game_destroy(app_game_handle_t *handle)
{
    if (handle) {
        free(*handle);
        *handle = NULL;
    }
}

void app_game_reset(app_game_handle_t game)
{
    if (!game) {
        return;
    }
    const uint32_t hi = game->world.hi_score;
    const app_game_config_t config = game->config;
    memset(game, 0, sizeof(*game));
    game->config = config;
    game->world.hi_score = hi;
    game->world.player_x = config.width * 0.5f;
    game->world.player_y = config.height - PLAYER_BOTTOM_GAP;
    game->rng = 0x1234567u;
    set_phase(game, APP_GAME_PHASE_TITLE);
}

void app_game_set_paused(app_game_handle_t game, bool paused)
{
    if (game) {
        game->input.paused = paused;
        game->world.paused = paused;
    }
}

void app_game_set_pointer(app_game_handle_t game, int32_t x, int32_t y, bool pressed)
{
    if (!game) {
        return;
    }
    if (pressed && !game->input.pointer_down) {
        game->press_latched = true;
    }
    game->input.pointer_x = x < 0 ? 0 : (x >= game->config.width ? game->config.width - 1 : x);
    game->input.pointer_y = y < 0 ? 0 : (y >= game->config.height ? game->config.height - 1 : y);
    game->input.pointer_down = pressed;
}

void app_game_update(app_game_handle_t game)
{
    if (!game || game->input.paused) {
        return;
    }
    app_game_world_t *w = &game->world;
    const bool press = game->press_latched;
    game->press_latched = false;
    ++game->input.tick;
    ++w->tick;
    if (w->phase_ticks < UINT16_MAX) {
        ++w->phase_ticks;
    }
    switch (w->phase) {
    case APP_GAME_PHASE_TITLE:
        if (press) {
            start_game(game);
        }
        break;
    case APP_GAME_PHASE_PLAYING:
        update_playing(game, press);
        break;
    case APP_GAME_PHASE_GAME_OVER:
        update_aliens(game);
        update_bolts(game);
        if (press && w->phase_ticks >= GAME_OVER_LOCK) {
            start_game(game);
        }
        break;
    }
    update_effects(game);
}

app_game_snapshot_t app_game_read(app_game_handle_t game)
{
    return game ? game->input : (app_game_snapshot_t) {
        0
    };
}

const app_game_world_t *app_game_world(app_game_handle_t game)
{
    return game ? &game->world : NULL;
}

uint32_t app_game_state_hash(app_game_handle_t game)
{
    if (!game) {
        return 0;
    }
    const app_game_world_t *w = &game->world;
    uint32_t h = 2166136261u;
#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
    MIX(w->phase);
    MIX(w->tick);
    MIX(w->score);
    MIX(w->wave);
    MIX(w->lives);
    MIX(w->aliens_left);
    MIX(w->player_alive);
    MIX((int32_t)w->player_x);
    MIX(w->shot.active);
    MIX((int32_t)w->shot.y);
    MIX(game->rng);
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        MIX(w->aliens[i].mode);
        MIX(w->aliens[i].hp);
        MIX((int32_t)w->aliens[i].x);
        MIX((int32_t)w->aliens[i].y);
    }
#undef MIX
    return h;
}
