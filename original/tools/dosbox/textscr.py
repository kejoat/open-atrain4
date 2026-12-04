# Prints the DOSBox text screen (B800:0000) via the DOSBox Staging REST API (127.0.0.1:8086).
import urllib.request
d=urllib.request.urlopen('http://127.0.0.1:8086/api/v1/memory/0xB8000/4000',timeout=5).read()
for r in range(25):
    print(''.join(chr(d[(r*80+c)*2]) if 32<=d[(r*80+c)*2]<127 else ' ' for c in range(80)).rstrip())
