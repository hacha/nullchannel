# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 hacha
# The site's pages in two languages, over what fm1-base's tools/make_site.py makes (or alone, for a preview):
#   SITE/index.html          the front page (app/site/landing.md)
#   SITE/ja/index.html       the Japanese front page (app/site/landing.ja.md), if there is one
#   SITE/manual/index.html   the manual (app/docs/MANUAL.md), its images in SITE/manual/img
#   SITE/manual/ja/index.html  the Japanese manual (app/docs/MANUAL.ja.md), the same images
# with base/tools/manual_html.py, then fixed for what it does not know: the firmware's name as the manuals write it
# (fm1.toml's is the files' NULLCHANNEL), Japanese (its words, lang, no spaces where a line was wrapped), the way
# between the two languages, one id per subsection, lists inside lists, and links written as GitHub makes the sections'
# anchors (#6-home-and-the-modes), so the Markdown's links work on GitHub and here.
#   python3 app/site/pages.py SITE_DIR [VERSION PACKAGE_NAME]
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

APP = Path(__file__).resolve().parents[1]
BASE = APP.parent / "base"
sys.path.insert(0, str(BASE / "tools"))
from build import read_conf  # noqa: E402

CJK = "　-ヿ㐀-鿿＀-￯"
BLOCK = re.compile(r"(#|\||```|---|\d+\. |- |!\[|> |\s*</?details)")
JA_WORDS = [                                   # base's English words on a Japanese page
    ('<html lang="en">', '<html lang="ja">'),
    ('>Skip to content<', '>本文へ<'),
    ('<h1>Manual</h1>', '<h1>マニュアル</h1>'),
    ('aria-label="Contents"><h2 id="contents">Contents</h2>', 'aria-label="目次"><h2 id="contents">目次</h2>'),
    ('>Emulator</a>', '>エミュレーター</a>'), ('>Install</a>', '>インストール</a>'),
    ('>Manual</a>', '>マニュアル</a>'), ('>Source</a>', '>ソース</a>'),
]


def join_cjk(md):
    """a wrapped line joined to the one before: without a space between two Japanese characters or after Japanese
    punctuation (a browser would show the newline as a space between them), with one by a Latin word"""
    out = []
    for ln in md.splitlines():
        prev = out[-1] if out else ""
        cont = ln.strip() and prev.strip() and (ln.startswith("  ") or not BLOCK.match(ln)) \
            and not prev.startswith(("#", "|", "```", "!["))
        end, start = prev.rstrip()[-1:], ln.strip()[:1]
        if cont and (re.match(f"[{CJK}]", end) or re.match(f"[{CJK}]", start)):
            both = re.match(f"[{CJK}]", end) and re.match(f"[{CJK}]", start)
            punct = end in "、。）」』：；！？" or start in "（「『"
            out[-1] = prev.rstrip() + ("" if both or punct else " ") + ln.strip()   # (Japanese by a Latin word: a space)
        else:
            out.append(ln)
    return "\n".join(out) + "\n"


def gh_slug(title):
    """the anchor GitHub gives a heading: lower case, only letters, digits, spaces and hyphens, spaces as hyphens"""
    return re.sub(r"[^\w\- ]", "", title.strip().lower()).replace(" ", "-")


def anchors(md):
    """links to the numbered sections as GitHub writes them (#6-home-and-the-modes) -> base's ids (#s6), so one
    Markdown works on GitHub and on the site"""
    for n, t in re.findall(r"^## (\d+)\. (.+)$", md, re.M):
        md = md.replace(f"](#{gh_slug(f'{n}. {t}')})", f"](#s{n})")
    return md


ITEM = re.compile(r"^(\s*)(\d+\.|-) (.*)$")


