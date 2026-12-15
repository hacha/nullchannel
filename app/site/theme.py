# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 hacha
# Puts NULL CHANNEL's colours (theme.css: the set's dark, its pink, its cyan and its green number) last in the <head>
# of every page of a site made by fm1-base's tools/make_site.py and app/site/pages.py, with its fonts, the tab's icon
# and the card a shared link shows; and on a page with contents, the contents again beside the text (shown on a wide window, the section in view marked).
#   python3 app/site/theme.py SITE_DIR          (as ./site.sh does)
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
MARK = "<!-- nullchannel theme -->"
FONTS = ('<link rel="preconnect" href="https://fonts.googleapis.com">\n'
         '<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>\n'
         '<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Barlow+Semi+Condensed:wght@500;600;700'
         '&family=IBM+Plex+Sans:wght@400;600&family=Noto+Sans+JP:wght@400;700&display=swap">\n')
# the tab's icon: the set's sun going down, cut by the lines of the screen, on the cyan horizon (drawn here, in the
# page itself: no file to find from each folder)
ICON = ("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'>"
        "<defs><linearGradient id='s' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='#ffc58f'/>"
        "<stop offset='1' stop-color='#ff9ad5'/></linearGradient></defs>"
        "<rect width='32' height='32' rx='6' fill='#14111d'/>"
        "<path d='M4 22a12 12 0 0 1 24 0z' fill='url(#s)'/>"
        "<rect x='4' y='14.6' width='24' height='1.5' fill='#14111d'/><rect x='4' y='18.2' width='24' height='1.8' fill='#14111d'/>"
        "<rect x='2' y='22' width='28' height='2.2' fill='#7ef0ff'/>"
        "<rect x='4' y='26.4' width='24' height='1.3' fill='#9a7ce0'/></svg>")
ICON_LINK = '<link rel="icon" href="data:image/svg+xml,' + ICON.replace("#", "%23") + '">\n'
HERE_JS = """<script>
(() => {  // the contents beside the text: the section in view
  const links = [...document.querySelectorAll('aside.toc a')];
  const heads = links.map(a => document.getElementById(a.hash.slice(1))).filter(Boolean);
  if (!heads.length) return;
  const mark = () => {
    let i = 0;
    heads.forEach((h, j) => { if (h.getBoundingClientRect().top < innerHeight * .3) i = j; });
    links.forEach((a, j) => a.classList.toggle('here', j === i));
  };
  addEventListener('scroll', mark, {passive: true}); mark();
})();
</script>
"""


def side_contents(html):
    """the contents (base's nav.contents in the text) copied into an <aside> beside <main>"""
    m = re.search(r'<nav class="contents" aria-label="([^"]+)"><h2 id="contents">([^<]+)</h2>(.*?)</nav>', html, re.S)
    if not m or '<div class="page">' not in html:
        return html
    items = re.sub(r'(<a href="#s(\d+)">)', r'\1<span class="n">\2</span>', m.group(3))
    aside = f'<aside class="toc" aria-label="{m.group(1)}"><h2>{m.group(2)}</h2>{items}</aside>\n'
    html = html.replace('<div class="page">', '<div class="page has-toc">', 1)
    html = html.replace('<main id="content"', aside + '<main id="content"', 1)
    return html.replace("</body>", HERE_JS + "</body>", 1)


def share(html, rel, conf):
    """a link to the page shown as a card where it is shared: its title, its description (else the firmware's), the
    start screen (for a page on the site's address, fm1.toml's site)"""
    site = conf.get("site")
    if not site or 'property="og:' in html:
        return ""
    title = re.search(r"<title>([^<]*)</title>", html)
    desc = re.search(r'<meta name="description" content="([^"]*)"', html)
    desc = desc.group(1) if desc else conf.get("description", "").replace("&", "&amp;").replace('"', "&quot;")
    url = site + (rel[:-len("index.html")] if rel.endswith("index.html") else rel)
    return ('<meta property="og:type" content="website">\n<meta property="og:site_name" content="NULL CHANNEL">\n'
            f'<meta property="og:title" content="{title.group(1) if title else "NULL CHANNEL"}">\n'
            f'<meta property="og:description" content="{desc}">\n<meta property="og:url" content="{url}">\n'
            f'<meta property="og:image" content="{site}manual/img/screen-start.png">\n'
            '<meta property="og:image:width" content="240">\n<meta property="og:image:height" content="240">\n'
            '<meta name="twitter:card" content="summary">\n')


def read_conf():
    """fm1.toml's site and description (one-line strings)"""
    text = (HERE.parent / "fm1.toml").read_text(encoding="utf-8")
    return {k: m.group(1) for k in ("site", "description")
            for m in [re.search(rf'^{k}\s*=\s*"([^"]*)"', text, re.M)] if m}


def main(site):
    css = (HERE / "theme.css").read_text(encoding="utf-8")
    conf = read_conf()
    for p in sorted(Path(site).rglob("*.html")):
        html = p.read_text(encoding="utf-8")
        if MARK in html:
            continue
        i = html.find("</head>")
        if i < 0:
            raise SystemExit(f"theme.py: {p}: no </head>")
        rel = p.relative_to(site).as_posix()
        icon = "" if 'rel="icon"' in html else ICON_LINK
        html = html[:i] + f"{MARK}\n{icon}{share(html, rel, conf)}{FONTS}<style>\n{css}</style>\n" + html[i:]
        p.write_text(side_contents(html), encoding="utf-8")
        print(f"theme: {p}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: python3 app/site/theme.py SITE_DIR")
    main(sys.argv[1])
