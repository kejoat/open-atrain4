#!/usr/bin/env bash
# Reads changed file names (one per line) on stdin and prints "code=<bool> website=<bool> docs_only=<bool>" (#467).
# light = pure documentation: docs/**, website/src/content/** (wiki pages and their images), issue/PR templates and
# markdown outside the code folders. Any other file under website/ (config, components, scripts, package files) still
# affects the site build, so it keeps the full tier. Unknown paths count as code (fail safe).
code=false; website=false; docs_only=true
while IFS= read -r f; do
  [ -n "$f" ] || continue
  case "$f" in website/*) website=true ;; esac
  case "$f" in
    docs/*|website/src/content/*|.github/ISSUE_TEMPLATE/*|.github/PULL_REQUEST_TEMPLATE*) ;;
    website/*) code=true; docs_only=false ;;
    src/*|tests/*|cmake/*|scripts/*|packaging/*|installer/*) code=true; docs_only=false ;;
    *.md) ;;
    *) code=true; docs_only=false ;;
  esac
done
echo "code=$code website=$website docs_only=$docs_only"
