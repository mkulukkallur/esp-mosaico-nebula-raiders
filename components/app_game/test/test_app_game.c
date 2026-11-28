// SPDX-License-Identifier: Apache-2.0
/* Host behaviour test for the Nebula Raiders model. Build and run:
 *   gcc -std=c11 -Wall -Wextra -Werror -O2 -o test_app_game \
 *       components/app_game/test/test_app_game.c components/app_game/app_game.c -lm
 * A simple bot plays several games; the test checks invariants and flows. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "../include/app_game.h"

static int s_failures;
#define CHECK(cond, ...) do { if (!(cond)) { ++s_failures; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct {
    uint32_t max_score, max_wave, games_over, kills_diving_seen, deaths;
} stats_t;

static void tap(app_game_handle_t g, int x, int y)
{
    app_game_set_pointer(g, x, y, true);
    app_game_update(g);
    app_game_set_pointer(g, x, y, false);
}

/* Bot: aim under formation aliens, steer clear of divers and incoming bolts. */
static int bot_target(const app_game_world_t *w)
{
    float best = 1e9f;
    float target = w->player_x;
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        const app_game_alien_t *a = &w->aliens[i];
        if (a->mode == APP_GAME_ALIEN_DEAD || a->y < 0 || a->y > w->player_y - 120) {
            continue;
        }
        const float d = fabsf(a->x - w->player_x);
        if (d < best) {
            best = d;
            target = a->x;
        }
    }
    float push = 0;
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        const app_game_alien_t *a = &w->aliens[i];
        const float dy = w->player_y - a->y;
        if (a->mode == APP_GAME_ALIEN_DIVING && dy > -10 && dy < 150 && fabsf(a->x - w->player_x) < 50) {
            push += a->x < w->player_x ? 70 : -70;
        }
    }
    for (int b = 0; b < APP_GAME_MAX_BOLTS; ++b) {
        const app_game_bolt_t *bolt = &w->bolts[b];
        const float dy = w->player_y - bolt->y;
        if (!bolt->active || dy < 0 || dy > 110) {
            continue;
        }
        const float eta = dy / bolt->vy;
        const float hit_x = bolt->x + bolt->vx * eta;
        if (fabsf(hit_x - w->player_x) < 26) {
            push += hit_x < w->player_x ? 60 : -60;
        }
    }
    if (push != 0) {
        target = w->player_x + push;
        if (target < 30 || target > 450) {
            target = w->player_x - push;
        }
    }
    return (int)target;
}

static void play(app_game_handle_t g, int ticks, bool skilled, stats_t *st)
{
    bool was_alive = false;
    uint8_t prev_left = 0;
    uint32_t prev_score = 0;
    for (int t = 0; t < ticks; ++t) {
        const app_game_world_t *w = app_game_world(g);
        if (w->phase == APP_GAME_PHASE_TITLE ||
                (w->phase == APP_GAME_PHASE_GAME_OVER && w->phase_ticks > 60)) {
            if (w->phase == APP_GAME_PHASE_GAME_OVER) {
                ++st->games_over;
            }
            tap(g, 240, 400);
            w = app_game_world(g);
            CHECK(w->phase == APP_GAME_PHASE_PLAYING, "tap should start a game");
            CHECK(w->score == 0 && w->lives == 3 && w->wave == 1, "fresh game state");
            continue;
        }
        if (w->phase == APP_GAME_PHASE_PLAYING) {
            const int x = skilled ? bot_target(w) : 240;
            app_game_set_pointer(g, x, 420, true);
        } else {
            app_game_set_pointer(g, 240, 420, false);
        }
        app_game_update(g);
        w = app_game_world(g);

        /* Invariants. */
        int alive = 0, bolts = 0;
        for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
            alive += w->aliens[i].mode != APP_GAME_ALIEN_DEAD;
            CHECK(w->aliens[i].hp <= 2, "alien hp range");
            CHECK(!isnan(w->aliens[i].x) && !isnan(w->aliens[i].y), "alien position finite");
        }
        for (int b = 0; b < APP_GAME_MAX_BOLTS; ++b) {
            bolts += w->bolts[b].active;
        }
        CHECK(alive == w->aliens_left, "aliens_left %u matches alive %d", w->aliens_left, alive);
        CHECK(w->player_x >= 0 && w->player_x <= 480, "player on screen");
        CHECK(w->score >= prev_score || w->phase_ticks <= 1, "score monotonic in a game");
        CHECK(w->hi_score >= w->score, "hi score tracks score");
        CHECK(w->lives <= 6, "lives cap");
        if (w->phase == APP_GAME_PHASE_PLAYING && prev_left && w->aliens_left > prev_left) {
            CHECK(w->banner > 0, "new wave shows banner");
        }
        if (was_alive && !w->player_alive) {
            ++st->deaths;
        }
        for (int i = 0; i < APP_GAME_MAX_POPUPS; ++i) {
            st->kills_diving_seen += w->popups[i].life == 35;
        }
        was_alive = w->player_alive;
        prev_left = w->aliens_left;
        prev_score = w->phase == APP_GAME_PHASE_PLAYING ? w->score : 0;
        st->max_score = w->score > st->max_score ? w->score : st->max_score;
        st->max_wave = w->wave > st->max_wave ? w->wave : st->max_wave;
        (void)bolts;
    }
}

