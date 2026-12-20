#!/usr/bin/env python3
"""Checks and styles Recharged's manual (docs/manual).

The manual is plain Markdown: README.md is its table of contents, and each
other .md file is one page. Nothing in the pages says how they look. This
tool gives them the launcher's look, the same for every page, each time it runs:

  manual.py check        checks the pages (also what the other two do first)
  manual.py site OUT     a website: one HTML file per page; published from
                           main (.github/workflows/manual.yml)
  manual.py wiki OUT     the pages of a GitHub wiki, with its sidebar; needs
                           rsvg-convert (librsvg) for the headings' pictures

What a page may use is kept small, so that it reads the same on GitHub, on
the website and in the wiki: one "# Title", a first paragraph that says what
the page is about, "## Subtitles", paragraphs, lists, tables, pictures on a line
of their own, and notes ("> [!TIP]").
"""

import argparse
import html
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PAGES = ROOT / "docs" / "manual"
FRONT_PAGE = ROOT / "README.md"
STYLE = Path(__file__).resolve().parent / "style.css"
FONT = ROOT / "assets" / "launcher" / "LiberationSans-Bold.ttf"
FONT_LICENSE = ROOT / "LICENSES" / "OFL-Liberation.txt"
REPOSITORY = "https://github.com/previouslevelgames/recharged"
BRANCH = "main"
# Where .github/workflows/manual.yml publishes `site`.
SITE = "https://previouslevelgames.github.io/recharged/"
WIKI = REPOSITORY + "/wiki"
WIKI_FILES = REPOSITORY.replace("github.com", "raw.githubusercontent.com/wiki")

# Short pages, short subtitles: a subtitle is a bar on one line. The pages that
# explain every option (options*.md) are for looking things up, and may be longer.
MAX_WORDS = 500
MAX_REFERENCE_WORDS = 1000
MAX_TITLE = 28
MAX_SUBTITLE = 28
MAX_IMAGE_BYTES = 400 * 1024
NOTES = {"NOTE": "Good to know", "TIP": "Tip", "IMPORTANT": "Important", "WARNING": "Careful"}

IMAGE = re.compile(r"!\[([^\]]*)\]\(([^)\s]+)\)")
LIST_ITEM = re.compile(r"( *)(-|\d+\.) +(.*)")
INLINE = re.compile(r"`(?P<code>[^`]+)`|\*\*(?P<bold>(?:[^*]|\*(?!\*))+)\*\*|\*(?P<italic>[^*]+)\*"
                    r"|\[(?P<text>(?:\*\*|[^\]])+)\]\((?P<target>[^)\s]+)\)")


@dataclass
class Block:
    kind: str  # heading, text, list, table, image, note
    text: str = ""
    level: int = 0
    target: str = ""
    items: list = field(default_factory=list)  # list: (text, nested list or None); table: rows
    blocks: list = field(default_factory=list)  # note


@dataclass
class Page:
    name: str
    title: str
    intro: str
    blocks: list


def plain(text):
    """A line's text without its Markdown."""
    def repl(match):
        groups = match.groupdict()
        return plain(groups["bold"] or groups["italic"] or groups["text"]) if not groups["code"] else groups["code"]
    return INLINE.sub(repl, text)


def slug(text):
    """GitHub's anchor of a heading."""
    return re.sub(r"[^\w\- ]", "", plain(text).lower()).replace(" ", "-")


def parse_list(lines, where, problems):
    """A list and, in an item, one nested list; wrapped lines belong to their item."""
    items, ordered, indent = [], None, None
    nested = []

    def close_nested():
        nonlocal nested
        if nested:
            text, _ = items[-1]
            items[-1] = (text, parse_list(nested, where, problems))
            nested = []

    for line in lines:
        match = LIST_ITEM.fullmatch(line)
        if match and (indent is None or len(match[1]) <= indent):
            close_nested()
            indent = len(match[1]) if indent is None else indent
            ordered = match[2] != "-" if ordered is None else ordered
            if ordered != (match[2] != "-"):
                problems.append(f"{where}: one list mixes numbers and dashes: {line.strip()}")
            if ordered and int(match[2][:-1]) != len(items) + 1:
                problems.append(f"{where}: a list's numbers don't count up: {line.strip()}")
            items.append((match[3].strip(), None))
        elif match or nested:
            nested.append(line)
        else:
            text, inner = items[-1]
            items[-1] = (f"{text} {line.strip()}", inner)
    close_nested()
    return Block("list", level=1 if ordered else 0, items=items)


