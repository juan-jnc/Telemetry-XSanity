import argparse
import io
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

WIRE_SRC = os.path.join(ROOT, "src", "extras", "XSanityTelemetry.h")
PARSER_SRC = os.path.join(ROOT, "tools", "arduino", "XSanityTelemetry", "XSanityParser.h")

SKETCHES = [
    os.path.join(ROOT, "tools", "arduino", "XSanityTelemetry"),
    os.path.join(ROOT, "tools", "arduino", "XSanitySerial"),
]

DOCS = [
    os.path.join(ROOT, "Docs", "Telemetry.md"),
    os.path.join(ROOT, "Docs", "Telemetry.en.md"),
    os.path.join(ROOT, "Docs", "Telemetry.pt.md"),
]

CLIENT = os.path.join(ROOT, "tools", "telemetry_client.py")


def read(path):
    return io.open(path, encoding="utf-8", errors="replace").read()


def write(path, text):
    mode = "r+" if os.path.exists(path) else "w"
    f = io.open(path, mode, encoding="utf-8", newline="")
    f.seek(0)
    f.write(text)
    f.truncate()
    f.close()


def frame_types(text):
    out = {}
    for m in re.finditer(r"#define\s+XS_FRAME_(\w+)\s+(\d+)", text):
        out[m.group(1)] = int(m.group(2))
    return out


def main():
    p = argparse.ArgumentParser(
        description="Sync the Arduino header copies and check the protocol is "
                    "documented consistently")
    p.add_argument("--check", action="store_true",
                   help="only report, do not copy (exit 1 if out of date)")
    args = p.parse_args()

    problems = []
    copied = []

    wire = read(WIRE_SRC)
    parser = read(PARSER_SRC)

    for folder in SKETCHES:
        for name, src_text in (("XSanityTelemetry.h", wire),
                               ("XSanityParser.h", parser)):
            dst = os.path.join(folder, name)
            if os.path.exists(dst) and read(dst) == src_text:
                continue
            if args.check:
                problems.append("stale copy: %s" % os.path.relpath(dst, ROOT))
            else:
                write(dst, src_text)
                copied.append(os.path.relpath(dst, ROOT))

    types = frame_types(wire)
    if not types:
        problems.append("no XS_FRAME_* defines found in the wire header")

    for name in sorted(types, key=lambda k: types[k]):
        if ("case XS_FRAME_%s:" % name) not in parser:
            problems.append("parser does not dispatch XS_FRAME_%s" % name)
        for doc in DOCS:
            if name not in read(doc):
                problems.append("%s does not mention %s" % (
                    os.path.relpath(doc, ROOT), name))

    client = read(CLIENT)
    for name in types:
        if ("FRAME_%s = %d" % (name, types[name])) not in client:
            problems.append("telemetry_client.py missing FRAME_%s = %d" % (
                name, types[name]))

    for f in copied:
        print("copied  %s" % f)

    if problems:
        print("")
        for msg in problems:
            print("PROBLEM %s" % msg)
        return 1

    print("frame types: %s" % ", ".join(
        "%s=%d" % (k, types[k]) for k in sorted(types, key=lambda k: types[k])))
    print("headers, parser dispatch, docs and test client all agree")
    return 0


if __name__ == "__main__":
    sys.exit(main())
