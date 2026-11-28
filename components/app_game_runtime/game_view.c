// SPDX-License-Identifier: Apache-2.0
/* Nebula Raiders renderer. Procedural pixel-art sprites drawn as merged
 * horizontal runs with the engine's accelerated rectangle/text calls only,
 * so the Host and device produce identical RGB565 frames without assets. */
#include <stdio.h>
#include "private/game_view.h"
#include "raylib_lite_raylib.h"

enum { SPRITE_SCALE = 3, MINI_SCALE = 2, HUD_TEXT = 20, BIG_TEXT = 40 };
/* The panel has ~60 px rounded corners; keep corner HUD items inside the arc. */
enum { HUD_SIDE = 46, HUD_TOP = 12 };

typedef struct {
    int w, h;
    const char *rows[10];   /* '.' transparent, 'a'..'d' palette index 0..3. */
} sprite_t;

/* ---- palette ---------------------------------------------------------- */

static const Color C_WHITE = {255, 255, 255, 255};
static const Color C_SPACE = {3, 4, 16, 255};
static const Color C_CYAN = {80, 220, 255, 255};
static const Color C_GOLD = {255, 200, 60, 255};
static const Color C_RED = {255, 70, 80, 255};
static const Color C_DIM = {120, 130, 170, 255};
static const Color C_VIOLET = {200, 90, 255, 255};

static const Color k_wasp_pal[4] = {{150, 225, 255, 255}, {255, 200, 40, 255}, {70, 40, 20, 255}, {0}};
static const Color k_mantis_pal[4] = {{70, 220, 110, 255}, {200, 255, 120, 255}, {255, 60, 60, 255}, {0}};
static const Color k_orb_pal[4] = {{230, 90, 255, 255}, {110, 40, 200, 255}, {255, 210, 80, 255}, {0}};
static const Color k_orb_hurt_pal[4] = {{255, 120, 120, 255}, {150, 30, 60, 255}, {255, 210, 80, 255}, {0}};
static const Color k_ship_pal[4] = {{255, 255, 255, 255}, {175, 195, 230, 255}, {255, 70, 70, 255}, {255, 150, 40, 255}};
static const Color k_ship_pal_alt[4] = {{255, 255, 255, 255}, {175, 195, 230, 255}, {255, 70, 70, 255}, {255, 230, 90, 255}};

/* Particle colours by model palette index: spark, wasp, mantis, ship, orb. */
static const Color k_particle[5] = {
    {255, 255, 255, 255}, {255, 200, 40, 255}, {90, 240, 130, 255},
    {255, 140, 40, 255}, {210, 100, 255, 255}
};

/* ---- sprites (original designs) --------------------------------------- */

static const sprite_t k_wasp[2] = {
    {11, 9, {"aa.......aa", "aaa..b..aaa", ".aaabbbaaa.", "...bcbcb...", "...bbbbb...",
             "....ccc....", "....bbb....", "....ccc....", ".....b....."}},
    {11, 9, {"...........", ".....b.....", "....bbb....", "aaabcbcbaaa", "aaabbbbbaaa",
             ".aa.ccc.aa.", "....bbb....", "....ccc....", ".....b....."}},
};

static const sprite_t k_mantis[2] = {
    {11, 9, {"b.........b", "bb...a...bb", ".b..aaa..b.", ".bbacacabb.", "...aaaaa...",
             "..aaaaaaa..", "..a.aaa.a..", "..a..a..a..", ".a.......a."}},
    {11, 9, {"...b...b...", "..bb.a.bb..", ".b..aaa..b.", ".bbacacabb.", "...aaaaa...",
             "..aaaaaaa..", "..a.aaa.a..", ".a...a...a.", "a.........a"}},
};

static const sprite_t k_orb[2] = {
    {11, 9, {"...aaaaa...", "..abbbbba..", ".abcbbbcba.", "aaaaaaaaaaa", "cabbbbbbbac",
             ".abbbbbbba.", "..abbbbba..", "...aaaaa...", "....c.c...."}},
    {11, 9, {"...aaaaa...", "..abbbbba..", ".abbcbcbba.", "caaaaaaaaac", "aabbbbbbbaa",
             ".abbbbbbba.", "..abbbbba..", "...aaaaa...", "...c...c..."}},
};

static const sprite_t k_ship = {
    13, 10, {"......a......", "......a......", ".....aba.....", ".....bbb.....",
             "..c..bbb..c..", "..c.bbcbb.c..", ".cbbbbcbbbbc.", "cbbbbbbbbbbbc",
             "bbb.bbbbb.bbb", "dd...ddd...dd"}
};

