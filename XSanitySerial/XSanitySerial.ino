#define XS_BUF 40
#include "XSanityParser.h"

static const uint8_t PIN_BEAT = LED_BUILTIN;
static const uint8_t PIN_LIGHTS[6] = { 2, 3, 4, 5, 6, 7 };

static const uint16_t BEAT_FLASH_MS = 60;
static const uint32_t LINK_TIMEOUT_MS = 3000;

static int32_t lastBeat;
static uint32_t beatFlashUntil;
static uint32_t lastFrameMs;

static uint8_t curState;
static uint16_t curBpmX100;
static uint16_t curCombo;
static uint8_t curGrade;
static uint32_t curScore;

static void setLights(uint8_t mask)
{
  for (uint8_t i = 0; i < 6; i++)
    digitalWrite(PIN_LIGHTS[i], (mask & (1 << i)) ? HIGH : LOW);
}

void xsOnTick()
{
  lastFrameMs = millis();
  if (xsBuf[18] != 0) return;

  curState = xsBuf[16];
  curScore = xsRdU32(8);
  curBpmX100 = xsRdU16(12);
  curCombo = xsRdU16(14);
  curGrade = xsBuf[17];
}

void xsOnMotion()
{
  lastFrameMs = millis();
  if (xsTotal < 6 + 11 + 1) return;

  setLights((xsBuf[6 + 8] & XS_MOTION_LIGHTS_VALID) ? xsBuf[6 + 9] : 0);

  int32_t beat = xsFloorDiv1000(xsRdI32(6 + 4));
  if (beat == lastBeat) return;

  lastBeat = beat;
  beatFlashUntil = millis() + BEAT_FLASH_MS;
  digitalWrite(PIN_BEAT, HIGH);
}

void xsOnBpmChange()
{
  lastFrameMs = millis();
}

void xsOnMods()
{
  lastFrameMs = millis();
}

void xsOnScreen()
{
  lastFrameMs = millis();
  if (xsTotal < 6 + 2 + 1) return;

  curState = xsBuf[6];
  if (curState != XS_STATE_GAMEPLAY) {
    setLights(0);
    lastBeat = 0x7FFFFFFF;
  }
}

void xsOnSongStart()
{
  lastFrameMs = millis();
  lastBeat = 0x7FFFFFFF;
}

void xsOnSongSelected()
{
  lastFrameMs = millis();
}

void xsOnSongEnd()
{
  lastFrameMs = millis();
  setLights(0);
  lastBeat = 0x7FFFFFFF;
}

void xsOnScore()
{
  lastFrameMs = millis();
}

void setup()
{
  Serial.begin(115200);
  pinMode(PIN_BEAT, OUTPUT);
  for (uint8_t i = 0; i < 6; i++) pinMode(PIN_LIGHTS[i], OUTPUT);
  setLights(0);

  xsResetParser();
  lastBeat = 0x7FFFFFFF;
  lastFrameMs = millis();
}

void loop()
{
  while (Serial.available() > 0)
    xsFeed((uint8_t)Serial.read());

  if (beatFlashUntil && (int32_t)(millis() - beatFlashUntil) >= 0) {
    digitalWrite(PIN_BEAT, LOW);
    beatFlashUntil = 0;
  }

  if (millis() - lastFrameMs > LINK_TIMEOUT_MS) {
    setLights(0);
    digitalWrite(PIN_BEAT, LOW);
    curState = 0;
    curCombo = 0;
    lastBeat = 0x7FFFFFFF;
    xsResetParser();
    lastFrameMs = millis();
  }
}
