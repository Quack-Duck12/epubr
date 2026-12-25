#!/usr/bin/env python3
"""Build EPUB and image fixtures for the V14 regression tests.

EPUBs cover font restoration and identity edge cases; generated/pictures/ contains valid,
truncated, and malformed images with reference RGBA output for decoder tests.
The bundled Comic Relief fonts stand in for otherwise unrelated test faces.
"""
import zipfile, hashlib, os, binascii, re

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "generated", "books"); os.makedirs(OUT, exist_ok=True)   # removed by make clean
F1 = open(os.path.join(HERE, "../../assets/fonts/ComicRelief-Regular.ttf"), "rb").read()   # stands in for CinzelRegular
F2 = open(os.path.join(HERE, "../../assets/fonts/ComicRelief-Bold.ttf"), "rb").read()      # stands in for YoungSerifRegular

def adobe(data, ident):
    key = binascii.unhexlify(ident.replace("urn:uuid:", "").replace("-", ""))
    d = bytearray(data)
    for i in range(min(1024, len(d))): d[i] ^= key[i % 16]
    return bytes(d)

def idpf(data, ident):
    key = hashlib.sha1("".join(ident.split()).encode()).digest()
    d = bytearray(data)
    for i in range(min(1040, len(d))): d[i] ^= key[i % 20]
    return bytes(d)

ALG_ADOBE = "http://ns.adobe.com/pdf/enc#RC"
ALG_IDPF = "http://www.idpf.org/2008/embedding"
ALG_DRM = "http://www.w3.org/2001/04/xmlenc#aes128-cbc"

def enc_xml(entries):
    body = "".join(f'<enc:EncryptedData xmlns:enc="http://www.w3.org/2001/04/xmlenc#"><enc:EncryptionMethod Algorithm="{a}"/>'
                   f'<enc:CipherData><enc:CipherReference URI="{u}"/></enc:CipherData></enc:EncryptedData>' for u, a in entries)
    return f'<?xml version="1.0"?><encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container">{body}</encryption>'

PAGE_CSS = ("@font-face { font-family: CinzelRegular; src: url(fonts/00001.ttf); }\n"
            "@font-face { font-family: CinzelRegular; src: url(fonts/00001.ttf); }\n"
            "@font-face { font-family: YoungSerifRegular; src: url(fonts/00002.ttf); }\n")
USE_CSS = "h2 { font-family: CinzelRegular; }\np { font-family: YoungSerifRegular; }\n"
NOUSE_CSS = "h2 { font-family: inherit; }\np { font-family: inherit; }\n"

def chapter(n):
    return (f'<?xml version="1.0" encoding="utf-8"?><html xmlns="http://www.w3.org/1999/xhtml"><head><title>c{n}</title>'
            f'<link rel="stylesheet" href="page_styles.css"/><link rel="stylesheet" href="stylesheet.css"/></head><body>'
            f'<h2>CHAPTER {n}</h2><p>Hello, my name is Wesley and this is chapter {n} of the pen pal letters.</p>'
            f'<p>Another paragraph so there is more than one run of text to check.</p></body></html>')

