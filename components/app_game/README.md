# app_game

Owns the Nebula Raiders rules: phases (title, playing, game over), the swaying
formation, looping dives and escorts, the player's single shot, enemy bolts,
collisions, scoring, lives, waves and effect particles. It is pure C with no
Engine, RTOS, display or other application dependency. The private instance is
defined only in `app_game.c`; `include/app_game.h` exports an opaque handle,
configuration, a value snapshot and a borrowed read-only world for rendering.

```c
app_game_handle_t game = NULL;
const app_game_config_t config = {480, 480}; /* pixels */
if (app_game_create(&config, &game) == APP_GAME_OK) {
    app_game_set_pointer(game, 240, 420, true);   /* press: start / steer / fire */
    app_game_update(game);                        /* one 30 Hz tick */
    const app_game_world_t *world = app_game_world(game);
    (void)world;                                  /* draw from this */
    app_game_destroy(&game);
}
```

## Contracts

- The creator owns the handle and serializes every call on one loop; no locks,
  waits or ISR use. Only create/destroy allocate (one block, ~5 KB).
- `app_game_world()` borrows instance memory; the pointer stays valid until
  destroy, but its contents change on every mutating call. Never write through it.
- Input: a press edge (pointer down after up) is latched until the next tick, so
  short taps are never lost. While playing, a held pointer steers toward its x
  (max 13 px/tick) and fires whenever no player shot is active.
- `app_game_reset()` returns to the title screen and keeps the session high score.
  A game-over screen ignores taps for 45 ticks before a tap restarts.
- Pausing stops ticks (and therefore all motion); input is still recorded.
- Determinism: the RNG is per-instance xorshift32, seeded from the tick at which
  a game starts, so identical input sequences replay identically on Host and
  device. `app_game_state_hash()` covers phase, score, lives, wave, player,
  shot, RNG and every alien.
- Units: positions are pixels (sprite centres), velocities pixels per tick, timers
  ticks. Pool sizes are the `APP_GAME_MAX_*` constants in the header.

## Testing

`test/test_app_game.c` is a Host-only behaviour test (not built into firmware). A
bot plays ~24 minutes of games and checks invariants (alien count, hp range,
score monotonicity, hi-score, lives cap), flows (title wait, pause, formation
arrival, wave clear, game over, restart, reset) and replay determinism.
