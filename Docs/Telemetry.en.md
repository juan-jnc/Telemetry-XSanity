# XSanity Telemetry (protocol v1)

*[Español](Telemetry.md) · [Português](Telemetry.pt.md)*

An output-only feed of live game state for external clients: microcontrollers
(Arduino / ESP32), OBS overlays, chat bots, lighting rigs. It is separate from the
existing streamer command port.

## Quick start

1. Make sure the game is running.
2. Connect a TCP socket to port **51338** and send one byte: `T` for text, `B` for binary.
3. Read frames.

```
python tools/telemetry_client.py --mode text
```

That test client prints every frame and, on exit, reports the real tick rate plus any
CRC or desync errors. Use it to confirm the feed works before writing your own.

## Ports

| Port | Preference | Direction | Clients |
|---|---|---|---|
| 51337 | `StreamerListenPort` | in + out | 1 (the streamer bridge) |
| 51338 | `StreamerTelemetryPort` | **out only** | up to 8 |

Port 51338 executes no commands. The only byte it ever reads is the handshake.

Preferences:

- `StreamerTelemetryEnabled` (bool, default `true`)
- `StreamerTelemetryPort` (int, default `51338`)
- `StreamerTelemetryTickHz` (int, default `30`, clamped to 1..120)

The listener binds to `INADDR_ANY`, so a device elsewhere on the LAN — an ESP32, a
Raspberry Pi — can connect directly without a bridge.

## Handshake

On connect the client sends **one byte**:

- `'B'` → fixed-layout binary frames
- `'T'` → text frames

If no byte arrives within 2 seconds the client falls back to text mode, so you can probe
the port with `telnet` or `nc` without sending anything.

## Frames

Two classes, distinguished by the `type` field:

- **Periodic**, at `StreamerTelemetryTickHz`, *droppable*: if a peer falls more than 8 KB
  behind, these are dropped. Losing one is harmless — each is a full snapshot, not a delta.
  - `TICK` (`type = 1`): per-player game state. Fixed size, no strings.
  - `MOTION` (`type = 5`): beat, lights, scroll, freeze/delay/warp.
- **Events**, never dropped:
  - `SONG_START` (2), `SONG_END` (3), `SCORE` (4)
  - `BPM_CHANGE` (6): when the live BPM changes
  - `MODS` (7): the active mod string, on change (checked at 4 Hz)
  - `SONG_SELECTED` (8): the song highlighted in ScreenSelectMusic, as the wheel moves
    or the difficulty changes
  - `SCREEN` (9): the name of the active screen, whenever it changes

**`TICK` is the only frame without a `length` field.** Every other frame carries the
6-byte header with `length`, so an older client can skip any type it does not recognise
by reading `length + 1` bytes. That is why new frame types do **not** bump `version`:
`version` describes the layout of existing frames, not the catalogue of types.

### Binary

All integers are **little-endian**. `crc8` is Dallas/Maxim (reflected polynomial `0x8C`)
computed over every preceding byte of the frame.

`XsTelemetryTick` — 20 fixed bytes:

| offset | type | field |
|---|---|---|
| 0 | u8 | `magic` = `0xA5` |
| 1 | u8 | `version` = `1` |
| 2 | u8 | `type` = `1` |
| 3 | u8 | `seq` |
| 4 | u32 | `music_ms` |
| 8 | u32 | `score` (Phoenix) |
| 12 | u16 | `bpm_x100` |
| 14 | u16 | `combo` |
| 16 | u8 | `state` |
| 17 | u8 | `grade` |
| 18 | u8 | `player` |
| 19 | u8 | `crc8` |

Events carry `XsTelemetryEventHeader` (6 bytes: magic, version, type, seq, `length` u16),
then `length` payload bytes, then `crc8`.

**The `length` field is what makes ignoring events cheap.** A client that only wants ticks
reads the first 4 bytes and, if `type != 1`, reads `length` and discards `length + 1`
bytes. It never has to understand the payloads or allocate memory.

`SONG_START` payload: `bpm_x100` u16, `length_ms` u32, `meter` u8, `title_len` u8 + title,
`artist_len` u8 + artist. Strings are truncated to 64 bytes and are **not** terminated.