def parse(text, where, problems):
    blocks = []
    for chunk in re.split(r"\n(?:[ \t]*\n)+", text.strip("\n")):
        lines = chunk.split("\n")
        first = lines[0]
        if re.search(r"<[A-Za-z/!]", INLINE.sub("", chunk)):
            problems.append(f"{where}: HTML in a page (the look comes from tools/manual): {first[:60]}")
        if match := re.fullmatch(r"(#+) +(.+)", first):
            if len(lines) > 1:
                problems.append(f"{where}: an empty line belongs after the heading {first!r}")
            if len(match[1]) > 2:
                problems.append(f"{where}: only # and ## headings: {first!r}")
            blocks.append(Block("heading", match[2].strip(), min(len(match[1]), 2)))
        elif match := IMAGE.fullmatch(chunk.strip()):
            blocks.append(Block("image", match[1], target=match[2]))
        elif IMAGE.search(chunk):
            problems.append(f"{where}: a picture needs a line of its own: {first[:60]}")
        elif first.startswith(">"):
            match = re.fullmatch(r"> \[!([A-Z]+)\]", first)
            if not match or match[1] not in NOTES:
                problems.append(f"{where}: a note starts with one of {', '.join(f'> [!{n}]' for n in NOTES)}: {first}")
                continue
            body = "\n".join(re.sub(r"^> ?", "", line) for line in lines[1:])
            blocks.append(Block("note", match[1], blocks=parse(body, where, problems)))
        elif first.startswith("|"):
            rows = [[cell.strip() for cell in line.strip().strip("|").split("|")] for line in lines]
            if len(rows) < 3 or any(len(row) != len(rows[0]) for row in rows) \
                    or any(not re.fullmatch(r":?-+:?", cell) for cell in rows[1]):
                problems.append(f"{where}: not a table (header, dashes, rows of as many cells): {first[:60]}")
                continue
            blocks.append(Block("table", items=[rows[0]] + rows[2:]))
        elif LIST_ITEM.fullmatch(first):
            blocks.append(parse_list(lines, where, problems))
        elif re.match(r"( {4}|\t|```|~~~|\* |\+ |=+$|-{3,}$)", first):
            problems.append(f"{where}: pages don't use this Markdown: {first[:60]}")
        else:
            blocks.append(Block("text", " ".join(line.strip() for line in lines)))
    return blocks


def texts(blocks):
    """Every line of text with Markdown in it."""
    for block in blocks:
        if block.kind in ("text", "heading"):
            yield block.text
        elif block.kind == "list":
            for text, nested in block.items:
                yield text
                if nested:
                    yield from texts([nested])
        elif block.kind == "table":
            for row in block.items:
                yield from row
        elif block.kind == "note":
            yield from texts(block.blocks)


def images(blocks):
    return [block for block in blocks if block.kind == "image"]


def links(page):
    for text in texts(page.blocks):
        yield from links_of(text)


def links_of(text):
    for match in INLINE.finditer(text):
        if match["target"]:
            yield match["target"]
        elif match["bold"] or match["italic"]:
            yield from links_of(match["bold"] or match["italic"])


def anchors(path):
    """The anchors of a Markdown file's headings."""
    text = re.sub(r"^```.*?^```", "", path.read_text(encoding="utf-8"), flags=re.M | re.S)
    return {slug(match[1]) for match in re.finditer(r"^#+ +(.+?) *$", text, re.M)}