/* Draw a sprite centred at (cx, cy), merging same-colour runs per row. */
static void draw_sprite(const sprite_t *s, float cx, float cy, int scale,
                        const Color pal[4], bool flash)
{
    const int x0 = (int)cx - s->w * scale / 2;
    const int y0 = (int)cy - s->h * scale / 2;
    for (int r = 0; r < s->h; ++r) {
        const char *row = s->rows[r];
        int c = 0;
        while (c < s->w) {
            const char ch = row[c];
            int run = 1;
            while (c + run < s->w && row[c + run] == ch) {
                ++run;
            }
            if (ch >= 'a' && ch <= 'd') {
                DrawRectangle(x0 + c * scale, y0 + r * scale, run * scale, scale,
                              flash ? C_WHITE : pal[ch - 'a']);
            }
            c += run;
        }
    }
}

static Color dim(Color c, int num, int den)
{
    return (Color) {
        (unsigned char)(c.r * num / den), (unsigned char)(c.g * num / den),
        (unsigned char)(c.b * num / den), 255
    };
}

static void draw_centered(const char *text, int y, int size, Color color)
{
    DrawText(text, (GetScreenWidth() - MeasureText(text, size)) / 2, y, size, color);
}

static void draw_alien_kind(uint8_t kind, uint8_t hp, float x, float y, int frame, bool flash)
{
    switch (kind) {
    case APP_GAME_ALIEN_ORB:
        draw_sprite(&k_orb[frame], x, y, SPRITE_SCALE, hp > 1 ? k_orb_pal : k_orb_hurt_pal, flash);
        break;
    case APP_GAME_ALIEN_MANTIS:
        draw_sprite(&k_mantis[frame], x, y, SPRITE_SCALE, k_mantis_pal, flash);
        break;
    default:
        draw_sprite(&k_wasp[frame], x, y, SPRITE_SCALE, k_wasp_pal, flash);
        break;
    }
}

/* ---- scene layers ----------------------------------------------------- */

static void draw_starfield(uint32_t tick)
{
    ClearBackground(C_SPACE);
    for (int i = 0; i < 90; ++i) {
        const uint32_t seed = (uint32_t)i * 2654435761u;
        const int layer = i % 3;
        const int x = (int)(seed % 480u);
        const int y = (int)((seed / 480u + tick * (uint32_t)(layer + 1)) % 480u);
        const bool twinkle = ((tick / 6u + (uint32_t)i) % 11u) == 0;
        if (layer == 2) {
            DrawRectangle(x, y, 2, 2, twinkle ? C_CYAN : (Color){200, 210, 255, 255});
        } else {
            DrawPixel(x, y, layer ? (Color){110, 120, 170, 255} : (Color){60, 64, 110, 255});
        }
    }
}

static void draw_aliens(const app_game_world_t *w)
{
    const int formation_frame = (int)(w->tick / 16u) & 1;
    const int dive_frame = (int)(w->tick / 4u) & 1;
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        const app_game_alien_t *a = &w->aliens[i];
        if (a->mode == APP_GAME_ALIEN_DEAD || a->y < -20.0f) {
            continue;
        }
        const int frame = a->mode == APP_GAME_ALIEN_FORMATION ? formation_frame : dive_frame;
        draw_alien_kind(a->kind, a->hp, a->x, a->y, frame, a->flash & 2);
    }
}

static void draw_projectiles(const app_game_world_t *w)
{
    if (w->shot.active) {
        DrawRectangle((int)w->shot.x - 2, (int)w->shot.y - 6, 4, 14, C_CYAN);
        DrawRectangle((int)w->shot.x - 1, (int)w->shot.y - 6, 2, 10, C_WHITE);
    }
    const bool blink = (w->tick / 2u) & 1;
    for (int b = 0; b < APP_GAME_MAX_BOLTS; ++b) {
        const app_game_bolt_t *bolt = &w->bolts[b];
        if (bolt->active) {
            DrawRectangle((int)bolt->x - 2, (int)bolt->y - 5, 4, 10, blink ? C_RED : C_GOLD);
            DrawRectangle((int)bolt->x - 1, (int)bolt->y - 3, 2, 6, C_WHITE);
        }
    }
}

static void draw_player(const app_game_world_t *w)
{
    if (!w->player_alive || (w->invulnerable && ((w->tick / 3u) & 1))) {
        return;
    }
    const Color *pal = (w->tick / 2u) & 1 ? k_ship_pal : k_ship_pal_alt;
    draw_sprite(&k_ship, w->player_x, w->player_y, SPRITE_SCALE, pal, false);
}

static void draw_effects(const app_game_world_t *w)
{
    for (int i = 0; i < APP_GAME_MAX_PARTICLES; ++i) {
        const app_game_particle_t *p = &w->particles[i];
        if (!p->life) {
            continue;
        }
        const Color c = dim(k_particle[p->color % 5], p->life > 20 ? 20 : p->life, 20);
        const int size = p->life > 10 ? 3 : 2;
        DrawRectangle((int)p->x, (int)p->y, size, size, c);
    }
    char text[8];
    for (int i = 0; i < APP_GAME_MAX_POPUPS; ++i) {
        const app_game_popup_t *p = &w->popups[i];
        if (p->life) {
            snprintf(text, sizeof(text), "%u", (unsigned)p->points);
            DrawText(text, (int)p->x - MeasureText(text, HUD_TEXT) / 2, (int)p->y - 10,
                     HUD_TEXT, (p->life / 3) & 1 ? C_GOLD : C_WHITE);
        }
    }
}

