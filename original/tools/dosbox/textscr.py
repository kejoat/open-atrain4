# Prints the DOSBox text screen (B800:0000) via the DOSBox Staging REST API.
# usage: textscr.py [port]   (default 8086; headless instance N: 8086+N)
import sys
import urllib.request
port = int(sys.argv[1]) if len(sys.argv) > 1 else 8086
d = urllib.request.urlopen(f'http://127.0.0.1:{port}/api/v1/memory/0xB8000/4000', timeout=5).read()
for r in range(25):
    print(''.join(chr(d[(r*80+c)*2]) if 32 <= d[(r*80+c)*2] < 127 else ' ' for c in range(80)).rstrip())
