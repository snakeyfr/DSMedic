#!/usr/bin/env python3
"""DS Medic diagnostics server: receives the reports and feedback consoles
send, and serves the online fixes list, the files for Install Tools and the
updates for More > Updates.

    python3 tools/diag_server.py --port 8080 --data dsmedic-data
    python3 tools/diag_server.py --data dsmedic-data --list

Point DS Medic at it with  make SERVER=http://<host>:8080/dsmedic/  or a line
server=http://<host>:8080/dsmedic/ in DSMedic/settings.ini on the console's
SD card. The console can only use plain http:// (no modern TLS on a DS), so
run it on your own network, or behind a web server that also answers http.

  POST <prefix>upload        stores the JSON report, answers {"ok":true,"id":...}
  POST <prefix>feedback      stores the user's feedback (JSON), answers the same
  GET  <prefix>fixes.txt     the fixes list (<data>/fixes.txt, see tools/fixes.txt)
  GET  <prefix>tools.txt     the tools list (<data>/tools.txt, made by
                             tools/make_tools_list.py from tools/tools.in)
  GET  <prefix>tools/<file>  a file from <data>/tools/ (only names the list
                             could use: letters, digits, . _ - + and /)
  GET  <prefix>update.txt    the newest version (<data>/update.txt, made by
                             tools/make_update.py from a release), and
                             beta.txt, the one for consoles on Beta
  GET  <prefix>update/<file> a file from <data>/update/ (the same names)
  GET  <prefix>              a one-line status

Reports are stored as <data>/uploads/<date>/<time>-<id>.json and feedback
as <data>/feedback/<date>/<time>-<id>.json, exactly as received. DS Medic
promises users that their data is never shared or used against them: keep
these files private. The server logs no IP addresses, and no feedback text.

    python3 tools/diag_server.py --data dsmedic-data --feedback   (read it)

Standard library only. SPDX-License-Identifier: MIT
"""
import argparse
import datetime
import http.server
import json
import os
import re
import secrets
import shutil
import sys
import threading

MAX_BODY = 256 * 1024
MAX_FEEDBACK = 16 * 1024
LOCK = threading.Lock()
PLAIN = re.compile(r"^[A-Za-z0-9._+\-/]+$")


def tool_file(tools_dir, name):
    """The path of <tools_dir>/<name>, or None when the name is not one a tools list could hold, or the file
    is not inside tools_dir (no "..", no hidden files, no links out of the folder)."""
    if not PLAIN.match(name) or name.startswith("/") or any(not p or p.startswith(".") for p in name.split("/")):
        return None
    base = os.path.realpath(tools_dir)
    path = os.path.realpath(os.path.join(base, *name.split("/")))
    if not path.startswith(base + os.sep) or not os.path.isfile(path):
        return None
    return path


