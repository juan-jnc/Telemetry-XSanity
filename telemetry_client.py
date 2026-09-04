import argparse
import socket
import struct
import sys
import time

MAGIC = 0xA5
VERSION = 1

FRAME_TICK = 1
FRAME_SONG_START = 2
FRAME_SONG_END = 3
FRAME_SCORE = 4
FRAME_MOTION = 5
FRAME_BPM_CHANGE = 6
FRAME_MODS = 7
FRAME_SONG_SELECTED = 8
FRAME_SCREEN = 9

TICK_SIZE = 20
EVENT_HEADER_SIZE = 6

STATE_NAMES = {0: "idle", 1: "select", 2: "gameplay", 3: "evaluation"}

GRADE_NAMES = [
    "SSS+", "SSS", "SS+", "SS", "S+", "S",
    "AAA+", "AAA", "AA+", "AA", "A+", "A",
    "B", "C", "D", "F",
]


def crc8(data):
    crc = 0
    for byte in data:
        inbyte = byte
        for _ in range(8):
            mix = (crc ^ inbyte) & 0x01
            crc >>= 1
            if mix:
                crc ^= 0x8C
            inbyte >>= 1
    return crc


def grade_name(value):
    if value == 255:
        return "-"
    if 0 <= value < len(GRADE_NAMES):
        return GRADE_NAMES[value]
    return "?%d" % value


def state_name(value):
    return STATE_NAMES.get(value, "?%d" % value)


class Stats(object):
    def __init__(self):
        self.frames = 0
        self.ticks = 0
        self.events = 0
        self.crc_errors = 0
        self.desyncs = 0
        self.version_errors = 0
        self.started = time.time()

    def report(self):
        elapsed = max(1e-6, time.time() - self.started)
        print("")
        print("frames      %d in %.1fs" % (self.frames, elapsed))
        print("ticks       %d (%.1f Hz)" % (self.ticks, self.ticks / elapsed))
        print("events      %d" % self.events)
        print("crc errors  %d" % self.crc_errors)
        print("desyncs     %d" % self.desyncs)
        print("bad version %d" % self.version_errors)
        ok = self.crc_errors == 0 and self.desyncs == 0 and self.version_errors == 0
        print("")
        print("OK" if ok else "FAILED")
        return 0 if ok else 1


def read_string(payload, offset):
    if offset >= len(payload):
        return "", offset
    length = payload[offset]
    offset += 1
    value = payload[offset:offset + length].decode("utf-8", "replace")
    return value, offset + length


def decode_tick(frame):
    fields = struct.unpack_from("<4B2I", frame, 0)
    magic, version, ftype, seq = fields[0:4]
    music_ms, score = fields[4:6]
    bpm_x100, combo = struct.unpack_from("<2H", frame, 12)
    state, grade, player = struct.unpack_from("<3B", frame, 16)
    return "TICK  seq=%-3d state=%-10s bpm=%7.2f t=%8.3fs score=%7d combo=%5d grade=%-4s p%d" % (
        seq, state_name(state), bpm_x100 / 100.0, music_ms / 1000.0,
        score, combo, grade_name(grade), player)


def decode_song_info(label, seq, payload):
    bpm_x100, length_ms, meter = struct.unpack_from("<HIB", payload, 0)
    title, offset = read_string(payload, 7)
    artist, offset = read_string(payload, offset)

    charts = []
    if offset < len(payload):
        count = payload[offset]
        offset += 1
        for _ in range(count):
            if offset + 2 > len(payload):
                break
            pn = payload[offset]
            pm = payload[offset + 1]
            style, offset = read_string(payload, offset + 2)
            charts.append("p%d=%s%d" % (pn, style, pm))

    return "%-5s seq=%-3d bpm=%.2f len=%.1fs lv%-3d %-14s %s - %s" % (
        label, seq, bpm_x100 / 100.0, length_ms / 1000.0, meter,
        " ".join(charts) if charts else "-", title, artist)


def decode_score(seq, payload):
    (score, percent, perfect, great, good, bad, miss,
     max_combo, grade, failed, player) = struct.unpack_from("<I7H3B", payload, 0)
    return ("SCORE seq=%-3d p%d score=%d grade=%s %.2f%% "
            "P=%d G=%d Gd=%d B=%d M=%d maxcombo=%d failed=%d") % (
        seq, player, score, grade_name(grade), percent / 100.0,
        perfect, great, good, bad, miss, max_combo, failed)


def decode_motion(seq, payload):
    beat, light_beat, flags, lights, count = struct.unpack_from("<2i3B", payload, 0)
    names = []
    if flags & 0x01:
        names.append("freeze")
    if flags & 0x02:
        names.append("delay")
    if flags & 0x04:
        names.append("warp")
    lights_txt = ("%02X" % lights) if (flags & 0x08) else "--"
    scrolls = []
    off = 11
    for _ in range(count):
        pn, scroll, cmod = struct.unpack_from("<BHB", payload, off)
        off += 4
        scrolls.append("p%d=%.3f%s" % (pn, scroll / 1000.0, "c" if cmod else "x"))
    return "MOTN  seq=%-3d beat=%9.3f light=%9.3f lights=%s %-18s %s" % (
        seq, beat / 1000.0, light_beat / 1000.0, lights_txt,
        ",".join(names) if names else "-", " ".join(scrolls))


