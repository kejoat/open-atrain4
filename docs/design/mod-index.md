# Online mod index (D4): signed static index and the client

Status: **superseded and removed 2026-12-07** ([ADR 0020](../decisions/0020-no-online-mod-index.md); the code is in the
git history, nothing of it is built any more). Earlier status: built 2026-12-05 (post-1.0 work, owner decision D4 = (b) "after 1.0", **no hosting for now**; libraries:
owner decision D12 = libcurl + libsodium, section 9). Nothing is hosted and no index URL or key is built into the
game: the client only talks to an index the player configures on the **Online** page of the Mods window (section
5.4). Built: the index format, minisign verification (libsodium), HTTPS and `file://` fetching (libcurl), cache with
rollback state, install/update, the Online page and `openA4-cli mod index build|verify`.

Related: [`mod-api.md`](mod-api.md) section 8 (packages, resolver), [`mod-security.md`](mod-security.md) (threat model
of mod packages), [`../modding/packages.md`](../modding/packages.md) (package rules), ADR 0008, ADR 0012.

## 1. Goals and non-goals

- A player can **find, install and update mods from inside the game** (Mods window) instead of copying zips by hand.
- The index is a **static file set** (`index.json`, `index.json.minisig`, the package zips) that any static host can
  serve: GitHub Pages, a release page, an S3 bucket, a USB stick (`file://`). No server code, no accounts, no API.
- **Signed by an offline key**: a compromised host or a man in the middle can at worst withhold updates; it cannot
  make the game install a package the key holder did not list.
- **Privacy:** the game contacts the index only when the player asks it to (section 6).
- Non-goals: uploading mods, ratings, comments, accounts, automatic background updates, executing anything from the
  index. Packages from the index are ordinary packages: the same `mod validate` rules, the same resolver, the same Lua
  sandbox ([`mod-security.md`](mod-security.md)).

How comparable projects do it: OpenTTD's BaNaNaS (custom TCP content server, MD5 per file, no signature), Factorio's
mod portal (HTTPS API + login, SHA-1 per release), OpenRCT2 (no in-game index), Minecraft launchers (Modrinth: HTTPS
API with SHA-512 per file). Package managers that must survive a hostile mirror sign their metadata: apt (InRelease,
OpenPGP), TUF/Notary (role keys, versions and expiry against rollback and freeze attacks), Homebrew bottles (SHA-256 in
signed formulae), and many small projects use **minisign** (Ed25519) for release files. This design takes the
smallest useful part of TUF: one signed metadata file with a monotonic sequence number and an optional expiry, and a
SHA-256 + size per package inside it.

## 2. Files of an index

```text
<base>/index.json            the index (section 3), UTF-8 JSON, at most 4 MiB
<base>/index.json.minisig    minisign signature of index.json (section 4)
<base>/<id>-<version>.zip    the packages (or any other URL the index names)
```

The client is given the URL of `index.json`; the signature is always `<that URL>.minisig`.

## 3. `index.json` (format 1)

```json
{
  "format": 1,
  "name": "Example index",
  "sequence": 42,
  "generated": 1767225600,
  "expires": 1775001600,
  "mods": [
    {
      "id": "monthly_subsidy",
      "name": {"de": "Monatlicher Zuschuss", "en": "Monthly subsidy"},
      "description": {"de": "Zahlt jeden Monat einen Zuschuss.", "en": "Pays a subsidy every month."},
      "authors": ["Example Author"],
      "license": "MIT",
      "homepage": "https://example.org/monthly_subsidy",
      "versions": [
        {
          "version": "1.1.0",
          "url": "monthly_subsidy-1.1.0.zip",
          "sha256": "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08",
          "size": 12345,
          "game": ">=1.0.0 <2.0.0",
          "package_hash": "1b4f0e9851971998e732078544c96b36c3d01cedf7caa332359d6f1d83567014"
        }
      ]
    }
  ]
}
```

