#ifndef XSANITY_PARSER_H
#define XSANITY_PARSER_H

#include "XSanityTelemetry.h"

#ifndef XS_BUF
#define XS_BUF 160
#endif

static uint8_t xsBuf[XS_BUF];
static uint16_t xsIdx;
static uint16_t xsTotal;
static uint8_t xsCrc;
static uint8_t xsRunning;

void xsOnTick();
void xsOnMotion();
void xsOnBpmChange();
void xsOnMods();
void xsOnSongStart();
void xsOnSongSelected();
void xsOnScreen();
void xsOnSongEnd();
void xsOnScore();

static inline uint16_t xsRdU16(uint16_t off)
{
  return (uint16_t)xsBuf[off] | ((uint16_t)xsBuf[off + 1] << 8);
}

static inline uint32_t xsRdU32(uint16_t off)
{
  return (uint32_t)xsBuf[off] | ((uint32_t)xsBuf[off + 1] << 8)
       | ((uint32_t)xsBuf[off + 2] << 16) | ((uint32_t)xsBuf[off + 3] << 24);
}

static inline int32_t xsRdI32(uint16_t off)
{
  return (int32_t)xsRdU32(off);
}

static inline uint16_t xsStored()
{
  return (xsIdx < XS_BUF) ? xsIdx : (uint16_t)XS_BUF;
}

static inline int32_t xsFloorDiv1000(int32_t v)
{
  return (v >= 0) ? (v / 1000) : -(((-v) + 999) / 1000);
}

static uint8_t xsCrcStep(uint8_t c, uint8_t b)
{
  for (uint8_t i = 0; i < 8; i++) {
    uint8_t mix = (c ^ b) & 0x01;
    c >>= 1;
    if (mix) c ^= 0x8C;
    b >>= 1;
  }
  return c;
}

static void xsResetParser()
{
  xsIdx = 0;
  xsTotal = 0;
  xsCrc = 0;
  xsRunning = 0;
}

static void xsDispatch(uint8_t type)
{
  switch (type) {
    case XS_FRAME_TICK:       xsOnTick(); break;
    case XS_FRAME_MOTION:     xsOnMotion(); break;
    case XS_FRAME_BPM_CHANGE: xsOnBpmChange(); break;
    case XS_FRAME_MODS:       xsOnMods(); break;
    case XS_FRAME_SONG_START: xsOnSongStart(); break;
    case XS_FRAME_SONG_SELECTED: xsOnSongSelected(); break;
    case XS_FRAME_SCREEN:     xsOnScreen(); break;
    case XS_FRAME_SONG_END:   xsOnSongEnd(); break;
    case XS_FRAME_SCORE:      xsOnScore(); break;
    default: break;
  }
}

static void xsFeed(uint8_t b)
{
  if (!xsRunning) {
    if (b != XS_TELEMETRY_MAGIC) return;
    xsRunning = 1;
    xsIdx = 0;
    xsTotal = 0;
    xsCrc = 0;
  }

  if (xsIdx < XS_BUF) xsBuf[xsIdx] = b;
  xsIdx++;

  if (xsTotal == 0 || xsIdx < xsTotal) xsCrc = xsCrcStep(xsCrc, b);

  if (xsIdx == 4) {
    if (xsBuf[1] != XS_TELEMETRY_VERSION) { xsResetParser(); return; }
    if (xsBuf[2] == XS_FRAME_TICK) xsTotal = 20;
    return;
  }

  if (xsTotal == 0) {
    if (xsIdx == 6) {
      xsTotal = 6 + xsRdU16(4) + 1;
      xsCrc = 0;
      for (uint16_t i = 0; i < 6; i++) xsCrc = xsCrcStep(xsCrc, xsBuf[i]);
    }
    return;
  }

  if (xsIdx < xsTotal) return;

  if (xsCrc == b) xsDispatch(xsBuf[2]);
  xsResetParser();
}

#endif
