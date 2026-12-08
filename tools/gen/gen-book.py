"""The Joshua Tree Book: docs/book/*.md plus docs/GUIDE.md as Appendix A, to landing/book/index.html. The appendix is read
from docs/ at build time, so the book and the guide cannot drift.

Markdown it knows beyond paragraphs, headings and lists: `> **Note**` and `> **Try it yourself**` boxes,
`![caption](art/name.svg)` figures (inlined so they take the page's colours), `![caption](shots/name.png)` screenshots, all numbered Figure <chapter>-<n>, and `|` tables.

`python3 tools/gen/gen-book.py` writes the page. `--pdf` also prints two PDFs beside it with headless Chrome: the book
(7 x 9.25 in, colour) and the printer version (US Letter, black on white, landing/book/printer.css). It needs pypdf, for
the contents' page numbers. `--check` fails if
the page is stale or the preface's edition is not VERSION's major.
"""
import glob, html, os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.chdir(ROOT)
CHAPTERS = sorted(glob.glob("docs/book/[0-9]*.md"))
WORDS = "docs/book/words.md"   # the glossary at the back: "- **word**: meaning", each linked to the chapter that puts it in bold
OUT = "landing/book/index.html"
PDF = "landing/book/joshua-tree-book.pdf"
PRINT_PDF = "landing/book/joshua-tree-book-print.pdf"   # US Letter, little ink (landing/book/printer.css)
APPENDICES = [("docs/GUIDE.md", "A", "The user guide", None, "## Nimbus"), ("docs/GUIDE.md", "B", "Build a Nimbus", "## Nimbus", None)]   # file, letter, title, from and up to these headings
# one plate a section, in order, all in the house blue as dots and scanlines (bookink.py). pi and chip are from Wikimedia
# Commons photos, credited at the back; the rest are the system itself
ART = ["dunes", "pi", "chip", "desktop", "launchpad", "files", "weather", "about", "samantha", "terminal", "pc64", "notes", "nimbus"]

KW = r"\b(static|const|unsigned|signed|struct|enum|union|extern|inline|volatile|if|else|while|for|do|switch|case|default|return|break|continue|goto|sizeof)\b|^#\w+"
TY = r"\b(void|char|short|int|long|float|double|\w+_(?:t|context|key))\b"


def blocks(text):
    """(lang, body) for every fenced block, in order."""
    return [(m.group(1), m.group(2)) for m in re.finditer(r"^```(\w*)\n(.*?)^```$", text, re.M | re.S)]


def programs():
    """(chapter, index, source, expected output or None) for every runnable block."""
    found = []
    for path in CHAPTERS:
        bs = blocks(open(path).read())
        for i, (lang, body) in enumerate(bs):
            if False and lang == "plank" and re.search(r"^fn main\(\)", body, re.M):
                want = bs[i + 1][1] if i + 1 < len(bs) and bs[i + 1][0] == "output" else None
                found.append((path, i, body, want))
    return found


def check_one(job):
    path, i, body, want = job
    # the program sits at the repo root so `import "lib/ai.pk"` resolves; it runs in a scratch folder so files it writes vanish
    d = tempfile.mkdtemp()
    src = os.path.join(ROOT, f".book-{os.path.basename(path)[:-3]}-{i}.pk")
    open(src, "w").write(body)
    try:
        got = subprocess.run([os.path.join(ROOT, "plank"), "run", src], capture_output=True, text=True, cwd=d)
        fmt = subprocess.run([os.path.join(ROOT, "plank"), "fmt", "--check", src], capture_output=True, text=True)
    finally:
        for f in (src, src[:-3]):
            if os.path.exists(f):
                os.remove(f)
    where = f"{path} block {i + 1}"
    if got.returncode != 0:
        return f"{where}: did not run\n{body}\n{got.stderr}"
    if want is not None and got.stdout != want:
        return f"{where}: printed\n{got.stdout}but the book says\n{want}"
    if fmt.returncode != 0:
        return f"{where}: not laid out the way plank fmt would\n{fmt.stdout}{fmt.stderr}"
    return None