def nested_lists(md):
    """a list base reads only flat, made here instead: one with a list inside (lines indented under an item, starting
    - or 1.), or with blank lines in it (items apart, or an item of several paragraphs: a blank line, then the next
    paragraph indented to the item's text), as GitHub reads them. A mark (NCLIST0..) holds its place in the Markdown.
    -> the Markdown, the lists' HTML"""
    from manual_html import inline
    lines, out, made, i = md.splitlines(), [], [], 0

    def next_text(j):                               # the next line with something on it
        while j < len(lines) and not lines[j].strip():
            j += 1
        return lines[j] if j < len(lines) else ""

    while i < len(lines):
        m = ITEM.match(lines[i])
        if not m or m.group(1):
            out.append(lines[i])
            i += 1
            continue
        ordered, block = m.group(2)[0].isdigit(), []
        while i < len(lines):
            ln = lines[i]
            top = ITEM.match(ln) and not ITEM.match(ln).group(1)
            if top and ITEM.match(ln).group(2)[0].isdigit() != ordered:
                break
            if top or (ln.startswith(" ") and ln.strip()):
                block.append(ln)
            elif not ln.strip():
                nxt = next_text(i)
                n = ITEM.match(nxt)
                if not (nxt.startswith(" ") or (n and not n.group(1) and n.group(2)[0].isdigit() == ordered)):
                    break
                if block and block[-1]:
                    block.append("")
            else:
                break
            i += 1
        if "" not in block and not any(ITEM.match(b) and ITEM.match(b).group(1) for b in block):
            out.extend(block)                       # flat and tight: base's own
            continue
        root = {"items": [], "ordered": ordered, "indent": 0, "start": None}
        stack, live, owner, gap = [root], [], None, False    # live: (text column, item) of the items still open
        for b in block:
            if not b:
                gap = True
                continue
            mm = ITEM.match(b)
            if not mm:
                col = len(b) - len(b.lstrip())
                if gap:                             # a new paragraph: of the open item whose text starts at or before it
                    owner = max((x for x in live if x[0] <= col), key=lambda x: x[0], default=live[-1])[1]
                    owner["body"].append(["p", b.strip()])
                else:                               # a wrapped line
                    owner["body"][-1][1] += " " + b.strip()
                gap = False
                continue
            gap = False
            d = len(mm.group(1))
            live = [x for x in live if x[0] <= d]
            while len(stack) > 1 and stack[-1]["indent"] > d:
                stack.pop()
            if d > stack[-1]["indent"] and owner is not None:
                sub = {"items": [], "ordered": mm.group(2)[0].isdigit(), "indent": d, "start": None}
                live[-1][1]["body"].append(["list", sub])
                stack.append(sub)
            lst = stack[-1]
            if lst["start"] is None and lst["ordered"]:
                lst["start"] = int(mm.group(2)[:-1])
            owner = {"body": [["p", mm.group(3)]]}
            lst["items"].append(owner)
            live.append((d + len(mm.group(2)) + 1, owner))

        def html_of(lst):
            tag = "ol" if lst["ordered"] else "ul"
            start = f' start="{lst["start"]}"' if lst["ordered"] and lst["start"] not in (None, 1) else ""
            return f"<{tag}{start}>" + "".join(f"<li>{item_html(it)}</li>" for it in lst["items"]) + f"</{tag}>"

        def item_html(it):
            paras = sum(1 for k, _ in it["body"] if k == "p")
            return "".join((inline(v) if paras == 1 else f"<p>{inline(v)}</p>") if k == "p" else html_of(v)
                           for k, v in it["body"])
        out += ["", f"NCLIST{len(made)}", ""]
        made.append(html_of(root))
    return "\n".join(out) + "\n", made


def put_lists(page, made):
    for k, h in enumerate(made):
        page = page.replace(f"<p>NCLIST{k}</p>", h, 1)
    return page


def render(md_text, dst, name, conf, home=False):
    with tempfile.TemporaryDirectory() as t:
        src = Path(t) / "page.md"
        src.write_text(md_text, encoding="utf-8")
        args = [sys.executable, str(BASE / "tools" / "manual_html.py"), str(src), str(dst), "--name", name,
                "--repo", conf.get("repo", ""), "--tagline", conf.get("tagline", "")]
        subprocess.run(args + (["--home"] if home else []), check=True, capture_output=True)
    return dst.read_text(encoding="utf-8")


