#ifndef GAME_H
#define GAME_H
#include "race.h"
#include "render.h"

enum { ST_TITLE, ST_MENU, ST_RACE, ST_PAUSE, ST_RESULTS };
enum { CAM_CHASE, CAM_FAR, CAM_HOOD, CAM_COUNT };

typedef struct {
  int track, opponents, laps, diff, paint;
  int steer_mode;   // STEER_DPAD or STEER_TILT, for the sideways Wii Remote
  int invert_tilt;
  int camera;
} Settings;

int game_init(void);                       // 0 if the data could not be loaded
int game_frame(const Pad *pad, float dt);  // one displayed frame; returns 0 to quit to the loader
// for the PC preview and tests
Race *game_race(void);
Settings *game_settings(void);
void game_start_race(void);
void game_set_state(int st);
extern int game_show_stats;
extern const Camera *game_cam_override;  // a fixed camera for screenshots


#endif
