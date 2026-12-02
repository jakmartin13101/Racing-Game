#ifndef RACE_H
#define RACE_H
#include "car.h"

#define MAX_CARS 8
enum { RS_COUNTDOWN, RS_RACING, RS_DONE };
enum { DIFF_EASY, DIFF_NORMAL, DIFF_HARD };

typedef struct {
  const Track *t;
  int track_index;
  Car cars[MAX_CARS];
  int ncars;
  int player;          // index of the player's truck, or -1 for an all-AI demo
  int laps, diff;
  int state;
  float countdown;     // seconds until green
  float time;          // race clock
  float after_finish;
  int order[MAX_CARS]; // standings, best first
  int nfinished;
  int autopilot;       // the AI drives the player's truck (attract mode and the PC preview)
} Race;

typedef struct { float grip, pace, band, mistakes; } Difficulty;
extern const Difficulty DIFFS[3];
extern const char *DIFF_NAMES[3];

typedef struct { const char *name; u32 rgb; } Paint;
#define NPAINTS 8
extern const Paint PAINTS[NPAINTS];

void race_start(Race *r, int track, int opponents, int laps, int diff, int paint, const char *player_name);
void race_step(Race *r, float dt);
int race_position(const Race *r, int car);  // 1-based
float race_goal(const Race *r);
void race_respawn(Race *r, Car *c);

void ai_init(Car *c, const Track *t, const Difficulty *d);
void ai_update(Race *r, Car *c, float dt, float leader_gap);

#endif