| Property | Rules |
|---|---|
| `format` | integer, must be `1`; a client refuses a newer format with "index format N is newer than this game" |
| `name` | text, 1–64 characters (shown in the Mods window) |
| `sequence` | integer 1 … 2^53−1, **strictly increasing** with every published index (rollback protection, 5.2) |
| `generated` | Unix time (seconds, UTC) when the index was built; informational |
| `expires` | **required** Unix time; after it the index is refused (freeze protection, 5.2); must be > `generated` and at most 366 days after it (`mod index build` writes 30 days by default and refuses more than 365) |
| `mods` | array, at most 5,000 entries, ids unique |
| `mods[].id` | mod id, same rule as `mod.json` (2–48 characters `a-z 0-9 _`, starting with a letter, not reserved) |
| `mods[].name`, `description` | text or `{"de": …, "en": …}` (two-letter languages), name ≤ 48, description ≤ 2,000 characters (the `mod.json` limits); `description` optional; DE and EN are expected, others allowed |
| `mods[].authors` | 1–64 texts of 1–64 characters |
| `mods[].license` | 1–64 characters (SPDX expression recommended); the moderation rule (section 8) requires a licence that allows redistribution |
| `mods[].homepage` | optional `http(s)://` URL as in `mod.json`, ≤ 2,048 characters (shown as text only, never opened automatically) |
| `mods[].versions` | 1–100 entries, versions unique |
| `versions[].version` | semantic version as in `mod.json` |
| `versions[].url` | package URL, ≤ 2,048 characters: a **relative** path (resolved against the index URL; segments follow the package path rules, no `..`), or an absolute `https://` URL. `file://` URLs are allowed only in an index that was itself loaded from `file://`, so a remote index can never make the game read local files |
| `versions[].sha256` | SHA-256 of the package file (the zip bytes), 64 lower-case hex digits |
| `versions[].size` | size of the package file in bytes, 1 … 512 MiB (the package size limit) |
| `versions[].game` | version range of OpenA4 versions that can load it, copied from the manifest's `game` (its lower bound is the minimum remake version); the client hides versions whose range does not contain the running version |
| `versions[].package_hash` | optional package identity hash (packages.md "Package hash"); when present, the installed package must have it |

Unknown properties are errors (a typo must not silently drop a security property). The same strict JSON parser as for
mod files is used (duplicate keys rejected, depth 64, 500,000 values).

The index is **metadata only**: the authoritative description of a mod is still its `mod.json`. After download the
client checks that the package's manifest has the listed `id` and `version` (and `package_hash` if given).

## 4. Signature

### 4.1 Scheme: minisign (Ed25519)

