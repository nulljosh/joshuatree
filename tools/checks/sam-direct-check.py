#!/usr/bin/env python3
"""Samantha on the Pi (14.1, arch/arm64/samdirect.h): the pure half of `sam` asking the AI service straight from the Pi.

Host-only, no hardware: compiles samdirect.h with clang under address and undefined-behaviour sanitizers and drives it.
  1. samd_parse reads JT/SAMANTHA.TXT: url= alone (port 443, path /api/chat), a port and a path, a token, a model, comments, CRLF.
     It refuses http://, a space in the path, a bad host, port 0 and 70000, a short or spaced token, a bad model, an unknown key, a
     second url= and a file with no url=, and wipes what it had read when it refuses.
     30.38.0: samd_parse_all reads up to three services with `next` between them, and refuses the whole file when one is bad.
     The file tools/gen/card-keys.py writes from a samantha.txt parses back the same, and the token never shows in its output.
  2. samd_hist_add and samd_body build the request: valid JSON, the system text first, then the turns in order, quotes,
     backslashes and newlines round-trip, controls and non-ASCII bytes cannot break it. Fifty long turns keep the newest
     and stay within SAMD_HIST_MAX; her answers stay whole up to SAMD_ANSWER_MAX, questions are cut at SAMD_TURN_MAX.
     A role other than user or assistant is refused. samd_hist_pop takes back only the newest turn (a failed question),
     and is safe on an empty history.
  3. samd_content reads the answer from both reply shapes: Ollama's (turing.jaybulb.com /api/chat) and OpenAI's (Turing's
     serve.py, with json.dumps' spaces and \\u escapes), curly quotes and dashes as ASCII in
     either encoding, a "content": null passed over, nothing from a reply with no content, a cut at the cap.
  4. ask.c: the Pi's status goes only to a
     chosen service, a SAMANTHA.TXT that does not parse is said and never falls back to the public default, and a Pi
     build's default is Turing's host.
Usage: python3 tools/checks/sam-direct-check.py   (from the repo root)
"""
import json, os, re, shutil, subprocess, sys, tempfile

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
if not shutil.which("clang"): print("SKIP: no clang"); sys.exit(0)
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-500:]))
    if not ok: fails.append(name)

HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "samdirect.h"
static unsigned rd(char *b, unsigned cap) { unsigned n = (unsigned)fread(b, 1, cap, stdin); return n; }
int main(int argc, char **argv) {
    static char in[1 << 20], out[1 << 20];
    unsigned n = rd(in, sizeof in);
    if (!strcmp(argv[1], "parse")) {
        struct samd_service s; memset(&s, 0x55, sizeof s);
        int ok = samd_parse(in, n, &s);
        unsigned zero = 1; for (unsigned i = 0; i < sizeof s; i++) if (((unsigned char *)&s)[i]) zero = 0;
        if (ok) { printf("1 %s %u %s %u %s", s.host, s.port, s.path, s.token_n, s.token); if (s.model[0]) printf(" model=%s", s.model); }
        else printf("0 %s", zero ? "wiped" : "not-wiped");
    } else if (!strcmp(argv[1], "all")) {   /* 30.38.0: every service the file names */
        struct samd_service s[SAMD_SERVICES]; memset(s, 0x55, sizeof s);
        int k = samd_parse_all(in, n, s, SAMD_SERVICES);
        unsigned zero = 1; for (unsigned i = 0; i < sizeof s; i++) if (((unsigned char *)s)[i]) zero = 0;
        printf("%d", k); for (int i = 0; i < k; i++) printf(" %s%s,%u,%s", s[i].host, s[i].path, s[i].token_n, s[i].model);
        if (!k) printf(" %s", zero ? "wiped" : "not-wiped");
    } else if (!strcmp(argv[1], "body")) {   /* stdin: the system text, then \x01-separated turns, user first */
        static struct samd_hist h; samd_hist_clear(&h);
        char *sep = memchr(in, 1, n); unsigned sn = sep ? (unsigned)(sep - in) : n, at = sn + 1, turn = 0;
        while (sep && at <= n) {
            char *e = memchr(in + at, 1, n - at); unsigned l = e ? (unsigned)(e - (in + at)) : n - at;
            if (!samd_hist_add(&h, turn++ % 2 ? "assistant" : "user", in + at, l)) { puts("ADD_FAIL"); return 1; }
            at += l + 1; if (!e) break;
        }
        if (h.n > SAMD_HIST_MAX) { puts("HIST_OVER"); return 1; }
        unsigned k = samd_body(out, argc > 2 ? (unsigned)atoi(argv[2]) : sizeof out, argc > 3 ? argv[3] : "", in, sn, &h);
        fwrite(out, 1, k, stdout);
    } else if (!strcmp(argv[1], "role")) {
        static struct samd_hist h; samd_hist_clear(&h);
        printf("%d%d%d%d", samd_hist_add(&h, "user", "a", 1), samd_hist_add(&h, "assistant", "b", 1),
               samd_hist_add(&h, "system", "c", 1), samd_hist_add(&h, "users", "d", 1));
    } else if (!strcmp(argv[1], "pop")) {   /* add u, a, u; pop; then the body. Then pop everything and once more. */
        static struct samd_hist h; samd_hist_clear(&h);
        samd_hist_add(&h, "user", "first", 5); samd_hist_add(&h, "assistant", "answer", 6); samd_hist_add(&h, "user", "failed", 6);
        samd_hist_pop(&h);
        unsigned k = samd_body(out, sizeof out, "", "S", 1, &h);
        fwrite(out, 1, k, stdout);
        samd_hist_pop(&h); samd_hist_pop(&h); samd_hist_pop(&h);
        printf("|%u", h.n);
    } else if (!strcmp(argv[1], "content")) {
        unsigned cap = argc > 2 ? (unsigned)atoi(argv[2]) : sizeof out;
        unsigned m = samd_content(in, n, out, cap);
        printf("%u:", m); fwrite(out, 1, m, stdout);
    }
    return 0;
}
'''

tmp = tempfile.mkdtemp(prefix="jt-samdirect-")
try:
    open(tmp + "/h.c", "w").write(HARNESS)
    exe = tmp + "/h"
    cc = subprocess.run(["clang", "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                         "-fno-sanitize-recover=all", "-I", os.path.join(root, "arch/arm64"), tmp + "/h.c", "-o", exe],
                        capture_output=True, text=True)
    if cc.returncode: print("FAIL: samdirect.h does not compile on the host\n" + cc.stderr); sys.exit(1)
    def run(mode, data, *extra):
        r = subprocess.run([exe, mode, *map(str, extra)], input=data if isinstance(data, bytes) else data.encode(), capture_output=True)
        if r.returncode: fails.append("harness %s crashed" % mode); print("  FAIL: harness crashed\n" + r.stderr.decode(errors="replace")[-1500:])
        return r.stdout.decode("latin-1")

    # ---- 1. the card file ----
    TOK = "0123456789abcdefTOKEN"
    good = [
        ("url=https://turing.jaybulb.com\n", "1 turing.jaybulb.com 443 /api/chat 0 "),
        ("url=https://ai.example.com:8443/v1/chat/completions\r\ntoken=%s\r\n" % TOK, "1 ai.example.com 8443 /v1/chat/completions 21 " + TOK),
        ("# where Samantha is\n\nurl=https://10.0.2.2:9443/api/chat  \n", "1 10.0.2.2 9443 /api/chat 0 "),
        ("token=%s\nurl=https://x.example/" % TOK, "1 x.example 443 / 21 " + TOK),
        ("url=https://x.example/v1/chat/completions\nmodel=maker/chat-1.5:free\r\n", "1 x.example 443 /v1/chat/completions 0  model=maker/chat-1.5:free"),
    ]
    for text, want in good: check("parses %r" % text[:40], run("parse", text) == want, run("parse", text))
    bad = ["url=http://turing.jaybulb.com\n", "url=https://x.com/a b\n", "url=https://x_y.com\n", "url=https://x.com:0/\n",
           "url=https://x.com:70000/\n", "url=https://x.com\ntoken=short\n", "url=https://x.com\ntoken=0123456789 abcdefgh\n",
           "url=https://x.com\nkey=1\n", "url=https://x.com\nurl=https://y.com\n", "token=%s\n" % TOK, "", "url=https://\n",
           "url=https://" + "a" * 64 + "\n", "url=https://x.com/" + "p" * 96 + "\n", "url=https://x.com\ntoken=" + "t" * 128 + "\n",
           "url=https://x.com:\n", "url=https://x.com:44a/\n", "url=https://x.com\nmodel=\n", "url=https://x.com\nmodel=a b\n",
           "url=https://x.com\nmodel=a\"b\n", "url=https://x.com\nmodel=a\\b\n", "url=https://x.com\nmodel=a\nmodel=b\n",
           "url=https://x.com\nmodel=" + "m" * 64 + "\n", "model=a\n"]
    for text in bad: check("refuses %r and wipes it" % text[:40], run("parse", text) == "0 wiped", run("parse", text))

    # 30.38.0: more than one service, `next` between them
    ONE, TWO, THREE = "url=https://a.example\n", "url=https://b.example/v1/chat/completions\ntoken=%s\nmodel=maker/b\n" % TOK, "url=https://c.example/\nmodel=c\n"
    A, B, C = " a.example/api/chat,0,", " b.example/v1/chat/completions,21,maker/b", " c.example/,0,c"
    for text, want in [(ONE, "1" + A), (ONE + "next\n" + TWO, "2" + A + B), (TWO + "next \r\n# the third\n" + THREE + "next\n" + ONE.strip(), "3" + B + C + A)]:
        check("reads every service of %r" % text[:60], run("all", text) == want, run("all", text))
    for text in ["", "next\n", ONE + "next\n", ONE + "next", "next\n" + ONE, ONE + "next\nmodel=x\n", ONE + TWO, ONE + "next\nurl=http://b.example\n", "next\n".join([ONE] * 4)]:
        check("refuses all of %r and wipes it" % text[:60], run("all", text) == "0 wiped", run("all", text))

    src = tmp + "/samantha.txt"; open(src, "w").write("url=https://ai.example.com/v1/chat/completions\ntoken=%s\nmodel=maker/chat-1\n" % TOK)
    env = {k: v for k, v in os.environ.items() if k not in ("WIFI_CONF",)}
    env.update(SAM_SERVICE_FILE=src, WIFI_CONF=tmp + "/none")
    r = subprocess.run([sys.executable, os.path.join(root, "tools/gen/card-keys.py"), tmp + "/card"], env=env, capture_output=True, text=True)
    written = open(tmp + "/card/SAMANTHA.TXT").read() if os.path.exists(tmp + "/card/SAMANTHA.TXT") else ""
    check("card-keys.py writes SAMANTHA.TXT and says so without the token", r.returncode == 0 and "Samantha service" in r.stdout
          and TOK not in r.stdout + r.stderr, r.stdout + r.stderr)
    check("what card-keys.py wrote parses on the Pi", run("parse", written) == "1 ai.example.com 443 /v1/chat/completions 21 " + TOK + " model=maker/chat-1", written)

    # ---- 2. the request ----
    SYS = 'You are Samantha. Say "hi" \\ end [[note TEXT]].'
    turns = ['what is "this"?\nline two', "It is [[note x]]\n[[led blink]]", "The Pi ran your actions. Results:\nnote x: pi: x\n\ttab\x07bell \xe9"]
    body = run("body", (SYS + "\x01" + "\x01".join(turns)).encode("latin-1"))
    try: d = json.loads(body)
    except ValueError: d = None; check("the body is JSON", False, body[:300])
    if d:
        msgs = d.get("messages", [])
        check("model samantha, not streamed", d.get("model") == "samantha" and d.get("stream") is False, body[:200])
        check("the system text first, then the turns in order", [m["role"] for m in msgs] == ["system", "user", "assistant", "user"], msgs)
        check("quotes, backslashes and newlines round-trip", msgs[0]["content"] == SYS and msgs[1]["content"] == turns[0] and msgs[2]["content"] == turns[1], msgs[:3])
        check("controls become spaces and a non-ASCII byte a ?", msgs[3]["content"] == "The Pi ran your actions. Results:\nnote x: pi: x\n tab bell ?", msgs[3])
    named = run("body", SYS + "\x01hi", 1 << 20, "maker/chat-1")
    try: d = json.loads(named)
    except ValueError: d = {}
    check("30.32.0: the model the card names is the one asked for", d.get("model") == "maker/chat-1" and len(d.get("messages", [])) == 2, named[:200])
    long_turns = [("turn %02d " % i) + "x" * 1600 for i in range(50)]
    body = run("body", SYS + "\x01" + "\x01".join(long_turns))
    try: d = json.loads(body); msgs = d["messages"]
    except (ValueError, KeyError): msgs = []
    check("fifty long turns: still JSON, the newest kept, the oldest dropped, questions cut to SAMD_TURN_MAX, her answers whole",
          len(msgs) >= 3 and msgs[0]["role"] == "system" and msgs[-1]["content"].startswith("turn 49") and not any(m["content"].startswith("turn 00") for m in msgs)
          and all(len(m["content"]) == (1500 if m["role"] == "user" else 1608) for m in msgs[1:]), [(m["role"], len(m["content"])) for m in msgs])
    big = "x" * 5000
    body = run("body", SYS + "\x01q\x01" + big)
    try: msgs = json.loads(body)["messages"]
    except (ValueError, KeyError): msgs = []
    check("an answer past SAMD_ANSWER_MAX is cut there", len(msgs) == 3 and len(msgs[2]["content"]) == 4096, [len(m["content"]) for m in msgs])
    popped = run("pop", "")
    try: pm = json.loads(popped.split("|")[0])["messages"]
    except (ValueError, KeyError): pm = []
    check("samd_hist_pop takes back only the failed question; popping past empty is safe",
          [m["content"] for m in pm] == ["S", "first", "answer"] and popped.endswith("|0"), popped[-200:])
    check("a body that does not fit comes back empty, not cut", run("body", SYS + "\x01" + turns[0], 60) == "")
    check("only user and assistant turns go in the history", run("role", "") == "1100")

    # ---- 3. the answer ----
    ollama = '{"model":"samantha","message":{"role":"assistant","content":"Hi, I\'m \\"Sam\\".\\nAsk away. \\/ \\\\ done"},"done":true}'
    check("Ollama's shape, escapes undone", run("content", ollama) == '33:Hi, I\'m "Sam".\nAsk away. / \\ done', run("content", ollama))
    openai = json.dumps({"id": "x", "choices": [{"index": 0, "message": {"role": "assistant", "content": "It’s 5—6… \U0001F600!\n[[note hi]]"}}]})
    check("OpenAI's shape with spaces and \\u escapes, curly quote, dash, ellipsis, an emoji as one ?",
          run("content", openai) == "24:It's 5-6. ?!\n[[note hi]]", run("content", openai))
    raw = '{"message":{"content":"It\xe2\x80\x99s \xe2\x80\x9cok\xe2\x80\x9d \xc3\xa9"}}'.encode("latin-1")
    check("raw UTF-8 punctuation as ASCII", run("content", raw) == '11:It\'s "ok" ?', run("content", raw))
    check("a null content is passed over for the next one", run("content", '{"content": null, "message": {"content": "yes"}}') == "3:yes")
    check("no content: nothing", run("content", '{"error":"busy"}') == "0:" and run("content", "") == "0:")
    check("a cut-off reply: what arrived", run("content", '{"message":{"content":"half an ans') == "11:half an ans")
    check("the cap holds", run("content", ollama, 5) == "5:Hi, I")

    # ---- 4. ask.c ----
    ask = open(os.path.join(root, "arch/arm64/ask.c")).read()
    steps = re.search(r"static void ask_steps\(.*?\n}\n", ask, re.S)
    steps = steps.group(0) if steps else ""
    begin = re.search(r"static int sam_begin\(.*?\n}\n", ask, re.S)
    begin = begin.group(0) if begin else ""
    post_fn = re.search(r"static int direct_post\(.*?\n}\n", ask, re.S)
    post_fn = post_fn.group(0) if post_fn else ""
    check("the Pi's status goes only to a chosen service", re.search(r"if \(sam_named\(\)\) \{[^}]*pi_status", post_fn, re.S) is not None
          and post_fn.count("pi_status") == 1 and "return turn_sv != &svc || SAM_HOSTED_HOST[0];" in ask, post_fn[:400])
    check("a failed question comes back out of the history, the turns before it stay",
          "samd_hist_pop(&ac->hist)" in post_fn and "samd_hist_clear" not in post_fn)
    check("a SAMANTHA.TXT that does not parse is said, and never falls back to the public default",
          "if (card_svc_bad) return 0;" in ask and "JT/SAMANTHA.TXT is not well formed" in begin)
    check("a Pi build's default service is Turing's host", '#define HOSTED_HOST (SAM_HOSTED_HOST[0] ? SAM_HOSTED_HOST : "turing.jaybulb.com")' in ask)
    check("the card's SAMANTHA.TXT is read with samd_parse", re.search(r'fat_read_file\("SAMANTHA\.TXT".*\n.*samd_parse', ask) is not None)
finally:
    shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL: %d samdirect check(s) failed" % len(fails)); sys.exit(1)
print("PASS: the Pi's own Samantha path: the card file, the chat request with its history, and both reply shapes")