def inline(s):
    s = html.escape(s, quote=False)
    s = re.sub(r"`([^`]+)`", lambda m: "<code>" + m.group(1) + "</code>", s)
    s = re.sub(r"\*\*([^*]+)\*\*", r"<b>\1</b>", s)
    s = re.sub(r"(?<![\w*])\*([^*\s][^*]*)\*(?![\w*])", r"<em>\1</em>", s)
    s = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", r'<a href="\2">\1</a>', s)
    return s


def highlight(code):
    """C source to HTML: comments, strings, keywords, types and numbers."""
    out, i = [], 0
    tok = re.compile(r"(?P<c>/\*.*?\*/|//[^\n]*)|(?P<s>\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])')|(?P<k>" + KW + ")|(?P<t>" + TY + r")|(?P<n>\b(?:0x[0-9a-fA-F]+|\d+)[uUlL]*\b)", re.S | re.M)
    for m in tok.finditer(code):
        out.append(html.escape(code[i:m.start()], quote=False))
        t = html.escape(m.group(0), quote=False)
        out.append(f'<span class="{m.lastgroup}">{t}</span>')
        i = m.end()
    out.append(html.escape(code[i:], quote=False))
    return "".join(out)


def slug(s):
    return re.sub(r"[^a-z0-9]+", "-", s.lower()).strip("-")


def figure(caption, src, fig):
    """An SVG is inlined so it takes the page's colours; a photo (the user guide's, Appendix A) is shrunk into landing/book/img."""
    path = next((p for p in (os.path.join("docs/book", src), os.path.join("docs", src)) if os.path.exists(p)), None)
    if not path or "breadboard" in src:   # Joshua, 2026-11-28: no breadboard picture in the book
        return ""
    if path.endswith(".svg"):
        body = open(path).read().strip()
    else:
        name = os.path.splitext(os.path.basename(path))[0] + ".png"
        out = os.path.join("landing/book/img", name)
        if not os.path.exists(out):   # made once and committed, so --check (and CI's landing job) needs no Pillow
            from PIL import Image
            from bookink import ink
            os.makedirs("landing/book/img", exist_ok=True)
            im = Image.open(path).convert("RGB"); im.thumbnail((1200, 1200)); ink(im, out)
        body = f'<img src="img/{name}" alt="{html.escape(caption)}" loading="lazy">'
    return f'<figure class="fig">{body}<figcaption><b>Figure {fig}:</b> {inline(caption)}</figcaption></figure>'


def table(rows):
    cells = [[c.strip().replace("\\|", "|") for c in re.split(r"(?<!\\)\|", r.strip().strip("|"))] for r in rows if not re.match(r"^\|[\s:|-]+\|$", r.strip())]
    head, body = cells[0], cells[1:]
    th = "".join(f"<th>{inline(c)}</th>" for c in head)
    tb = "".join("<tr>" + "".join(f"<td>{inline(c)}</td>" for c in r) + "</tr>" for r in body)
    return f'<div class="table"><table><thead><tr>{th}</tr></thead><tbody>{tb}</tbody></table></div>'