After that comes the per-player block: `player_count` u8, then for each player
`player` u8, `meter` u8, `style_len` u8 + the style code (`S`, `D`, `HD`, `SP`, `DP`,
`CP`, `RT`). The standalone `meter` above is the master player's and is kept for
compatibility; in doubles **use the per-player block**, which is the only thing that
tells `p0 S5` from `p1 D12`.

`SONG_SELECTED` payload: identical to `SONG_START`.

`SCREEN` payload: `state` u8, `name_len` u8 + the screen name (`ScreenTitleMenu`, `ScreenSelectMusic`, `ScreenGameplay`, …).

`SONG_END` payload: empty.

`SCORE` payload: see `XsTelemetryScore` in the header (21 bytes).

`MOTION` payload: `XsTelemetryMotionHeader` (11 bytes: `beat_x1000` i32,
`light_beat_x1000` i32, `flags` u8, `lights` u8, `player_count` u8), followed by
`player_count` × `XsTelemetryMotionPlayer` (4 bytes: `player` u8, `scroll_x1000` u16,
`cmod` u8 — 1 for CMod, 0 for xMod).

`BPM_CHANGE` payload: `XsTelemetryBpmChange` (10 bytes).

`MODS` payload: `player` u8, `length` u16, then the string (truncated to 1024 bytes, not
terminated).

`SONG_END` is emitted when the song ends; `SCORE` when the evaluation screen opens.

### Text

Tab-separated fields, each frame terminated by `NUL` (`\0`) — the same framing as port
51337, **not** newline. Your reader must accumulate until the NUL; one `recv()` does not
equal one frame.

```
T <state> <bpm> <music_ms> <score> <combo> <grade> <player>
M <beat> <light_beat> <flags> <lights> <n> [<player> <scroll> <cmod>] ...
S <title> <artist> <bpm> <length_ms> <meter> [pN=<style><meter>] ...
X
B <bpm> <beat> <music_ms>
L <title> <artist> <bpm> <length_ms> <meter> [pN=<style><meter>] ...
P <state> <screen_name>
O <player> <mods>
E <score> <grade> <percent> <perfect> <great> <good> <bad> <miss> <maxcombo> <failed> <player>
```

In text mode the grade is a string (`SSS+`, `AAA`, `A`, `F`, …) or `-` when not applicable.

## Snapshot on connect

If a song is already playing, a peer receives that song's `SONG_START` as soon as the
handshake completes. Without it, a client that starts mid-song — an Arduino that reboots,
an overlay you reload — would have no title or artist until the next song. The frame is
the original one, resent verbatim, so its `seq` will **not** be consecutive with the ticks
that follow.

## Multiple players

During gameplay **one `TICK` per active player** is emitted each period, distinguished by
the `player` field. `MOTION` carries all players in a single frame, and `SCORE` emits one
per player. A client that watches only one player must filter on `player` — if it assumes
one frame per period, it will see double in doubles play.

Outside gameplay a single `TICK` is emitted for the master player.

Note this is **local two-player** (P1/P2 on the same machine), which is what the game's
own enabled-player logic reports. Remote players in an online room are not visible here.

## Lights and musical sync

For a lighting rig, **do not use the tick's BPM to keep time.** Integrating BPM on the
client accumulates drift and breaks on every stop or tempo change. Use `MOTION` instead:

- `beat_x1000` is the current beat. Detecting a beat crossing is comparing the integer
  part against the previous one — exact, drift-free, and it survives BPM changes, stops
  and warps.
- `light_beat_x1000` is the same beat **shifted ahead** by the lights falloff. It is what
  the cabinet uses to compensate for lamp latency: if your hardware is slow to light up,
  this is the one you want.
- `lights` is the bitmask of the 6 cabinet lights the game already computes (4 marquee +
  2 bass). If your goal is to mirror the cabinet, that work is already done — do not
  rebuild it from BPM.
- `flags` marks freeze, delay and warp — the moments when the beat does not advance the
  way you would expect.

**`lights` is only valid when `flags` has `XS_MOTION_LIGHTS_VALID` (`0x08`).** The game
skips updating its lights state entirely when no lights driver is configured, so without
that bit the field does not mean "all off" — it means the game is not computing it.
Ignore it.

`BPM_CHANGE` is for *reacting* to a tempo change (switching a lighting pattern at a break,
say), not for keeping the pulse.

## Enums

`state`: 0 idle · 1 select · 2 gameplay · 3 evaluation