def subsections(page):
    """### 5.1 MAIN: base gives every 5.x the section's id (s5); each its own (s5-1). A heading with no letters of
    a..z (### 世界) gets none from base: each its own (h1, h2..)"""
    page = re.sub(r'<h3 id="s\d+">(\d+)\.(\d+)', r'<h3 id="s\1-\2">\1.\2', page)
    n = iter(range(1, 1000))
    return re.sub(r'<(h[23]) id="">', lambda m: f'<{m.group(1)} id="h{next(n)}">', page)


def sub_links(page):
    """links to a subsection as GitHub writes them (#the-five-hours, #時間帯) -> its id here (base's, or subsections')"""
    for hid, text in re.findall(r'<h3 id="([^"]+)">([^<]+)</h3>', page):
        slug = gh_slug(text)
        if slug and slug != hid:
            page = page.replace(f'href="#{slug}"', f'href="#{hid}"')
    return page


def other_language(page, href, label, lang):
    """the [日本語](MANUAL.ja.md) line under the title -> a link at the end of the site's header"""
    page = re.sub(r'<p class="lede"><a href="MANUAL(\.ja)?\.md">[^<]*</a></p>\n', "", page)
    page = re.sub(r"(<h1>[^<]*</h1>\n)<p>", r'\1<p class="lede">', page, count=1)    # the first words: the lede
    return page.replace("</nav></header>", f'<a href="{href}" lang="{lang}" hreflang="{lang}">{label}</a></nav></header>', 1)


WIDE = "ＮＵＬＬ　ＣＨＡＮＮＥＬ"                 # (as the screen's title: tools/gen_jp.py's TITLE)


def wide_title(html, name):
    """the name in a page's big heading (<h1>) full-width, as the FM-1's screen shows it; read out as the name
    (titles, links, the mirror's port search and the rest keep the name as typed)"""
    if name != "NULL CHANNEL":
        return html
    span = f'<span class="nc-wide" aria-hidden="true">{WIDE}</span><span class="nc-sr">{name}</span>'
    return re.sub(r"<h1>([^<]*)</h1>", lambda m: "<h1>" + m.group(1).replace(name, span) + "</h1>"
                  if name in m.group(1) else m.group(0), html, count=1)


def describe(page, md):
    """a front page's description (search results, a shared link's card): its first two sentences, in its language
    (base writes one line for every page: "NAME, TAGLINE for NAME, a firmware ..." on a front page)"""
    first = next((b.strip() for b in md.split("\n\n") if b.strip() and b.strip()[0] not in "#!<|"), "")
    if not first:
        return page
    if re.search(r"[。]", first):
        said = "".join(s + "。" for s in first.split("。")[:2] if s)
    else:
        said = " ".join(re.split(r"(?<=[.!?])\s+", first)[:2])
    said = said.replace("&", "&amp;").replace('"', "&quot;").replace("<", "&lt;")
    return re.sub(r'<meta name="description" content="[^"]*">', f'<meta name="description" content="{said}">', page, count=1)


