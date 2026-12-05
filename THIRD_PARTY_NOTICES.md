# Third-party notices

OpenA4 is licensed under the AGPL-3.0-only (see [LICENSE](LICENSE)). Builds include the third-party libraries below
under their own licences. **Every release package** (Windows installer, Linux AppImage; ADR 0018) carries the complete
licence text of each library in the folder `licenses/` next to this file (`docs\licenses\` in the Windows install,
`usr/share/doc/OpenA4/licenses/` in the AppImage), taken from the build itself, as the licences require for binary
distributions. What each library is used for: [docs/building.md](docs/building.md#presets).

| Component | Used for | Licence | In |
|---|---|---|---|
| SDL 3 | window, input, audio, file dialogs | zlib (some headers MIT, Apache-2.0, BSD-3-Clause) | all packages |
| Dear ImGui | tool panels, import screen, map editor | MIT | all packages |
| spdlog, {fmt} | logging | MIT | all packages |
| cpptrace | stack traces in crash reports | MIT | all packages |
| libdwarf | debug information for cpptrace (Linux) | LGPL-2.1 (static; the complete OpenA4 source is available under the AGPL, so it can be relinked) | Linux |
| zstd | compressed debug sections (Linux, via libdwarf) | BSD-3-Clause | Linux |
| libFLAC, libogg | CD music as FLAC (import and playback) | BSD-3-Clause | all packages |
| libzip | mod packages | BSD-3-Clause (text below) | all packages |
| libcurl | HTTPS downloads of the mod index (only on the player's click) | curl licence (MIT-style) | all packages |
| libsodium | signature check (minisign, Ed25519) of the mod index | ISC | all packages |
| OpenSSL | TLS for libcurl (Windows uses the system's schannel instead) | Apache-2.0 | Linux, macOS |
| zlib | deflate | zlib (text below) | all packages |
| Lua | mod scripts | MIT (text below) | all packages |
| sol2 | Lua binding | MIT (text below) | all packages |
| Microsoft Visual C++ runtime (`vcruntime140*.dll`, `msvcp140*.dll`) | C++ runtime, installed next to the program | Microsoft Visual Studio redistributable code | Windows |
| Inno Setup | the Windows setup and uninstaller program | Inno Setup License (permissive), © Jordan Russell and Martijn Laan, <https://jrsoftware.org/> | Windows installer |
| AppImage type-2 runtime | the start code of the AppImage file | MIT, © AppImage project, <https://github.com/AppImage/type2-runtime> | Linux AppImage |

The texts of the four libraries that were listed first are also reproduced here:

## libzip

Reads mod packages (`.zip`), `src/mods`. <https://libzip.org/>, BSD-3-Clause.

```
Copyright (C) 1999-2020 Dieter Baron and Thomas Klausner

The authors can be contacted at <info@libzip.org>

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

1. Redistributions of source code must retain the above copyright
  notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
  notice, this list of conditions and the following disclaimer in
  the documentation and/or other materials provided with the
  distribution.

3. The names of the authors may not be used to endorse or promote
  products derived from this software without specific prior
  written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHORS ``AS IS'' AND ANY EXPRESS
OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## zlib

Deflate decompression, used by libzip and by the PNG reader for mod art (src/content). <https://zlib.net/>, zlib
licence.

```
(C) 1995-2026 Jean-loup Gailly and Mark Adler

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

## Lua

Scripting language of mod scripts (Lua 5.4.8, compiled as C++ by the overlay port `cmake/vcpkg-ports/oa4-lua`),
`src/scripting`. <https://www.lua.org/>, MIT licence.

```
Copyright (C) 1994-2025 Lua.org, PUC-Rio.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

## sol2

C++ binding layer between the game and mod scripts, `src/scripting`. <https://github.com/ThePhD/sol2>, MIT licence.

```
The MIT License (MIT)

Copyright (c) 2013-2022 Rapptz, ThePhD, and contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```