class Manual:
    """The pages in the order of README.md, and what is wrong with them."""

    def __init__(self, folder):
        self.folder = folder
        self.problems = []
        self.pages = {}
        for path in sorted(folder.glob("*.md")):
            self.read(path)
        self.index = self.pages.get("README")
        self.sections = []  # (title, [(page name, summary)]): README.md's lists of pages
        if self.index:
            self.read_sections()
        else:
            self.problems.append(f"{folder}: no README.md, the table of contents")
        self.check()

    def read(self, path):
        where = path.name
        blocks = parse(path.read_text(encoding="utf-8"), where, self.problems)
        title = blocks[0].text if blocks and blocks[0].kind == "heading" and blocks[0].level == 1 else ""
        if not title or any(b.kind == "heading" and b.level == 1 for b in blocks[1:]):
            self.problems.append(f"{where}: a page has one # Title, its first line")
        intro = blocks[1].text if len(blocks) > 1 and blocks[1].kind == "text" else ""
        if not intro:
            self.problems.append(f"{where}: the first paragraph says what the page is about")
        self.pages[path.stem] = Page(path.stem, title or path.stem, intro, blocks[2:] if intro else blocks[1:])

    def read_sections(self):
        title = None
        for block in self.index.blocks:
            if block.kind == "heading":
                title = block.text
            elif block.kind == "list" and block.level:
                entries = []
                for text, _ in block.items:
                    match = re.fullmatch(r"\[([^\]]+)\]\(([\w-]+)\.md\): (.+)", text)
                    if not match:
                        self.problems.append(f"README.md: not '[Title](page.md): what it is about': {text}")
                        continue
                    page = self.pages.get(match[2])
                    if page and page.title != match[1]:
                        self.problems.append(f"README.md: {match[2]}.md is called {page.title!r}, not {match[1]!r}")
                    entries.append((match[2], match[3]))
                self.sections.append((title, entries))

    def order(self):
        return [self.pages[name] for _, entries in self.sections for name, _ in entries if name in self.pages]

    def check(self):
        listed = [name for _, entries in self.sections for name, _ in entries]
        for name in self.pages:
            if name != "README" and listed.count(name) != 1:
                self.problems.append(f"{name}.md: README.md lists it {listed.count(name)} times, not once")
        used = set()
        for page in self.pages.values():
            self.check_page(page, used)
        for path in sorted((self.folder / "images").glob("*")):
            if path.name not in used:
                self.problems.append(f"images/{path.name}: no page shows it")
        # The project's README leads to single pages.
        front = FRONT_PAGE.read_text(encoding="utf-8")
        for name, anchor in re.findall(rf"\]\({re.escape(SITE)}([^)#]*)#?([^)]*)\)", front):
            page = self.folder / (re.sub(r"\.html$", ".md", name) if name else "README.md")
            if page.suffix != ".md" or not page.is_file() or anchor and anchor not in anchors(page):
                self.problems.append(f"{name}: the project's README.md leads to a page or heading that isn't there")

    def check_page(self, page, used):
        where = f"{page.name}.md"
        words = sum(len(plain(text).split()) for text in texts(page.blocks))
        most = MAX_REFERENCE_WORDS if page.name.startswith("options") else MAX_WORDS
        if words > most:
            self.problems.append(f"{where}: {words} words, more than {most}: split the page or say it shorter")
        if len(page.title) > MAX_TITLE:
            self.problems.append(f"{where}: the title is longer than {MAX_TITLE} letters")
        if re.search(r'[\\/:*?"<>|]', page.title):
            self.problems.append(f"{where}: a wiki page can't have this title: {page.title!r}")
        subtitles = [block.text for block in page.blocks if block.kind == "heading"]
        for text in subtitles:
            if len(plain(text)) > MAX_SUBTITLE or plain(text) != text:
                self.problems.append(f"{where}: a subtitle is plain text of at most {MAX_SUBTITLE} letters: {text!r}")
            if subtitles.count(text) > 1:
                self.problems.append(f"{where}: two subtitles are called {text!r}")
        for block in images(page.blocks):
            used.add(Path(block.target).name)
            path = self.folder / block.target
            if not re.fullmatch(r"images/[a-z0-9-]+\.(jpg|png)", block.target) or not path.is_file():
                self.problems.append(f"{where}: no such picture (images/name.jpg or .png): {block.target}")
            elif path.stat().st_size > MAX_IMAGE_BYTES:
                self.problems.append(f"{where}: {block.target} is larger than {MAX_IMAGE_BYTES // 1024} KB")
            if len(block.text) < 10:
                self.problems.append(f"{where}: say what {block.target} shows: ![here](...)")
        for target in [*links(page), *links_of(page.intro)]:
            self.check_link(page, target)

    def check_link(self, page, target):
        if re.match(r"https://", target):
            return
        name, _, anchor = target.partition("#")
        path = (self.folder / name).resolve() if name else self.folder / f"{page.name}.md"
        if not path.is_file() or path.suffix != ".md" or not path.is_relative_to(ROOT):
            self.problems.append(f"{page.name}.md: no such page: {target}")
        elif anchor and anchor not in anchors(path):
            self.problems.append(f"{page.name}.md: no such heading: {target}")


