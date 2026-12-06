"""Shared helpers for the tools that talk to the DOSBox Staging REST API (127.0.0.1:8086) and need the game's
data segment (DGROUP). Used by a4trainer.py and dosbox/snapshot.py. Python 3 stdlib only."""
import http.client
import io
import json
import struct
import time
import urllib.error

DEFAULT_PORT = 8086
API = f'http://127.0.0.1:{DEFAULT_PORT}/api/v1'
_port = DEFAULT_PORT
_conn = None   # one keep-alive connection per process: a new TCP connection per request exhausts ephemeral ports


def set_port(port):
    """Talk to another DOSBox instance (headless instance N listens on 8086+N, tools/headless)."""
    global API, _port, _conn
    API = f'http://127.0.0.1:{port}/api/v1'
    _port = port
    if _conn:
        _conn.close()
        _conn = None


def request(path, data=None, timeout=10):
    """GET (PUT with data) API/<path> over the shared connection; returns the body. Raises urllib.error.HTTPError for
    non-2xx and URLError when unreachable (same as urlopen, so callers stay unchanged)."""
    global _conn
    method = 'PUT' if data is not None else 'GET'
    headers = {'Content-Type': 'application/octet-stream'} if data is not None else {}
    url = f'{API}/{path.lstrip("/")}'
    for attempt in (0, 1):
        if _conn is None:
            _conn = http.client.HTTPConnection('127.0.0.1', _port, timeout=timeout)
        _conn.timeout = timeout
        try:
            _conn.request(method, f'/api/v1/{path.lstrip("/")}', body=data, headers=headers)
            r = _conn.getresponse()
            body = r.read()
        except (http.client.HTTPException, ConnectionError, TimeoutError, OSError) as e:
            _conn.close()
            _conn = None
            if attempt == 0 and not isinstance(e, TimeoutError):
                continue   # server closed an idle keep-alive connection: reconnect once
            raise urllib.error.URLError(e) from e
        if r.status >= 300:
            raise urllib.error.HTTPError(url, r.status, r.reason, r.headers, io.BytesIO(body))
        return body


def get(addr, n):
    return request(f'memory/{addr:#x}/{n:#x}')


def put(addr, data):
    request(f'memory/{addr:#x}', data)


def plausible(seg_base):
    """Check that seg_base (physical address of DS:0) is the game's data segment (DGROUP)."""
    try:
        y, m, dd, h = struct.unpack('<4H', get(seg_base + 0xfac, 8))
        # the game's table of segment pointers (in DGROUP) points back to DGROUP itself
        refs = struct.unpack('<H', get(seg_base + 0x61a2, 2))[0], struct.unpack('<H', get(seg_base + 0x67b6, 2))[0]
    except urllib.error.HTTPError:
        return False
    return refs == (seg_base // 16,) * 2 and 1 <= y <= 999 and 1 <= m <= 12 and 1 <= dd <= 31 and 0 <= h <= 23


def locate():
    """Physical address of the game's DS:0. Uses the CPU's DS first, then scans conventional memory."""
    for _ in range(20):
        r = json.loads(request('cpu/state'))['registers']
        if r['ds'] == r['ss'] and plausible(r['ds'] * 16):
            return r['ds'] * 16
        time.sleep(0.02)
    mem = get(0, 0xa0000)
    for seg in range(0x100, 0xa000 - 0x700):
        b = seg * 16
        if struct.unpack_from('<H', mem, b + 0x61a2)[0] == seg and struct.unpack_from('<H', mem, b + 0x67b6)[0] == seg \
                and plausible(b):
            return b
    raise SystemExit('game data not found - is _.EXE running in DOSBox (with a game loaded)?')
