#!/usr/bin/env python3
"""Small Markdown -> PDF converter used to build the project reports (needs: pip install reportlab).

    python3 report/md2pdf.py report/final_report.md            ->  report/final_report.pdf

Supported: # ## ### headings, paragraphs, - / * / 1. lists, | tables |, ``` code blocks,
![caption](image.png){width=14}  (width in cm), **bold**, *italic*, `code`, a line "<<<pagebreak>>>".
The first "# " heading is the title of the cover; lines starting with "> " on the cover are subtitle lines.
"""
import os
import re
import sys

from reportlab.lib import colors
from reportlab.lib.enums import TA_LEFT
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import cm
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (Image, KeepTogether, PageBreak, Paragraph, Preformatted,
                                SimpleDocTemplate, Spacer, Table, TableStyle)

FONT_SETS = [
    ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
     "/usr/share/fonts/truetype/dejavu/DejaVuSans-Oblique.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"),
    (os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "fonts", "DejaVuSans.ttf"),
     os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "fonts", "DejaVuSans-Bold.ttf"),
     os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "fonts", "DejaVuSans-Oblique.ttf"),
     os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "fonts", "DejaVuSansMono.ttf")),
    ("C:/Windows/Fonts/arial.ttf", "C:/Windows/Fonts/arialbd.ttf", "C:/Windows/Fonts/ariali.ttf", "C:/Windows/Fonts/cour.ttf"),
]
BASE, BOLD, ITAL, MONO = "Helvetica", "Helvetica-Bold", "Helvetica-Oblique", "Courier"
for regular, bold, ital, mono in FONT_SETS:
    if all(os.path.exists(p) for p in (regular, bold, mono)):
        pdfmetrics.registerFont(TTFont("Body", regular))
        pdfmetrics.registerFont(TTFont("Body-Bold", bold))
        pdfmetrics.registerFont(TTFont("Body-Italic", ital if os.path.exists(ital) else regular))
        pdfmetrics.registerFont(TTFont("Mono", mono))
        pdfmetrics.registerFontFamily("Body", normal="Body", bold="Body-Bold", italic="Body-Italic", boldItalic="Body-Bold")
        BASE, BOLD, ITAL, MONO = "Body", "Body-Bold", "Body-Italic", "Mono"
        break

NAVY = colors.HexColor("#0b2a4a")
ACCENT = colors.HexColor("#0277bd")
GRID = colors.HexColor("#b8c7d6")
HEAD = colors.HexColor("#e3eef8")

S = {
    "body": ParagraphStyle("body", fontName=BASE, fontSize=9.6, leading=13.2, alignment=TA_LEFT, spaceAfter=5),
    "h1": ParagraphStyle("h1", fontName=BOLD, fontSize=17, leading=21, textColor=NAVY, spaceBefore=6, spaceAfter=8),
    "h2": ParagraphStyle("h2", fontName=BOLD, fontSize=13, leading=17, textColor=ACCENT, spaceBefore=10, spaceAfter=5),
    "h3": ParagraphStyle("h3", fontName=BOLD, fontSize=10.8, leading=14, textColor=NAVY, spaceBefore=7, spaceAfter=3),
    "li": ParagraphStyle("li", fontName=BASE, fontSize=9.6, leading=13, leftIndent=14, bulletIndent=3, spaceAfter=2),
    "cell": ParagraphStyle("cell", fontName=BASE, fontSize=8.3, leading=10.6),
    "cellh": ParagraphStyle("cellh", fontName=BOLD, fontSize=8.3, leading=10.6, textColor=NAVY),
    "cap": ParagraphStyle("cap", fontName=ITAL, fontSize=8.3, leading=10.5, textColor=colors.HexColor("#44586b"), spaceAfter=8),
    "code": ParagraphStyle("code", fontName=MONO, fontSize=7.6, leading=9.6, backColor=colors.HexColor("#f2f6fa"),
                           borderPadding=4, spaceBefore=3, spaceAfter=7, leftIndent=4),
    "title": ParagraphStyle("title", fontName=BOLD, fontSize=26, leading=31, textColor=NAVY, spaceAfter=10),
    "sub": ParagraphStyle("sub", fontName=BASE, fontSize=12, leading=16, textColor=colors.HexColor("#44586b"), spaceAfter=4),
}


def inline(t):
    t = t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    t = re.sub(r"`([^`]+)`", lambda m: '<font name="%s" size="8.4" color="#0b4f8a">%s</font>' % (MONO, m.group(1)), t)
    t = re.sub(r"\*\*([^*]+)\*\*", r"<b>\1</b>", t)
    t = re.sub(r"(?<![\w*])\*([^*\s][^*]*)\*(?![\w*])", r"<i>\1</i>", t)
    return t