static uint32_t run_hash(int ticks)
{
    app_game_handle_t g = NULL;
    const app_game_config_t cfg = {480, 480};
    app_game_create(&cfg, &g);
    stats_t st = {0};
    play(g, ticks, true, &st);
    const uint32_t h = app_game_state_hash(g);
    app_game_destroy(&g);
    return h;
}

int main(void)
{
    app_game_handle_t g = NULL;
    const app_game_config_t cfg = {480, 480};
    CHECK(app_game_create(NULL, &g) == APP_GAME_INVALID_ARGUMENT, "NULL config rejected");
    CHECK(app_game_create(&cfg, &g) == APP_GAME_OK && g, "create");
    CHECK(app_game_world(g)->phase == APP_GAME_PHASE_TITLE, "starts on title");

    /* Idle on title: nothing starts without a tap. */
    for (int i = 0; i < 90; ++i) {
        app_game_update(g);
    }
    CHECK(app_game_world(g)->phase == APP_GAME_PHASE_TITLE, "title waits for tap");

    /* Pause freezes ticks. */
    tap(g, 240, 240);
    const uint32_t tick = app_game_world(g)->tick;
    app_game_set_paused(g, true);
    for (int i = 0; i < 30; ++i) {
        app_game_update(g);
    }
    CHECK(app_game_world(g)->tick == tick, "paused model does not tick");
    app_game_set_paused(g, false);

    /* Formation arrives and parks. */
    for (int i = 0; i < 200; ++i) {
        app_game_set_pointer(g, 240, 420, false);
        app_game_update(g);
    }
    int parked = 0;
    for (int i = 0; i < APP_GAME_MAX_ALIENS; ++i) {
        parked += app_game_world(g)->aliens[i].mode == APP_GAME_ALIEN_FORMATION ||
                  app_game_world(g)->aliens[i].mode == APP_GAME_ALIEN_DIVING ||
                  app_game_world(g)->aliens[i].mode == APP_GAME_ALIEN_RETURNING;
    }
    CHECK(parked == APP_GAME_MAX_ALIENS, "all aliens arrived (%d)", parked);

    /* Passive player (never moves, holds fire) eventually loses all lives. */
    stats_t passive = {0};
    play(g, 30 * 60 * 4, false, &passive);
    CHECK(passive.games_over >= 1, "passive player reaches game over");
    CHECK(passive.max_score > 0, "passive player still scores");

    /* Skilled bot over ~20 minutes of play. */
    app_game_reset(g);
    stats_t skilled = {0};
    play(g, 30 * 60 * 20, true, &skilled);
    CHECK(skilled.max_wave >= 2, "bot clears at least one wave (max %u)", skilled.max_wave);
    CHECK(skilled.kills_diving_seen > 0, "diving kills award popups");
    CHECK(skilled.deaths > 0, "aliens can kill the player");
    CHECK(app_game_world(g)->hi_score >= skilled.max_score, "hi score kept across games");

    /* Reset keeps the high score and returns to title. */
    const uint32_t hi = app_game_world(g)->hi_score;
    app_game_reset(g);
    CHECK(app_game_world(g)->phase == APP_GAME_PHASE_TITLE && app_game_world(g)->hi_score == hi,
          "reset keeps hi score");

    CHECK(run_hash(6000) == run_hash(6000), "deterministic replay");

    printf("passive: games_over=%u max_score=%u deaths=%u\n",
           passive.games_over, passive.max_score, passive.deaths);
    printf("skilled: games_over=%u max_score=%u max_wave=%u deaths=%u diving_kills=%u\n",
           skilled.games_over, skilled.max_score, skilled.max_wave, skilled.deaths,
           skilled.kills_diving_seen);
    app_game_destroy(&g);
    CHECK(g == NULL, "destroy clears handle");
    printf(s_failures ? "FAILED (%d)\n" : "ALL PASSED\n", s_failures);
    return s_failures ? 1 : 0;
}