def render(text, chapter_id, label=None, plain="shell", figs=None):
    """One chapter to HTML. `label` overrides the opener ("Appendix A"); `plain` is how an unlabelled ``` block is
    shown, so the docs' examples get highlighted like the book's. Returns (title, number label, html)."""
    lines, out, i = text.split("\n"), [], 0
    para, title, number = [], None, label
    figs = figs if figs is not None else [0]

    def flush():
        if para:
            words = " ".join(para)   # a listing's title, or a line that ends in a colon, stays on the page of what follows it
            out.append(('<p class="lead">' if words.startswith("**Listing") or words.endswith(":") else "<p>") + inline(words) + "</p>")
            para.clear()

    while i < len(lines):
        line = lines[i]
        if line.startswith("```"):
            flush()
            lang = line[3:].strip() or plain
            j = i + 1
            while not lines[j].startswith("```"):
                j += 1
            body = "\n".join(lines[i + 1:j])
            if lang == "c":
                out.append(f'<pre class="code"><code>{highlight(body)}</code></pre>')
            elif lang == "output":
                out.append(f'<pre class="output" aria-label="Output"><code>{html.escape(body, quote=False)}</code></pre>')
            else:
                out.append(f'<pre class="shell"><code>{html.escape(body, quote=False)}</code></pre>')
            i = j + 1
            continue
        m = re.match(r"^(#{1,4}) (.*)", line)
        f = re.match(r"^!\[([^\]]*)\]\(([^)]+)\)$", line)
        if m:
            flush()
            level, words = len(m.group(1)), m.group(2)
            if level == 1:
                n = re.match(r"^(\d+)\. (.*)", words)
                if n and not label:
                    number, words = "Chapter " + n.group(1), n.group(2)
                    figs[0] = int(n.group(1))
                title = words
                out.append(f'<h1 id="{chapter_id}">{inline(words)}</h1>')
            else:
                out.append(f'<h{level} id="{chapter_id}-{slug(words)}">{inline(words)}</h{level}>')
        elif f:
            flush()
            figs.append(None)
            out.append(figure(f.group(1), f.group(2), f"{figs[0] or chapter_id[-1].upper()}-{len(figs) - 1}"))
        elif line.startswith(">"):
            flush()
            quote = []
            while i < len(lines) and lines[i].startswith(">"):
                quote.append(lines[i][1:].removeprefix(" "))
                i += 1
            head = re.match(r"^\*\*([^*]+)\*\*\s*", quote[0])
            kind = head.group(1) if head else "Note"
            if head:
                quote[0] = quote[0][head.end():]
            _, _, inner = render("\n".join(quote), chapter_id, label="box", plain=plain, figs=figs)
            out.append(f'<aside class="box {slug(kind).split("-")[0]}"><p class="box-h">{inline(kind)}</p>{inner}</aside>')
            continue
        elif line.startswith("|"):
            flush()
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                rows.append(lines[i])
                i += 1
            out.append(table(rows))
            continue
        elif re.match(r"^(- |\d+\. )", line):
            flush()
            ordered = not line.startswith("- ")
            items = []
            while i < len(lines) and re.match(r"^(- |\d+\. )", lines[i]):
                items.append(re.sub(r"^(- |\d+\. )", "", lines[i]))
                i += 1
            tag = "ol" if ordered else "ul"
            out.append(f"<{tag}>" + "".join("<li>" + inline(x) + "</li>" for x in items) + f"</{tag}>")
            continue
        elif not line.strip():
            flush()
        else:
            para.append(line.strip())
        i += 1
    flush()
    return title, number, "\n".join(out)


def section(cid, number, title, body, n):
    """A chapter opener in the No Starch way: a big number, the title, a halftone plate; then the text."""
    big = number.split()[-1] if number else ""
    plate = ART[n % len(ART)]
    head = f'<header class="opener"><div class="plate" style="--img: url(art/{plate}.png)" aria-hidden="true"></div>'
    head += f'<p class="chap-no"><span>{number or ""}</span><b>{big}</b></p></header>' if number else "</header>"
    edit = f'<a class="edit" href="https://github.com/nulljosh/joshuatree/edit/main/{cid}">Edit this page</a>'
    return f'<section class="chapter" data-src="{cid}">\n{head}\n{body}\n{edit}\n</section>'


