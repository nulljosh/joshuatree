#!/usr/bin/env python3
"""Links a Spotify account for the Pi's Blackcomb remote (16.0.0, out of the old Mac relay's spotify.py). Run once on the
Mac; tools/flash-pi.sh then puts the login on the card as JT/SPOTIFY.TXT (tools/gen/card-keys.py), and the Pi sends it
with each command to the speech service, which keeps nothing. Needs Premium.

    python3 tools/spotify-login.py CLIENT_ID      (the Spotify app's redirect URI must be http://127.0.0.1:8770/callback)

PKCE, so no client secret ever lives on disk: the browser sends a code to a one-shot loopback server, and the refresh
token goes in ~/.claude-relay-spotify.json, mode 600 (the name the card's keys have always read). Never prints it.
"""
import base64, hashlib, http.server, json, os, secrets, sys, urllib.parse, urllib.request, webbrowser

CALLBACK = "http://127.0.0.1:8770/callback"
STORE = os.path.expanduser("~/.claude-relay-spotify.json")
SCOPE = "user-read-playback-state user-modify-playback-state"


def login(client_id):
    verifier = secrets.token_urlsafe(64)
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
    got = {}
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a): pass
        def do_GET(self):
            got.update(urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query))
            self.send_response(200); self.send_header("Content-Type", "text/plain"); self.end_headers(); self.wfile.write(b"Spotify linked. Close this tab.")
    srv = http.server.HTTPServer(("127.0.0.1", 8770), H)
    url = "https://accounts.spotify.com/authorize?" + urllib.parse.urlencode(dict(
        client_id=client_id, response_type="code", redirect_uri=CALLBACK, scope=SCOPE, code_challenge_method="S256", code_challenge=challenge))
    print("open this if the browser does not:", url); webbrowser.open(url)
    while "code" not in got and "error" not in got: srv.handle_request()
    if "code" not in got: sys.exit("spotify: login refused: %s" % got["error"][0])
    form = dict(grant_type="authorization_code", code=got["code"][0], redirect_uri=CALLBACK, client_id=client_id, code_verifier=verifier)
    req = urllib.request.Request("https://accounts.spotify.com/api/token", urllib.parse.urlencode(form).encode(), method="POST")
    with urllib.request.urlopen(req, timeout=20) as r: t = json.load(r)
    tmp = STORE + ".tmp"   # whole or not at all: a crash mid-write never leaves half a refresh token
    with os.fdopen(os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w") as f: json.dump({"client_id": client_id, "refresh_token": t["refresh_token"]}, f)
    os.replace(tmp, STORE)
    print("spotify: linked, refresh token in", STORE)


if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__)
    login(sys.argv[1])
