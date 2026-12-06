"""Find game variables in emulated RAM through the DOSBox Staging REST API (127.0.0.1:8086).

Typical workflow: note a value shown in the game (e.g. cash 125,442,650 DM -> stored as 12,544,265 units of 10),
`find` it; or `dump` before and after an action and `diff` the two dumps to see which bytes changed.

  py -3 -I memscan.py find 12544265 [--width 2|4] [--dump out.bin]
  py -3 -I memscan.py dump before.bin [--start 0x60000 --length 0x20000]
  py -3 -I memscan.py diff before.bin after.bin [--width 2|4] [--base 0x60000]

Dumps are emulated memory (game code/data): keep them in local/tmp/, never commit them.
"""
import argparse
import logging
import struct
import sys
import http.client
import io
import urllib.error

PORT = 8086   # --port changes it
_conn = None   # one keep-alive connection (a new one per request exhausts ephemeral ports)
CHUNK = 0x100000  # the API serves at most this much per request
log = logging.getLogger("memscan")


def request(path: str, timeout: int = 30) -> bytes:
    """GET over the shared keep-alive connection; reconnects once if the server closed it."""
    global _conn
    for attempt in (0, 1):
        if _conn is None:
            _conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=timeout)
        try:
            _conn.request("GET", f"/api/v1/{path}")
            r = _conn.getresponse()
            body = r.read()
        except (http.client.HTTPException, OSError) as e:
            _conn.close()
            _conn = None
            if attempt == 0 and not isinstance(e, TimeoutError):
                continue
            raise urllib.error.URLError(e) from e
        if r.status >= 300:
            raise urllib.error.HTTPError(path, r.status, r.reason, r.headers, io.BytesIO(body))
        return body


def read_mem(start: int, length: int) -> bytes:
    out = bytearray()
    for off in range(start, start + length, CHUNK):
        n = min(CHUNK, start + length - off)
        try:
            out += request(f"memory/{off:#x}/{n:#x}", timeout=30)
        except urllib.error.HTTPError as e:
            # "Failed to execute command: timeout": emulation is stalled (window minimized or never focused)
            sys.exit(f"DOSBox REST API error {e.code}: {e.read().decode(errors='replace').strip()}; "
                     "bring the DOSBox window to the foreground (not minimized) and retry")
        except urllib.error.URLError as e:
            sys.exit(f"DOSBox REST API not reachable ({e.reason}); is the game running via A4.cmd?")
    log.debug("read %#x bytes from %#x", len(out), start)
    return bytes(out)


def find(mem: bytes, value: int, widths: list[int], base: int, limit: int = 40) -> None:
    fmts = {2: ("<H", "<h"), 4: ("<I", "<i")}
    for w in widths:
        for fmt in fmts[w]:
            try:
                pat = struct.pack(fmt, value)
            except struct.error:
                continue  # value does not fit this type
            hits, i = [], mem.find(pat)
            while i != -1 and len(hits) < limit:
                hits.append(f"{base + i:#07x}")
                i = mem.find(pat, i + 1)
            if hits:
                print(f"{value} as {fmt}: {' '.join(hits)}{' ...' if len(hits) == limit else ''}")
            break  # signed form only matters if unsigned did not fit


def diff(a: bytes, b: bytes, width: int, base: int, limit: int = 200) -> None:
    fmt = "<H" if width == 2 else "<I"
    shown = 0
    for off in range(0, min(len(a), len(b)) - width + 1, width):
        va, vb = struct.unpack_from(fmt, a, off)[0], struct.unpack_from(fmt, b, off)[0]
        if va != vb:
            print(f"{base + off:#07x}: {va} -> {vb} ({vb - va:+d})")
            shown += 1
            if shown >= limit:
                print(f"... stopped after {limit} changes")
                return
    print(f"{shown} changed {width}-byte words")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--port", type=int, default=8086, help="REST API port (8086; headless N: 8086+N)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("find", "dump"):
        p = sub.add_parser(name)
        p.add_argument("--start", type=lambda x: int(x, 0), default=0)
        p.add_argument("--length", type=lambda x: int(x, 0), default=0xA0000)  # conventional memory (640 KB)
    sub.choices["find"].add_argument("value", type=int)
    sub.choices["find"].add_argument("--width", type=int, choices=(2, 4), action="append")
    sub.choices["find"].add_argument("--dump", help="also save the memory read")
    sub.choices["dump"].add_argument("out")
    p = sub.add_parser("diff")
    p.add_argument("a")
    p.add_argument("b")
    p.add_argument("--width", type=int, choices=(2, 4), default=4)
    p.add_argument("--base", type=lambda x: int(x, 0), default=0, help="address the dumps start at")
    args = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(name)s: %(message)s")
    global PORT
    PORT = args.port

    if args.cmd == "diff":
        try:
            a, b = open(args.a, "rb").read(), open(args.b, "rb").read()
        except OSError as e:
            sys.exit(f"cannot read dump: {e}")
        diff(a, b, args.width, args.base)
        return
    mem = read_mem(args.start, args.length)
    out = args.out if args.cmd == "dump" else args.dump
    if out:
        open(out, "wb").write(mem)
        print(f"saved {len(mem):#x} bytes from {args.start:#x} to {out}")
    if args.cmd == "find":
        find(mem, args.value, args.width or [4, 2], args.start)


if __name__ == "__main__":
    main()