def outside(target):
    """A link to one of the repository's other documents, on GitHub."""
    name, _, anchor = target.partition("#")
    path = (PAGES / name).resolve().relative_to(ROOT).as_posix()
    return f"{REPOSITORY}/blob/{BRANCH}/{path}" + (f"#{anchor}" if anchor else "")


# --- The website -------------------------------------------------------------

def site_href(target):
    if target.startswith("https://"):
        return target
    name, _, anchor = target.partition("#")
    if "/" in name:
        return outside(target)
    file = "" if not name else "index.html" if name == "README.md" else name.replace(".md", ".html")
    return file + (f"#{anchor}" if anchor else "")


def inline(text):
    out, at = [], 0
    for match in INLINE.finditer(text):
        out.append(html.escape(text[at:match.start()], quote=False))
        at = match.end()
        if match["code"]:
            out.append(f"<kbd>{html.escape(match['code'])}</kbd>")
        elif match["bold"]:
            out.append(f"<strong>{inline(match['bold'])}</strong>")
        elif match["italic"]:
            out.append(f"<em>{inline(match['italic'])}</em>")
        else:
            out.append(f'<a href="{html.escape(site_href(match["target"]))}">{inline(match["text"])}</a>')
    out.append(html.escape(text[at:], quote=False))
    return "".join(out)


def html_list(block):
    tag = "ol" if block.level else "ul"
    items = "".join(f"<li><div>{inline(text)}{html_list(nested) if nested else ''}</div></li>"
                    for text, nested in block.items)
    return f"<{tag}>{items}</{tag}>"


def html_block(block):
    if block.kind == "text":
        return f"<p>{inline(block.text)}</p>"
    if block.kind == "list":
        return html_list(block)
    if block.kind == "image":
        target, alt = html.escape(block.target), html.escape(block.text)
        return (f'<figure><a href="{target}"><img src="{target}" alt="{alt}" loading="lazy"></a></figure>')
    if block.kind == "table":
        head = "".join(f"<th>{inline(cell)}</th>" for cell in block.items[0])
        rows = "".join("<tr>" + "".join(f"<td>{inline(cell)}</td>" for cell in row) + "</tr>"
                       for row in block.items[1:])
        return f'<div class="table"><table><thead><tr>{head}</tr></thead><tbody>{rows}</tbody></table></div>'
    if block.kind == "note":
        body = "".join(html_block(inner) for inner in block.blocks)
        return f'<aside class="{block.text.lower()}"><b>{NOTES[block.text]}</b>{body}</aside>'
    raise ValueError(block.kind)


def html_cards(page):
    """A card for each subtitle, as on the launcher's pages; what comes before the first has its own."""
    cards, title, body = [], None, []

    def close():
        if title or body:
            heading = f'<h2 id="{slug(title)}"><span>{html.escape(title)}</span></h2>' if title else ""
            cards.append(f'<section class="card">{heading}{"".join(body)}</section>')

    for block in page.blocks:
        if block.kind == "heading":
            close()
            title, body = block.text, []
        else:
            body.append(html_block(block))
    close()
    return "".join(cards)


