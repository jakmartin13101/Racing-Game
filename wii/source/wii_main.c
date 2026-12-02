// Gravel Riot for Wii: start-up and the main loop.
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gr.h"
#include "game.h"
#include "world_bin.h"
#include "tracks_bin.h"

static volatile int reset_pressed, power_pressed;
static void on_reset(u32 irq, void *ctx) { (void)irq; (void)ctx; reset_pressed = 1; }
static void on_power(void) { power_pressed = 1; }

const u8 *plat_world_data(size_t *size) { *size = world_bin_size; return world_bin; }
const u8 *plat_tracks_data(size_t *size) { *size = tracks_bin_size; return tracks_bin; }
double plat_time(void) { return ticks_to_microsecs(gettime()) / 1e6; }

int main(int argc, char **argv) {
  (void)argc; (void)argv;
  gfx_init();
  SYS_SetResetCallback(on_reset);
  SYS_SetPowerCallback(on_power);
  if (!game_init()) {
    // nothing to draw with: fall back to the text console to say why
    printf("\n\n  Gravel Riot: the embedded map data could not be read.\n");
    for (int i = 0; i < 600; i++) VIDEO_WaitVSync();
    return 1;
  }
  double last = plat_time();
  Settings *S = game_settings();
  Pad pad;
  for (;;) {
    input_poll(&pad, S->steer_mode, S->invert_tilt);
    double now = plat_time();
    float dt = (float)(now - last);
    last = now;
    if (!game_frame(&pad, dt) || reset_pressed) break;
    if (power_pressed) SYS_ResetSystem(SYS_POWEROFF, 0, 0);
  }
  audio_engine(0, 0, 0);
  return 0;  // back to the Homebrew Channel
}