def glossary(parts):
    """The word list, and the chapters with an id on the first bold use of each word. A word no chapter explains, or a
    bold word missing from the list, stops the build, so the two cannot drift."""
    plain = {"bold", "32-bit x86", "64-bit ARM", "signed", "hashed"}   # bold, but not a word to look up
    entries = re.findall(r"^- \*\*(.+?)\*\*: (.+)$", open(WORDS).read(), flags=re.M)
    rows, found = [], set()
    for word, meaning in entries:
        bold = re.compile(r"<b>((?:32-bit )?" + re.escape(word) + r"(?:e?s)?)</b>", re.I)
        n = next((i for i, p in enumerate(parts) if bold.search(p)), None)
        if n is None:
            sys.exit(f"{WORDS}: no chapter has **{word}** in bold")
        wid = "w-" + slug(word)
        found.add(bold.search(parts[n]).group(1))
        parts[n] = bold.sub(lambda m: f'<b id="{wid}">{m.group(1)}</b>', parts[n], count=1)
        rows.append(f'<li><a href="#{wid}"><b>{inline(word)}</b><span>{inline(meaning)}</span><i data-page="{wid}"></i></a></li>')
    left = {b for p in parts for b in re.findall(r"<b>([^<]+)</b>", p)} - found - plain
    left = {b for b in left if not re.match(r"(Listing|Figure) |\d+$", b)}
    if left:
        sys.exit(f"{WORDS}: no meaning for {', '.join(sorted(left))}")
    tail = open(WORDS).read().partition("\n## ")   # the picture credits, after the list
    credits = render("# x\n\n## " + tail[2], "words")[2].split("</h1>", 1)[1]
    intro = re.search(r"^# .+\n\n(.+)$", open(WORDS).read(), flags=re.M).group(1)
    return parts, f'<section class="chapter" data-src="{WORDS}">\n<h1 id="words">Words to know</h1>\n<p>{inline(intro)}</p>\n<ul class="words">\n' + "\n".join(rows) + f"\n</ul>\n{credits}\n</section>"


def page():
    parts, toc = [], []
    for n, path in enumerate(CHAPTERS):
        cid = slug(os.path.basename(path)[:-3])
        title, number, body = render(open(path).read(), cid)
        toc.append(f'<li><a href="#{cid}"><small>{(number or "").removeprefix("Chapter ")}</small>{inline(title)}</a></li>')
        parts.append(section(path, number, title, body, n))
    parts, words = glossary(parts)
    for n, (path, letter, name, first, last) in enumerate(APPENDICES):
        cid = "appendix-" + letter.lower()
        text = open(path).read()
        text = text[text.index(first) + len(first) if first else text.index("\n"):text.index(last) if last else None]
        text = re.sub(r"<!-- book: skip -->.*?<!-- book: go on -->", "", f"# {name}\n{text}", flags=re.S)   # for the people who build it, not for readers
        text = re.sub(r"^\s*</?details>.*$|^\s*<details><summary>.*$", "", text, flags=re.M)   # a printed book shows it all
        text = re.sub(r"^</?p>$|^<img .*$|^---$", "", text, flags=re.M)   # GitHub's pictures and rule: the book has its own
        text = re.sub(r"\]\((?!https?:|#|hardware/|brand/|shots/|art/)([^)]+\.md[^)]*)\)", r"](https://github.com/nulljosh/joshuatree/blob/main/docs/\1)", text)
        title, number, body = render(text, cid, label="Appendix " + letter, plain="shell")
        body = re.sub(r'(<figure class="fig">(?:(?!</figure>).)*</figure>)\s*(<figure class="fig">(?:(?!</figure>).)*</figure>)', r'<div class="pair">\1\2</div>', body, flags=re.S)   # front and rear, side by side
        toc.append(f'<li><a href="#{cid}"><small>{letter}</small>{inline(title)}</a></li>')
        parts.append(section(path, number, title, body, n + len(CHAPTERS)))
    toc.append('<li><a href="#words"><small></small>Words to know</a></li>')
    parts.append(words)
    # One edition per major (Joshua, 2026-12-03): a patch or minor leaves the book alone, a new major makes --check fail until it is rebuilt.
    version = open("VERSION").read().strip().split(".")[0]
    tpl = open("docs/book/page.html").read()
    paged = [re.sub(r'href="#([^"]+)"(.*)</a>', r'href="#\1"\2<i data-page="\1"></i></a>', t) for t in toc]   # pdf() fills in the numbers
    return tpl.replace("{{toc-pages}}", "\n".join(paged)).replace("{{toc}}", "\n".join(toc)).replace("{{chapters}}", "\n".join(parts)).replace("{{version}}", version)