`index.json` is signed with [minisign](https://jedisct1.github.io/minisign/) in its default prehashed mode
(`ED`: Ed25519 over BLAKE2b-512 of the file). Reasons: Ed25519 is small, fast, deterministic and has no parameter
choices; minisign's file format is simple (two base64 lines), stable since 2015 and supported by independent
implementations (minisign C, rsign2/Rust, go-minisign, signify-compatible key sizes); the key holder can sign with
the stock `minisign` tool and keep the secret key **offline and encrypted** (scrypt), so the game never needs secret-key
code. OpenPGP (too complex to parse safely), X.509/code-signing certificates (cost, renewal, CA trust) and HMAC (shared
secret in the game) were rejected.

Files (all lines end in `\n`; `\r\n` accepted):

```text
index.json.minisig                         public key (built into the game)
untrusted comment: <text>                  untrusted comment: <text>
<base64: "ED" | key id (8) | sig (64)>     <base64: "Ed" | key id (8) | public key (32)>
trusted comment: <text>
<base64: global signature (64)>
```

Verification (all must hold, otherwise the index is refused and nothing of it is used):

1. The signature file is at most 4 KiB, has exactly these four lines, the base64 decodes to exactly 74 / 64 bytes,
   the algorithm is `ED` (the legacy non-prehashed `Ed` is refused: one mode, less code).
2. The key id is one of the **trusted keys built into the game** (5.3); an unknown key id is "signed by an unknown
   key", not a fallback to another key.
3. Ed25519 verify of the signature over BLAKE2b-512(index.json) with that key.
4. Ed25519 verify of the global signature over (signature ‖ trusted comment text) with the same key: the trusted
   comment is authenticated too. The client requires it to contain `file:index.json` (minisign writes
   `timestamp:<t> file:<name>` by default), so a signature of some other file of the same key cannot be replayed as an
   index signature.
5. Optional address binding: when the trusted comment has a `url:<address>` field (`minisign -S -m index.json -t
   "file:index.json url:https://example.org/mods/index.json"`), the index is accepted only from exactly that address
   (also from the cache), so an index of one channel cannot be served as another channel signed with the same key.
   Without the field the index is valid at any address (mirrors). `mod index verify` shows the bound address.

Only after this is `index.json` parsed (the parser never sees unsigned bytes).

### 4.2 Package integrity

Packages are not signed individually: the signed index pins each package's **SHA-256 and size**. The client
downloads at most `size` bytes (a longer response is cut and refused), compares the hash, and only then treats the
file as a package.

### 4.3 Keys

- The game carries a small list of trusted public keys (`oa4::mods::builtin_index_keys()`, empty for now: no
  hosting). Two slots are planned: the current key and the next key, so a key can be rotated with one release overlap.
- A player may add a key (`mod_index.public_key` in `openA4.json`, or SCHLUESSEL / KEY on the Online page: the
  second line of a minisign `.pub` file, or the whole file pasted) to use a private or test index.
- A leaked key is revoked by a game release that drops it; until then the expiry (5.2) limits the damage window.

### 4.4 Backend, fail-closed

The verifier is an interface (`oa4::mods::SignatureBackend`: Ed25519 verify + BLAKE2b-512); the game's backend is
libsodium (`src/mods/src/sodium_backend.cpp`: `crypto_sign_verify_detached`, unkeyed `crypto_generichash` with 64
bytes, as minisign). If `sodium_init()` fails, `default_signature_backend()` is null and every index is refused with
"signature check not available"; there is no "skip signature" switch in the game. The CLI `mod index verify
--skip-signature` checks structure and package hashes only and says so.

## 5. Fetching, caching, updates

### 5.1 When

Only on a **player action**: opening the "Online" page of the Mods window and pressing **Check** (or the CLI). No
fetch at start-up, no timer, no update check in the background. The last verified index is cached and shown with its
date until the next check.

### 5.2 Rules

| Rule | Why |
|---|---|
| Index and signature are fetched, then verified together; the cache is replaced only by a verified pair | a half-updated or tampered cache cannot be used |
| The cached pair is **verified again** whenever it is loaded | the cache folder is not trusted more than the network |
| A new index whose `sequence` is **lower** than the highest seen **from the same signing key** is refused ("older than an index already seen from key …"); an equal sequence must be byte-identical (SHA-256 kept with it). The same rule also holds against the cached index of the same URL. A cached index older than the key's highest is refused when loaded | rollback to an index that lists a vulnerable old version, also through another address or a deleted cache |
| An index past its `expires` is refused (also from the cache) | freeze attack: a mirror keeps serving an old index forever |
| Limits: index ≤ 4 MiB, signature ≤ 4 KiB, package ≤ its `size` (≤ 512 MiB); per transfer 30 s connect timeout, at least 1 KiB/s over 60 s | a hostile server cannot exhaust memory or hang the game |
| HTTPS only (TLS ≥ 1.2, certificate and host name verified, no insecure fallback); redirects only to `https://`, at most 5; only the answer 200 counts; no cookies, no authentication, no compressed transfer encodings, no proxy credentials stored by the game (proxies from the usual environment variables, never for 127.0.0.1) | transport privacy; TLS is defence in depth, the signature is the security boundary |
| Certificates: Windows uses schannel and the Windows certificate store (revocation checked where reachable, `CURLSSLOPT_REVOKE_BEST_EFFORT`); Linux and macOS use the static OpenSSL of the build with `SSL_CERT_FILE` or the first system bundle found (`/etc/ssl/certs/ca-certificates.crt`, `/etc/pki/tls/certs/ca-bundle.crt`, `/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem`, `/etc/ssl/ca-bundle.pem`, `/etc/ssl/cert.pem`); none found = an error naming the `ca-certificates` package | the vcpkg OpenSSL would look in its own build prefix, which does not exist on a player's system (AppImage) |
| `file://` URLs: absolute local paths only (`file:///C:/x/index.json`, `file:///home/x/index.json`, host empty or `localhost`), percent-decoded, read with the same limits | local testing, offline distribution (USB stick, LAN share) |

Implementation: `oa4::mods::HttpsFetcher` (`src/mods/src/https_fetcher.cpp`; `CURLOPT_PROTOCOLS_STR` and
`CURLOPT_REDIR_PROTOCOLS_STR` = `https`, `CURLOPT_MAXFILESIZE_LARGE` plus a counting write callback, `CURLOPT_FAILONERROR`,
connect/low-speed/total timeouts 30 s / 1 KiB/s over 60 s / 1 h, cancellation through the progress callback when
the window closes). `file://` goes through `FileFetcher`.

Cache: `<user data>/cache/mod-index/` with `index.json`, `index.json.minisig` and `state.json` (`url`, `sequence`,
`checked` time). One index URL at a time: a new URL starts with an empty list until it is checked. An unreadable cached
`index.json` with the same sequence counts as no cache (logged); the key state still compares the bytes.

Rollback state: `<user data>/mod-index-keys.json`, **outside the cache** (`{"keys": {"<key id>": {"sequence": N,
"sha256": "<hex>"}}}`, at most 64 keys; keys the player no longer uses are dropped first). Switching the URL or
deleting the cache folder does not reset it; a damaged file is treated as empty with a warning (only someone with
access to the user folder can damage it, and they could delete it as well).

### 5.3 Install and update

1. The Mods window lists the index's mods with the newest version whose `game` range contains the running OpenA4
   version: **new** (not installed), **update** (installed version is older), **installed** (same or newer, or a
   folder package: folders are the author's development copies and are never touched), **incompatible** (no version
   for this OpenA4 version).
2. **Install / Update** downloads to `<mods>/.download/<id>-<version>.zip` (names starting with `.` are skipped by
   the mods-folder scan), checks size and SHA-256, then reads it with the normal package reader (`read_package`:
   zip rules, limits, original-file guard, manifest), and checks `id`, `version` and `package_hash` against the index.
3. Only then it is moved to `<mods>/<id>-<version>.zip` (rename within the same folder: atomic). Afterwards the zip
   packages of the same id with a **lower** version are deleted (otherwise the older one could win by file name);
   each is read again first. Zips of the same id with an equal or higher version (copied in by the player) stay and are
   named in the result. The details of an UPDATE row name the zips it will remove ("Then removes: …"), the status line
   after the install the removed and kept ones. A file of the target name that is not the same package is never
   overwritten; folders are never touched.
4. The player's selection (`openA4.json` `"mods"`) is not changed: a new mod is off until switched on (as for a zip
   copied by hand), an updated mod keeps its state. As for every package, sim content applies to the next new game.