def html_contents(manual):
    """The start page: its picture, and the pages by section."""
    out, sections = [], iter(manual.sections)
    blocks = manual.index.blocks
    for at, block in enumerate(blocks):
        if block.kind == "heading":
            follows = blocks[at + 1] if at + 1 < len(blocks) else None
            if follows and follows.kind == "list" and follows.level:
                title, entries = next(sections)
                tiles = "".join(
                    f'<a class="tile" href="{name}.html"><b>{number}</b><span><strong>'
                    f'{html.escape(manual.pages[name].title)}</strong>{inline(summary)}</span></a>'
                    for number, (name, summary) in enumerate(entries, 1))
                out.append(f'<section class="card"><h2 id="{slug(title)}"><span>{html.escape(title)}</span></h2>'
                           f'<div class="tiles">{tiles}</div></section>')
            else:
                rest = []
                for inner in blocks[at + 1:]:
                    if inner.kind == "heading":
                        break
                    rest.append(html_block(inner))
                out.append(f'<section class="card"><h2 id="{slug(block.text)}"><span>{html.escape(block.text)}'
                           f'</span></h2>{"".join(rest)}</section>')
        elif block.kind == "image" and at == 0:
            out.append(f'<section class="card hero">{html_block(block)}</section>')
    return "".join(out)


def html_page(manual, page):
    nav = []
    for title, entries in manual.sections:
        items = "".join(
            f'<a href="{name}.html"{" aria-current=page" if name == page.name else ""}>'
            f"{html.escape(manual.pages[name].title)}</a>" for name, _ in entries)
        nav.append(f"<h3><span>{html.escape(title)}</span></h3>{items}")
    start = page is manual.index
    order = [manual.index, *manual.order()]
    at = order.index(page)
    steps = []
    if at > 0:
        steps.append(f'<a class="button back" href="{site_href(order[at - 1].name + ".md")}"><span>'
                     f"{html.escape(order[at - 1].title if at > 1 else 'Contents')}</span></a>")
    if at + 1 < len(order):
        steps.append(f'<a class="button next" href="{order[at + 1].name}.html"><span>'
                     f"{html.escape(order[at + 1].title)}</span></a>")
    body = html_contents(manual) if start else html_cards(page)
    title = page.title if start else f"{page.title} - {manual.index.title}"
    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{html.escape(title)}</title>
<meta name="description" content="{html.escape(plain(page.intro))}">
<link rel="stylesheet" href="style.css">
</head>
<body>
<header class="sidebar">
<a class="logo" href="index.html"><small><span>Manual</span></small><b>Recharged</b><i>Mario Strikers Charged</i></a>
<input type="checkbox" id="menu" aria-label="Show the contents"><label for="menu"><span>Contents</span></label>
<nav aria-label="Contents">{"".join(nav)}</nav>
</header>
<main>
<div class="title"><h1>{html.escape(page.title)}</h1><p>{inline(page.intro)}</p></div>
{body}
<div class="steps">{"".join(steps)}</div>
<footer>Recharged is an unofficial project, not affiliated with Nintendo or Next Level Games.
<a href="{REPOSITORY}">Recharged on GitHub</a></footer>
</main>
</body>
</html>
"""


def write_site(manual, out):
    for page in manual.pages.values():
        name = "index" if page is manual.index else page.name
        (out / f"{name}.html").write_text(html_page(manual, page), encoding="utf-8")
    shutil.copyfile(STYLE, out / "style.css")
    for file in (FONT, FONT_LICENSE):
        shutil.copyfile(file, out / file.name)
    shutil.copytree(manual.folder / "images", out / "images")


# --- The wiki ----------------------------------------------------------------

def advances(font):
    """Each character's width, as a part of the font size."""
    data = font.read_bytes()
    tables = {}
    for at in range(12, 12 + 16 * struct.unpack(">H", data[4:6])[0], 16):
        tag, _, offset, _ = struct.unpack(">4sIII", data[at:at + 16])
        tables[tag.decode()] = offset
    units = struct.unpack(">H", data[tables["head"] + 18:tables["head"] + 20])[0]
    count = struct.unpack(">H", data[tables["hhea"] + 34:tables["hhea"] + 36])[0]
    widths = [struct.unpack(">H", data[tables["hmtx"] + 4 * i:tables["hmtx"] + 4 * i + 2])[0] for i in range(count)]
    cmap = tables["cmap"]
    for i in range(struct.unpack(">H", data[cmap + 2:cmap + 4])[0]):
        offset = cmap + struct.unpack(">I", data[cmap + 8 + 8 * i:cmap + 12 + 8 * i])[0]
        if struct.unpack(">H", data[offset:offset + 2])[0] == 4:
            break
    else:
        raise ValueError(f"{font}: no character map this tool reads")
    segments = struct.unpack(">H", data[offset + 6:offset + 8])[0] // 2
    words = struct.unpack(f">{4 * segments + 1}H", data[offset + 14:offset + 16 + 8 * segments])
    ends, starts = words[:segments], words[segments + 1:2 * segments + 1]
    deltas, ranges = words[2 * segments + 1:3 * segments + 1], words[3 * segments + 1:]
    base = offset + 16 + 6 * segments

    def width(character):
        code = ord(character)
        for i in range(segments):
            if starts[i] <= code <= ends[i]:
                glyph = code
                if ranges[i]:
                    place = base + 2 * i + ranges[i] + 2 * (code - starts[i])
                    glyph = struct.unpack(">H", data[place:place + 2])[0]
                glyph = (glyph + deltas[i]) & 0xFFFF
                return widths[min(glyph, count - 1)] / units
        raise ValueError(f"{font}: no {character!r}")
    return width