def pdf():
    """Print the page to a PDF the way a reader's browser would, with the print styles in book.css."""
    chrome = os.environ.get("CHROME") or next((c for c in ["/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", "google-chrome", "chromium"]
                                              if os.path.exists(c) or subprocess.run(["which", c], capture_output=True).returncode == 0), None)
    if not chrome:
        sys.exit("no Chrome found for --pdf; set CHROME=/path/to/chrome")
    # served over http, not file://: Chrome refuses CSS masks (the halftone plates) from file URLs
    import functools, http.server, threading
    from pypdf import PdfReader, PdfWriter   # reads the chapters' page numbers back for the contents page, adds the bookmarks
    pages = {}
    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *a):
            pass
        def do_GET(self):   # /book/?book is the page without printer.css, the 7 x 9.25 in edition; /book/?print is with it
            if self.path not in ("/book/?book", "/book/?print"):
                return super().do_GET()
            body = open(OUT).read()
            if self.path == "/book/?book":
                body = re.sub(r'<link [^>]*printer\.css[^>]*>', "", body)
            body = re.sub(r'<i data-page="([^"]+)"></i>', lambda m: f"<i>{pages.get(m.group(1), 0)}</i>", body).encode()
            self.send_response(200); self.send_header("Content-Type", "text/html; charset=utf-8"); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory="landing"))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        for out, query in ((PDF, "?book"), (PRINT_PDF, "?print")):
            for _ in range(2):   # once to learn where each chapter lands, once with those numbers in the contents
                subprocess.run([chrome, "--headless", "--disable-gpu", "--no-pdf-header-footer", "--virtual-time-budget=4000",
                                f"--print-to-pdf={os.path.join(ROOT, out)}", f"http://127.0.0.1:{srv.server_port}/book/{query}"], check=True, capture_output=True, timeout=240)
                r = PdfReader(out)
                pages = {k.lstrip("/"): r.get_destination_page_number(d) + 1 for k, d in r.named_destinations.items()}
            missing = [c for c in re.findall(r'data-page="([^"]+)"', open(OUT).read()) if c not in pages]
            if missing:
                sys.exit(f"{out}: no page number for {', '.join(missing)}")
            w = PdfWriter(clone_from=out)
            w.add_metadata({"/Title": "The Joshua Tree Book", "/Author": "Joshua Trommel", "/Subject": "How a computer works, from the first instruction to the desktop"})
            contents = re.search(r'<nav class="contents.*?</nav>', open(OUT).read(), flags=re.S).group(0)
            for cid, no, name in re.findall(r'<a href="#([^"]+)"><small>(.*?)</small>(.*?)<i ', contents):   # the sidebar in Preview
                w.add_outline_item(title=html.unescape(re.sub(r"<[^>]+>", "", f"{no}  {name}" if no else name)), page_number=pages[cid] - 1)
            w.write(out)
            print(f"wrote {out}, {os.path.getsize(out) // 1024} KB")
    finally:
        srv.shutdown()


if __name__ == "__main__":
    if "--check" in sys.argv:
        progs = programs()
        with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
            fails = [f for f in pool.map(check_one, progs) if f]
        for f in fails:
            print("FAIL", f)
        stale = not os.path.exists(OUT) or open(OUT).read() != page()
        major = open("VERSION").read().split(".")[0]   # the book keeps up with every major: bump the preface line and add the chapter
        if f"This edition covers Joshua Tree {major}." not in open("docs/book/00-preface.md").read():
            print(f"FAIL the book is behind: VERSION is {major}.x, the preface's edition line is not; write the new major into docs/book")
            stale = True
        for p in glob.glob("landing/book/art/*") + glob.glob("landing/book/img/*"):   # byte 25 of a PNG is its colour type, 3 is a palette
            if open(p, "rb").read(26)[1:4] + open(p, "rb").read(26)[25:] != b"PNG\x03":
                fails.append(p); print(f"FAIL {p} has no dots and scanlines, save it with tools/gen/bookink.py")
        if stale:
            print(f"FAIL {OUT} is stale, run python3 tools/gen/gen-book.py")
        print(f"{len(progs)} programs in the book, {len(fails)} programs or pictures wrong")
        sys.exit(1 if fails or stale else 0)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    open(OUT, "w").write(page())
    print(f"wrote {OUT}, {len(CHAPTERS)} chapters, {len(APPENDICES)} appendices, {len(programs())} programs")
    if "--pdf" in sys.argv:
        pdf()