def main(site, version="preview", pkg=None):
    site = Path(site)
    conf = read_conf(APP / "fm1.toml")
    pkg = pkg or conf.get("name", APP.name).lower() + ".fwsc"
    en = (APP / "docs" / "MANUAL.md").read_text(encoding="utf-8")
    name = re.search(r"^# (.+)$", en, re.M).group(1).strip()          # NULL CHANNEL
    (site / "manual" / "ja").mkdir(parents=True, exist_ok=True)

    landing_md = APP / "site" / "landing.md"
    landing = landing_md.read_text(encoding="utf-8") if landing_md.exists() else None
    landing_ja = APP / "site" / "landing.ja.md"
    if landing is not None:
        landing = landing.replace("{{VERSION}}", version).replace("{{PKG}}", pkg)
        landing = re.sub(r"^# .+$", f"# {name}", landing, count=1, flags=re.M)
        page = describe(wide_title(render(landing, site / "index.html", name, conf, home=True), name), landing)
    if landing is not None and landing_ja.exists():                    # the front page in Japanese, at ja/ (its own links written for there)
        page = page.replace("</nav></header>", '<a href="ja/" lang="ja" hreflang="ja">日本語</a></nav></header>', 1)
        (site / "index.html").write_text(page, encoding="utf-8")
        (site / "ja").mkdir(parents=True, exist_ok=True)
        ja = landing_ja.read_text(encoding="utf-8").replace("{{VERSION}}", version).replace("{{PKG}}", pkg)
        ja = re.sub(r"^# .+$", f"# {name}", ja, count=1, flags=re.M)
        page = describe(wide_title(render(join_cjk(ja), site / "ja" / "index.html", name, conf, home=True), name), ja)
        for a, b in JA_WORDS:
            page = page.replace(a, b)
        head, sep, rest = page.partition("</header>")   # the header's links: from ja/
        head = re.sub(r'href="(?!https?:|#|\.\./)([^"]*)"', lambda m: 'href="../' + ("" if m.group(1) == "./" else m.group(1)) + '"', head)
        head = head.replace('href="../manual/"', 'href="../manual/ja/"')
        head = head.replace('<a class="home" href="../"', '<a class="home" href="./"', 1)
        page = head.replace("</nav>", '<a href="../" lang="en" hreflang="en">English</a></nav>', 1) + sep + rest
        page = re.sub(r"<title>[^<]*</title>", f"<title>{name} · FM-1 のための深夜の放送</title>", page, count=1)
        (site / "ja" / "index.html").write_text(page, encoding="utf-8")
    if (APP / "site" / "img").is_dir():
        shutil.copytree(APP / "site" / "img", site / "img", dirs_exist_ok=True)

    en, lists = nested_lists(anchors(en))
    page = put_lists(render(en, site / "manual" / "index.html", name, conf), lists)
    page = other_language(sub_links(subsections(page)), "ja/", "日本語", "ja")
    (site / "manual" / "index.html").write_text(page, encoding="utf-8")
    shutil.copytree(APP / "docs" / "img", site / "manual" / "img", dirs_exist_ok=True)

    ja = (APP / "docs" / "MANUAL.ja.md").read_text(encoding="utf-8")
    ja = re.sub(r"^# .+$", f"# {name}", ja, count=1, flags=re.M)        # (the site's header comes with the name)
    ja = re.sub(r"^## 目次$", "## Contents", ja, count=1, flags=re.M)   # (base makes the contents of that one)
    ja, lists = nested_lists(anchors(ja))          # (before the lines are joined: a list's own lines kept)
    page = put_lists(render(join_cjk(ja), site / "manual" / "ja" / "index.html", name, conf), lists)
    for a, b in JA_WORDS:
        page = page.replace(a, b)
    page = re.sub(r"<title>Manual · ", "<title>マニュアル · ", page)
    page = page.replace('href="../', 'href="../../').replace('src="img/', 'src="../img/')
    page = page.replace('href="../../manual/" aria-current', 'href="./" aria-current')
    if landing_ja.exists():                    # (home: the Japanese front page)
        page = page.replace('<a class="home" href="../../"', '<a class="home" href="../../ja/"', 1)
    page = other_language(sub_links(subsections(page)), "../", "English", "en")
    (site / "manual" / "ja" / "index.html").write_text(page, encoding="utf-8")
    files = conf.get("name", APP.name)          # (NULLCHANNEL: the files' name, which base's own pages show)
    for sub in ("emu", "install", "mirror", "backup"):   # base's pages (the full site's): the name as the manuals write it
        f = site / sub / "index.html"
        if f.exists():
            f.write_text(wide_title(f.read_text(encoding="utf-8").replace(files, name), name), encoding="utf-8")
    print(f"pages: {site}: {'index.html, ' if landing is not None else ''}manual/index.html, manual/ja/index.html")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 4):
        sys.exit("usage: python3 app/site/pages.py SITE_DIR [VERSION PACKAGE_NAME]")
    main(*sys.argv[1:])
