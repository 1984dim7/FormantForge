#!/usr/bin/env python3
"""Serve build/pages-deploy locally with the same cross-origin isolation headers as the live site.

  ./tools/release/build_pages.sh && python3 tools/release/serve_pages.py   # http://localhost:4180/demo/?edition=trial
"""
import functools
import http.server
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2] / "build" / "pages-deploy"
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 4180


class Handler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()


Handler.extensions_map[".wasm"] = "application/wasm"
http.server.ThreadingHTTPServer(("127.0.0.1", PORT), functools.partial(Handler, directory=str(ROOT))).serve_forever()
