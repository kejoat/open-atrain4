#!/usr/bin/env python3
"""Byte-exact check of the GPU palette lookup (#25): for several screens openA4 runs twice on the GPU renderer, with
--gpu-palette on and off, each with a hidden window and --gpu-shot, and the two read-backs must be identical.
The hd-* screens (#454, HD map recolouring and layers on the GPU) need a mod with HD art (--hd-mod, made by
scripts/make-hd-test-mod.py) and compare --gpu-hd on against off.

    py -3 -I scripts/check-gpu-palette.py --exe openA4.exe --data <game data folder> [--hd-mod <folder>] [--verbose]

Needs a GPU renderer (Direct3D 12, or Vulkan with lavapipe under WSL) and the imported game data; no window is shown, no sound is played.
Exit 0 = all screens identical, 1 = a difference or a fallback to the CPU, 2 = a run failed.
"""
import argparse
import logging
import os
import pathlib
import shutil
import subprocess
import sys

log = logging.getLogger("check-gpu-palette")
RETRIES = 1  # --gpu-shot runs on a fixed step, so one pair is deterministic
HERE = pathlib.Path(__file__).resolve().parent
SCREENS = {
    "title": ["--frames", "30"],
    "map": ["--load", "1", "--frames", "40"],
    "stocks": ["--load", "1", "--press", "stocks", "--frames", "40"],
    "classic-map": ["--classic", "--load", "1", "--frames", "40"],
    "classic-stocks": ["--classic", "--load", "1", "--press", "stocks", "--frames", "40"],
    "dual": ["--load", "1", "--press", "dual", "--frames", "40"],
    "bank": ["--load", "1", "--press", "bank", "--frames", "40"],
    "options": ["--load", "1", "--press", "options", "--frames", "40"],
    "news": ["--new-game", "1", "--frames", "40"],  # the newspaper is a focus view (cropped and enlarged on the GPU, #461)
    "news-classic": ["--classic", "--new-game", "1", "--frames", "40"],
    # Larger text (#286): the modal dialog enlarged by the presentation; the settings file is written by run()
    "zoom-options": ["--load", "1", "--press", "options", "--frames", "40"],
    "zoom-bank": ["--load", "1", "--press", "bank", "--frames", "40"],
    "zoom-stocks": ["--load", "1", "--press", "stocks", "--frames", "40"],
    # The map editor draws through the same lookup (#461); it has no --gpu-shot, so its window read-back is compared
    "editor": ["--editor", "--frames", "20"],
}
# HD map recolouring (#454): only with --hd-mod; the map is at HD scale, stocks has the dimmed palette around the window
HD_SCREENS = {
    "hd-map": ["--load", "1", "--frames", "40"],
    "hd-stocks": ["--load", "1", "--press", "stocks", "--frames", "40"],
    "hd-dual": ["--load", "1", "--press", "dual", "--frames", "40"],
}
# A headless run (software renderer, no window) dismisses the newspaper and saves slot 1 for the --load screens.
MAKE_SAVE = '{"do":"frames","n":20}\n{"do":"key","name":"enter"}\n{"do":"frames","n":40}\n{"do":"save","slot":1}\n'