def make_table(rows, width):
    ncol = max(len(r) for r in rows)
    rows = [r + [""] * (ncol - len(r)) for r in rows]
    weights = []
    for c in range(ncol):
        longest = max(len(re.sub(r"[`*]", "", r[c])) for r in rows)
        weights.append(min(max(longest, 7), 46))
    tot = float(sum(weights))
    cw = [width * w / tot for w in weights]
    data = []
    for i, r in enumerate(rows):
        data.append([Paragraph(inline(c.strip()), S["cellh"] if i == 0 else S["cell"]) for c in r])
    t = Table(data, colWidths=cw, repeatRows=1)
    t.setStyle(TableStyle([
        ("BACKGROUND", (0, 0), (-1, 0), HEAD),
        ("GRID", (0, 0), (-1, -1), 0.4, GRID),
        ("VALIGN", (0, 0), (-1, -1), "TOP"),
        ("LEFTPADDING", (0, 0), (-1, -1), 3.5), ("RIGHTPADDING", (0, 0), (-1, -1), 3.5),
        ("TOPPADDING", (0, 0), (-1, -1), 2.5), ("BOTTOMPADDING", (0, 0), (-1, -1), 2.5),
        ("ROWBACKGROUNDS", (0, 1), (-1, -1), [colors.white, colors.HexColor("#f7fafd")]),
    ]))
    return t


def build(md_path, pdf_path):
    base_dir = os.path.dirname(os.path.abspath(md_path))
    lines = open(md_path, encoding="utf-8").read().split("\n")
    story = []
    frame_w = A4[0] - 3.6 * cm
    i = 0
    title_done = False
    para = []

    def flush():
        if para:
            story.append(Paragraph(inline(" ".join(para)), S["body"]))
            para.clear()

    while i < len(lines):
        ln = lines[i]
        if ln.strip() == "<<<pagebreak>>>":
            flush(); story.append(PageBreak()); i += 1; continue
        if ln.startswith("```"):
            flush()
            i += 1
            code = []
            while i < len(lines) and not lines[i].startswith("```"):
                code.append(lines[i]); i += 1
            i += 1
            story.append(Preformatted("\n".join(code), S["code"]))
            continue
        if ln.startswith("# ") and not title_done:
            flush()
            title_done = True
            story.append(Spacer(1, 3.2 * cm))
            story.append(Paragraph(inline(ln[2:]), S["title"]))
            i += 1
            while i < len(lines) and (lines[i].startswith("> ") or not lines[i].strip()):
                if lines[i].startswith("> "):
                    story.append(Paragraph(inline(lines[i][2:]), S["sub"]))
                i += 1
            continue
        m = re.match(r"^(#{1,3}) (.*)", ln)
        if m:
            flush()
            lvl = len(m.group(1))
            story.append(Paragraph(inline(m.group(2)), S["h%d" % lvl]))
            i += 1
            continue
        if ln.strip().startswith("|"):
            flush()
            rows = []
            while i < len(lines) and lines[i].strip().startswith("|"):
                cells = [c for c in lines[i].strip().strip("|").split("|")]
                if not all(re.fullmatch(r"\s*:?-{2,}:?\s*", c) for c in cells):
                    rows.append([c.strip() for c in cells])
                i += 1
            story.append(make_table(rows, frame_w))
            story.append(Spacer(1, 6))
            continue
        m = re.match(r"^!\[(.*?)\]\((.*?)\)(\{width=([\d.]+)\})?", ln.strip())
        if m:
            flush()
            path = m.group(2)
            if not os.path.isabs(path):
                path = os.path.join(base_dir, path)
            if os.path.exists(path):
                from reportlab.lib.utils import ImageReader
                iw, ih = ImageReader(path).getSize()
                w = float(m.group(4)) * cm if m.group(4) else frame_w
                w = min(w, frame_w)
                items = [Image(path, width=w, height=w * ih / iw), Paragraph(inline(m.group(1)), S["cap"])]
                story.append(KeepTogether(items))
            else:
                story.append(Paragraph("[missing image: %s]" % inline(m.group(2)), S["cap"]))
            i += 1
            continue
        m = re.match(r"^(\s*)([-*]|\d+\.) (.*)", ln)
        if m:
            flush()
            bullet = "•" if m.group(2) in "-*" else m.group(2)
            txt = m.group(3)
            i += 1
            while i < len(lines) and lines[i].startswith("  ") and not re.match(r"^\s*([-*]|\d+\.) ", lines[i]) and lines[i].strip():
                txt += " " + lines[i].strip(); i += 1
            story.append(Paragraph(inline(txt), S["li"], bulletText=bullet))
            continue
        if not ln.strip():
            flush(); i += 1; continue
        para.append(ln.strip())
        i += 1
    flush()

    title = os.path.basename(md_path).replace(".md", "").replace("_", " ")

    def footer(canvas, doc):
        canvas.saveState()
        canvas.setFont(BASE, 8)
        canvas.setFillColor(colors.HexColor("#6b7f92"))
        canvas.drawString(1.8 * cm, 1.1 * cm, "Airport Control Tower - Group 18 - " + title)
        canvas.drawRightString(A4[0] - 1.8 * cm, 1.1 * cm, "page %d" % doc.page)
        canvas.restoreState()

    doc = SimpleDocTemplate(pdf_path, pagesize=A4, leftMargin=1.8 * cm, rightMargin=1.8 * cm,
                            topMargin=1.6 * cm, bottomMargin=1.8 * cm, title=title, author="Group 18")
    doc.build(story, onFirstPage=lambda c, d: None, onLaterPages=footer)
    print("wrote", pdf_path)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    src = sys.argv[1]
    build(src, sys.argv[2] if len(sys.argv) > 2 else os.path.splitext(src)[0] + ".pdf")
