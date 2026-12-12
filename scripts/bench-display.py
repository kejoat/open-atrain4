#!/usr/bin/env python3
"""Display benchmark (#440): runs openA4 --bench-frames over sizes x modes x effect presets and writes one JSON file
plus a short summary. Hidden window, muted; run it on the machine you want to measure and send the JSON.

    py -3 -I scripts/bench-display.py --exe <openA4.exe> --data <game data folder> --out bench.json
        [--renderer gpu|compatible|software] [--sizes 1920x1080,2560x1440,3840x2160] [--modes classic,modern]
        [--presets off,scanlines-light,scanlines,crt-cheap,crt,crt-curved] [--frames 300]
        [--user-dir <folder with mods/ for HD art>] [--note "text"]

Per run it reports (ms per frame, mean after warm-up): convert (CPU palette conversion), upload (texture copy),
draw (scaling + effect + ImGui, with the GPU waited for), total. The #25 gate compares convert + upload with 3 ms
at 4K Modern. Effect presets need the gpu renderer; other renderers only get "off". The result describes this
machine only: label approximations (software renderer, lavapipe) with --note.
"""
import argparse
import json
import logging
import os
import platform
import subprocess
import sys
import tempfile

log = logging.getLogger("bench-display")
GATE_MS = 3.0
SIZES = ["1920x1080", "2560x1440", "3840x2160"]
PRESETS = ["off", "scanlines-light", "scanlines", "crt-cheap", "crt", "crt-curved"]


def run_one(a, mode, size, preset, user_dir):
    out = os.path.join(user_dir, f"bench-{mode}-{size}-{preset}.json")
    cmd = [a.exe, "--data", a.data, "--user-dir", user_dir, "--no-intro", "--no-videos", "--mute",
           "--renderer", a.renderer, "--window", size, "--new-game", "1", "--speed", "40",
           "--bench-frames", str(a.frames), "--bench-json", out, "--log-level", "warn"]
    if mode == "classic":
        cmd.append("--classic")
    if preset != "off":
        cmd += ["--shader", preset]
    env = os.environ.copy()
    env["SDL_AUDIODRIVER"] = "dummy"
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    log.info("run: %s", " ".join(cmd))
    try:
        r = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=a.timeout, creationflags=flags)
    except subprocess.TimeoutExpired:
        log.error("timeout: %s %s %s", mode, size, preset)
        return None
    if r.returncode != 0 or not os.path.exists(out):
        log.error("failed (%s): %s %s %s\n%s", r.returncode, mode, size, preset, r.stderr[-500:])
        return None
    with open(out, encoding="utf-8") as f:
        data = json.load(f)
    data["config"] = {"mode": mode, "size": size, "preset": preset}
    return data


def summary(results, note):
    lines = ["mode    size       preset           active  convert  upload    draw   total   (ms, mean)"]
    for r in results:
        c, p, run = r["config"], r["parts"], r["run"]
        lines.append(f"{c['mode']:<7} {c['size']:<10} {c['preset']:<16} {str(run['effect_active']):<7} "
                     f"{p['convert']['avg']:7.2f} {p['upload']['avg']:7.2f} {p['draw']['avg']:7.2f} "
                     f"{p['total']['avg']:7.2f}")
    four_k = [r for r in results if r["config"]["mode"] == "modern" and r["config"]["preset"] == "off"
              and r["run"]["window"][0] >= 3840]
    if four_k:
        r = four_k[0]
        cost = r["parts"]["convert"]["avg"] + r["parts"]["upload"]["avg"]
        hd = "on" if r["run"]["hd_map"] or r["run"]["hd_pictures"] else "off"
        lines.append(f"gate (#25): convert + upload at 4K Modern, effect off, HD art {hd}: {cost:.2f} ms "
                     f"-> {'above' if cost > GATE_MS else 'below'} {GATE_MS} ms")
    else:
        lines.append("gate (#25): no 4K Modern run without effect in this set")
    if note:
        lines.append("note: " + note)
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--data", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--renderer", default="gpu", choices=["auto", "gpu", "compatible", "software"])
    ap.add_argument("--sizes", default=",".join(SIZES))
    ap.add_argument("--modes", default="classic,modern")
    ap.add_argument("--presets", default=",".join(PRESETS))
    ap.add_argument("--frames", type=int, default=300)
    ap.add_argument("--user-dir", help="user folder (its mods/ can hold HD art); default: an empty temp folder")
    ap.add_argument("--note", default="", help="free text stored in the file, e.g. 'lavapipe, approximation'")
    ap.add_argument("--timeout", type=int, default=240)
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    logging.basicConfig(level=logging.INFO if a.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    presets = a.presets.split(",") if a.renderer == "gpu" else ["off"]
    results = []
    with tempfile.TemporaryDirectory() as tmp:
        user_dir = a.user_dir or tmp
        os.makedirs(user_dir, exist_ok=True)
        for mode in a.modes.split(","):
            for size in a.sizes.split(","):
                for preset in presets:
                    r = run_one(a, mode, size, preset, user_dir)
                    if r:
                        results.append(r)
    doc = {"schema": 1, "tool": "scripts/bench-display.py",
           "machine": {"system": platform.platform(), "processor": platform.processor(), "cpus": os.cpu_count()},
           "renderer_asked": a.renderer, "note": a.note, "results": results}
    with open(a.out, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)
    print(summary(results, a.note))
    return 0 if results else 1


if __name__ == "__main__":
    sys.exit(main())
