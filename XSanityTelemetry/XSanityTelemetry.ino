#define XS_BUF 160
#include "XSanityParser.h"

#if defined(ESP8266)
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif

static const char *WIFI_SSID = "your-ssid";
static const char *WIFI_PASS = "your-password";
static const char *XS_HOST = "192.168.1.100";
static const uint16_t XS_PORT = 51338;

static const uint8_t PIN_BEAT = LED_BUILTIN;

#if defined(ESP8266)
static const uint8_t PIN_LIGHTS[6] = { 5, 4, 14, 12, 13, 15 };
#else
static const uint8_t PIN_LIGHTS[6] = { 16, 17, 18, 19, 21, 22 };
#endif

static const uint16_t BEAT_FLASH_MS = 60;
static const uint16_t RECONNECT_MS = 2000;

static const char *GRADE_NAMES[16] = {
  "SSS+", "SSS", "SS+", "SS", "S+", "S",
  "AAA+", "AAA", "AA+", "AA", "A+", "A",
  "B", "C", "D", "F"
};

WiFiClient client;

static int32_t lastBeat;
static uint32_t beatFlashUntil;
static uint32_t lastAttempt;

static const char *gradeName(uint8_t g)
{
  return (g < 16) ? GRADE_NAMES[g] : "-";
}

static void setLights(uint8_t mask)
{
  for (uint8_t i = 0; i < 6; i++)
    digitalWrite(PIN_LIGHTS[i], (mask & (1 << i)) ? HIGH : LOW);
}

void xsOnTick()
{
  if (xsBuf[18] != 0) return;

  Serial.print("state=");
  Serial.print(xsBuf[16]);
  Serial.print(" bpm=");
  Serial.print(xsRdU16(12) / 100.0f, 2);
  Serial.print(" score=");
  Serial.print(xsRdU32(8));
  Serial.print(" combo=");
  Serial.print(xsRdU16(14));
  Serial.print(" grade=");
  Serial.println(gradeName(xsBuf[17]));
}

void xsOnMotion()
{
  if (xsTotal < 6 + 11 + 1) return;

  setLights((xsBuf[6 + 8] & XS_MOTION_LIGHTS_VALID) ? xsBuf[6 + 9] : 0);

  int32_t beat = xsFloorDiv1000(xsRdI32(6 + 4));
  if (beat == lastBeat) return;

  lastBeat = beat;
  beatFlashUntil = millis() + BEAT_FLASH_MS;
  digitalWrite(PIN_BEAT, HIGH);

  Serial.print(((beat & 3) == 0) ? "BEAT * " : "beat   ");
  Serial.println(beat);
}

void xsOnBpmChange()
{
  if (xsTotal < 6 + 10 + 1) return;

  Serial.print("BPM change -> ");
  Serial.println(xsRdU16(6) / 100.0f, 2);
}

static void printSongInfo(const char *label)
{
  if (xsTotal < 6 + 8 + 1) return;

  Serial.print(label);
  Serial.print(" bpm=");
  Serial.print(xsRdU16(6) / 100.0f, 2);
  Serial.print(" len=");
  Serial.print(xsRdU32(8) / 1000.0f, 1);
  Serial.print("s lv");
  Serial.print(xsBuf[12]);
  Serial.print("  ");

  uint16_t stored = xsStored();
  uint16_t titleLen = xsBuf[13];
  for (uint16_t i = 0; i < titleLen && (uint16_t)(14 + i) < stored; i++)
    Serial.write(xsBuf[14 + i]);
  Serial.println();
}

void xsOnMods()
{
  if (xsTotal < 6 + 3 + 1) return;

  Serial.print("MODS p");
  Serial.print(xsBuf[6]);
  Serial.print("  ");

  uint16_t stored = xsStored();
  uint16_t len = xsRdU16(7);
  for (uint16_t i = 0; i < len && (uint16_t)(9 + i) < stored; i++)
    Serial.write(xsBuf[9 + i]);
  Serial.println();
}

void xsOnScreen()
{
  if (xsTotal < 6 + 2 + 1) return;

  Serial.print("SCRN state=");
  Serial.print(xsBuf[6]);
  Serial.print("  ");

  uint16_t stored = xsStored();
  uint16_t len = xsBuf[7];
  for (uint16_t i = 0; i < len && (uint16_t)(8 + i) < stored; i++)
    Serial.write(xsBuf[8 + i]);
  Serial.println();
}

void xsOnSongStart()
{
  printSongInfo("SONG");
  lastBeat = 0x7FFFFFFF;
}

void xsOnSongSelected()
{
  printSongInfo("PICK");
}

void xsOnSongEnd()
{
  Serial.println("SONG end");
  setLights(0);
  lastBeat = 0x7FFFFFFF;
}

void xsOnScore()
{
  if (xsTotal < 6 + 21 + 1) return;

  Serial.print("FINAL p");
  Serial.print(xsBuf[6 + 20]);
  Serial.print(" score=");
  Serial.print(xsRdU32(6));
  Serial.print(" grade=");
  Serial.print(gradeName(xsBuf[6 + 18]));
  Serial.println(xsBuf[6 + 19] ? " FAILED" : "");
}

static void connectGame()
{
  if (millis() - lastAttempt < RECONNECT_MS) return;
  lastAttempt = millis();

  if (!client.connect(XS_HOST, XS_PORT)) {
    Serial.println("connect failed");
    return;
  }

  client.write((uint8_t)'B');
  client.flush();
  xsResetParser();
  lastBeat = 0x7FFFFFFF;
  Serial.println("connected");
}

void setup()
{
  Serial.begin(115200);
  pinMode(PIN_BEAT, OUTPUT);
  for (uint8_t i = 0; i < 6; i++) pinMode(PIN_LIGHTS[i], OUTPUT);
  setLights(0);

  xsResetParser();
  lastBeat = 0x7FFFFFFF;

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("wifi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(250);
    Serial.print(".");
  }
  Serial.println("");
  Serial.println(WiFi.localIP());
}

void loop()
{
  if (!client.connected()) {
    setLights(0);
    connectGame();
    return;
  }

  int avail = client.available();
  while (avail-- > 0) xsFeed((uint8_t)client.read());

  if (beatFlashUntil && (int32_t)(millis() - beatFlashUntil) >= 0) {
    digitalWrite(PIN_BEAT, LOW);
    beatFlashUntil = 0;
  }
}
