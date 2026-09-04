# XSanity Telemetry (protocolo v1)

*[Español](Telemetry.md) · [English](Telemetry.en.md)*

Um feed somente de saída com o estado do jogo ao vivo, para clientes externos:
microcontroladores (Arduino / ESP32), overlays de OBS, bots de chat, sistemas de
iluminação. É separado da porta de comandos do streamer que já existia.

## Começo rápido

1. Deixe o jogo rodando.
2. Abra um socket TCP na porta **51338** e envie um byte: `T` para texto, `B` para binário.
3. Leia os frames.

```
python tools/telemetry_client.py --mode text
```

Esse cliente de teste imprime cada frame e, ao sair, informa a taxa real de tick e
quaisquer erros de CRC ou dessincronização. Use-o para confirmar que o feed funciona antes
de escrever o seu.

## Portas

| Porta | Preferência | Direção | Clientes |
|---|---|---|---|
| 51337 | `StreamerListenPort` | entrada + saída | 1 (a ponte do streamer) |
| 51338 | `StreamerTelemetryPort` | **só saída** | até 8 |

A porta 51338 não executa nenhum comando. O único byte que ela lê é o do handshake.

Preferências:

- `StreamerTelemetryEnabled` (bool, padrão `true`)
- `StreamerTelemetryPort` (int, padrão `51338`)
- `StreamerTelemetryTickHz` (int, padrão `30`, limitado a 1..120)

O listener usa `INADDR_ANY`, então um dispositivo em outro ponto da rede local — um ESP32,
um Raspberry Pi — pode se conectar direto, sem ponte.

## Handshake

Ao conectar, o cliente envia **um byte**:

- `'B'` → frames binários de layout fixo
- `'T'` → frames de texto

Se nenhum byte chegar em 2 segundos, o cliente cai para o modo texto. Assim dá para testar
a porta com `telnet` ou `nc` sem enviar nada.

## Frames

Duas classes, distinguidas pelo campo `type`:

- **Periódicos**, a `StreamerTelemetryTickHz`, *descartáveis*: se o peer atrasar mais de
  8 KB, são descartados. Perder um é inofensivo — cada um é um snapshot completo, não um
  delta.
  - `TICK` (`type = 1`): estado de jogo por jogador. Tamanho fixo, sem strings.
  - `MOTION` (`type = 5`): beat, luzes, scroll, freeze/delay/warp.
- **Eventos**, nunca descartados:
  - `SONG_START` (2), `SONG_END` (3), `SCORE` (4)
  - `BPM_CHANGE` (6): quando o BPM muda ao vivo
  - `MODS` (7): a string de mods ativa, quando muda (verificada a 4 Hz)
  - `SONG_SELECTED` (8): a música destacada na ScreenSelectMusic, conforme a roda se
    move ou a dificuldade muda
  - `SCREEN` (9): o nome da tela ativa, sempre que ela muda

**`TICK` é o único frame sem campo `length`.** Todos os outros levam o cabeçalho de
6 bytes com `length`, então um cliente antigo pula qualquer tipo que não conheça lendo
`length + 1` bytes. É por isso que tipos novos **não** sobem a `version`: `version`
descreve o layout dos frames existentes, não o catálogo de tipos.

### Binário

Todos os inteiros são **little-endian**. `crc8` é Dallas/Maxim (polinômio `0x8C`
refletido), calculado sobre todos os bytes anteriores do frame.

`XsTelemetryTick` — 20 bytes fixos:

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

Os eventos levam `XsTelemetryEventHeader` (6 bytes: magic, version, type, seq, `length`
u16), depois `length` bytes de payload, depois `crc8`.

**O campo `length` é o que torna barato ignorar eventos.** Um cliente que só quer ticks lê
os 4 primeiros bytes e, se `type != 1`, lê `length` e descarta `length + 1` bytes. Nunca
precisa entender os payloads nem alocar memória.

Payload de `SONG_START`: `bpm_x100` u16, `length_ms` u32, `meter` u8, `title_len` u8 +
título, `artist_len` u8 + artista. As strings são truncadas em 64 bytes e **não** têm
terminador.

Depois vem o bloco por jogador: `player_count` u8 e, para cada jogador, `player` u8,
`meter` u8, `style_len` u8 + a sigla do estilo (`S`, `D`, `HD`, `SP`, `DP`, `CP`, `RT`).
O `meter` solto acima é o do master player e fica por compatibilidade; no modo duplo
**use o bloco por jogador**, que é o único que distingue `p0 S5` de `p1 D12`.

