epubr font folder
=================

Put font files (.ttf, .otf, .ttc, .otc) here for books that ask for a font they do not contain
(for example "Comic Sans MS" or "Calibri"). Subfolders are searched too.

Lookup order for each font a book asks for:
  1. the font the book embeds itself (@font-face)
  2. fonts installed on the computer         (View > "Installed fonts if missing")
  3. the font folders, most personal first    (View > "epubr fonts if missing")
       %APPDATA%\epubr\fonts   (Linux/macOS: ~/.config/epubr/fonts)
       fonts\ or assets\fonts\ next to the program   <- this folder
  4. the reader's own serif/sans

Fonts are found by the family name inside the file, not by file name. If the exact family is missing, a
substitute is tried: Comic Sans MS -> Comic Relief, Arial -> Liberation Sans / Arimo, Times New Roman ->
Liberation Serif / Tinos, Calibri -> Carlito, Cambria -> Caladea, Georgia -> Gelasio, Courier New ->
Liberation Mono / Cousine, and a few more.

To choose your own substitutes, add a plain text file named aliases.txt to any font folder:

    # requested name = fonts to try, in order
    comic sans ms = Comic Relief, Comic Neue
    calibri = Carlito

Changes are picked up when the window regains focus, or press Reload fonts in Settings.

Comic Relief (included) is (c) 2013 The Comic Relief Project Authors, SIL Open Font License 1.1 (see OFL.txt).
Only fonts whose license allows redistribution should be placed in the copy that ships with the program.
