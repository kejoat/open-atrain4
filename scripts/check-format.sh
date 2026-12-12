#!/usr/bin/env bash
# Local clang-format check, same pin and flags as the CI "format" job (#427).
#   scripts/check-format.sh                 check C++ files changed vs origin/main (committed, staged, unstaged, untracked)
#   scripts/check-format.sh --all           check every C++ file under src/ and tests/
#   scripts/check-format.sh --fix [--all]   format in place instead
#   scripts/check-format.sh --install-hook  install an opt-in git pre-push hook that runs the check
# The pinned clang-format lives in a private venv (default <repo>/local/tools/fmt-venv, override with
# FORMAT_VENV); the system Python is never modified. Works in Git Bash, Linux and macOS.
set -euo pipefail
repo=$(git rev-parse --show-toplevel)
cd "$repo"
# Pin: keep in sync with CLANG_FORMAT_SPEC in the CI workflow.
spec="clang-format~=21.1.0"
common=$(cd "$(git rev-parse --git-common-dir)/.." && pwd)
venv=${FORMAT_VENV:-"$common/local/tools/fmt-venv"}
mode=check
all=0
for a in "$@"; do
  case $a in
    --fix) mode=fix ;;
    --all) all=1 ;;
    --install-hook)
      hook=$(git rev-parse --git-path hooks/pre-push)
      printf '#!/usr/bin/env bash\nexec "$(git rev-parse --show-toplevel)/scripts/check-format.sh"\n' > "$hook"
      chmod +x "$hook"
      echo "pre-push hook installed: $hook (delete the file to opt out)"
      exit 0 ;;
    -h|--help) sed -n '2,8p' "$0"; exit 0 ;;
    *) echo "unknown option: $a" >&2; exit 2 ;;
  esac
done

find_bin() { for p in "$venv/Scripts/clang-format.exe" "$venv/bin/clang-format"; do [ -x "$p" ] && { echo "$p"; return; }; done; return 0; }
bin=$(find_bin)
if [ -z "$bin" ]; then
  py=$(command -v python3 || command -v python || true)
  [ -n "$py" ] || { echo "error: Python 3 is needed once to create $venv" >&2; exit 1; }
  echo "installing $spec into $venv"
  "$py" -m venv "$venv"
  for p in "$venv/Scripts/pip.exe" "$venv/bin/pip"; do [ -x "$p" ] && { "$p" install -q "$spec"; break; }; done
  bin=$(find_bin)
  [ -n "$bin" ] || { echo "error: clang-format install failed" >&2; exit 1; }
fi
echo "using $("$bin" --version)"

pat=('src/*.cpp' 'src/*.hpp' 'src/*.h' 'src/*.cc' 'src/*.ixx' 'tests/*.cpp' 'tests/*.hpp' 'tests/*.h' 'tests/*.cc')
if [ $all = 1 ]; then
  mapfile -t files < <(git ls-files -- "${pat[@]}")
else
  base=origin/main
  git fetch -q origin main 2>/dev/null || echo "warning: fetch failed, origin/main may be stale" >&2
  git rev-parse -q --verify "$base" >/dev/null || { echo "error: $base not found (git fetch)" >&2; exit 1; }
  mapfile -t files < <({ git diff --name-only --diff-filter=d "$base"...HEAD -- "${pat[@]}"
                         git diff --name-only --diff-filter=d HEAD -- "${pat[@]}"
                         git ls-files --others --exclude-standard -- "${pat[@]}"; } | sort -u)
fi
[ ${#files[@]} -gt 0 ] || { echo "no C++ files to check"; exit 0; }
echo "$mode: ${#files[@]} files"
if [ $mode = fix ]; then
  "$bin" -i "${files[@]}"
  echo "formatted"
elif "$bin" --dry-run --Werror "${files[@]}"; then
  echo "format OK"
else
  echo "format check failed: run scripts/check-format.sh --fix" >&2
  exit 1
fi