Payload de `SONG_SELECTED`: idêntico ao de `SONG_START`.

Payload de `SCREEN`: `state` u8, `name_len` u8 + o nome da tela (`ScreenTitleMenu`, `ScreenSelectMusic`, `ScreenGameplay`, …).

Payload de `SONG_END`: vazio.

Payload de `SCORE`: ver `XsTelemetryScore` no header (21 bytes).

Payload de `MOTION`: `XsTelemetryMotionHeader` (11 bytes: `beat_x1000` i32,
`light_beat_x1000` i32, `flags` u8, `lights` u8, `player_count` u8), seguido de
`player_count` × `XsTelemetryMotionPlayer` (4 bytes: `player` u8, `scroll_x1000` u16,
`cmod` u8 — 1 para CMod, 0 para xMod).

Payload de `BPM_CHANGE`: `XsTelemetryBpmChange` (10 bytes).

Payload de `MODS`: `player` u8, `length` u16, depois a string (truncada em 1024 bytes, sem
terminador).

`SONG_END` é emitido ao terminar a música; `SCORE` ao abrir a tela de avaliação.

### Texto

Campos separados por tab, cada frame terminado em `NUL` (`\0`) — o mesmo enquadramento da
porta 51337, **não** newline. Seu leitor precisa acumular até o NUL; um `recv()` não é
igual a um frame.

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

No modo texto o grade vem como string (`SSS+`, `AAA`, `A`, `F`, …) ou `-` quando não se
aplica.

## Snapshot ao conectar

Se já há uma música tocando, o peer recebe o `SONG_START` dessa música assim que completa
o handshake. Sem isso, um cliente que começa no meio da música — um Arduino que reinicia,
um overlay que você recarrega — ficaria sem título nem artista até a próxima música. O
frame é o original, reenviado igual, então o `seq` **não** será consecutivo com os ticks
que vêm em seguida.

## Vários jogadores

Durante o gameplay é emitido **um `TICK` por jogador ativo** a cada período, distinguidos
pelo campo `player`. O `MOTION` leva todos os jogadores em um único frame, e o `SCORE`
emite um por jogador. Um cliente que observa só um jogador precisa filtrar por `player` —
se assumir um frame por período, no modo duplo vai ver o dobro.

Fora do gameplay é emitido um único `TICK`, do master player.

Note que isto é **dois jogadores locais** (P1/P2 na mesma máquina), que é o que a lógica
de jogadores ativos do próprio jogo reporta. Jogadores remotos em uma sala online não
aparecem aqui.

## Luzes e sincronia musical

Para um sistema de iluminação, **não use o BPM do tick para marcar o tempo.** Integrar BPM
no cliente acumula desvio e quebra a cada stop ou mudança de andamento. Use o `MOTION`:

- `beat_x1000` é o beat atual. Detectar a passagem de um beat é comparar a parte inteira
  com a anterior — exato, sem desvio, e sobrevive a mudanças de BPM, stops e warps.
- `light_beat_x1000` é o mesmo beat **adiantado** pelo falloff das luzes. É o que o gabinete
  usa para compensar a latência das lâmpadas: se o seu hardware demora a acender, é esse
  que você quer.
- `lights` é a bitmask das 6 luzes de gabinete que o jogo já calcula (4 da marquise + 2 de
  grave). Se o objetivo é espelhar o gabinete, isso já está resolvido — não reconstrua a
  partir do BPM.
- `flags` marca freeze, delay e warp — os momentos em que o beat não avança como você
  esperaria.

**`lights` só é válido quando `flags` traz `XS_MOTION_LIGHTS_VALID` (`0x08`).** O jogo
nem atualiza seu estado de luzes quando não há driver de luzes configurado, então sem
esse bit o campo não significa "tudo apagado" — significa que o jogo não está
calculando. Ignore.

`BPM_CHANGE` serve para *reagir* a uma mudança de andamento (trocar um padrão de luzes num
break, por exemplo), não para marcar o pulso.

## Enums

`state`: 0 idle · 1 seleção · 2 gameplay · 3 avaliação

`grade`: 0 `SSS+` · 1 `SSS` · 2 `SS+` · 3 `SS` · 4 `S+` · 5 `S` · 6 `AAA+` · 7 `AAA` ·
8 `AA+` · 9 `AA` · 10 `A+` · 11 `A` · 12 `B` · 13 `C` · 14 `D` · 15 `F` · 255 sem grade.

`flags`: `0x01` freeze · `0x02` delay · `0x04` warp · `0x08` luzes válidas