def decode_bpm_change(seq, payload):
    bpm, beat, music_ms = struct.unpack_from("<HiI", payload, 0)
    return "BPM   seq=%-3d bpm=%.2f beat=%.3f t=%.3fs" % (
        seq, bpm / 100.0, beat / 1000.0, music_ms / 1000.0)


def decode_screen(seq, payload):
    state = payload[0]
    name, _ = read_string(payload, 1)
    return "SCRN  seq=%-3d state=%-10s %s" % (seq, state_name(state), name)


def decode_mods(seq, payload):
    player = payload[0]
    length = struct.unpack_from("<H", payload, 1)[0]
    mods = payload[3:3 + length].decode("utf-8", "replace")
    return "MODS  seq=%-3d p%d %s" % (seq, player, mods)


def decode_event(seq, ftype, payload):
    if ftype == FRAME_SONG_START:
        return decode_song_info("START", seq, payload)
    if ftype == FRAME_SONG_SELECTED:
        return decode_song_info("PICK", seq, payload)
    if ftype == FRAME_SONG_END:
        return "END   seq=%d" % seq
    if ftype == FRAME_SCORE:
        return decode_score(seq, payload)
    if ftype == FRAME_MOTION:
        return decode_motion(seq, payload)
    if ftype == FRAME_BPM_CHANGE:
        return decode_bpm_change(seq, payload)
    if ftype == FRAME_MODS:
        return decode_mods(seq, payload)
    if ftype == FRAME_SCREEN:
        return decode_screen(seq, payload)
    return "EVENT seq=%d type=%d len=%d" % (seq, ftype, len(payload))


def run_binary(sock, stats, quiet):
    buf = b""
    while True:
        chunk = sock.recv(4096)
        if not chunk:
            return
        buf += chunk

        while True:
            if len(buf) < 4:
                break

            if buf[0] != MAGIC:
                stats.desyncs += 1
                buf = buf[1:]
                continue

            ftype = buf[2]
            if ftype == FRAME_TICK:
                total = TICK_SIZE
            else:
                if len(buf) < EVENT_HEADER_SIZE:
                    break
                total = EVENT_HEADER_SIZE + struct.unpack_from("<H", buf, 4)[0] + 1

            if len(buf) < total:
                break

            frame, buf = buf[:total], buf[total:]

            if frame[1] != VERSION:
                stats.version_errors += 1
                continue

            if crc8(frame[:-1]) != frame[-1]:
                stats.crc_errors += 1
                continue

            stats.frames += 1
            periodic = ftype in (FRAME_TICK, FRAME_MOTION)
            if ftype == FRAME_TICK:
                stats.ticks += 1
                line = decode_tick(frame)
            else:
                if not periodic:
                    stats.events += 1
                line = decode_event(frame[3], ftype, frame[6:-1])

            if not quiet or not periodic:
                print(line)
                sys.stdout.flush()


def run_text(sock, stats, quiet):
    buf = b""
    while True:
        chunk = sock.recv(4096)
        if not chunk:
            return
        buf += chunk

        while b"\0" in buf:
            frame, _, buf = buf.partition(b"\0")
            if not frame:
                continue
            stats.frames += 1
            tag = frame[:1]
            periodic = tag in (b"T", b"M")
            if tag == b"T":
                stats.ticks += 1
            elif not periodic:
                stats.events += 1
            if not quiet or not periodic:
                print(frame.decode("utf-8", "replace").replace("\t", " | "))
                sys.stdout.flush()


def main():
    parser = argparse.ArgumentParser(
        description="XSanity telemetry test client (protocol v1)")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=51338)
    parser.add_argument("--mode", choices=["binary", "text"], default="binary")
    parser.add_argument("--seconds", type=float, default=0,
                        help="stop after N seconds (0 = until Ctrl+C)")
    parser.add_argument("--quiet", action="store_true",
                        help="print events only, hide the tick stream")
    args = parser.parse_args()

    try:
        sock = socket.create_connection((args.host, args.port), timeout=5)
    except OSError as e:
        print("could not connect to %s:%d (%s)" % (args.host, args.port, e))
        return 2

    sock.sendall(b"B" if args.mode == "binary" else b"T")
    print("connected to %s:%d in %s mode" % (args.host, args.port, args.mode))

    if args.seconds > 0:
        sock.settimeout(args.seconds)
    else:
        sock.settimeout(None)

    stats = Stats()
    try:
        if args.mode == "binary":
            run_binary(sock, stats, args.quiet)
        else:
            run_text(sock, stats, args.quiet)
    except (KeyboardInterrupt, socket.timeout):
        pass
    except OSError as e:
        print("connection lost: %s" % e)
    finally:
        sock.close()

    return stats.report()


if __name__ == "__main__":
    sys.exit(main())
