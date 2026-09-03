# XSanity Telemetry — Arduino

Full protocol reference: [English](../../Docs/Telemetry.en.md) ·
[Português](../../Docs/Telemetry.pt.md) · [Español](../../Docs/Telemetry.md)

## Pick your sketch

| Folder | Board | How data arrives |
|---|---|---|
| `XSanityTelemetry/` | ESP32 / ESP8266 | WiFi, straight to the game on port 51338 |
| `XSanitySerial/` | Uno / Nano / anything | USB, fed by a bridge running on the PC |

Both fold down to the same parser. Only the transport differs.

## Before you flash

**WiFi sketch** — edit the four constants at the top of `XSanityTelemetry.ino`:

```c
static const char *WIFI_SSID = "your-ssid";
static const char *WIFI_PASS = "your-password";
static const char *XS_HOST   = "192.168.1.100";
static const uint16_t XS_PORT = 51338;
```

`XS_HOST` is the IP of the PC running the game. Both devices must be on the same
network.

**Both sketches** — check `PIN_LIGHTS` and `PIN_BEAT` against pins that actually exist
on your board. The defaults are ESP32 pins in the WiFi sketch (with an ESP8266 branch)
and 2..7 in the serial sketch.

## Running the serial sketch

The Arduino cannot open a TCP socket, so a bridge on the PC does it and pushes the bytes
down USB:

```
pip install pyserial
python ../telemetry_serial_bridge.py COM4
```

Use the port the Arduino IDE shows for your board (`COM4`, `/dev/ttyUSB0`, …). Close the
Serial Monitor first — only one program can hold the port.

The serial sketch prints nothing: that port is its data input. Its output is the pins. If
the bridge stops, the board blanks its outputs after 3 seconds.

## Check the feed before blaming the board

Run this on the PC with the game open. If it does not work here, the sketch will not work
either:

```
python ../telemetry_client.py --mode binary
```

It prints every frame and, on exit, the real tick rate plus any CRC or desync errors.
`--quiet` hides the periodic stream so you only see songs, BPM changes and scores.

## What you get

| Frame | When |
|---|---|
| `TICK` | 30 Hz — state, BPM, score, combo, grade, per player |
| `MOTION` | 30 Hz — beat, cabinet lights, scroll, freeze/delay/warp |
| `SONG_SELECTED` | the highlighted song changes in the song wheel |
| `SONG_START` / `SONG_END` | a song starts / finishes |
| `SCORE` | the evaluation screen opens |
| `BPM_CHANGE` | the tempo changes mid-song |
| `MODS` | the active mod string changes |

For anything beat-synced, use `MOTION`'s `light_beat`, not the BPM. The docs explain why.

## Files

`XSanityTelemetry.h` and `XSanityParser.h` in each folder are **generated copies**. Do not
edit them here — edit `src/extras/XSanityTelemetry.h` (wire format) or
`tools/arduino/XSanityTelemetry/XSanityParser.h` (parser), then run:

```
python ../telemetry_sync.py
```

That copies them into both sketch folders and verifies the headers, the parser dispatch,
the three docs and the test client all agree on the frame types. Run it with `--check` to
report without writing.
