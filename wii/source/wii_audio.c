// Sound on the Wii through ASND: a looped V8 burble whose pitch follows the revs, and short synthesised beeps.
// Everything is generated at start-up, so there are no sound files to load.
#include <gccore.h>
#include <asndlib.h>
#include <malloc.h>
#include <string.h>
#include "gr.h"

#define ENG_LEN 1024
#define ENG_PULSES 8  // one buffer = two turns of a V8 crank: eight firing pulses
static s16 *engine;
static s16 *beep_hi, *beep_lo, *thud;
static int beep_hi_n, beep_lo_n, thud_n;
static int engine_on = -1;
static int ready;

static s16 *tone(float freq, float secs, float decay, int *n, int noise) {
  int len = ((int)(secs * 48000) * 2 + 31) & ~31;
  s16 *b = memalign(32, len);
  int cnt = len / 2;
  u32 r = 99;
  for (int i = 0; i < cnt; i++) {
    float t = i / 48000.0f, env = expf(-t * decay);
    float v = noise ? ((r = r * 1664525u + 1013904223u) >> 16) / 32768.0f - 1 : sinf(2 * PI_F * freq * t);
    b[i] = (s16)(v * env * 9000);
  }
  DCFlushRange(b, len);
  *n = len;
  return b;
}

static void init(void) {
  ASND_Init();
  ASND_Pause(0);
  engine = memalign(32, ENG_LEN * 2);
  u32 r = 7;
  for (int i = 0; i < ENG_LEN; i++) {
    float ph = (float)i / ENG_LEN * ENG_PULSES;
    int k = (int)ph;
    float f = ph - k;
    // each firing pulse: a sharp rise and a ringing decay; uneven loudness gives the cross-plane lope
    float amp = (k & 1 ? 0.75f : 1.0f) * (k == 3 ? 1.15f : 1.0f);
    float v = amp * expf(-f * 5.0f) * sinf(f * PI_F * 3.0f);
    float n = ((r = r * 1664525u + 1013904223u) >> 16) / 65536.0f - 0.5f;
    engine[i] = (s16)((v * 0.85f + n * 0.12f) * 12000);
  }
  DCFlushRange(engine, ENG_LEN * 2);
  beep_hi = tone(1320, 0.35f, 7, &beep_hi_n, 0);
  beep_lo = tone(660, 0.22f, 9, &beep_lo_n, 0);
  thud = tone(0, 0.18f, 22, &thud_n, 1);
  ready = 1;
}

void audio_engine(int on, float rpm01, float load) {
  if (!ready) init();
  if (!on) {
    if (engine_on == 1) ASND_StopVoice(0);
    engine_on = 0;
    return;
  }
  // firing frequency of a V8: rpm / 60 * 4; the buffer holds eight pulses
  float rpm = 950 + rpm01 * 6050;
  int rate = (int)(rpm / 60.0f * 4 / ENG_PULSES * ENG_LEN);
  int vol = (int)(90 + load * 70 + rpm01 * 40);
  if (engine_on != 1) {
    ASND_SetInfiniteVoice(0, VOICE_MONO_16BIT, rate, 0, engine, ENG_LEN * 2, vol, vol);
    engine_on = 1;
  } else {
    ASND_ChangePitchVoice(0, rate);
    ASND_ChangeVolumeVoice(0, vol, vol);
  }
}

void audio_event(int kind) {
  if (!ready) init();
  int v = ASND_GetFirstUnusedVoice();
  if (v < 1) return;
  switch (kind) {
    case SND_BEEP: ASND_SetVoice(v, VOICE_MONO_16BIT, 48000, 0, beep_lo, beep_lo_n, 200, 200, NULL); break;
    case SND_GO: ASND_SetVoice(v, VOICE_MONO_16BIT, 48000, 0, beep_hi, beep_hi_n, 220, 220, NULL); break;
    case SND_MENU: ASND_SetVoice(v, VOICE_MONO_16BIT, 72000, 0, beep_lo, beep_lo_n / 3 & ~31, 120, 120, NULL); break;
    case SND_HIT:
    case SND_LAND: ASND_SetVoice(v, VOICE_MONO_16BIT, 48000, 0, thud, thud_n, 200, 200, NULL); break;
  }
}
