# 0020: No online mod index

- Date: 2026-12-07
- Status: accepted (owner, issue #105); supersedes the client part of D4 / D12

## Context

The online mod index (signed `index.json`, minisign check with libsodium, HTTPS download with libcurl, the ONLINE page of
the Mods window, `openA4-cli mod index build|verify`, design [`../design/mod-index.md`](../design/mod-index.md)) was
built after decision D4 but never had a host: the project does not plan to run its own index.

## Decision

- The ONLINE button, the online page and the whole index client are removed (code, tests, fuzz target, the
  `mod_index` setting). An old `mod_index` entry in `openA4.json` is ignored.
- Installing a mod means putting its zip (or folder) into the mods folder (System > Mods > FOLDER); mod hosting
  platforms work the same way: download, put into the folder. The Mods window says so, and
  [`../modding/packages.md`](../modding/packages.md) documents it.
- libcurl, libsodium and (on Linux/macOS) OpenSSL leave the vcpkg manifest: smaller packages, less attack surface.
- The design text stays as history in `mod-index.md` (status: superseded). The code is in the git history before this
  change if an index is ever wanted again.
