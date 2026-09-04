# XSanity Telemetry (protocolo v1)

*[English](Telemetry.en.md) - [Portugues](Telemetry.pt.md)*

Feed de solo salida para clientes externos: microcontroladores (Arduino / ESP32),
overlays de OBS, bots de chat. Es independiente del puerto de comandos existente.

## Puertos

| Puerto | Preferencia | Dirección | Clientes |
|---|---|---|---|
| 51337 | `StreamerListenPort` | entrada + salida | 1 (el bridge del streamer) |
| 51338 | `StreamerTelemetryPort` | **solo salida** | hasta 8 |

El 51338 no ejecuta ningún comando. Lo único que lee es el byte de handshake.

Preferencias:

- `StreamerTelemetryEnabled` (bool, default `true`)
- `StreamerTelemetryPort` (int, default `51338`)
- `StreamerTelemetryTickHz` (int, default `30`, clamp 1..120)

## Handshake

Al conectar, el cliente manda **un byte**:

- `'B'` → tramas binarias de tamaño fijo
- `'T'` → tramas de texto

Si no llega ningún byte en 2 segundos, el cliente pasa a modo texto. Eso permite
probar el puerto con `telnet` o `nc` sin mandar nada.

## Tramas

Dos clases, distinguidas por el campo `type`:

- **Periódicas**, a `StreamerTelemetryTickHz`, *droppables*: si el peer se atrasa más
  de 8 KB se descartan. Perder una es inofensivo — cada una es un snapshot completo,
  no un delta.
  - `TICK` (`type = 1`): estado de juego por jugador. Tamaño fijo, sin strings.
  - `MOTION` (`type = 5`): beat, lights, scroll, freeze/delay/warp.
- **Eventos**, nunca descartados:
  - `SONG_START` (2), `SONG_END` (3), `SCORE` (4)
  - `BPM_CHANGE` (6): al cambiar el BPM en vivo
  - `MODS` (7): la cadena de mods activa, al cambiar (se revisa a 4 Hz)
  - `SONG_SELECTED` (8): la cancion resaltada en ScreenSelectMusic, al moverse la rueda
    o al cambiar de dificultad
  - `SCREEN` (9): el nombre de la pantalla activa, cada vez que cambia

**`TICK` es la única trama sin campo `length`.** Todas las demás llevan la cabecera de
6 bytes con `length`, así que un cliente viejo salta cualquier tipo que no conozca
leyendo `length + 1` bytes. Por eso los tipos nuevos **no** suben `version`: `version`
describe el layout de las tramas existentes, no el catálogo de tipos.

### Binario

Todos los enteros son **little-endian**. `crc8` es Dallas/Maxim (polinomio `0x8C`
reflejado) calculado sobre todos los bytes anteriores de la trama.

`XsTelemetryTick` — 20 bytes fijos:

| offset | tipo | campo |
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

Los eventos llevan cabecera `XsTelemetryEventHeader` (6 bytes: magic, version,
type, seq, `length` u16), luego `length` bytes de payload, luego `crc8`.

**El campo `length` es lo que hace barato ignorar eventos.** Un cliente que solo
quiera ticks lee los 4 primeros bytes, y si `type != 1` lee `length` y descarta
`length + 1` bytes. No necesita entender los payloads ni reservar memoria.

Payload de `SONG_START`: `bpm_x100` u16, `length_ms` u32, `meter` u8,
`title_len` u8 + título, `artist_len` u8 + artista. Los strings van truncados a
64 bytes y **no** llevan terminador.

A partir de ahí viene el bloque por jugador: `player_count` u8, y por cada jugador
`player` u8, `meter` u8, `style_len` u8 + la sigla del estilo (`S`, `D`, `HD`, `SP`,
`DP`, `CP`, `RT`). El `meter` suelto de antes es el del master player y se mantiene por
compatibilidad; en dobles **usa el bloque por jugador**, que es el único que distingue
`p0 S5` de `p1 D12`.

Payload de `SONG_SELECTED`: idéntico al de `SONG_START`.

Payload de `SCREEN`: `state` u8, `name_len` u8 + el nombre de la pantalla (`ScreenTitleMenu`, `ScreenSelectMusic`, `ScreenGameplay`, …).

Payload de `SONG_END`: vacío.

Payload de `SCORE`: ver `XsTelemetryScore` en el header (21 bytes).

