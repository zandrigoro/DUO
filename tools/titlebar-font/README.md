# titlebar-font (Windows workaround)

`make_titlebar_fonts.py` writes the three tiny fonts in `src/app/resources/fonts/`:

| File | Family | Style |
|---|---|---|
| `segoe-ui-thin.ttf` | Segoe UI | Thin (weight 100) |
| `segoe-fluent-icons-thin.ttf` | Segoe Fluent Icons | Thin (weight 100) |
| `segoe-mdl2-assets-thin.ttf` | Segoe MDL2 Assets | Thin (weight 100) |

They are made from scratch by the script (Python standard library only, no third-party font
data). Each has two glyphs, `.notdef` (a box, never used) and one **empty** glyph that every
BMP character maps to. Nothing drawn with them is visible.

## Why

Qt 6.12 paints a hidden image of its own title bar on every window state change, also for
windows with the normal system title bar (`QWindowsWindow::updateCustomTitlebar()`). It asks
for the system message font and the icon font at `QFont::Thin`. Those families have no Thin
style, so Qt's font match is not exact, and Qt then reads every installed font once per process
(~0.7 s on a PC with ~1500 fonts), on the UI thread, inside the first maximize. Windows shows
the new window area black meanwhile.

The app (`src/app/titlebar_fonts.cpp`, Windows only) registers these fonts at startup, after
the system styles of the same family are loaded. The two requests then match exactly and the
full font scan does not run. All other text keeps using the system fonts (only a Thin style is
added). The family names are used only so that Qt's lookup matches; the fonts contain no
Microsoft font data.

Remove the fonts, this tool and `titlebar_fonts.*` when Qt stops calling
`updateCustomTitlebar()` for windows with a system title bar.

## Regenerate

From the repository root:

```powershell
python tools/titlebar-font/make_titlebar_fonts.py
```

The output is deterministic (same bytes every run).
