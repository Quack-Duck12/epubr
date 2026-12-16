"""Create cover-loading EPUB fixtures for test_covers.cpp.

The large red/blue covers make incorrect resizing visible; other files exercise
missing, corrupt, and invalid EPUB/cover handling. Usage: make_cover_fixtures.py <outdir>
"""
import io, os, sys, zipfile
from PIL import Image

out = sys.argv[1]
os.makedirs(out, exist_ok=True)

def picture(w, h, fmt):
    im = Image.new("RGB", (w, h), (220, 20, 20))
    im.paste((20, 20, 220), (w // 2, 0, w, h))
    b = io.BytesIO()
    im.save(b, fmt)
    return b.getvalue()

def epub(name, title, cover=None, cover_name="cover.jpg", declare_cover=True, cover_bytes=None):
    items = '<item id="c1" href="c1.xhtml" media-type="application/xhtml+xml"/>'
    meta = f'<dc:title>{title}</dc:title><dc:creator>Author of {title}</dc:creator><dc:language>en</dc:language><dc:identifier id="uid">id-{name}</dc:identifier>'
    if declare_cover:
        mt = "image/png" if cover_name.endswith(".png") else "image/jpeg"
        items += f'<item id="cover-image" href="{cover_name}" media-type="{mt}" properties="cover-image"/>'
    opf = ('<?xml version="1.0"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="uid">'
           f'<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">{meta}</metadata><manifest>{items}</manifest>'
           '<spine><itemref idref="c1"/></spine></package>')
    z = zipfile.ZipFile(os.path.join(out, name), "w")
    z.writestr("mimetype", "application/epub+zip", zipfile.ZIP_STORED)
    z.writestr("META-INF/container.xml", '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
    z.writestr("OEBPS/content.opf", opf)
    z.writestr("OEBPS/c1.xhtml", '<html xmlns="http://www.w3.org/1999/xhtml"><body><p>Hello</p></body></html>')
    data = cover_bytes if cover_bytes is not None else cover
    if data is not None:
        z.writestr("OEBPS/" + cover_name, data)
    z.close()

jpg = picture(1200, 1800, "JPEG")
png = picture(1200, 1800, "PNG")
for i in range(24):
    epub(f"big{i:02d}.epub", f"Big {i}", jpg if i % 2 == 0 else png, "cover.jpg" if i % 2 == 0 else "cover.png")
epub("small.epub", "Small", picture(200, 300, "PNG"), "cover.png")
epub("nocover.epub", "No cover", declare_cover=False)
epub("corrupt.epub", "Corrupt cover", cover_bytes=b"this is not a picture at all, just text bytes " * 20)
epub("missing.epub", "Missing cover file", cover=None)
open(os.path.join(out, "notazip.epub"), "wb").write(b"definitely not a zip file" * 10)
print("fixtures in", out)
