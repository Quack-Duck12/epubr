#!/usr/bin/env python3
"""Build embedded-font EPUB fixtures. Output: ./generated/*.epub.

Requires fontTools and the FreeFont, ADF and GFS Baskerville fixture fonts at
the paths below; fixtures cover resolution, formats, obfuscation and fallbacks.
"""
import zipfile, hashlib, os, io, base64, struct, random
from fontTools.ttLib import TTFont

FF = "/usr/share/fonts/truetype/freefont/"
GIL = "/usr/share/fonts/truetype/adf/"
BASK = "/usr/share/fonts/truetype/baskerville/GFSBaskerville.otf"
def rd(p): return open(p, "rb").read()

OUT = "generated"; os.makedirs(OUT, exist_ok=True)

TEXT = "The quick brown fox jumps over the lazy dog 0123456789. Sphinx of black quartz, judge my vow."
def para(cls, label, extra=""):
    return f'<p class="{cls}">{label}: {TEXT}</p>\n'
def styled(cls, label):
    return (f'<p class="{cls}">{label} regular. <b>{label} bold.</b> <i>{label} italic.</i> '
            f'<b><i>{label} bold italic.</i></b> Tail text again to wrap the line a bit longer than one row.</p>\n')

def xhtml(title, body, head=""):
    return f'''<?xml version="1.0" encoding="utf-8"?>
<html xmlns="http://www.w3.org/1999/xhtml"><head><title>{title}</title>{head}</head>
<body><h1>{title}</h1>
{body}</body></html>'''