static void draw_hud(const app_game_world_t *w)
{
    char text[24];
    DrawText("SCORE", HUD_SIDE, HUD_TOP, HUD_TEXT, C_RED);
    snprintf(text, sizeof(text), "%06lu", (unsigned long)w->score);
    DrawText(text, HUD_SIDE, HUD_TOP + 22, HUD_TEXT, C_WHITE);
    DrawText("HI", 480 - HUD_SIDE - MeasureText("HI", HUD_TEXT), HUD_TOP, HUD_TEXT, C_RED);
    snprintf(text, sizeof(text), "%06lu", (unsigned long)w->hi_score);
    DrawText(text, 480 - HUD_SIDE - MeasureText(text, HUD_TEXT), HUD_TOP + 22, HUD_TEXT, C_WHITE);
    if (w->phase != APP_GAME_PHASE_TITLE) {
        snprintf(text, sizeof(text), "WAVE %u", (unsigned)w->wave);
        draw_centered(text, HUD_TOP, HUD_TEXT, C_DIM);
        /* Reserve ships (the one in play is not shown). */
        const int reserve = w->lives > 0 ? w->lives - (w->player_alive ? 1 : 0) : 0;
        for (int i = 0; i < reserve && i < 6; ++i) {
            draw_sprite(&k_ship, 70.0f + (float)i * 32.0f, 458.0f, MINI_SCALE, k_ship_pal, false);
        }
    }
}

/* ---- screens ---------------------------------------------------------- */

static void draw_title(const app_game_world_t *w)
{
    const int bob = (int)((w->tick / 8u) % 2u) * 2;
    draw_centered("NEBULA", 86 + bob, 56, C_VIOLET);
    draw_centered("RAIDERS", 146 + bob, 56, C_GOLD);

    static const struct {
        uint8_t kind;
        const char *label;
    } rows[3] = {
        {APP_GAME_ALIEN_ORB, "80   DIVING 200"},
        {APP_GAME_ALIEN_MANTIS, "50   DIVING 100"},
        {APP_GAME_ALIEN_WASP, "30   DIVING  60"},
    };
    const int frame = (int)(w->tick / 16u) & 1;
    for (int i = 0; i < 3; ++i) {
        const int y = 238 + i * 42;
        draw_alien_kind(rows[i].kind, 2, 128.0f, (float)y + 10.0f, frame, false);
        DrawText(rows[i].label, 168, y, HUD_TEXT, C_WHITE);
    }
    if ((w->tick / 15u) & 1) {
        draw_centered("TOUCH TO START", 380, 28, C_CYAN);
    }
    draw_centered("DRAG TO MOVE  -  HOLD TO FIRE", 424, HUD_TEXT, C_DIM);
}

static void draw_banner(const app_game_world_t *w)
{
    char text[16];
    snprintf(text, sizeof(text), "WAVE %u", (unsigned)w->wave);
    draw_centered(text, 214, BIG_TEXT, C_GOLD);
    if (w->wave == 1) {
        draw_centered("GET READY", 264, HUD_TEXT, C_WHITE);
    }
}

static void draw_game_over(const app_game_world_t *w)
{
    DrawRectangle(0, 180, 480, 140, (Color){10, 6, 30, 255});
    DrawRectangle(0, 180, 480, 2, C_VIOLET);
    DrawRectangle(0, 318, 480, 2, C_VIOLET);
    draw_centered("GAME OVER", 196, BIG_TEXT, C_RED);
    char text[32];
    snprintf(text, sizeof(text), "SCORE %lu   WAVE %u", (unsigned long)w->score, (unsigned)w->wave);
    draw_centered(text, 248, HUD_TEXT, C_WHITE);
    if (w->phase_ticks >= 45 && ((w->tick / 15u) & 1)) {
        draw_centered("TOUCH TO PLAY AGAIN", 282, HUD_TEXT, C_CYAN);
    }
}

void game_view_draw(const app_game_world_t *w)
{
    draw_starfield(w->tick);
    if (w->phase == APP_GAME_PHASE_TITLE) {
        draw_title(w);
    } else {
        draw_aliens(w);
        draw_projectiles(w);
        draw_player(w);
        draw_effects(w);
        if (w->phase == APP_GAME_PHASE_PLAYING && w->banner) {
            draw_banner(w);
        }
        if (w->phase == APP_GAME_PHASE_GAME_OVER) {
            draw_game_over(w);
        }
    }
    draw_hud(w);
    if (w->paused) {
        DrawRectangle(0, 216, 480, 48, (Color){10, 6, 30, 255});
        draw_centered("PAUSED", 224, 32, C_WHITE);
    }
}