def make_handler(data_dir, prefix):
    up_dir = os.path.join(data_dir, "uploads")
    fb_dir = os.path.join(data_dir, "feedback")

    class Handler(http.server.BaseHTTPRequestHandler):
        server_version = "DSMedicDiag/1"

        def log_message(self, fmt, *args):  # no client addresses in the log
            sys.stderr.write("%s %s\n" % (datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"), fmt % args))

        def answer(self, code, obj=None, text=None, ctype="application/json"):
            body = (json.dumps(obj) if obj is not None else text or "").encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", ctype + "; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(body)

        def path_is(self, name):
            path = self.path.split("?", 1)[0]
            return path == prefix + name

        def send_file(self, path, ctype):
            size = os.path.getsize(path)
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(size))
            self.send_header("Connection", "close")
            self.end_headers()
            with open(path, "rb") as f:
                shutil.copyfileobj(f, self.wfile, 64 * 1024)

        def do_GET(self):
            path = self.path.split("?", 1)[0]
            for name in ("fixes.txt", "tools.txt", "update.txt", "beta.txt", "tester.txt"):
                if self.path_is(name):
                    p = os.path.join(data_dir, name)
                    if not os.path.isfile(p):
                        return self.answer(404, text=f"no {name} here\n", ctype="text/plain")
                    return self.send_file(p, "text/plain; charset=utf-8")
            for folder in ("tools", "update"):
                if path.startswith(prefix + folder + "/"):
                    base = os.path.join(data_dir, folder)
                    p = tool_file(base, path[len(prefix) + len(folder) + 1:])
                    if not p:
                        return self.answer(404, text="no such file\n", ctype="text/plain")
                    self.log_message("%s %s", "tool" if folder == "tools" else "update", os.path.relpath(p, base))
                    return self.send_file(p, "application/octet-stream")
            if self.path_is("") or self.path_is("index.html"):
                n = sum(len(files) for _, _, files in os.walk(up_dir)) if os.path.isdir(up_dir) else 0
                return self.answer(200, text=f"DS Medic diagnostics server: {n} report(s) received\n",
                                   ctype="text/plain")
            return self.answer(404, {"ok": False, "error": "not found"})

        def do_POST(self):
            feedback = self.path_is("feedback")
            if not feedback and not self.path_is("upload"):
                return self.answer(404, {"ok": False, "error": "not found"})
            try:
                n = int(self.headers.get("Content-Length", "-1"))
            except ValueError:
                n = -1
            if n < 0:
                return self.answer(411, {"ok": False, "error": "length required"})
            if n > (MAX_FEEDBACK if feedback else MAX_BODY):
                return self.answer(413, {"ok": False, "error": "too large"})
            raw = self.rfile.read(n)
            try:
                doc = json.loads(raw.decode("utf-8"))
            except (UnicodeDecodeError, ValueError):
                return self.answer(400, {"ok": False, "error": "not JSON"})
            schema = "dsmedic-feedback/" if feedback else "dsmedic-diag/"
            if not isinstance(doc, dict) or not str(doc.get("schema", "")).startswith(schema):
                return self.answer(400, {"ok": False, "error": "not DS Medic feedback" if feedback
                                         else "not a DS Medic report"})
            rid = secrets.token_hex(4).upper()
            now = datetime.datetime.now()
            day = os.path.join(fb_dir if feedback else up_dir, now.strftime("%Y-%m-%d"))
            with LOCK:
                os.makedirs(day, exist_ok=True)
                with open(os.path.join(day, now.strftime("%H%M%S") + "-" + rid + ".json"), "wb") as f:
                    f.write(raw)
            dev = doc.get("device") or {}
            if feedback:
                fb = doc.get("feedback") or {}
                self.log_message("feedback %s: %s, rating %s, %s, %s", rid, fb.get("kind"), fb.get("rating"),
                                 dev.get("model"), dev.get("system_version") or dev.get("mode"))
                return self.answer(200, {"ok": True, "id": rid})
            ov = doc.get("overall") or {}
            self.log_message("report %s: %s, %s, %s with a problem", rid, dev.get("model"),
                             dev.get("system_version") or dev.get("mode"), ov.get("fails"))
            return self.answer(200, {"ok": True, "id": rid})

    return Handler


def list_reports(data_dir):
    up_dir = os.path.join(data_dir, "uploads")
    rows = 0
    for dirpath, _, files in sorted(os.walk(up_dir)):
        for name in sorted(files):
            if not name.endswith(".json"):
                continue
            try:
                with open(os.path.join(dirpath, name), encoding="utf-8") as f:
                    doc = json.load(f)
            except (OSError, ValueError):
                continue
            dev = doc.get("device") or {}
            probs = [f"{r.get('id')}: {t}" for r in doc.get("results", []) for st, t in r.get("lines", [])
                     if st in ("WARN", "FAIL")]
            print(f"{os.path.basename(dirpath)} {name[:-5]:16} {dev.get('id', '?'):19} {dev.get('model', '?'):22} "
                  f"{dev.get('system_version') or dev.get('mode') or '?':7} "
                  f"({len(probs)} problem(s), {len(doc.get('errors', []))} error(s))")
            for p in probs[:8]:
                print("        " + p)
            rows += 1
    print(f"{rows} report(s)")


def list_feedback(data_dir):
    fb_dir = os.path.join(data_dir, "feedback")
    rows = 0
    for dirpath, _, files in sorted(os.walk(fb_dir)):
        for name in sorted(files):
            if not name.endswith(".json"):
                continue
            try:
                with open(os.path.join(dirpath, name), encoding="utf-8") as f:
                    doc = json.load(f)
            except (OSError, ValueError):
                continue
            fb, dev, app = doc.get("feedback") or {}, doc.get("device") or {}, doc.get("app") or {}
            res = doc.get("results") or []
            probs = [f"{r.get('id')} {r.get('status')}" for r in res if r.get("status") in ("WARN", "FAIL")]
            rating = fb.get("rating")
            print(f"{os.path.basename(dirpath)} {name[:-5]:16} {str(fb.get('kind', '?')):9} "
                  f"{('rating ' + str(rating)) if rating else 'no rating':9} {dev.get('model', '?')} "
                  f"{dev.get('system_version') or dev.get('mode') or ''} (DS Medic {app.get('version', '?')} "
                  f"{app.get('edition', '')})")
            print("        " + str(fb.get("text") or "(no message)"))
            if res:
                print(f"        {len(res)} test result(s)" + (": " + ", ".join(probs) if probs else ", no problems"))
            rows += 1
    print(f"{rows} feedback message(s)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="0.0.0.0", help="address to listen on (default: all)")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--data", default="dsmedic-data", help="folder for reports, fixes.txt, tools.txt and tools/")
    ap.add_argument("--prefix", default="/dsmedic/", help="URL path before upload, fixes.txt and tools.txt")
    ap.add_argument("--list", action="store_true", help="list the stored reports and exit")
    ap.add_argument("--feedback", action="store_true", help="list the stored feedback and exit")
    a = ap.parse_args()
    prefix = "/" + a.prefix.strip("/") + "/" if a.prefix.strip("/") else "/"
    os.makedirs(a.data, exist_ok=True)
    if a.list:
        return list_reports(a.data)
    if a.feedback:
        return list_feedback(a.data)
    fixes = os.path.join(a.data, "fixes.txt")
    if not os.path.exists(fixes):
        starter = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fixes.txt")
        if os.path.exists(starter):
            with open(starter, encoding="utf-8") as src, open(fixes, "w", encoding="utf-8") as dst:
                dst.write(src.read())
    if os.path.isdir(os.path.join(a.data, "tools")) and not os.path.exists(os.path.join(a.data, "tools.txt")):
        print(f"Note: {a.data}/tools/ has no list yet: run  python3 tools/make_tools_list.py --data {a.data}")
    srv = http.server.ThreadingHTTPServer((a.host, a.port), make_handler(a.data, prefix))
    print(f"DS Medic diagnostics server on port {a.port}: set server=http://<this computer>:{a.port}{prefix} "
          f"in DSMedic/settings.ini. Reports go to {os.path.abspath(a.data)}/uploads, feedback to "
          f"{os.path.abspath(a.data)}/feedback.")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
