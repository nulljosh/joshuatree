#!/usr/bin/env python3
"""The dev card's keys as files on the card (13.19.0), so a signed release image can replace the kernel with
`update install` and still join Wi-Fi and reach Samantha.

    tools/gen/card-keys.py OUT_DIR    writes WIFI.TXT, SAMANTHA.TXT and SPOTIFY.TXT into OUT_DIR (the card's JT/)

  WIFI.TXT      ssid= and pmk= in hex from WIFI_CONF (default ~/.config/joshuatree/wifi.conf), as wifi.c's net_load reads
  SAMANTHA.TXT  15.2.0: where the Pi asks Samantha itself, no Mac (arch/arm64/samdirect.h), from SAM_SERVICE_FILE (default
                ~/.config/joshuatree/samantha.txt): url=https://HOST[:PORT][/PATH] and an optional token= of 16 to 127
                printable characters, and an optional model= for another provider's model. A line `next` starts another
                service, three at most. With no file the Pi asks turing.jaybulb.com/api/chat, which needs no token.
  SPOTIFY.TXT   15.7.0: the Spotify login the Pi sends with each command (arch/arm64/hear.h), from SPOTIFY_LOGIN (default
                ~/.claude-relay-spotify.json, written once by tools/spotify-login.py): client_id= and refresh=. The Pi
                rewrites it when Spotify rotates the token.
A file whose source is missing is left out, and the line says so. Never prints a key, a token or a passphrase.
Run with --selftest for the format checks.
"""
import hashlib, os, re, sys

SAM_URL = re.compile(r"https://[A-Za-z0-9][A-Za-z0-9.-]{0,62}(:([1-9][0-9]{0,4}))?(/[!-~]{0,94})?")

def samantha(path):
    """The service file, checked by samdirect.h's samd_parse_all rules, as the card's SAMANTHA.TXT."""
    services = [[]]
    for line in open(path).read().splitlines():
        if line.strip() == "next": services.append([])
        else: services[-1].append(line.strip())
    if len(services) > 3: raise SystemExit("card-keys: samantha.txt names three services at most")
    return "next\n".join(service(lines) for lines in services)

def service(lines):
    url = tok = model = None
    for line in lines:
        if not line or line.startswith("#"): continue
        k, _, v = line.partition("=")
        if k == "url" and url is None: url = v
        elif k == "token" and tok is None: tok = v
        elif k == "model" and model is None: model = v
        else: raise SystemExit("card-keys: samantha.txt takes url=, token= and model= lines, and next between two services")
    m = SAM_URL.fullmatch(url or "")
    if not m or (m.group(2) and int(m.group(2)) > 65535): raise SystemExit("card-keys: samantha.txt needs url=https://HOST[:PORT][/PATH]")
    if tok is not None and (not 16 <= len(tok) <= 127 or any(not "!" <= c <= "~" for c in tok)):
        raise SystemExit("card-keys: the Samantha token must be 16 to 127 printable characters")
    if model is not None and not re.fullmatch(r"[!#-\[\]-~]{1,63}", model):
        raise SystemExit("card-keys: the Samantha model must be 1 to 63 printable characters, no quote or backslash")
    return "url=%s\n" % url + ("token=%s\n" % tok if tok else "") + ("model=%s\n" % model if model else "")

def spotify(path):
    """spotify.py's login store as the card's SPOTIFY.TXT, two lines hear.h reads."""
    import json
    d = json.load(open(path)); cid, rt = d.get("client_id", ""), d.get("refresh_token", "")
    if not re.fullmatch(r"[A-Za-z0-9]{16,64}", cid) or not re.fullmatch(r"[!-~]{8,380}", rt):
        raise SystemExit("card-keys: the Spotify login needs a client_id and a refresh_token")
    return "client_id=%s\nrefresh=%s\n" % (cid, rt)

def wifi(path):
    conf = dict(l.split("=", 1) for l in open(path).read().splitlines() if "=" in l)
    ssid, psk = conf.get("ssid", ""), conf.get("psk", "")
    if not ssid or len(ssid) > 32 or not 8 <= len(psk) <= 63: raise SystemExit("card-keys: wifi.conf needs ssid= (up to 32) and psk= (8 to 63)")
    pmk = hashlib.pbkdf2_hmac("sha1", psk.encode(), ssid.encode(), 4096, 32)
    return "ssid=%s\npmk=%s\n" % (ssid.encode().hex(), pmk.hex())