`lights`: `0x01` marquise sup. esquerda · `0x02` marquise sup. direita · `0x04` marquise
inf. esquerda · `0x08` marquise inf. direita · `0x10` grave esquerdo · `0x20` grave direito

## Cliente Arduino

Há dois sketches em `tools/arduino/`, conforme o caminho que o dado faz até a placa:

| Sketch | Placa | Transporte |
|---|---|---|
| `XSanityTelemetry/` | ESP32 / ESP8266 | WiFi, direto na porta 51338 |
| `XSanitySerial/` | Uno / Nano / qualquer uma | USB, alimentado por uma ponte no PC |

Os dois compartilham `XSanityParser.h` (a máquina de estados dos frames) e
`XSanityTelemetry.h` (o formato). Esses dois headers são **cópias** dos originais em
`src/extras/`; se o protocolo mudar, é preciso copiá-los de novo para as duas pastas.

O parser não aloca nada e nunca guarda um frame inteiro: acumula o CRC byte a byte e
armazena só os primeiros `XS_BUF` bytes. Um frame maior que o buffer ainda é validado e só
perde a cauda — no sketch serial `XS_BUF` é 40, o que comporta `TICK`, `MOTION`,
`BPM_CHANGE` e `SCORE` completos e trunca o título do `SONG_START`.

AVR e ESP são little-endian como o x86, então um `memcpy` do buffer sobre
`XsTelemetryTick` funciona direto. De qualquer forma o jogo serializa byte a byte, para
que o formato não dependa do endianness do host.

Ajuste `PIN_LIGHTS` para pinos que existam na sua placa antes de gravar.

### Sem WiFi: a ponte USB

Um Uno não tem pilha de rede, então não consegue abrir o socket sozinho.
`tools/telemetry_serial_bridge.py` fica no meio: abre a porta 51338, corta o stream em
frames e os repassa à porta serial sem alterar nada.

```
pip install pyserial
python tools/telemetry_serial_bridge.py COM4
```

Ele repassa apenas frames inteiros, nunca parciais, então a placa nunca vê um frame
partido por um flush. A 115200 baud há ~11 KB/s; um `TICK` mais um `MOTION` a 30 Hz dão
~1,6 KB/s, com folga. Para dois jogadores ou placas mais lentas, `--no-ticks` deixa só
eventos e `MOTION`, e `--drop-types` filtra por tipo (já descarta o tipo 7, a string de
mods, o único frame que pode passar de 100 bytes).

A placa detecta a queda da ponte por timeout (3 s sem frames) e desliga as saídas.

Em Leonardo ou Micro, aumente o `--reset-delay` para a ponte esperar o reset da placa.

## Versionamento

`version` é `1`. Campos novos entram **só no fim** da struct e sobem a versão; campos
existentes nunca são reordenados nem reinterpretados. Os `static_assert` do header quebram
a compilação se uma struct mudar de tamanho por acidente.

## Coisas que parecem bug e não são

**O score pode cair.** `score` é o Phoenix score, calculado como uma média corrente sobre
as notas já julgadas, não um acumulador. Um miss baixa a média, então o valor pode
diminuir mesmo com o combo subindo. Não trate como monotônico.

**`seq` dá a volta.** É u8: depois de 255 vem 0. Use para detectar frames perdidos
(`(seq - anterior) & 0xFF` deve dar 1), não como contador absoluto.

**`grade` muda durante a música.** Vem do score corrente, então sobe e desce ao vivo. O
grade final é o do evento `SCORE`.

**Um `recv()` não é um frame.** TCP não preserva fronteiras de mensagem. Acumule e faça o
parse por comprimento (binário) ou por NUL (texto).

## Limites conhecidos

- `bpm_x100` satura em 655,35 BPM.
- `scroll_x1000` satura em 65,535; um CMod alto (scroll = BPM alvo) satura muito antes.
- `MOTION` só é emitido durante o gameplay.
- `MODS` é verificado a 4 Hz, não na cadência do tick: montar a string de mods não é de
  graça e ela não muda rápido o bastante para justificar.
- `music_ms` é 0 até a música começar (fica 0 durante o lead-in).
- `percent` vem das contagens de julgamento, não dos dance points: com alguns score
  keepers os dance points ficam em 0 e a porcentagem lia 0,00%.
- `failed` significa que a barra de vida chegou a zero, o mesmo flag que o resto do projeto reporta.
- `combo`, as contagens de julgamento e `max_combo` saturam em 65535.
