// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque model owned by one loop; no concurrent or ISR access.
 * Lifecycle, timing and gameplay contracts: ../README.md. */
typedef struct app_game *app_game_handle_t;

typedef enum {
    APP_GAME_OK = 0,
    APP_GAME_INVALID_ARGUMENT,
    APP_GAME_NO_MEMORY,
} app_game_err_t;

typedef struct {
    uint16_t width;    /**< Viewport width in pixels, 1..65535. */
    uint16_t height;   /**< Viewport height in pixels, 1..65535. */
} app_game_config_t;

/* Pool sizes and roster; the view may iterate these arrays directly. */
enum {
    APP_GAME_FORMATION_COLS = 8,
    APP_GAME_FORMATION_ROWS = 4,
    APP_GAME_MAX_ALIENS = 26,
    APP_GAME_MAX_BOLTS = 24,
    APP_GAME_MAX_PARTICLES = 128,
    APP_GAME_MAX_POPUPS = 6,
};

typedef enum {
    APP_GAME_PHASE_TITLE = 0,
    APP_GAME_PHASE_PLAYING,
    APP_GAME_PHASE_GAME_OVER,
} app_game_phase_t;

typedef enum {
    APP_GAME_ALIEN_WASP = 0,   /**< Rows 2-3; one hit. */
    APP_GAME_ALIEN_MANTIS,     /**< Row 1; one hit; escorts diving orbs. */
    APP_GAME_ALIEN_ORB,        /**< Row 0; two hits (shield, then core). */
} app_game_alien_kind_t;

typedef enum {
    APP_GAME_ALIEN_DEAD = 0,
    APP_GAME_ALIEN_ENTERING,   /**< Flying to its slot at wave start (may be off-screen). */
    APP_GAME_ALIEN_FORMATION,  /**< Parked in its swaying formation slot. */
    APP_GAME_ALIEN_DIVING,     /**< Attack run toward the player. */
    APP_GAME_ALIEN_RETURNING,  /**< Re-entered from the top, flying back to its slot. */
} app_game_alien_mode_t;

typedef struct {
    float x, y;        /**< Sprite centre in pixels. */
    uint8_t kind;      /**< app_game_alien_kind_t */
    uint8_t mode;      /**< app_game_alien_mode_t */
    uint8_t hp;        /**< Remaining hits, 0..2. */
    uint8_t flash;     /**< Ticks of hit flash remaining. */
} app_game_alien_t;

typedef struct {
    float x, y, vx, vy;  /**< Pixels and pixels per tick. */
    bool active;
} app_game_bolt_t;

typedef struct {
    float x, y, vx, vy;
    uint8_t life;        /**< Remaining ticks; 0 means free. */
    uint8_t color;       /**< Palette index chosen by the model, interpreted by the view. */
} app_game_particle_t;

typedef struct {
    float x, y;
    uint16_t points;
    uint8_t life;        /**< Remaining ticks; 0 means free. */
} app_game_popup_t;

/** Read-only world for rendering. Valid until the next mutating call. */
typedef struct {
    app_game_phase_t phase;
    uint32_t tick;              /**< Update count, wraps modulo 2^32; not milliseconds. */
    uint32_t score, hi_score;
    uint8_t wave;               /**< 1-based wave number. */
    uint8_t lives;              /**< Ships remaining, including the one in play. */
    uint8_t aliens_left;
    bool paused;
    float player_x, player_y;   /**< Ship centre in pixels. */
    bool player_alive;
    uint8_t invulnerable;       /**< Ticks of post-respawn protection remaining. */
    uint16_t banner;            /**< Ticks of "WAVE n" banner remaining. */
    uint16_t phase_ticks;       /**< Ticks spent in the current phase (saturates). */
    float formation_dx;         /**< Current horizontal sway offset in pixels. */
    app_game_bolt_t shot;       /**< Player shot; at most one at a time. */
    app_game_alien_t aliens[APP_GAME_MAX_ALIENS];
    app_game_bolt_t bolts[APP_GAME_MAX_BOLTS];
    app_game_particle_t particles[APP_GAME_MAX_PARTICLES];
    app_game_popup_t popups[APP_GAME_MAX_POPUPS];
} app_game_world_t;

typedef struct {
    uint32_t tick;       /**< Update count, wraps modulo 2^32; not milliseconds. */
    int32_t pointer_x;   /**< Pixels from left edge, 0..width-1. */
    int32_t pointer_y;   /**< Pixels from top edge, 0..height-1. */
    bool pointer_down;
    bool paused;
} app_game_snapshot_t;

/** Copy config and create a caller-owned model; arguments must be non-NULL.
 * Width/height must be positive; clears *out_handle on failure.
 * Returns APP_GAME_OK, APP_GAME_INVALID_ARGUMENT or APP_GAME_NO_MEMORY. */
app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *out_handle);

/** Free the model and clear the handle; borrowed copies become invalid.
 * NULL pointer/handle is a no-op. */
void app_game_destroy(app_game_handle_t *handle);

/** Return to the title screen with input, tick and pause cleared.
 * Keeps the viewport and session high score. NULL is a no-op. */
void app_game_reset(app_game_handle_t handle);
/** Change pause state. NULL is a no-op. Pausing stops ticks, not input recording. */
void app_game_set_paused(app_game_handle_t handle, bool paused);
/** Set pointer coordinates in pixels (clamped to viewport) and button state.
 * NULL handle is a no-op. */
void app_game_set_pointer(app_game_handle_t handle, int32_t x, int32_t y, bool pressed);
/** Advance one fixed tick unless paused; the caller supplies cadence (30 Hz).
 * NULL handle is a no-op; no rendering or hardware access. */
void app_game_update(app_game_handle_t handle);
/** Return a value snapshot on the owning loop; NULL returns all zeros. */
app_game_snapshot_t app_game_read(app_game_handle_t handle);
/** Borrow the read-only world; NULL handle returns NULL. */
const app_game_world_t *app_game_world(app_game_handle_t handle);
/** Deterministic hash of gameplay state for replay checks; NULL returns 0. */
uint32_t app_game_state_hash(app_game_handle_t handle);

#ifdef __cplusplus
}
#endif