def main(out):
    os.makedirs(out, exist_ok=True)
    def write(name, data, mode="w"):
        tmp = os.path.join(out, name + ".part")
        with open(tmp, mode) as fh: fh.write(data)
        os.replace(tmp, os.path.join(out, name))
    done = []
    wc = os.path.expanduser(os.environ.get("WIFI_CONF", "~/.config/joshuatree/wifi.conf"))
    if os.path.exists(wc): write("WIFI.TXT", wifi(wc)); done.append("Wi-Fi")
    sf = os.path.expanduser(os.environ.get("SAM_SERVICE_FILE", "~/.config/joshuatree/samantha.txt"))
    if os.path.exists(sf): write("SAMANTHA.TXT", samantha(sf)); done.append("Samantha service")
    sp = os.path.expanduser(os.environ.get("SPOTIFY_LOGIN", "~/.claude-relay-spotify.json"))
    if os.path.exists(sp): write("SPOTIFY.TXT", spotify(sp)); done.append("Spotify login")
    print("card keys: " + (", ".join(done) if done else "none (no wifi.conf, samantha.txt or Spotify login here)") + " on the card, so update install keeps them")

def selftest():
    import tempfile
    d = tempfile.mkdtemp()
    open(d + "/w", "w").write("ssid=Cafe\npsk=password1\n")
    w = wifi(d + "/w"); assert w.startswith("ssid=43616665\npmk=") and len(w.split("pmk=")[1].strip()) == 64
    # the PMK is IEEE 802.11's PBKDF2-SHA1, 4096 rounds: the published test vector for "password" / "IEEE"
    assert hashlib.pbkdf2_hmac("sha1", b"password", b"IEEE", 4096, 32).hex().startswith("f42c6fc52df0ebef9ebb4b90b38a5f90")
    open(d + "/s", "w").write("# Samantha\nurl=https://ai.example.com:8443/v1/chat/completions\ntoken=0123456789abcdef0123\n")
    assert samantha(d + "/s") == "url=https://ai.example.com:8443/v1/chat/completions\ntoken=0123456789abcdef0123\n"
    open(d + "/s", "w").write("url=https://turing.jaybulb.com\n"); assert samantha(d + "/s") == "url=https://turing.jaybulb.com\n"
    two = "url=https://a.example\nnext\nurl=https://b.example/v1/chat/completions\nmodel=maker/b\n"
    open(d + "/s", "w").write("# two\n" + two); assert samantha(d + "/s") == two
    for bad in ("url=https://a.example\nnext\n", "next\n".join(["url=https://a.example\n"] * 4), "url=http://x.com\n", "url=https://x.com/a b\n", "url=https://x.com\ntoken=short\n", "url=https://x.com\nkey=1\n", "url=https://x.com\nmodel=a\"b\n", "url=https://x.com\nmodel=\n", "token=0123456789abcdef0123\n"):
        open(d + "/s", "w").write(bad)
        try: samantha(d + "/s"); raise AssertionError("accepted " + repr(bad))
        except SystemExit: pass
    open(d + "/p", "w").write('{"client_id": "0123456789abcdef0123456789abcdef", "refresh_token": "AQDx-7f_3k9"}')
    assert spotify(d + "/p") == "client_id=0123456789abcdef0123456789abcdef\nrefresh=AQDx-7f_3k9\n"
    for bad in ('{"client_id": "x", "refresh_token": "AQDx7f3k9"}', '{"client_id": "0123456789abcdef", "refresh_token": "a b"}'):
        open(d + "/p", "w").write(bad)
        try: spotify(d + "/p"); raise AssertionError("accepted " + bad)
        except SystemExit: pass
    print("card-keys selftest ok")

if __name__ == "__main__":
    if sys.argv[1:] == ["--selftest"]: selftest()
    elif len(sys.argv) == 2: main(sys.argv[1])
    else: sys.exit(__doc__)