`grade`: 0 `SSS+` · 1 `SSS` · 2 `SS+` · 3 `SS` · 4 `S+` · 5 `S` · 6 `AAA+` · 7 `AAA` ·
8 `AA+` · 9 `AA` · 10 `A+` · 11 `A` · 12 `B` · 13 `C` · 14 `D` · 15 `F` · 255 no grade.

`flags`: `0x01` freeze · `0x02` delay · `0x04` warp · `0x08` lights valid

`lights`: `0x01` marquee upper-left · `0x02` marquee upper-right · `0x04` marquee
lower-left · `0x08` marquee lower-right · `0x10` bass left · `0x20` bass right

## Arduino client

Two sketches ship in `tools/arduino/`, depending on how data reaches the board:

| Sketch | Board | Transport |
|---|---|---|
| `XSanityTelemetry/` | ESP32 / ESP8266 | WiFi, straight to port 51338 |
| `XSanitySerial/` | Uno / Nano / anything | USB, fed by a bridge on the PC |

Both share `XSanityParser.h` (the frame state machine) and `XSanityTelemetry.h` (the wire
format). Those two headers are **copies** of the originals in `src/extras/`; if the
protocol changes they must be copied into both folders again.

The parser allocates nothing and never buffers a whole frame: it accumulates the CRC byte
by byte and stores only the first `XS_BUF` bytes. A frame larger than the buffer still
validates and only loses its tail — in the serial sketch `XS_BUF` is 40, which holds
`TICK`, `MOTION`, `BPM_CHANGE` and `SCORE` in full and truncates the `SONG_START` title.

AVR and ESP are little-endian like x86, so a `memcpy` of the buffer onto `XsTelemetryTick`
works directly. The game serialises byte by byte anyway, so the format does not depend on
host endianness.

Set `PIN_LIGHTS` to pins that exist on your board before flashing.

### No WiFi: the USB bridge

An Uno has no network stack, so it cannot open the socket itself.
`tools/telemetry_serial_bridge.py` sits in between: it opens port 51338, splits the stream
into frames and forwards them to the serial port unchanged.

```
pip install pyserial
python tools/telemetry_serial_bridge.py COM4
```

It forwards whole frames only, never partial ones, so the board never sees a frame split
by a flush. At 115200 baud you have ~11 KB/s; a `TICK` plus a `MOTION` at 30 Hz is
~1.6 KB/s, with plenty of headroom. For two players or slower boards, `--no-ticks` leaves
only events and `MOTION`, and `--drop-types` filters by type (it already drops type 7, the
mod string, the only frame that can exceed 100 bytes).

The board detects a dead bridge by timeout (3 s with no frames) and turns its outputs off.

On a Leonardo or Micro, raise `--reset-delay` so the bridge waits out the board's reset.

## Versioning

`version` is `1`. New fields go **only at the end** of a struct and bump the version;
existing fields are never reordered or reinterpreted. `static_assert`s in the header fail
the build if a struct changes size by accident.

## Things that look like bugs but are not

**The score can go down.** `score` is the Phoenix score, computed as a running average over
the notes judged so far, not an accumulator. A miss lowers the average, so the value can
decrease even while the combo rises. Do not treat it as monotonic.

**`seq` wraps.** It is a u8: after 255 comes 0. Use it to detect dropped frames
(`(seq - previous) & 0xFF` should be 1), not as an absolute counter.

**`grade` changes during the song.** It is derived from the running score, so it rises and
falls live. The final grade is the one in the `SCORE` event.

**One `recv()` is not one frame.** TCP does not preserve message boundaries. Accumulate and
parse by length (binary) or by NUL (text).

## Known limits

- `bpm_x100` saturates at 655.35 BPM.
- `scroll_x1000` saturates at 65.535; a high CMod (scroll = target BPM) saturates far sooner.
- `MOTION` is only emitted during gameplay.
- `MODS` is checked at 4 Hz, not at tick rate: building the mod string is not free and it
  does not change fast enough to justify it.
- `music_ms` is 0 until the music starts (it stays 0 through the lead-in).
- `percent` comes from the judgment counts, not from dance points: with some score
  keepers the dance points stay 0 and the percentage read 0.00%.
- `failed` means the life meter reached zero, the same flag the rest of the project reports.
- `combo`, the judgment counts and `max_combo` saturate at 65535.
