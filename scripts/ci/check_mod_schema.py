#!/usr/bin/env python3
"""CI check: the mod manifest samples agree with the published JSON Schema (data/schema/mod.schema.json).

Every file in tests/mods/manifests/good must validate, every file in .../bad must be rejected (files that are not
even JSON count as rejected). The C++ validator is tested against the same samples (tests/mods/manifest_test.cpp),
so schema and code cannot drift apart. tests/mods/manifests/bad-semantic holds rules the schema cannot express; it
is not checked here.

Needs the pip package jsonschema (pinned in .github/workflows/ci.yml).
Usage: check_mod_schema.py [--schema FILE] [--samples DIR]
Exit code: 0 ok, 1 a sample disagrees with the schema, 2 usage/environment error.
"""
from __future__ import annotations

import argparse
import json
import logging
import sys
from pathlib import Path

log = logging.getLogger("mod-schema")
ROOT = Path(__file__).resolve().parents[2]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--schema", type=Path, default=ROOT / "data/schema/mod.schema.json")
    parser.add_argument("--samples", type=Path, default=ROOT / "tests/mods/manifests")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(message)s")

    try:
        import jsonschema
    except ImportError:
        log.error("the 'jsonschema' package is missing (pip install jsonschema)")
        return 2
    try:
        schema = json.loads(args.schema.read_text(encoding="utf-8"))
        jsonschema.Draft202012Validator.check_schema(schema)
    except (OSError, ValueError, jsonschema.SchemaError) as e:
        log.error("cannot use schema %s: %s", args.schema, e)
        return 2
    validator = jsonschema.Draft202012Validator(schema)

    failures = 0
    counts = {"good": 0, "bad": 0}
    for kind in ("good", "bad"):
        files = sorted((args.samples / kind).glob("*.json"))
        if not files:
            log.error("no samples in %s", args.samples / kind)
            return 2
        for path in files:
            counts[kind] += 1
            try:
                errors = [e.message for e in validator.iter_errors(json.loads(path.read_text(encoding="utf-8")))]
            except ValueError as e:
                errors = [f"not valid JSON: {e}"]
            log.debug("%s: %s", path.name, errors[:1])
            if kind == "good" and errors:
                log.error("%s/%s should be valid but is rejected: %s", kind, path.name, errors[0])
                failures += 1
            elif kind == "bad" and not errors:
                log.error("%s/%s should be rejected but is valid", kind, path.name)
                failures += 1
    log.info("checked %d good and %d bad samples: %s", counts["good"], counts["bad"],
             "OK" if not failures else f"{failures} disagreement(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