Payload de `MOTION`: `XsTelemetryMotionHeader` (11 bytes: `beat_x1000` i32,
`light_beat_x1000` i32, `flags` u8, `lights` u8, `player_count` u8), seguido de
`player_count` × `XsTelemetryMotionPlayer` (4 bytes: `player` u8, `scroll_x1000` u16,
`cmod` u8 — 1 si es CMod, 0 si es xMod).

Payload de `BPM_CHANGE`: `XsTelemetryBpmChange` (10 bytes).

Payload de `MODS`: `player` u8, `length` u16, luego la cadena (truncada a 1024 bytes,
sin terminador).

`SONG_END` se emite al terminar la canción; `SCORE` al entrar a evaluación.

### Texto

Campos separados por tab, cada trama terminada en `NUL` (`\0`) — el mismo framing
que el puerto 51337, no newline.

```
T <state> <bpm> <music_ms> <score> <combo> <grade> <player>
M <beat> <light_beat> <flags> <lights> <n> [<player> <scroll> <cmod>] ...
S <title> <artist> <bpm> <length_ms> <meter> [pN=<estilo><meter>] ...
X
B <bpm> <beat> <music_ms>
L <title> <artist> <bpm> <length_ms> <meter> [pN=<estilo><meter>] ...
P <state> <screen_name>
O <player> <mods>
E <score> <grade> <percent> <perfect> <great> <good> <bad> <miss> <maxcombo> <failed> <player>
```

En texto el grade va como string (`SSS+`, `AAA`, `A`, `F`, …) o `-` si no aplica.

## Snapshot al conectar

Si hay una canción en curso, el peer recibe el `SONG_START` de esa canción en cuanto
completa el handshake. Sin eso, un cliente que arranca a mitad de canción — un Arduino
que reinicia, un overlay que recargas — se queda sin título ni artista hasta la
siguiente canción. La trama es la misma que se emitió al arrancar, reenviada tal cual,
así que el `seq` **no** será consecutivo con los ticks que le siguen.

## Varios jugadores

En gameplay se emite **un `TICK` por jugador activo** en cada periodo, distinguidos por
el campo `player`; `MOTION` lleva a todos en una sola trama y `SCORE` emite uno por
jugador. Un cliente que solo mira a uno debe filtrar por `player` — si asume una trama
por periodo, en dobles va a ver el doble.

Fuera de gameplay se emite un solo `TICK` con el master player.

## Luces y sincronía musical

Para un rig de luces **no uses el BPM del tick para llevar el compás**. Integrar BPM en
el cliente acumula deriva. Usa `MOTION`:

- `beat_x1000` es el beat actual. Detectar cruce de beat es comparar la parte entera
  contra la anterior — exacto, sin deriva, y sobrevive a cambios de BPM, stops y warps.
- `light_beat_x1000` es el mismo beat **adelantado** por `g_fLightsFalloffSeconds`. Es
  el que usa el gabinete para compensar la latencia de las lámparas: si tu hardware
  tarda en encender, este es el que quieres.
- `lights` es el bitmask de las 6 luces de gabinete que ya calcula `LightsManager`
  (marquesina ×4 + bajos ×2). Si lo que quieres es replicar el gabinete, esto ya está
  resuelto y no hay que reinventarlo desde el BPM.
- `flags` marca freeze, delay y warp — momentos donde el beat no avanza como esperas.

**`lights` solo es válido si `flags` trae `XS_MOTION_LIGHTS_VALID` (`0x08`).**
`LightsManager::Update()` hace `return` antes de tocar `m_LightsState` cuando no hay
driver de luces configurado, así que sin ese bit el campo no significa "todo apagado":
significa que el juego no lo está calculando. Ignóralo.

`BPM_CHANGE` sirve para reaccionar a cambios de tempo (cambiar un patrón de luces en un
break, por ejemplo), no para llevar el pulso.

## Enums

`state`: 0 idle · 1 select · 2 gameplay · 3 evaluation

`grade`: 0 `SSS+` · 1 `SSS` · 2 `SS+` · 3 `SS` · 4 `S+` · 5 `S` · 6 `AAA+` ·
7 `AAA` · 8 `AA+` · 9 `AA` · 10 `A+` · 11 `A` · 12 `B` · 13 `C` · 14 `D` · 15 `F` ·
255 sin grade. Coincide 1:1 con `PhoenixGrade` en `GameConstantsAndTypes.h`.