def build(name, files, manifest_extra="", spine=("ch1",), chapters=None, ident="urn:uuid:0f0f0f0f-0000-4000-8000-000000000001",
          uid_attr="BookId", encryption=None, opf_dir="OEBPS", extra_ident=""):
    """files: path(inside zip) -> bytes. chapters: dict id -> href (relative to opf dir)."""
    chapters = chapters or {"ch1": "Text/ch1.xhtml"}
    items = "".join(f'<item id="{i}" href="{h}" media-type="application/xhtml+xml"/>' for i, h in chapters.items())
    refs = "".join(f'<itemref idref="{i}"/>' for i in spine)
    opf = f'''<?xml version="1.0" encoding="utf-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="{uid_attr}">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
<dc:identifier id="{uid_attr}">{ident}</dc:identifier>{extra_ident}
<dc:title>{name}</dc:title><dc:creator>Test</dc:creator><dc:language>en</dc:language></metadata>
<manifest>{items}{manifest_extra}<item id="nav" href="nav.xhtml" properties="nav" media-type="application/xhtml+xml"/></manifest>
<spine>{refs}</spine></package>'''
    nav = '<?xml version="1.0"?><html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>t</title></head><body><nav epub:type="toc"><ol>' + \
          "".join(f'<li><a href="{h}">{i}</a></li>' for i, h in chapters.items()) + '</ol></nav></body></html>'
    path = f"{OUT}/{name}.epub"
    with zipfile.ZipFile(path, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip")  # stored
        z.writestr("META-INF/container.xml", f'<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="{opf_dir}/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>', zipfile.ZIP_DEFLATED)
        if encryption: z.writestr("META-INF/encryption.xml", encryption, zipfile.ZIP_DEFLATED)
        z.writestr(f"{opf_dir}/content.opf", opf, zipfile.ZIP_DEFLATED)
        z.writestr(f"{opf_dir}/nav.xhtml", nav, zipfile.ZIP_DEFLATED)
        for p, b in files.items():
            z.writestr(f"{opf_dir}/{p}" if not p.startswith("/") else p[1:], b, zipfile.ZIP_DEFLATED)
    return path

def font_item(i, href, mt="font/ttf"): return f'<item id="{i}" href="{href}" media-type="{mt}"/>'
CSSLINK = '<link rel="stylesheet" type="text/css" href="../Styles/style.css"/>'

# ---- 1. no embedded fonts
build("no-embedded-fonts",
      {"Text/ch1.xhtml": xhtml("No fonts", para("p", "Plain") + styled("p", "Plain"), CSSLINK),
       "Styles/style.css": "body{margin:0} p{margin:0.5em 0}"})

# ---- 2. one TTF, nested stylesheet + font paths, bold/italic only have the regular face
css = '''@font-face { font-family: "Alpha"; src: url("../Fonts/deep/Alpha-Regular.ttf") format("truetype"); }
.alpha { font-family: "Alpha", serif; }'''
build("single-truetype-font",
      {"Text/ch1.xhtml": xhtml("One TTF", para("alpha", "Alpha") + styled("alpha", "Alpha") + para("p", "Reader default"), CSSLINK),
       "Styles/style.css": css, "Fonts/deep/Alpha-Regular.ttf": rd(FF + "FreeMono.ttf")},
      manifest_extra=font_item("f1", "Fonts/deep/Alpha-Regular.ttf"))

# ---- 3. multiple families / faces, @import in a sub folder, data: URI, inline <style>, fallback lists, shorthand
css3 = '''@import url("sub/extra.css");
@font-face { font-family: "Alpha"; font-weight: normal; font-style: normal; src: url("../Fonts/Alpha-Regular.ttf"); }
@font-face { font-family: "Alpha"; font-weight: bold;   font-style: normal; src: url("../Fonts/Alpha-Bold.ttf"); }
@font-face { font-family: "Alpha"; font-weight: normal; font-style: italic; src: url("../Fonts/Alpha-Italic.ttf"); }
@font-face { font-family: "Alpha"; font-weight: 700;    font-style: italic; src: url("../Fonts/Alpha-BoldItalic.ttf"); }
@font-face { font-family: Beta; src: url(../Fonts/Beta-Regular.ttf) format("truetype"); }
@font-face { font-family: Beta; font-weight: bold; src: url(../Fonts/Beta-Bold.ttf) format("truetype"); }
/* comment with @font-face { font-family: "Ghost"; src: url(ghost.ttf); } inside */
@font-face { font-family: 'Gamma Two'; src: url("../Fonts/Gamma.ttf"); }
@font-face { font-family: "Epsilon"; src: url("data:font/ttf;base64,%s") format("truetype"); }
.alpha { font-family: "Alpha", serif; }
.beta  { font-family: Beta, sans-serif; }
.fall1 { font-family: "Nonexistent Font", Beta, serif; }
.fall2 { font-family: "Nonexistent Font", Georgia, serif; }
.upper { font-family: ALPHA; }
.short { font: italic bold 1.2em/1.4 "Gamma Two", serif; }
.eps   { font-family: Epsilon; }
.deltaCls { font-family: Delta; }
''' % base64.b64encode(rd(FF + "FreeSerifBold.ttf")).decode()
extra = '@font-face { font-family: "Delta"; src: url("../../Fonts/Delta.ttf"); }\n'
inline = '<style type="text/css">@font-face { font-family: "Zeta"; src: url("../Fonts/inline/Zeta.ttf"); } .zeta{font-family:Zeta,serif}</style>'
ch1 = (para("alpha", "Alpha") + styled("alpha", "Alpha") + styled("beta", "Beta") + para("fall1", "Fallback list to Beta") +
       para("fall2", "Fallback list to reader default (Georgia is not embedded)") + para("upper", "Upper-case family name ALPHA") +
       para("short", "Shorthand font: italic bold Gamma Two (only a regular face is embedded)") + para("eps", "Epsilon from data: URI (bold serif)") +
       para("deltaCls", "Delta from @import sub folder") + para("p", "Reader default again"))
ch2 = para("zeta", "Zeta from inline style") + para("alpha", "Alpha in chapter two (same book, family reused)") + para("p", "Reader default")
build("multiple-font-families",
      {"Text/ch1.xhtml": xhtml("Multi 1", ch1, CSSLINK), "Text/ch2.xhtml": xhtml("Multi 2", ch2, CSSLINK + inline),
       "Styles/style.css": css3, "Styles/sub/extra.css": extra,
       "Fonts/Alpha-Regular.ttf": rd(FF + "FreeMono.ttf"), "Fonts/Alpha-Bold.ttf": rd(FF + "FreeMonoBold.ttf"),
       "Fonts/Alpha-Italic.ttf": rd(FF + "FreeMonoOblique.ttf"), "Fonts/Alpha-BoldItalic.ttf": rd(FF + "FreeMonoBoldOblique.ttf"),
       "Fonts/Beta-Regular.ttf": rd(FF + "FreeSans.ttf"), "Fonts/Beta-Bold.ttf": rd(FF + "FreeSansBold.ttf"),
       "Fonts/Gamma.ttf": rd(FF + "FreeSerif.ttf"), "Fonts/Delta.ttf": rd(FF + "FreeSansBoldOblique.ttf"),
       "Fonts/inline/Zeta.ttf": rd(FF + "FreeMonoBold.ttf")},
      chapters={"ch1": "Text/ch1.xhtml", "ch2": "Text/ch2.xhtml"}, spine=("ch1", "ch2"),
      manifest_extra="".join(font_item(f"f{i}", p) for i, p in enumerate(["Fonts/Alpha-Regular.ttf", "Fonts/Alpha-Bold.ttf", "Fonts/Alpha-Italic.ttf", "Fonts/Alpha-BoldItalic.ttf", "Fonts/Beta-Regular.ttf", "Fonts/Beta-Bold.ttf", "Fonts/Gamma.ttf", "Fonts/Delta.ttf"])))

# ---- 4/5. font obfuscation (IDPF and Adobe)
def idpf_obf(data, ident):
    key = hashlib.sha1("".join(ident.split()).encode()).digest()
    b = bytearray(data)
    for i in range(min(1040, len(b))): b[i] ^= key[i % 20]
    return bytes(b)
def adobe_obf(data, ident):
    hexs = ident.replace("urn:uuid:", "").replace("-", "")
    key = bytes.fromhex(hexs)
    b = bytearray(data)
    for i in range(min(1024, len(b))): b[i] ^= key[i % 16]
    return bytes(b)
def enc_xml(alg, paths):
    return ('<?xml version="1.0"?><encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" xmlns:enc="http://www.w3.org/2001/04/xmlenc#">' +
            "".join(f'<enc:EncryptedData><enc:EncryptionMethod Algorithm="{alg}"/><enc:CipherData><enc:CipherReference URI="{p}"/></enc:CipherData></enc:EncryptedData>' for p in paths) + '</encryption>')
cssO = '''@font-face { font-family: "Obf"; src: url("../Fonts/Obf-Regular.otf"); }
@font-face { font-family: "Obf"; font-weight: bold; src: url("../Fonts/Obf-Bold.otf"); }
.obf { font-family: "Obf", serif; }'''
bodyO = para("obf", "Obfuscated") + styled("obf", "Obfuscated") + para("p", "Reader default")
for nm, ident, fn, alg in [("idpf-obfuscated-fonts", "urn:isbn:978-1-23456-789-7 \n ", idpf_obf, "http://www.idpf.org/2008/embedding"),
                           ("adobe-obfuscated-fonts", "urn:uuid:abcdef01-2345-4678-89ab-cdef01234567", adobe_obf, "http://ns.adobe.com/pdf/enc#RC")]:
    build(nm, {"Text/ch1.xhtml": xhtml("Obfuscated", bodyO, CSSLINK), "Styles/style.css": cssO,
               "Fonts/Obf-Regular.otf": fn(rd(GIL + "GilliusADF-Regular.otf"), ident), "Fonts/Obf-Bold.otf": fn(rd(GIL + "GilliusADF-Bold.otf"), ident)},
          ident=ident, encryption=enc_xml(alg, ["OEBPS/Fonts/Obf-Regular.otf", "OEBPS/Fonts/Obf-Bold.otf"]),
          manifest_extra=font_item("f1", "Fonts/Obf-Regular.otf", "application/vnd.ms-opentype") + font_item("f2", "Fonts/Obf-Bold.otf", "application/vnd.ms-opentype"))

# ---- 6. missing / unsupported / malformed fonts
good = rd(FF + "FreeSerifItalic.ttf")
trunc = rd(FF + "FreeMono.ttf")[:6000]
random.seed(1); garbage = bytes(random.randrange(256) for _ in range(20000))
corrupt = bytearray(rd(FF + "FreeMonoBold.ttf"))
for i in range(0x100, 0x200): corrupt[i] = 0xFF   # table directory trashed
woff2fake = b"wOF2" + bytes(range(200))
eot = bytes(34) + b"LP" + bytes(500)
cssB = '''@font-face { font-family: "Missing"; src: url("../Fonts/nothere.ttf"); }
@font-face { font-family: "Wtwo"; src: url("../Fonts/a.woff2") format("woff2"); }
@font-face { font-family: "Trunc"; src: url("../Fonts/trunc.ttf") format("truetype"); }
@font-face { font-family: "Garbage"; src: url("../Fonts/garbage.ttf"); }
@font-face { font-family: "Corrupt"; src: url("../Fonts/corrupt.ttf"); }
@font-face { font-family: "Eot"; src: url("../Fonts/a.eot?#iefix") format("embedded-opentype"); }
@font-face { font-family: "Remote"; src: url("https://example.com/f.ttf"); }
@font-face { font-family: "Good"; src: url("../Fonts/a.woff2") format("woff2"), url("../Fonts/good.ttf") format("truetype"); font-style: italic; }
@font-face { font-family: "NoSrc"; }
.missing{font-family:Missing,serif} .wtwo{font-family:Wtwo} .trunc{font-family:Trunc} .garbage{font-family:Garbage}
.corrupt{font-family:Corrupt} .eot{font-family:Eot} .remote{font-family:Remote} .good{font-family:Good} .chain{font-family:Trunc,Garbage,Good,serif}'''
bodyB = "".join(para(c, l) for c, l in [("missing", "Missing file"), ("wtwo", "WOFF2 (unsupported)"), ("trunc", "Truncated TTF"), ("garbage", "Garbage bytes"),
                                          ("corrupt", "Corrupt directory"), ("eot", "EOT"), ("remote", "Remote URL"), ("good", "Good (woff2 first, ttf second)"),
                                          ("chain", "Fallback chain Trunc, Garbage, Good")]) + para("p", "Reader default")
build("broken-and-unsupported-fonts", {"Text/ch1.xhtml": xhtml("Bad fonts", bodyB, CSSLINK), "Styles/style.css": cssB,
                 "Fonts/trunc.ttf": trunc, "Fonts/garbage.ttf": garbage, "Fonts/corrupt.ttf": bytes(corrupt), "Fonts/a.woff2": woff2fake,
                 "Fonts/a.eot": eot, "Fonts/good.ttf": good},
      manifest_extra=font_item("f1", "Fonts/trunc.ttf") + font_item("f2", "Fonts/good.ttf"))

# ---- 7. WOFF 1 (zlib tables, converted with fontTools) and OpenType/CFF
def to_woff(path):
    f = TTFont(path); f.flavor = "woff"; b = io.BytesIO(); f.save(b); return b.getvalue()
cssW = '''@font-face { font-family: "Woff"; src: url("../Fonts/Woff-Regular.woff") format("woff"); }
@font-face { font-family: "Woff"; font-weight: bold; src: url("../Fonts/Woff-Bold.woff") format("woff"); }
@font-face { font-family: "Cff"; src: url("../Fonts/Cff-Regular.otf") format("opentype"); }
@font-face { font-family: "Cff"; font-weight: bold; src: url("../Fonts/Cff-Bold.otf") format("opentype"); }
@font-face { font-family: "Cff"; font-style: italic; src: url("../Fonts/Cff-Italic.otf") format("opentype"); }
@font-face { font-family: "Cff"; font-weight: bold; font-style: italic; src: url("../Fonts/Cff-BoldItalic.otf") format("opentype"); }
@font-face { font-family: "Bask"; src: url("../Fonts/Bask.otf"); }
.woff{font-family:Woff} .cff{font-family:Cff} .bask{font-family:Bask,serif}'''
bodyW = styled("woff", "WOFF1") + styled("cff", "CFF OTF") + para("bask", "GFS Baskerville OTF") + para("p", "Reader default")
build("woff-and-opentype-fonts", {"Text/ch1.xhtml": xhtml("WOFF and OTF", bodyW, CSSLINK), "Styles/style.css": cssW,
                      "Fonts/Woff-Regular.woff": to_woff(FF + "FreeMono.ttf"), "Fonts/Woff-Bold.woff": to_woff(FF + "FreeMonoBold.ttf"),
                      "Fonts/Cff-Regular.otf": rd(GIL + "GilliusADF-Regular.otf"), "Fonts/Cff-Bold.otf": rd(GIL + "GilliusADF-Bold.otf"),
                      "Fonts/Cff-Italic.otf": rd(GIL + "GilliusADF-Italic.otf"), "Fonts/Cff-BoldItalic.otf": rd(GIL + "GilliusADF-BoldItalic.otf"),
                      "Fonts/Bask.otf": rd(BASK)})

# ---- 8. a font that lacks glyphs: the missing characters come from the reader's font
sub = TTFont(FF + "FreeMono.ttf")
from fontTools import subset
opts = subset.Options(); opts.layout_features = []
ss = subset.Subsetter(opts); ss.populate(text="ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz.")  # no digits
ss.subset(sub); bs = io.BytesIO(); sub.save(bs)
cssS = '@font-face { font-family: "Sub"; src: url("../Fonts/sub.ttf"); } .sub{font-family:Sub,serif}'
build("subset-font-missing-glyphs", {"Text/ch1.xhtml": xhtml("Subset", para("sub", "Subset (no digits in this font)") + para("p", "Reader default"), CSSLINK),
                    "Styles/style.css": cssS, "Fonts/sub.ttf": bs.getvalue()})
print("ok", sorted(os.listdir(OUT)))