def run(a, work, name, args, mode):
    hd = name in HD_SCREENS
    shot = work / f"{name}-{mode}.png"
    settings = work / "user" / "openA4.json"
    if name.startswith("zoom"):
        settings.write_text('{"extras":{"larger_text":true}}', encoding="utf-8")
    elif settings.exists():
        settings.unlink()
    cmd = [a.exe, "--data", a.data, "--user-dir", str(work / "user"), "--no-intro", "--no-videos", "--mute",
           "--renderer", "gpu", "--window", a.window, "--log-level", "info", *args,
           "--gpu-hd" if hd else "--gpu-palette", mode,
           "--window-shot" if name.startswith("editor") else "--gpu-shot", str(shot)]
    child_env = dict(os.environ)
    child_env["SDL_AUDIODRIVER"] = "dummy"
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    log.debug("%s", " ".join(cmd))
    r = subprocess.run(cmd, env=child_env, capture_output=True, text=True, timeout=a.timeout, creationflags=flags)
    if r.returncode != 0 or not shot.exists():
        raise RuntimeError(f"{name} ({mode}) failed with exit {r.returncode}: {r.stderr[-300:]}")
    text = r.stdout + r.stderr
    if hd and mode == "on" and "first frame through the GPU HD recolouring" not in text:
        raise RuntimeError(f"{name}: the HD recolouring did not run (no HD layers, or the CPU took over): {text[-300:]}")
    if hd and mode == "on" and "first frame with the HD picture layer through the GPU" not in text:
        raise RuntimeError(f"{name}: the HD picture layer did not run on the GPU (#463): {text[-300:]}")
    return shot, "CPU conversion from now on" in text or "CPU window picture from now on" in text


def make_save(a, work):
    script = work / "make-save.jsonl"
    script.write_text(MAKE_SAVE, encoding="utf-8")
    cmd = [a.exe, "--headless", "--data", a.data, "--user-dir", str(work / "user"), "--no-intro", "--no-videos",
           "--mute", "--new-game", "1", "--game-script", str(script), "--log-level", "warn"]
    child_env = dict(os.environ)
    child_env["SDL_AUDIODRIVER"] = "dummy"
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    r = subprocess.run(cmd, env=child_env, capture_output=True, text=True, timeout=a.timeout, creationflags=flags)
    if r.returncode != 0 or not (work / "user" / "saves" / "SAV01").exists():
        raise RuntimeError(f"could not make the test save (exit {r.returncode}): {r.stderr[-300:]}")


def compare(a, b):
    r = subprocess.run([sys.executable, "-I", str(HERE / "compare-shots.py"), str(a), str(b)], capture_output=True,
                       text=True, check=False)
    return r.returncode == 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--data", required=True)
    ap.add_argument("--window", default="1920x1080")
    ap.add_argument("--hd-mod", type=pathlib.Path, help="mod folder with HD art: also checks the hd-* screens (#454)")
    ap.add_argument("--work", default=str(HERE.parent / "local" / "tmp" / "check-gpu-palette"),
                    help="folder for the temporary shots (default local/tmp/check-gpu-palette)")
    ap.add_argument("--timeout", type=int, default=180)
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    a.exe = str(pathlib.Path(a.exe).resolve())
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    bad = 0
    work = pathlib.Path(a.work)
    work.mkdir(parents=True, exist_ok=True)
    try:
        make_save(a, work)
    except (RuntimeError, subprocess.TimeoutExpired, OSError) as e:
        log.error("%s", e)
        return 2
    screens = dict(SCREENS)
    if a.hd_mod is not None:
        mods = work / "user" / "mods" / a.hd_mod.name
        shutil.rmtree(mods, ignore_errors=True)
        shutil.copytree(a.hd_mod, mods)
        screens.update(HD_SCREENS)
    for name, args in screens.items():
        same = False
        fell_back = False
        tries = 0
        try:
            # Some screens (the live map) differ from run to run even on the CPU path; a real shader difference is
            # systematic, so one identical pair out of RETRIES is enough.
            while not same and tries < RETRIES:
                tries += 1
                on, fb = run(a, work, name, args, "on")
                off, _ = run(a, work, name, args, "off")
                fell_back = fell_back or fb
                same = compare(on, off)
        except (RuntimeError, subprocess.TimeoutExpired, OSError) as e:
            log.error("%s", e)
            return 2
        note = (", fell back to the CPU" if fell_back else "") + (f", {tries} tries (unstable screen)" if tries > 1 else "")
        log.info("%-15s %s%s", name, "identical" if same else "DIFFERENT", note)
        bad += (not same) or fell_back
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