`flags`: `0x01` freeze - `0x02` delay - `0x04` warp - `0x08` luces validas

`lights`: `0x01` marquesina sup-izq - `0x02` sup-der - `0x04` inf-izq - `0x08` inf-der - `0x10` bajo izq - `0x20` bajo der

## Cliente Arduino

Hay dos sketches en `tools/arduino/`, según cómo llegue el dato a la placa:

| Sketch | Placa | Transporte |
|---|---|---|
| `XSanityTelemetry/` | ESP32 / ESP8266 | WiFi directo al puerto 51338 |
| `XSanitySerial/` | Uno / Nano / cualquiera | USB, alimentado por un puente en el PC |

Ambos comparten `XSanityParser.h` (la máquina de estados que parsea las tramas) y
`XSanityTelemetry.h` (el formato). Los dos headers son **copias** de la fuente en
`src/extras/`; si el protocolo cambia hay que volver a copiarlos a las dos carpetas.

El parser no reserva memoria ni guarda tramas completas: acumula el CRC byte a byte y
solo almacena los primeros `XS_BUF` bytes. Por eso una trama más grande que el buffer
se valida igual y solo se pierde la cola — en el sketch serial `XS_BUF` es 40, que
alcanza para `TICK`, `MOTION`, `BPM_CHANGE` y `SCORE` completos, y trunca el título de
`SONG_START`.

### Sin WiFi: el puente USB

Un Uno no tiene pila de red, así que no puede abrir el socket. `tools/telemetry_serial_bridge.py`
hace de intermediario: abre el 51338, corta el stream en tramas y las reenvía al puerto
serie tal cual.

```
pip install pyserial
python tools/telemetry_serial_bridge.py COM4
```

Reenvía por tramas completas, nunca a medias, así que la placa nunca ve un frame partido
por un flush. A 115200 baudios caben ~11 KB/s; un `TICK` + un `MOTION` a 30 Hz son
~1.6 KB/s, de sobra. Con dos jugadores o placas lentas, `--no-ticks` deja solo eventos y
`MOTION`, y `--drop-types` filtra por tipo (por defecto filtra el 7, la cadena de mods,
que es la única trama que puede pasar de 100 bytes).

La placa detecta la caída del puente por timeout (3 s sin tramas) y apaga las salidas.

AVR y ESP son little-endian igual que x86, así que un `memcpy` del buffer sobre
`XsTelemetryTick` funciona directo. El juego serializa byte a byte de todos modos,
para que el formato no dependa del endianness del host.

## Versionado

`version` es `1`. Los campos nuevos van **solo al final** de cada struct y suben la
versión; nunca se reordena ni se reinterpreta un campo existente. Los `static_assert`
del header fallan la compilación si un struct cambia de tamaño sin querer.

## Cosas que parecen bugs y no lo son

**El score puede bajar.** `score` es el Phoenix score, que en `PlayerStageStats::GetPhoenixScore()`
se calcula como `Score / Num` — un promedio corrido sobre las notas ya juzgadas, no un
acumulador. Un miss baja el promedio, así que el valor puede decrecer aunque el combo suba.
No lo trates como monótono.

**`seq` envuelve.** Es u8: después de 255 viene 0. Sirve para detectar tramas perdidas
(`(seq - anterior) & 0xFF` debería dar 1), no como contador absoluto.

**`grade` cambia durante la canción.** Se deriva del score corriente, así que sube y baja
en vivo. El grade final es el del evento `SCORE`.

## Límites conocidos

- `bpm_x100` satura a 655.35 BPM.
- `scroll_x1000` satura a 65.535; un CMod alto (scroll = BPM objetivo) satura mucho antes.
- `MOTION` solo se emite en gameplay.
- `MODS` se revisa a 4 Hz, no a la cadencia del tick: construir la cadena de mods no es
  gratis y no cambia lo bastante rápido como para justificarlo.
- `music_ms` es 0 hasta que la música arranca (durante el lead-in queda en 0).
- `percent` sale de `GetPercentScore()` (conteos de juicio), no de dance points: en
  este fork los dance points quedan en 0 con algunos score keepers y daban 0.00%.
- `failed` sale de `m_bFailedAux` (vida a 0), que es el mismo flag que reporta SaniNet.
- `combo`, los conteos de juicio y `max_combo` saturan a 65535.