5. Every step is logged in module `mods` (URL, id, version, size, hash, reason on failure, ADR 0003); errors are shown
   in the window with the exact reason.

Dependencies are not installed automatically: the installed-mods list names missing dependencies (resolver) and the
player installs them from the Online list.

### 5.4 The Online page (Mods window)

System → Mods → **ONLINE** (key `W`) switches the Mods window to the index page, in the original's window style,
German or English like the rest of the menu:

| Part | What |
|---|---|
| ADRESSE / ADDRESS, SCHLUESSEL / KEY | the index URL and the publisher's public key, shown as `ID <key id> <base64>` (the id is what publishers announce); click to edit, type or **EINFUEGEN / PASTE** from the clipboard (a whole `.pub` file works), **LOESCHEN / CLEAR**, **FERTIG / DONE** or Enter. A new key is confirmed with its key id and a warning that what it signs can be installed; a new address with a warning to use only trusted ones |
| list | the index's mods with NEU / NEW, UPDATE, INSTALL. / INSTALLED, ORDNER / FOLDER, INKOMPAT. / INCOMPAT. |
| details | name, id, state and versions, size, authors, licence, description, homepage (text only); with nothing listed: how to switch it on and the privacy note |
| status lines | the last result or the exact refusal reason; index name and date of the last check; while working the received kilobytes |
| buttons | **ZURUECK / BACK**, **ONLINE: AN/AUS / ON/OFF** (the option, stored in `openA4.json`), **PRUEFEN / CHECK** (key `C`), **INSTALLIEREN / INSTALL** (install or update, key `I`), **OK** |

Opening the page reads only the verified cache; network work runs on a worker thread so the game keeps drawing, and
closing the window cancels it: the transfer stops at the next chunk (libcurl progress callback, `FileFetcher` every
64 KiB), the package reader between zip entries, the install between its steps; the window then waits only for that
step. Neither a check nor an install scans the whole mods folder again: the install takes its candidates from the
page's catalog and the page updates that catalog (`update_catalog`); the new mod appears (off) in the installed list. Logic: `oa4::app::OnlinePage` (`src/app/src/windows/mod_index_page.cpp`), window: `mods.cpp`.

## 6. Privacy

- Off by default; nothing is contacted unless the player switched the option on, entered an index URL and pressed
  **Check** or **Install**.
- Requests carry no identifiers: `User-Agent: OpenA4` (no version, no OS), no cookies, no query parameters added by
  the game, no telemetry, no "installed mods" report. The host sees only the IP address and which files were fetched;
  the Mods window says so next to the URL field.
- No index URL is built in. Should the owner host one later, it ships as a pre-filled but still **off** option.

## 7. Security summary

