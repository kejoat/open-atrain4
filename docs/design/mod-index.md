# Online mod index (D4): signed static index and the client

Status: design of 2026-12-05 (post-1.0 work, owner decision D4 = (b) "after 1.0", **no hosting for now**). Nothing is
hosted and no index URL is built into the game: the client only talks to an index the player configures. Built so
far: the index format, the minisign signature format, the client pipeline for `file://` indexes (fetch, verify, list,
install, update) and `openA4-cli mod index build|verify`. **Waiting for an owner decision (D12, section 9):** the HTTPS
library and the Ed25519 library. Until then every build refuses every index (fail-closed, section 4.4), so the
option stays inert even when switched on.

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
| `expires` | optional Unix time; after it the index is refused (freeze protection, 5.2); must be > `generated` |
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

Only after this is `index.json` parsed (the parser never sees unsigned bytes).

### 4.2 Package integrity

Packages are not signed individually: the signed index pins each package's **SHA-256 and size**. The client
downloads at most `size` bytes (a longer response is cut and refused), compares the hash, and only then treats the
file as a package.

### 4.3 Keys

- The game carries a small list of trusted public keys (`oa4::mods::kTrustedIndexKeys`, empty for now: no hosting).
  Two slots are planned: the current key and the next key, so a key can be rotated with one release overlap.
- A player may add a key in the configuration (`mod_index.public_key`, the second line of a minisign `.pub` file) to
  use a private or test index. The Mods window shows "own key" for such an index.
- A leaked key is revoked by a game release that drops it; until then the expiry (5.2) limits the damage window.

### 4.4 Fail-closed when no crypto library is present

The verifier is an interface (`oa4::mods::SignatureBackend`: Ed25519 verify + BLAKE2b-512). A build without a
backend (today, see D12) refuses every index with "signature check not available in this build"; there is no
"skip signature" switch in the game. Unit tests inject a test-only backend to exercise the whole pipeline; the
CLI `mod index verify --skip-signature` checks structure and package hashes only and says so.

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
| A new index whose `sequence` is **lower** than the cached one for the same URL is refused ("older than the index already seen"); an equal sequence must be byte-identical | rollback to an index that lists a vulnerable old version |
| An index past its `expires` is refused (also from the cache) | freeze attack: a mirror keeps serving an old index forever |
| Limits: index ≤ 4 MiB, signature ≤ 4 KiB, package ≤ its `size` (≤ 512 MiB); per transfer 30 s connect timeout, at least 1 KiB/s over 60 s | a hostile server cannot exhaust memory or hang the game |
| HTTPS only (TLS ≥ 1.2, system certificate store, no insecure fallback); redirects only to `https://`, at most 5; no cookies, no authentication, no proxy credentials stored by the game | transport privacy; TLS is defence in depth, the signature is the security boundary |
| `file://` URLs: absolute local paths only (`file:///C:/x/index.json`, `file:///home/x/index.json`, host empty or `localhost`), percent-decoded, read with the same limits | local testing, offline distribution (USB stick, LAN share) |

Cache: `<user data>/cache/mod-index/` with `index.json`, `index.json.minisig` and `state.json` (`url`, `sequence`,
`checked` time). One index URL at a time; changing the URL clears the cache (the rollback state belongs to a URL).

### 5.3 Install and update

1. The Mods window lists the index's mods with the newest version whose `game` range contains the running OpenA4
   version: **new** (not installed), **update** (installed version is older), **installed** (same or newer, or a
   folder package: folders are the author's development copies and are never touched), **incompatible** (no version
   for this OpenA4 version).
2. **Install / Update** downloads to `<mods>/.download/<id>-<version>.zip.part` (names starting with `.` are skipped by
   the mods-folder scan), checks size and SHA-256, then reads it with the normal package reader (`read_package`:
   zip rules, limits, original-file guard, manifest), and checks `id`, `version` and `package_hash` against the index.
3. Only then it is moved to `<mods>/<id>-<version>.zip` (rename within the same folder: atomic). On update, the other
   zip packages of the same id in the mods folder are deleted afterwards (otherwise the older one could win by file
   name). A file of that name that is not the same package is never overwritten.
4. The player's selection (`openA4.json` `"mods"`) is not changed: a new mod is off until switched on (as for a zip
   copied by hand), an updated mod keeps its state. As for every package, sim content applies to the next new game.
5. Every step is logged in module `mods` (URL, id, version, size, hash, reason on failure, ADR 0003); errors are shown
   in the window with the exact reason.

