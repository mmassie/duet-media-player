#!/usr/bin/env python3
"""Makes the encrypted "your day" page that Duet's Today shows first.

  python3 tools/publish-today.py brief.html --key duet-key.txt --out public/today.bin
  python3 tools/publish-today.py day.txt    --key 5f3a...      --out public/today.bin

The input is a Morning Brief page (.html) or a plain text file in the format described
in docs/today.md. --key is Duet's public key: the file it wrote to /today/duet-key.txt,
or the 64 characters themselves. That key can only lock, so it isn't a secret.

Put the result anywhere Duet can download it and add the address to /today/setup.txt.
Needs: pip install cryptography
"""
import argparse
import datetime
import math
import os
import re
import sys
from html.parser import HTMLParser
from pathlib import Path

ART_W, ART_H = 536, 120          # the drawing's box on Duet's front page
MAX_BYTES = 60_000


# ---------- reading a Morning Brief ----------
class Node:
    def __init__(self, tag, attrs, parent):
        self.tag, self.attrs, self.parent, self.kids = tag, dict(attrs), parent, []

    def text(self):
        return re.sub(r"\s+", " ", "".join(k if isinstance(k, str) else k.text() for k in self.kids)).strip()

    def find(self, test):
        for k in self.kids:
            if isinstance(k, Node):
                if test(k):
                    yield k
                yield from k.find(test)

    def cls(self):
        return (self.attrs.get("class") or "").split()


class Tree(HTMLParser):
    VOID = {"meta", "link", "br", "img", "hr", "input", "source", "wbr"}

    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.root = self.at = Node("root", [], None)

    def handle_starttag(self, tag, attrs):
        n = Node(tag, attrs, self.at)
        self.at.kids.append(n)
        if tag not in self.VOID:
            self.at = n

    def handle_startendtag(self, tag, attrs):
        self.at.kids.append(Node(tag, attrs, self.at))

    def handle_endtag(self, tag):
        n = self.at
        while n and n.tag != tag:
            n = n.parent
        if n and n.parent:
            self.at = n.parent

    def handle_data(self, data):
        if self.at.tag not in ("style", "script"):
            self.at.kids.append(data)


def tag(name):
    return lambda n: n.tag == name


def from_brief(html):
    t = Tree()
    t.feed(html)
    out = []
    h1 = next(t.root.find(tag("h1")), None)
    if not h1:
        sys.exit("No headline (<h1>) in this page: is it a Morning Brief?")
    head = next(t.root.find(lambda n: "d" in n.cls()), None)
    m = re.search(r"([A-Z][a-z]+) (\d{1,2}),? (\d{4})", head.text() if head else "") or re.search(r"([A-Z][a-z]+) (\d{1,2}), (\d{4})", html)
    if not m:
        sys.exit("Couldn't find the date in this page; add --date YYYY-MM-DD.")
    out.append("date: " + datetime.datetime.strptime(" ".join(m.groups()), "%B %d %Y").strftime("%Y-%m-%d"))
    out.append("headline: " + h1.text())
    for acts in t.root.find(lambda n: "acts" in n.cls()):
        for d in acts.find(tag("div")):
            b, p = next(d.find(tag("b")), None), next(d.find(tag("p")), None)
            if b and p:
                out.append(f"when: {b.text()} | {p.text()}")
    svg = next(t.root.find(tag("svg")), None)
    if svg:
        out += ["art: " + " ".join(f"{x},{y}" for x, y in line) for line in art(svg)]
    for s in t.root.find(tag("section")):
        h2 = next(s.find(tag("h2")), None)
        if not h2:
            continue
        out.append("# " + h2.text())
        for li in s.find(tag("li")):
            title = next(li.find(lambda n: "t" in n.cls()), None) or next(li.find(tag("b")), None)
            if title:
                out.append("## " + title.text())
            out += [p.text() for p in li.find(tag("p"))]
        out += [("" if p.text().startswith("+") else "+ ") + p.text()
                for p in s.find(lambda n: n.tag == "p" and n.parent is s)]
    return "\n".join(out) + "\n"


