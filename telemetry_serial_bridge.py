import argparse
import socket
import sys
import time

try:
    import serial
except ImportError:
    print("needs pyserial:  pip install pyserial")
    sys.exit(2)

MAGIC = 0xA5
FRAME_TICK = 1
EVENT_HEADER = 6
TICK_SIZE = 20


class Bridge(object):
    def __init__(self, args):
        self.args = args
        self.sock = None
        self.port = None
        self.buf = b""
        self.sent = 0
        self.dropped = 0
        self.last_report = time.time()

    def open_port(self):
        self.port = serial.Serial(self.args.port, self.args.baud, timeout=0,
                                  write_timeout=1)
        time.sleep(self.args.reset_delay)
        self.port.reset_input_buffer()
        self.port.reset_output_buffer()
        print("serial %s @ %d open" % (self.args.port, self.args.baud))

    def open_socket(self):
        self.sock = socket.create_connection((self.args.host, self.args.game_port),
                                             timeout=5)
        self.sock.sendall(b"B")
        self.sock.settimeout(1.0)
        self.buf = b""
        print("telemetry %s:%d connected" % (self.args.host, self.args.game_port))

    def wanted(self, ftype):
        if ftype == FRAME_TICK:
            return not self.args.no_ticks
        if ftype in self.args.drop_types:
            return False
        return True

    def pump(self):
        try:
            chunk = self.sock.recv(4096)
        except socket.timeout:
            return True
        if not chunk:
            return False
        self.buf += chunk

        out = b""
        while True:
            if len(self.buf) < 4:
                break
            if self.buf[0] != MAGIC:
                self.buf = self.buf[1:]
                continue

            ftype = self.buf[2]
            if ftype == FRAME_TICK:
                total = TICK_SIZE
            else:
                if len(self.buf) < EVENT_HEADER:
                    break
                total = EVENT_HEADER + int.from_bytes(self.buf[4:6], "little") + 1

            if len(self.buf) < total:
                break

            frame, self.buf = self.buf[:total], self.buf[total:]
            if self.wanted(ftype):
                out += frame
            else:
                self.dropped += 1

        if out:
            try:
                self.port.write(out)
                self.sent += len(out)
            except serial.SerialTimeoutException:
                self.dropped += 1

        now = time.time()
        if now - self.last_report >= 5.0:
            print("forwarded %d B (%.0f B/s), dropped %d frames" % (
                self.sent, self.sent / max(1e-6, now - self.last_report),
                self.dropped))
            self.sent = 0
            self.last_report = now

        return True

    def run(self):
        self.open_port()
        while True:
            try:
                if self.sock is None:
                    self.open_socket()
                if not self.pump():
                    raise OSError("game closed the connection")
            except KeyboardInterrupt:
                break
            except OSError as e:
                print("link down (%s), retrying" % e)
                if self.sock is not None:
                    self.sock.close()
                    self.sock = None
                time.sleep(2.0)

        if self.sock is not None:
            self.sock.close()
        self.port.close()
        return 0


def main():
    p = argparse.ArgumentParser(
        description="Forward XSanity telemetry from TCP to a serial port")
    p.add_argument("port", help="serial port, e.g. COM4 or /dev/ttyUSB0")
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--host", default="127.0.0.1")
    p.add_argument("--game-port", type=int, default=51338)
    p.add_argument("--reset-delay", type=float, default=2.0,
                   help="wait after opening the port so the board finishes resetting")
    p.add_argument("--no-ticks", action="store_true",
                   help="forward only events and motion, not the per-player tick")
    p.add_argument("--drop-types", type=int, nargs="*", default=[7],
                   help="frame types to filter out (default: 7, the mods string)")
    args = p.parse_args()

    return Bridge(args).run()


if __name__ == "__main__":
    sys.exit(main())
