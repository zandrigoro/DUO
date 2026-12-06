#pragma once

namespace duo::app {

// Windows only; returns true and does nothing on other systems.
//
// Why: Qt 6.12 (and Qt `dev` as of 2026-12) calls QWindowsWindow::updateCustomTitlebar() on
// every window state change, even for windows with the normal system title bar. It paints a
// hidden image with two QFont::Thin requests: the system message font ("Segoe UI") and the
// icon font ("Segoe Fluent Icons", Windows 10: "Segoe MDL2 Assets"). Neither family has a Thin
// style, so the font match is not exact and Qt then reads every installed font once per
// process (QWindowsFontDatabase::populateFamilyAliases): ~0.7 s with ~1500 fonts, on the UI
// thread, inside the first WM_SIZE of a maximize. Windows shows the new area black meanwhile.
//
// What: registers our own tiny "Thin" fonts (tools/titlebar-font, embedded under :/fonts) with
// exactly these family names. The requests then match exactly and the full scan never runs.
// Each font has no visible glyphs (the image is never shown for a system title bar) and maps
// every BMP character to an empty glyph, so the title text needs no fallback font either.
// Only the Thin style is added; every other text still uses the system's own styles (the
// family's system styles are loaded before ours is added).
//
// Returns false when a request could not be covered (the message font is not one we ship a
// font for); the caller then falls back to FontWarmup.
//
// Remove when Qt stops calling updateCustomTitlebar() for windows with a system title bar.
bool registerTitleBarFonts();

} // namespace duo::app
