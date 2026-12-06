# Prints the DOSBox text screen (B800:0000) via the DOSBox Staging REST API.
# usage: textscr.py [port]   (default 8086; headless instance N: 8086+N)
import os
import sys
sys.path[:0] = [os.path.dirname(os.path.dirname(os.path.abspath(__file__)))]   # python -I drops the script dir
import a4lib
a4lib.set_port(int(sys.argv[1]) if len(sys.argv) > 1 else 8086)
d = a4lib.get(0xB8000, 4000)
for r in range(25):
    print(''.join(chr(d[(r*80+c)*2]) if 32 <= d[(r*80+c)*2] < 127 else ' ' for c in range(80)).rstrip())
