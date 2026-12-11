#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 hacha
# The FM-1's screen and panel live in a browser on this computer, over the USB cable (fm1-base's screen mirror:
# fm1.toml mirror = true, base/web/mirror). Makes the page from fm1.toml, serves it on this computer only, and opens
# it in Chrome or Edge (the page needs Web MIDI, which Safari has not).
#   ./mirror.sh [PORT]   the port, 8123 if none; Ctrl-C stops it
#   PYTHON  a Python 3
set -e
cd "$(dirname "$0")"
PY="${PYTHON:-python3}"
PORT="${1:-8123}"
DIR=app/build/mirror
"$PY" - "$DIR" <<'EOF'
import pathlib
import sys
sys.path.insert(0, "base/tools")
import make_site
html = make_site.tool_pages("app").get("mirror/index.html")
if not html:
    sys.exit("mirror.sh: no mirror = true in app/fm1.toml")
out = pathlib.Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
(out / "index.html").write_text(html, encoding="utf-8")
EOF
URL="http://127.0.0.1:$PORT/"
echo "mirror.sh: $URL in Chrome or Edge, then Connect (Ctrl-C here stops it)"
(sleep 1; open -a "Google Chrome" "$URL" 2>/dev/null || open -a "Microsoft Edge" "$URL" 2>/dev/null ||
    echo "mirror.sh: open $URL in Chrome or Edge") &
exec "$PY" -m http.server "$PORT" --bind 127.0.0.1 --directory "$DIR"