| Threat | Defence |
|---|---|
| Malicious or compromised host / mirror / network | minisign signature with built-in keys; packages pinned by SHA-256 + size; HTTPS as second layer |
| Rollback / freeze | monotonic `sequence` per signing key (kept outside the cache) and per URL; required `expires` ≤ 366 days; optional `url:` binding in the trusted comment |
| Index points to local files | `file://` packages only in a `file://` index; relative paths without `..` |
| Huge or slow responses | size caps before parsing, download stops at `size`, timeouts |
| Malicious package listed by mistake | the package is still an untrusted mod: `read_package` (zip limits, path rules, original-file guard), resolver, Lua sandbox, all of [`mod-security.md`](mod-security.md); never extracted, never executed outside the sandbox |
| Parser attacks on the index | parsed only after the signature check; strict JSON parser with limits; schema with length limits; fuzz target `fuzz_mod_index` (index parser, writer round trip, minisign files; local smoke run 2026-12-06, clang 21 + ASan/UBSan: 1.64 million inputs in 180 s, no finding) |
| Log injection via index texts | names and errors go through `log::untrusted`; window texts through the font round trip like mod texts |
| Game data in packages | moderation rule (8) + original-file guard on install |

## 8. Moderation rule (for a later hosted index)

An index maintainer lists only packages that (1) pass `openA4-cli mod validate` (which rejects any file of the original
game), (2) carry a licence that allows redistribution, (3) contain no extracted or converted game assets (sprites,
pictures, sounds, maps or texts of the original, ADR 0009), (4) were reviewed by a person (scripts read once). The CLI
`mod index build` refuses packages that fail (1).

## 9. Decision D12: HTTP and crypto libraries

Adding third-party libraries is an owner decision (precedent D10). **Decided by the owner on 2026-12-05: libcurl +
libsodium**, both from vcpkg, linked statically on every preset (no extra DLL or shared library to ship; their licence
texts are installed with the others, `THIRD_PARTY_NOTICES.md`).

| Need | Options (all in vcpkg, actively maintained) | Decision |
|---|---|---|
| HTTPS | (a) **libcurl** (curl licence, MIT-style), `default-features: false` + `ssl` (schannel on Windows, OpenSSL elsewhere; no other protocols compiled in); (b) cpp-httplib (MIT, header-only, needs OpenSSL everywhere, smaller but less hardened against hostile servers); (c) own code on WinHTTP / NSURLSession / libcurl per platform | **(a) libcurl**: the most used and fuzzed HTTP client (OSS-Fuzz), precise limits, one API on all platforms |
| Ed25519 + BLAKE2b | (a) **libsodium** (ISC); (b) Monocypher (BSD-2 / CC0, one C file, audited 2017); (c) OpenSSL 3 EVP (Apache-2.0; not present on Windows with schannel) | **(a) libsodium**: minisign itself is built on it, so the verification is the reference behaviour; audited, constant-time, small API; tests create key pairs (`crypto_sign_keypair`) without external tools |

## 10. Implementation map

| Part | Where |
|---|---|
| Index model, parser, validator, writer, version selection, URL resolution | `src/mods/{include/oa4/mods,src}/mod_index.*` |
| minisign files (public key, signature, trusted comment), `SignatureBackend`; libsodium backend | `src/mods/.../minisign.*`, `src/mods/src/sodium_backend.cpp` |
| Client: verify, cache with rollback state, offers, install/update; `FileFetcher` | `src/mods/.../index_client.*` |
| `HttpsFetcher` (libcurl) | `src/mods/src/https_fetcher.cpp` |
| Configuration `"mod_index": {"enabled": false, "url": "", "public_key": ""}` in `openA4.json` | `src/app/.../user_data.*` |
| Online page (logic, worker) and its window | `src/app/.../mod_index_page.*`, `src/app/src/windows/mods.cpp` |
| CLI `mod index build <dir> --out <index.json> [--base-url <url>] [--sequence N] [--name <text>] [--expires-days N]` (1..365, default 30), `mod index verify <index.json> [--pubkey <file>] [--skip-signature]` | `src/cli/commands/mod.cpp` |
| Tests: real key pairs made in the test, local `file://` index, loopback HTTP server for the transfer limits, the Online page and window | `tests/mods/mod_index_test.cpp`, `tests/mods/https_fetcher_test.cpp`, `tests/app/windows/mod_index_page_test.cpp`, `tests/app/windows/mods_test.cpp` |
| Fuzz target `fuzz_mod_index` | `tests/mods/fuzz/mod_index_fuzz.cpp` |