BAR_HEIGHT = 40


def bar_svg(text, width_of):
    """A subtitle as one of the launcher's bars: leaning by a quarter of its height, with a hard shadow."""
    size, spacing, height, shadow = 19, 0.7, BAR_HEIGHT, 4
    caps = text.upper()
    lean = height / 4
    length = sum(width_of(c) + spacing / size for c in caps) * size
    width = lean + 14 + length + 16 + lean

    def box(dx, dy, color):
        points = f"{lean + dx},{dy} {width + dx},{dy} {width - lean + dx},{height + dy} {dx},{height + dy}"
        return f'<polygon points="{points}" fill="{color}"/>'
    label = html.escape(caps)
    font = f'font-family="Liberation Sans" font-weight="bold" font-size="{size}" letter-spacing="{spacing}"'
    baseline = height / 2 + size * 0.36
    place = f'transform="translate({lean + 14},{baseline}) skewX(-12)" {font}'
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width + shadow:.0f}" height="{height + shadow}">'
            f'{box(shadow, shadow, "#000000")}{box(0, 0, "#F09C00")}'
            f'<text {place} x="1.5" y="1.5" fill="#000000" stroke="#000000" stroke-width="2.4" '
            f'stroke-linejoin="round">{label}</text><text {place} fill="#FFFFFF">{label}</text></svg>')


def write_bars(headings, out):
    """The headings' pictures, drawn with the launcher's own font whatever fonts the computer has."""
    if not shutil.which("rsvg-convert"):
        raise SystemExit("manual.py wiki needs rsvg-convert (librsvg) to draw the headings")
    width_of = advances(FONT)
    out.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as scratch:
        config = Path(scratch) / "fonts.conf"
        config.write_text(f"<fontconfig><dir>{html.escape(str(FONT.parent))}</dir>"
                          f"<cachedir>{scratch}/cache</cachedir></fontconfig>", encoding="utf-8")
        for name, text in headings.items():
            subprocess.run(["rsvg-convert", "--zoom=2", "--format=png", f"--output={out / name}.png"],
                           input=bar_svg(text, width_of).encode(), check=True,
                           env={**os.environ, "FONTCONFIG_FILE": str(config)})


def wiki_name(page):
    return "Home" if page.name == "README" else page.title.replace(" ", "-")


def wiki_target(manual, page, target):
    if target.startswith("https://"):
        return target
    name, _, anchor = target.partition("#")
    if "/" in name:
        return outside(target)
    other = manual.pages[Path(name).stem] if name else page
    return f"{WIKI}/{wiki_name(other)}" + (f"#{anchor}" if anchor else "")


