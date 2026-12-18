#!/bin/bash
# The landing logo is generated, never hand-edited: tools/gen/logo.py must rebuild landing/logo.svg byte for byte.
set -e
cd "$(git rev-parse --show-toplevel)"
before=$(mktemp); cp landing/logo.svg "$before"
python3 tools/gen/logo.py
if cmp -s landing/logo.svg "$before"; then echo "logo-check: OK, tools/gen/logo.py rebuilds landing/logo.svg exactly"; rm "$before"
else cp "$before" landing/logo.svg; rm "$before"; echo "FAIL: landing/logo.svg differs from what tools/gen/logo.py draws (hand-edited?)"; exit 1; fi
# 26.23.1: the mark is the painting since 8.0, but the crayon tree logo.py draws stayed in the top bar, the book and the ad page.
if grep -nE '(mark-tree|icon|logo)\.svg' landing/index.html landing/book/index.html landing/ad/index.html docs/book/page.html; then
  echo "FAIL: a page still shows the old crayon tree (lines above): use glyph.png at 32 px and under, tree.png above"; exit 1; fi
echo "logo-check: OK, no landing page loads the old crayon tree"