def build(name, *, idents, unique_attr, enc, fonts, css, page_css=PAGE_CSS, font_href1="fonts/00001.ttf", extra=None):
    """idents: list of (id or None, text). fonts: {zip path: bytes}. enc: list of (uri, alg) or None."""
    idl = "".join((f'<dc:identifier id="{i}">{t}</dc:identifier>' if i else f'<dc:identifier>{t}</dc:identifier>') for i, t in idents)
    opf = (f'<?xml version="1.0" encoding="utf-8"?><package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="{unique_attr}">'
           f'<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">{idl}<dc:title>{name}</dc:title><dc:creator>Test</dc:creator><dc:language>en</dc:language></metadata>'
           '<manifest><item id="c1" href="c1.xhtml" media-type="application/xhtml+xml"/><item id="c2" href="c2.xhtml" media-type="application/xhtml+xml"/>'
           '<item id="css1" href="page_styles.css" media-type="text/css"/><item id="css2" href="stylesheet.css" media-type="text/css"/>'
           + "".join(f'<item id="f{i}" href="{p}" media-type="application/x-font-truetype"/>' for i, p in enumerate(fonts))
           + '<item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/></manifest><spine toc="ncx"><itemref idref="c1"/><itemref idref="c2"/></spine></package>')
    ncx = ('<?xml version="1.0"?><ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1"><head/><docTitle><text>t</text></docTitle><navMap>'
           '<navPoint id="n1" playOrder="1"><navLabel><text>One</text></navLabel><content src="c1.xhtml"/></navPoint>'
           '<navPoint id="n2" playOrder="2"><navLabel><text>Two</text></navLabel><content src="c2.xhtml"/></navPoint></navMap></ncx>')
    p = os.path.join(OUT, name + ".epub")
    with zipfile.ZipFile(p, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip", zipfile.ZIP_STORED)
        z.writestr("META-INF/container.xml", '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
        if enc is not None: z.writestr("META-INF/encryption.xml", enc_xml(enc))
        z.writestr("content.opf", opf); z.writestr("toc.ncx", ncx)
        z.writestr("c1.xhtml", chapter(1)); z.writestr("c2.xhtml", chapter(2))
        z.writestr("page_styles.css", page_css); z.writestr("stylesheet.css", css)
        for fp, data in fonts.items(): z.writestr(fp, data)
    return p

UUID = "urn:uuid:4b235bc0-4d8d-452f-a1ab-f8689fe6584e"
# 1. like The Alpha's Pen Pal: Adobe fonts, the unique-identifier names the SECOND dc:identifier, the CSS uses both fonts
build("fonts-adobe-obfuscated", idents=[(None, "MOBI-ASIN:B0TEST"), ("uuid_id", UUID), (None, "calibre:99")], unique_attr="uuid_id",
      enc=[("fonts/00001.ttf", ALG_ADOBE), ("fonts/00002.ttf", ALG_ADOBE)],
      fonts={"fonts/00001.ttf": adobe(F1, UUID), "fonts/00002.ttf": adobe(F2, UUID)}, css=USE_CSS)
# 2. the same book as it really is: fonts load fine but no rule names them
build("fonts-embedded-but-unused", idents=[(None, "MOBI-ASIN:B0TEST"), ("uuid_id", UUID)], unique_attr="uuid_id",
      enc=[("fonts/00001.ttf", ALG_ADOBE), ("fonts/00002.ttf", ALG_ADOBE)],
      fonts={"fonts/00001.ttf": adobe(F1, UUID), "fonts/00002.ttf": adobe(F2, UUID)}, css=NOUSE_CSS)
# 3. IDPF obfuscation, identifier with surrounding white space
IDP = "urn:isbn:978-1-23456-789-7 \n "
build("fonts-idpf-obfuscated", idents=[("bid", IDP)], unique_attr="bid", enc=[("fonts/00001.ttf", ALG_IDPF), ("fonts/00002.ttf", ALG_IDPF)],
      fonts={"fonts/00001.ttf": idpf(F1, IDP), "fonts/00002.ttf": idpf(F2, IDP)}, css=USE_CSS)
# 4. IDPF with a unique-identifier that is NOT the first identifier (the key must come from the named one)
build("fonts-idpf-second-identifier", idents=[("other", "urn:uuid:11111111-2222-4333-8444-555555555555"), ("real", "urn:uuid:aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee")], unique_attr="real",
      enc=[("fonts/00001.ttf", ALG_IDPF), ("fonts/00002.ttf", ALG_IDPF)],
      fonts={"fonts/00001.ttf": idpf(F1, "urn:uuid:aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"), "fonts/00002.ttf": idpf(F2, "urn:uuid:aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee")}, css=USE_CSS)
# 5. unique-identifier names an id that does not exist: other identifiers are tried, and it must be reported
build("fonts-unique-identifier-not-found", idents=[("x", "calibre:1"), ("y", UUID)], unique_attr="nothere",
      enc=[("fonts/00001.ttf", ALG_ADOBE), ("fonts/00002.ttf", ALG_ADOBE)],
      fonts={"fonts/00001.ttf": adobe(F1, UUID), "fonts/00002.ttf": adobe(F2, UUID)}, css=USE_CSS)
# 6. the identifier is wrong for the key: nothing restores the font
build("fonts-wrong-key", idents=[("uuid_id", "urn:uuid:99999999-9999-4999-8999-999999999999")], unique_attr="uuid_id",
      enc=[("fonts/00001.ttf", ALG_ADOBE), ("fonts/00002.ttf", ALG_ADOBE)],
      fonts={"fonts/00001.ttf": adobe(F1, UUID), "fonts/00002.ttf": adobe(F2, UUID)}, css=USE_CSS)
# 7. DRM-style algorithm: must be refused, not mangled
build("fonts-drm-encrypted", idents=[("uuid_id", UUID)], unique_attr="uuid_id", enc=[("fonts/00001.ttf", ALG_DRM), ("fonts/00002.ttf", ALG_DRM)],
      fonts={"fonts/00001.ttf": F1, "fonts/00002.ttf": F2}, css=USE_CSS)
# 8. the stylesheet names a font file that is not in the book
build("fonts-file-missing", idents=[("uuid_id", UUID)], unique_attr="uuid_id", enc=None, fonts={"fonts/00002.ttf": F2}, css=USE_CSS)
# 9. encryption.xml spells the path in another letter case than the archive
build("fonts-path-case-mismatch", idents=[("uuid_id", UUID)], unique_attr="uuid_id", enc=[("Fonts/00001.ttf", ALG_ADOBE), ("fonts/00002.ttf", ALG_ADOBE)],
      fonts={"fonts/00001.ttf": adobe(F1, UUID), "fonts/00002.ttf": adobe(F2, UUID)}, css=USE_CSS)
print("fixtures written to", OUT, sorted(os.listdir(OUT)))


# ---------------------------------------------------------------- pictures for the image decoder tests
import struct, zlib
from PIL import Image, ImageDraw
PICS = os.path.join(HERE, "generated", "pictures"); os.makedirs(PICS, exist_ok=True)
im = Image.new("RGB", (240, 160))
dr = ImageDraw.Draw(im)
for y in range(160):
    dr.line([(0, y), (239, y)], fill=(y * 255 // 159, 80, 255 - y * 255 // 159))
dr.ellipse((60, 30, 180, 130), outline=(255, 255, 0), width=6)
dr.rectangle((10, 10, 70, 50), fill=(0, 200, 0))
def save(name, img, **kw):
    path = os.path.join(PICS, name); img.save(path, **kw)
    ref = Image.open(path).convert("RGBA")           # what a reference decoder (PIL) makes of the same bytes
    open(path + ".rgba", "wb").write(ref.tobytes()); open(path + ".size", "w").write(f"{ref.width} {ref.height}")
save("photo.jpg", im, quality=90)
save("photo-prog.jpg", im, quality=85, progressive=True)
save("photo.png", im.convert("RGBA"))
save("onebit.png", im.convert("L").point(lambda v: 255 if v > 110 else 0).convert("1"))
save("photo.bmp", im)
save("photo.gif", im.convert("P", palette=Image.ADAPTIVE, colors=64))
raw = open(os.path.join(PICS, "photo.jpg"), "rb").read()
open(os.path.join(PICS, "truncated.jpg"), "wb").write(raw[: len(raw) // 2])
open(os.path.join(PICS, "garbage.bin"), "wb").write(bytes((i * 37 + 11) & 255 for i in range(4096)))
def chunk(t, d): c = struct.pack(">I", len(d)) + t + d; return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
bomb = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 30000, 30000, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(b"\x00" * 16)) + chunk(b"IEND", b"")
open(os.path.join(PICS, "bomb.png"), "wb").write(bomb)
print("pictures written to", PICS)