def wiki_page(manual, page, headings):
    """The page's Markdown with GitHub's own addresses, and its subtitles as pictures."""
    text = (manual.folder / f"{page.name}.md").read_text(encoding="utf-8")
    # A wiki page shows its name as the title.
    text = re.sub(r"\A# .+\n+", "", text)

    def heading(match):
        title = match[1]
        anchor = slug(title)
        picture = re.sub(r"[^a-z0-9-]", "", anchor)
        if headings.setdefault(picture, title) != title:
            raise SystemExit(f"two subtitles share the picture {picture}.png: {title!r}, {headings[picture]!r}")
        return (f'<a name="{anchor}"></a>\n\n## <a href="#{anchor}"><img src="{WIKI_FILES}/images/headings/{picture}'
                f'.png" alt="{html.escape(title)}" height="{BAR_HEIGHT + 4}"></a>')
    text = re.sub(r"^## +(.+?) *$", heading, text, flags=re.M)
    text = IMAGE.sub(lambda m: f"![{m[1]}]({WIKI_FILES}/{m[2]})", text)
    text = re.sub(r"(?<!\!)(\[(?:[^\]\[]|\[[^\]]*\])+\])\((?!https://)([^)\s]+)\)",
                  lambda m: f"{m[1]}({wiki_target(manual, page, m[2])})", text)
    order = manual.order()
    if page in order and order.index(page) + 1 < len(order):
        following = order[order.index(page) + 1]
        text += f"\n**Next:** [{following.title}]({WIKI}/{wiki_name(following)})\n"
    return text


def write_wiki(manual, out):
    headings = {}
    for page in manual.pages.values():
        (out / f"{wiki_name(page)}.md").write_text(wiki_page(manual, page, headings), encoding="utf-8")
    sidebar = [f"### [{manual.index.title}]({WIKI})"]
    for title, entries in manual.sections:
        sidebar.append(f"**{title.upper()}**\n\n" + "\n".join(
            f"- [{manual.pages[name].title}]({WIKI}/{wiki_name(manual.pages[name])})" for name, _ in entries))
    (out / "_Sidebar.md").write_text("\n\n".join(sidebar) + "\n", encoding="utf-8")
    (out / "_Footer.md").write_text(
        f"These pages are made from [docs/manual]({REPOSITORY}/tree/{BRANCH}/docs/manual): "
        "changes made here are overwritten.\n", encoding="utf-8")
    shutil.copytree(manual.folder / "images", out / "images")
    write_bars(headings, out / "images" / "headings")


def output_folder(path):
    """An empty folder at `path`: one this tool made before and a clone of the wiki are cleared, another is
    left alone."""
    mark = path / ".recharged-manual"
    if path.exists():
        config = path / ".git" / "config"
        wiki = config.is_file() and WIKI.replace("/wiki", ".wiki.git") in config.read_text(encoding="utf-8")
        if not path.is_dir() or (any(path.iterdir()) and not mark.is_file() and not wiki):
            raise SystemExit(f"{path} holds something else: choose an empty or a new folder")
        for entry in path.iterdir():
            if entry.name == ".git":
                continue  # a clone of the wiki
            shutil.rmtree(entry) if entry.is_dir() and not entry.is_symlink() else entry.unlink()
    path.mkdir(parents=True, exist_ok=True)
    mark.write_text("Made by tools/manual/manual.py; cleared when it runs again.\n", encoding="utf-8")
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("check", help="check the pages")
    commands.add_parser("site", help="make the website").add_argument("out", type=Path)
    commands.add_parser("wiki", help="make the GitHub wiki's pages").add_argument("out", type=Path)
    arguments = parser.parse_args()

    manual = Manual(PAGES)
    for problem in manual.problems:
        print(f"docs/manual/{problem}", file=sys.stderr)
    if manual.problems:
        return 1
    if arguments.command == "site":
        write_site(manual, output_folder(arguments.out))
    elif arguments.command == "wiki":
        write_wiki(manual, output_folder(arguments.out))
    print(f"{len(manual.pages)} pages, {len(list((PAGES / 'images').glob('*')))} pictures"
          + (f": {arguments.out}" if arguments.command != "check" else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
