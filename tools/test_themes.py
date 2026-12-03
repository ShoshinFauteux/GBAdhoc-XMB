#!/usr/bin/env python3
"""test_themes.py -- the Woodblock tokens, in both apps.

    python tools/test_themes.py

There is one theme, Woodblock, in two forms.  In the Windows app they are the
window's Dark / Light switch: desktop/ui/brand.css holds one set of tokens in
:root, the dark values ("Woodblock Night") plus the --dl-* tokens the light
window (the paper) reads.  This checks that brand.css has no other theme, that
nothing in the UI still names a removed one (mono, graphite, slate, teal,
classic), that every token the UI uses is defined, and that every --dl-* token
is read by the light window (desktop.css).
psp/theme.c: each g_themes[] entry must give a value for every field of theme_t
(psp/theme.h) -- a missing trailing initialiser would silently be 0, i.e.
transparent black -- and the colours both apps share must agree with brand.css:
the PSP's "night" with the dark tokens, the PSP's "woodblock" with the --dl-* ones.
The PSP app has exactly those two themes.  Exit 0 on success.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PSP_THEMES = ["woodblock", "night"]                              # the PSP's: the paper, the night
REMOVED = ["mono", "graphite", "slate", "teal", "classic"]
fail = []


def strip_comments(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def read(rel):
    return open(os.path.join(ROOT, rel), encoding="utf-8").read()


# ---- brand.css: one set of tokens, in :root
css = strip_comments(read("desktop/ui/brand.css"))
toks = {}
for sel, body in re.findall(r"([^{}]+)\{([^{}]*)\}", css):
    if sel.strip() != ":root":
        fail.append(f"brand.css: a block for {sel.strip()!r}; the tokens belong in :root (there is one theme)")
        continue
    for name, val in re.findall(r"(--[\w-]+)\s*:\s*([^;]+);", body):
        if name in toks:
            fail.append(f"brand.css defines {name} twice")
        toks[name] = val
every = set(toks)
# nothing names a removed theme; the page is always Woodblock
UI = ["desktop/ui/desktop.css", "desktop/ui/app.css", "desktop/ui/woodblock.css", "desktop/ui/model.js", "desktop/ui/desktop.js", "desktop/ui/online.js"]
local, used = set(), set()
for f in UI + ["desktop/ui/brand.css", "desktop/ui/desktop.html"]:
    s = read(f)
    if f in UI:
        local |= set(re.findall(r"(--[\w-]+)\s*:", s))
        used |= set(re.findall(r"var\((--[\w-]+)", s))
    for old in REMOVED:
        if re.search(r"data-theme=\W?%s\b|data-p=\W?%s\b|\[['\"]%s['\"]|theme\s*[:=]\s*['\"]%s\b|\b%s\s*:\s*\[" % (old, old, old, old, old), s):
            fail.append(f"{f} still names the removed theme {old}")
    for n in re.findall(r":root\[data-theme=(\w+)\]", s):
        if n != "woodblock":
            fail.append(f"{f} has rules for a theme called {n}")
for f in ["desktop/ui/desktop.js", "desktop/ui/model.js"]:
    if re.search(r"palette\b(?!;)|PALETTES|setPalette", re.sub(r"delete prefs\.palette;[^\n]*", "", read(f))):
        fail.append(f"{f} still has a colour theme to choose")
if not re.search(r"<html[^>]*\bdata-theme=\"woodblock\"", read("desktop/ui/desktop.html")):
    fail.append('desktop.html: <html> must carry data-theme="woodblock" (woodblock.css is nested under it)')
undefined = sorted(used - every - local)
if undefined:
    fail.append(f"used but defined nowhere: {', '.join(undefined)}")
# the light window: what it reads must be a token, and every --dl-* token must be read
desk = strip_comments(read("desktop/ui/desktop.css"))
m = re.search(r"\.win\[data-theme=light\]\s*\{([^{}]*)\}", desk)
light = set(re.findall(r"var\((--dl-[\w-]+)\)", m.group(1))) if m else set()
dl = {t for t in every if t.startswith("--dl-")}
if not m:
    fail.append("desktop.css: no .win[data-theme=light] rule")
for t in sorted(light - dl):
    fail.append(f"the light window reads {t}, which brand.css does not define")
for t in sorted(dl - light):
    fail.append(f"{t} is defined but the light window never reads it")
# Woodblock's rules: flat grounds and solid hairlines, in both forms
for tok in ["--line", "--line-2", "--dl-line", "--dl-line-2", "--page-bg", "--app-bg", "--dl-bg", "--dl-panel", "--card-bg", "--dl-card-bg"]:
    if not re.match(r"#[0-9a-f]{6}$", toks.get(tok, "").strip(), re.I):
        fail.append(f"{tok} must be one solid colour, is {toks.get(tok)!r}")
print(f"brand.css: Woodblock, {len(every)} tokens ({len(dl)} for the light window); {len(used)} tokens used by the UI")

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
if sorted(psp) != sorted(PSP_THEMES):
    fail.append(f"psp/theme.c themes are {sorted(psp)}, want {sorted(PSP_THEMES)}")
print(f"psp/theme.c: {len(psp)} themes x {len(fields)} fields")


def css_hex(v):
    v = v.strip()
    m = re.match(r"var\((--[\w-]+)\)", v)
    if m:
        v = toks.get(m.group(1), "")
    m = re.match(r"#([0-9a-f]{6})$", v.strip(), re.I)
    return m.group(1).upper() if m else None


# the colours both apps share: PSP field <- CSS token (rgb only; alpha is the PSP's own)
NIGHT = {"ink0": "--ink-0", "fg": "--fg", "fg2": "--fg-2", "fg3": "--fg-3", "fg4": "--fg-4",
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
for t, fmap in {"night": NIGHT, "woodblock": PAPER}.items():
    if t not in psp:
        continue
    for f, tok in fmap.items():
        if f not in psp[t]:
            continue
        want = css_hex(toks.get(tok, ""))
        got = psp[t].get(f, "")
        m = re.match(r"0x([0-9A-Fa-f]{8})u?$", got)
        if not want or not m:
            fail.append(f"[{t}] {f}/{tok}: cannot compare {got!r} with {toks.get(tok)!r}")
        elif m.group(1)[2:].upper() != want:
            fail.append(f"[{t}] psp {f} = #{m.group(1)[2:]} but brand.css {tok} = #{want}")

# The cards (ICON0) both apps paint: psp/art.c CARD_DAY / CARD_NIGHT (0xAABBGGRR, rgba()'s
# order; the ink's alpha is the painter's) against brand.css's card tokens, the night card
# with the dark window's, the paper with the light window's.
CARD_FIELDS = ["bg", "moon", "ink", "rule_gba", "rule_gb", "rule_gbc"]
CARD_TOKS = {"CARD_DAY": ["--dl-card-bg", "--dl-card-moon", "--dl-card-ink", "--dl-sys-gba", "--dl-sys-gb", "--dl-sys-gbc"],
             "CARD_NIGHT": ["--card-bg", "--card-moon", "--card-ink", "--sys-gba", "--sys-gb", "--sys-gbc"]}
art_src = strip_comments(open(os.path.join(ROOT, "psp", "art.c"), encoding="utf-8").read())
for name, ctoks in CARD_TOKS.items():
    m = re.search(r"static const card_pal " + name + r"\s*=\s*\{([^}]*)\}", art_src)
    if not m:
        fail.append(f"psp/art.c: no card_pal {name}")
        continue
    vals = [v.strip() for v in m.group(1).split(",") if v.strip()]
    if len(vals) != len(CARD_FIELDS):
        fail.append(f"psp/art.c {name} has {len(vals)} values for {len(CARD_FIELDS)} fields")
        continue
    for f, v, tok in zip(CARD_FIELDS, vals, ctoks):
        want = css_hex(toks.get(tok, ""))
        h = re.match(r"0x([0-9A-Fa-f]{8})u?$", v)
        if not want or not h:
            fail.append(f"[{name}] {f}/{tok}: cannot compare {v!r} with {toks.get(tok)!r}")
            continue
        bgr = h.group(1)[2:].upper()
        if bgr[4:6] + bgr[2:4] + bgr[0:2] != want:
            fail.append(f"[{name}] psp {f} = {v} (#{bgr[4:6]}{bgr[2:4]}{bgr[0:2]}) but brand.css {tok} = #{want}")
print("psp/art.c: day and night card palettes checked against brand.css")

for f in fail:
    print("FAIL:", f)

print("themes: PASS" if not fail else f"themes: {len(fail)} failure(s)")
sys.exit(1 if fail else 0)
