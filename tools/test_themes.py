#!/usr/bin/env python3
"""test_themes.py -- every theme defines every token, in both apps.

    python tools/test_themes.py

desktop/ui/brand.css: each [data-theme=...] block must define the same set of
custom properties (the union of all of them), the themes must be woodblock, mono
and graphite, and woodblock must be the default (the block that is also :root).
Every --dl-* token the light window reads (desktop.css) must exist in every theme.
psp/theme.c: each g_themes[] entry must give a value for every field of theme_t
(psp/theme.h) -- a missing trailing initialiser would silently be 0, i.e.
transparent black -- and the colours both apps share must agree with brand.css.

The PSP app keeps Woodblock's two forms as two themes: "woodblock" (the paper, the
desktop's light window: the --dl-* tokens) and "night" (the desktop's dark window).
Until the PSP app's Woodblock branch is merged, psp/theme.c still holds the five
themes of 0.2.0; that exact set is accepted with a note, and only the themes both
apps have (mono, graphite) are compared.  Exit 0 on success.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
THEMES = ["woodblock", "mono", "graphite"]                       # the desktop's
DEFAULT = "woodblock"
PSP_THEMES = ["woodblock", "night", "mono", "graphite"]          # the PSP's
PSP_BEFORE = ["mono", "graphite", "slate", "teal", "classic"]    # 0.2.0, before the PSP's Woodblock
RETIRED = ["slate", "teal", "classic"]
fail = []


def strip_comments(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def read(rel):
    return open(os.path.join(ROOT, rel), encoding="utf-8").read()


# ---- brand.css
css = strip_comments(read("desktop/ui/brand.css"))
blocks, default = {}, None
for sel, body in re.findall(r"([^{}]+)\{([^{}]*)\}", css):
    names = re.findall(r"data-theme=(\w+)\]", sel)
    toks = dict(re.findall(r"(--[\w-]+)\s*:\s*([^;]+);", body))
    for n in names:
        blocks.setdefault(n, {}).update(toks)
        if re.search(r"(^|,)\s*:root\s*(,|$)", sel.strip()):
            default = n
if sorted(blocks) != sorted(THEMES):
    fail.append(f"brand.css themes are {sorted(blocks)}, want {sorted(THEMES)}")
if default != DEFAULT:
    fail.append(f"brand.css: the default theme (the block that is also :root) is {default}, want {DEFAULT}")
every = set().union(*[set(b) for b in blocks.values()]) if blocks else set()
for t, b in blocks.items():
    miss = sorted(every - set(b))
    if miss:
        fail.append(f"brand.css [{t}] is missing {', '.join(miss)}")
# every token a stylesheet uses is defined (by a theme, by :root, or locally in the UI's own files)
root_toks = set()
for sel, body in re.findall(r"([^{}]+)\{([^{}]*)\}", css):
    if sel.strip() == ":root":
        root_toks |= set(re.findall(r"(--[\w-]+)\s*:", body))
UI = ["desktop/ui/desktop.css", "desktop/ui/app.css", "desktop/ui/woodblock.css", "desktop/ui/model.js", "desktop/ui/desktop.js", "desktop/ui/online.js"]
local, used = set(), set()
for f in UI:
    s = read(f)
    local |= set(re.findall(r"(--[\w-]+)\s*:", s))
    used |= set(re.findall(r"var\((--[\w-]+)", s))
    for old in RETIRED:
        if re.search(r"data-theme=%s\b|data-p=%s\b|\['%s'" % (old, old, old), s):
            fail.append(f"{f} still names the retired theme {old}")
undefined = sorted(used - every - root_toks - local)
if undefined:
    fail.append(f"used but defined nowhere: {', '.join(undefined)}")
# the light window: what it reads must be a theme token, and every --dl-* token must be read
desk = strip_comments(read("desktop/ui/desktop.css"))
m = re.search(r"\.win\[data-theme=light\]\s*\{([^{}]*)\}", desk)
light = set(re.findall(r"var\((--dl-[\w-]+)\)", m.group(1))) if m else set()
dl = {t for t in every if t.startswith("--dl-")}
if not m:
    fail.append("desktop.css: no .win[data-theme=light] rule")
for t in sorted(light - dl):
    fail.append(f"the light window reads {t}, which no theme defines")
for t in sorted(dl - light):
    fail.append(f"{t} is defined by the themes but the light window never reads it")
# Woodblock's rules: flat grounds and solid hairlines, in both forms
wb = blocks.get(DEFAULT, {})
for tok in ["--line", "--line-2", "--dl-line", "--dl-line-2", "--page-bg", "--app-bg", "--dl-bg", "--dl-panel", "--card-bg", "--dl-card-bg"]:
    if not re.match(r"#[0-9a-f]{6}$", wb.get(tok, "").strip(), re.I):
        fail.append(f"[{DEFAULT}] {tok} must be one solid colour, is {wb.get(tok)!r}")
for t in THEMES:
    if t != DEFAULT and blocks.get(t, {}).get("--card-bg", "").strip() != "none":
        fail.append(f"[{t}] --card-bg must be none (it keeps the HSL title cards)")
print(f"brand.css: {len(blocks)} themes x {len(every)} tokens ({len(dl)} for the light window); {len(used)} tokens used by the UI")

# ---- psp/theme.h + theme.c
h = strip_comments(read("psp/theme.h"))
struct = re.search(r"typedef struct\s*\{(.*?)\}\s*theme_t;", h, re.S).group(1)
fields = []
for decl in struct.split(";"):
    decl = decl.strip()
    if not decl:
        continue
    names = decl.split(None, 1)[1] if not decl.startswith("const char") else decl[len("const char"):]
    for n in names.split(","):
        n = n.strip().lstrip("*").strip()
        m = re.match(r"(\w+)\s*\[(\d+)\]", n)
        if m:
            fields += [f"{m.group(1)}[{i}]" for i in range(int(m.group(2)))]
        else:
            fields.append(n)
c = strip_comments(read("psp/theme.c"))
table = re.search(r"g_themes\[TH_COUNT\]\s*=\s*\{(.*)\};", c, re.S).group(1)
entries, depth, cur = [], 0, ""
for ch in table:
    if ch == "{":
        depth += 1
        if depth == 1:
            cur = ""
            continue
    if ch == "}":
        depth -= 1
        if depth == 0:
            entries.append(cur)
            continue
    if depth >= 1:
        cur += ch if ch not in "{}" else " "
psp = {}
for e in entries:
    vals = [v.strip() for v in e.replace("\n", " ").split(",") if v.strip()]
    tid = vals[0].strip('"')
    if len(vals) != len(fields):
        fail.append(f"psp/theme.c [{tid}] has {len(vals)} values for {len(fields)} fields")
    psp[tid] = dict(zip(fields, vals))
before = sorted(psp) == sorted(PSP_BEFORE)
if before:
    print("note: psp/theme.c still has the five themes of 0.2.0 (the PSP app's Woodblock is on its own branch);")
    print("      comparing only the themes both apps have until it is merged")
elif sorted(psp) != sorted(PSP_THEMES):
    fail.append(f"psp/theme.c themes are {sorted(psp)}, want {sorted(PSP_THEMES)}")
print(f"psp/theme.c: {len(psp)} themes x {len(fields)} fields")


def css_hex(v, toks):
    v = v.strip()
    m = re.match(r"var\((--[\w-]+)\)", v)
    if m:
        v = {"--r-lime": "#8ac32a", "--r-amber": "#f4bb20", "--r-pink": "#ef3f6d", "--r-teal": "#1fb5b0", "--r-violet": "#8d7bf3"}.get(m.group(1)) or toks.get(m.group(1), "")
    m = re.match(r"#([0-9a-f]{6})$", v.strip(), re.I)
    return m.group(1).upper() if m else None


# the colours both apps share: PSP field <- CSS token (rgb only; alpha is the PSP's own)
SHARED = {"ink0": "--ink-0", "fg": "--fg", "fg2": "--fg-2", "fg3": "--fg-3", "fg4": "--fg-4",
          "accent": "--accent", "accent_ink": "--accent-ink", "accent_edge": "--accent-edge", "accent_text": "--accent-text",
          "focus": "--focus", "cross": "--cross", "ok": "--ok", "warn": "--warn", "bad": "--bad", "info": "--info",
          "ok_text": "--ok-text", "warn_text": "--warn-text", "warn_text2": "--warn-text-2", "bad_text": "--bad-text",
          "info_text2": "--info-text-2", "strip_fade": "--strip-fade", "empty_a": "--empty-a", "empty_b": "--empty-b",
          "xmb_bg": "--xmb-bg", "xmb_wave[0]": "--xmb-wave-a", "xmb_wave[1]": "--xmb-wave-b", "xmb_wave[2]": "--xmb-wave-c"}
# the paper: the PSP's "woodblock" theme is the desktop's light window
PAPER = {"ink0": "--dl-bg-3", "fg": "--dl-text", "fg3": "--dl-text-2", "fg4": "--dl-text-3", "line": "--dl-line", "line2": "--dl-line-2",
         "accent": "--dl-accent", "accent_ink": "--dl-accent-ink", "accent_text": "--dl-accent-text", "focus": "--dl-focus",
         "ok": "--dl-ok", "warn": "--dl-warn", "bad": "--dl-bad", "ok_text": "--dl-ok-text", "warn_text": "--dl-warn-text",
         "bad_text": "--dl-bad-text", "info_text2": "--dl-info-text", "strip_fade": "--dl-bg",
         "xmb_bg": "--xmb-bg", "xmb_wave[0]": "--xmb-wave-a", "xmb_wave[1]": "--xmb-wave-b", "xmb_wave[2]": "--xmb-wave-c"}
# PSP theme -> (the brand.css block, the field map)
PAIRS = {"mono": ("mono", SHARED), "graphite": ("graphite", SHARED), "night": ("woodblock", SHARED), "woodblock": ("woodblock", PAPER)}
for t, (blk, fmap) in PAIRS.items():
    if t not in psp or blk not in blocks:
        continue
    for f, tok in fmap.items():
        if f not in psp[t]:
            continue
        want = css_hex(blocks[blk].get(tok, ""), blocks[blk])
        got = psp[t].get(f, "")
        m = re.match(r"0x([0-9A-Fa-f]{8})u?$", got)
        if not want or not m:
            fail.append(f"[{t}] {f}/{tok}: cannot compare {got!r} with {blocks[blk].get(tok)!r}")
        elif m.group(1)[2:].upper() != want:
            fail.append(f"[{t}] psp {f} = #{m.group(1)[2:]} but brand.css {tok} = #{want}")
    if fmap is PAPER:
        continue
    for f, tok in [("card_hue", "--card-gba-hue"), ("card_sat", "--card-gba-sat"), ("card_light", "--card-gba-light"), ("card_spread", "--card-spread")]:
        if float(psp[t].get(f, "nan").rstrip("f")) != float(blocks[blk].get(tok, "nan")):
            fail.append(f"[{t}] psp {f} = {psp[t].get(f)} but brand.css {tok} = {blocks[blk].get(tok)}")

for f in fail:
    print("FAIL:", f)
print("themes: PASS" if not fail else f"themes: {len(fail)} failure(s)")
sys.exit(1 if fail else 0)
