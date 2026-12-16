Fonts for epubr
===============

Put `.ttf`, `.otf`, `.ttc` or `.otc` files here when books request fonts they do not contain (for example, Comic Sans MS or Calibri). Subfolders are searched. epubr matches the font's internal family name, not its filename.

For each font named by a book, epubr tries:

1. A face embedded in the book (`@font-face`).
2. Installed fonts, if **Installed fonts if missing** is enabled.
3. epubr font folders, if **epubr fonts if missing** is enabled: `%APPDATA%\epubr\fonts` on Windows, `~/.config/epubr/fonts` (or `$XDG_CONFIG_HOME/epubr/fonts`) on Linux, then `fonts/` or `assets/fonts/` next to the executable. When running from the source tree, `assets/fonts/` in the working directory is also searched.
4. The reader's own serif or sans face.

If an exact family is unavailable, epubr can use substitutes (for example, Comic Sans MS → Comic Relief, Arial → Liberation Sans or Arimo, and Times New Roman → Liberation Serif or Tinos). To specify your own substitutes, create an `aliases.txt` file in a font folder:

    # requested name = fonts to try, in order
    comic sans ms = Comic Relief, Comic Neue
    calibri = Carlito

Font folders are reloaded when the window regains focus; you can also use **Reload fonts** in Settings.

Comic Relief is included under the SIL Open Font License 1.1; see `OFL.txt`. Only redistribute other fonts when their licenses allow it.