# ---------- the drawing: SVG strokes -> short straight lines ----------
def path_lines(d):
    tokens = re.findall(r"[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?", d)
    lines, line = [], []
    x = y = sx = sy = 0.0
    px = py = None                 # last control point, for S and T
    i, cmd, last = 0, "", ""

    def num():
        nonlocal i
        i += 1
        return float(tokens[i - 1])

    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
            if cmd in "Zz":
                line.append((sx, sy))
                x, y, last = sx, sy, "Z"
                continue
        rel, c = cmd.islower(), cmd.upper()
        ox, oy = (x, y) if rel else (0.0, 0.0)
        if c == "M":
            if line:
                lines.append(line)
            x, y = ox + num(), oy + num()
            sx, sy, line = x, y, [(x, y)]
            cmd = "l" if rel else "L"
        elif c in "LHV":
            if c == "L":
                x, y = ox + num(), oy + num()
            elif c == "H":
                x = ox + num()
            else:
                y = oy + num()
            line.append((x, y))
        elif c in "CSQT":
            if c in "ST":
                near = last in ("CS" if c == "S" else "QT")
                a = (2 * x - px, 2 * y - py) if near and px is not None else (x, y)
            else:
                a = (ox + num(), oy + num())
            pts = [(x, y), a]
            for _ in range({"C": 2, "S": 2, "Q": 1, "T": 1}[c]):
                pts.append((ox + num(), oy + num()))
            n = max(3, min(24, int(sum(math.dist(p, q) for p, q in zip(pts, pts[1:])) / 9)))
            for k in range(1, n + 1):
                t, q = k / n, pts
                while len(q) > 1:
                    q = [((1 - t) * u[0] + t * v[0], (1 - t) * u[1] + t * v[1]) for u, v in zip(q, q[1:])]
                line.append(q[0])
            px, py = pts[-2]
            x, y = pts[-1]
        elif c == "A":             # rare in these drawings: a straight line will do
            for _ in range(5):
                num()
            x, y = ox + num(), oy + num()
            line.append((x, y))
        else:
            break
        last = c
    if line:
        lines.append(line)
    return lines


def art(svg):
    box = [float(v) for v in re.split(r"[ ,]+", svg.attrs.get("viewbox") or "0 0 840 170")]
    lines = []
    f = lambda n, k: float(re.sub(r"[^\d.eE+-]", "", n.attrs.get(k) or "0") or 0)
    for n in svg.find(lambda n: True):
        if n.tag == "path":
            lines += path_lines(n.attrs.get("d") or "")
        elif n.tag == "line":
            lines.append([(f(n, "x1"), f(n, "y1")), (f(n, "x2"), f(n, "y2"))])
        elif n.tag in ("circle", "ellipse"):
            rx, ry = (f(n, "r"),) * 2 if n.tag == "circle" else (f(n, "rx"), f(n, "ry"))
            lines.append([(f(n, "cx") + rx * math.cos(a * math.pi / 10), f(n, "cy") + ry * math.sin(a * math.pi / 10)) for a in range(21)])
        elif n.tag in ("polyline", "polygon"):
            v = [float(q) for q in re.findall(r"[-+]?[\d.]+", n.attrs.get("points") or "")]
            p = list(zip(v[::2], v[1::2]))
            lines.append(p + p[:1] if n.tag == "polygon" else p)
    top = min((p[1] for l in lines for p in l), default=0)       # no empty space above the drawing
    k = min(ART_W / box[2], ART_H / max(1, box[1] + box[3] - top))
    out = []
    for l in lines:
        q = []
        for x, y in l:
            p = (min(ART_W, max(0, round((x - box[0]) * k))), min(ART_H, max(0, round((y - top) * k))))
            if not q or q[-1] != p:
                q.append(p)
        if len(q) == 1:
            q.append((q[0][0] + 1, q[0][1]))
        for a in range(0, max(1, len(q) - 1), 60):               # keep each line of the file short
            out.append(q[a:a + 61])
    return out[:80]


def plain(text):
    """Duet's fonts have no degree sign."""
    text = re.sub(r"\s*°\s*([FC])\b", r" \1", text)
    return re.sub(r"\s*°", " degrees", text)


# ---------- locking ----------
def lock(data, public):
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    from cryptography.hazmat.primitives.kdf.hkdf import HKDF

    once = X25519PrivateKey.generate()
    mine = once.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    shared = once.exchange(X25519PublicKey.from_public_bytes(public))
    key = HKDF(hashes.SHA256(), 32, mine + public, b"duet today v1").derive(shared)
    nonce = os.urandom(12)
    sealed = AESGCM(key).encrypt(nonce, data, b"DUETBOX1")
    return b"DUETBOX1" + mine + nonce + sealed[-16:] + sealed[:-16]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input", type=Path)
    ap.add_argument("--key", required=True, help="Duet's public key, or the file that holds it")
    ap.add_argument("--out", type=Path, default=Path("today.bin"))
    ap.add_argument("--show", action="store_true", help="also print the page as text")
    a = ap.parse_args()

    k = Path(a.key).read_text() if Path(a.key).is_file() else a.key
    m = re.search(r"\b[0-9a-fA-F]{64}\b", k)
    if not m:
        sys.exit("--key: expected 64 hex characters, from /today/duet-key.txt on Duet's book card")
    text = a.input.read_text(encoding="utf-8")
    if a.input.suffix.lower() in (".html", ".htm"):
        text = from_brief(text)
    text = plain(text)
    if not re.search(r"^date: \d{4}-\d{2}-\d{2}", text, re.M):
        sys.exit("The page needs a line like: date: 2026-12-24")
    data = text.encode()
    if len(data) > MAX_BYTES:
        sys.exit(f"Too long for Duet: {len(data)} bytes, at most {MAX_BYTES}")
    if a.show:
        print(text)
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_bytes(lock(data, bytes.fromhex(m[0])))
    print(f"Wrote {a.out} ({a.out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