Dependencies are not installed automatically: the details box names missing dependencies (from the downloaded
manifest, by the resolver) and the player installs them from the same list.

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
| Rollback / freeze | monotonic `sequence` per URL, optional `expires` |
| Index points to local files | `file://` packages only in a `file://` index; relative paths without `..` |
| Huge or slow responses | size caps before parsing, download stops at `size`, timeouts |
| Malicious package listed by mistake | the package is still an untrusted mod: `read_package` (zip limits, path rules, original-file guard), resolver, Lua sandbox, all of [`mod-security.md`](mod-security.md); never extracted, never executed outside the sandbox |
| Parser attacks on the index | parsed only after the signature check; strict JSON parser with limits; schema with length limits; fuzz target planned with the backend (`fuzz_mod_index`) |
| Log injection via index texts | names and errors go through `log::untrusted`; window texts through the font round trip like mod texts |
| Game data in packages | moderation rule (8) + original-file guard on install |

## 8. Moderation rule (for a later hosted index)

An index maintainer lists only packages that (1) pass `openA4-cli mod validate` (which rejects any file of the original
game), (2) carry a licence that allows redistribution, (3) contain no extracted or converted game assets (sprites,
pictures, sounds, maps or texts of the original, ADR 0009), (4) were reviewed by a person (scripts read once). The CLI
`mod index build` refuses packages that fail (1).

## 9. Open decision D12: HTTP and crypto libraries

Adding third-party libraries is an owner decision (precedent D10). Recommendation:

| Need | Options (all in vcpkg, actively maintained) | Recommendation |
|---|---|---|
| HTTPS | (a) **libcurl** (curl licence, MIT-style), `default-features: false` + `schannel` on Windows (system certificate store, no OpenSSL), OpenSSL elsewhere; (b) cpp-httplib (MIT, header-only, needs OpenSSL everywhere, smaller but less hardened against hostile servers); (c) own code on WinHTTP / NSURLSession / libcurl per platform | **(a) libcurl**: the most used and fuzzed HTTP client (OSS-Fuzz), precise limits (`CURLOPT_PROTOCOLS_STR=https`, `CURLOPT_REDIR_PROTOCOLS_STR=https`, `CURLOPT_MAXFILESIZE_LARGE`, low-speed timeouts), one API on all platforms |
| Ed25519 + BLAKE2b | (a) **libsodium** (ISC); (b) Monocypher (BSD-2 / CC0, one C file, audited 2017); (c) OpenSSL 3 EVP (Apache-2.0; only Ed25519, BLAKE2b-512 via EVP too, but not present on Windows with schannel) | **(a) libsodium**: minisign itself is built on it, so the verification is the reference behaviour; audited, constant-time, small API (`crypto_sign_verify_detached`, `crypto_generichash`); tests can create key pairs (`crypto_sign_keypair`) without external tools |

Both licences are permissive and compatible with AGPL-3.0 and the commercial licence (ADR 0017); both would be
listed in `THIRD_PARTY_NOTICES.md`. With the decision, the remaining work is: the libsodium `SignatureBackend`, a
libcurl `Fetcher`, tests with a key pair generated in the test, a fuzz target for the index parser, the "Online"
page of the Mods window and the configuration fields in the Options.

## 10. Implementation map

| Part | Where | State |
|---|---|---|
| Index model, parser, validator, writer, version selection, URL resolution | `src/mods/{include/oa4/mods,src}/mod_index.*` | built |
| minisign files (public key, signature, trusted comment), `SignatureBackend` interface | `src/mods/.../minisign.*` | built (no backend: D12) |
| Client: fetch (`Fetcher` interface; `file://` implementation), verify, cache with rollback state, install/update | `src/mods/.../index_client.*` | built for `file://`; HTTPS fetcher waits for D12 |
| Configuration `"mod_index": {"enabled": false, "url": "", "public_key": ""}` in `openA4.json` | `src/app/.../user_data.*` | built (no UI yet) |
| CLI `mod index build <dir> --out <index.json> [--base-url <url>] [--sequence N] [--name <text>] [--expires-days N]`, `mod index verify <index.json> [--pubkey <file>] [--skip-signature]` | `src/cli/commands/mod.cpp` | built (verify needs `--skip-signature` until D12) |
| "Online" page of the Mods window | `src/app/src/windows/mods.cpp` | after D12 (every index is refused until then) |
| Tests (local `file://` index, test-only backend, no network) | `tests/mods/mod_index_test.cpp` | built |
