#ifndef CAR_H
#define CAR_H
#include "world.h"

// The "Ridgeline" trophy truck, driven by an arcade model tuned to feel like the browser game's Rapier truck
// (game/src/vehicle.js TUNE): 1650 kg, about 55 m/s flat out, boost, loose ground with ~80% of the grip,
// six-speed box for the rev counter. No rigid-body solver: the truck follows the ground, flies off crests
// and lips, and lands again.
typedef struct {
  // physics
  Vec3 p, v;
  float yaw, yaw_rate;
  float pitch, roll;          // body attitude drawn on screen (smoothed)
  float susp;                 // suspension bob, metres
  int ground;                 // wheels on the ground
  float air;                  // seconds airborne
  float surface;              // 1 on the road, 0 on loose ground
  float steer;                // smoothed steering, -1..1
  float boost;                // tank, 0..1
  float power;                // rubber band for the AI
  float spin, wheel_steer;    // wheel roll angle and front wheel steer angle, for drawing
  int gear; float rpm, shift;
  float land_impact;
  // controls
  float in_steer, in_throttle, in_brake;
  int in_boost, in_hand, in_analog;
  // track position
  int row; float lat, off;
  int last_safe;
  float lava_t;               // > 0 while sinking into lava, then respawn
  float stuck_t;
  int leaping;                // launched over the crater
  // race
  int is_player, number, paint;
  char name[16];
  int lap; float prev_rel, dist;
  int finished; float time;
  // AI
  float lane, lane_pref, phase, skill, ai_lift, ai_reverse, ai_stuck_t;
  u32 seed;
  // model (built per truck: its paint and race number)
  void *model;
} Car;

void car_reset(Car *c, const Track *t, int row, float lat, float yaw, float speed);
void car_step(Car *c, const Track *t, float dt);
void car_collide(Car *a, Car *b);
void car_collide_buildings(Car *c);
float car_speed(const Car *c);

#endif
