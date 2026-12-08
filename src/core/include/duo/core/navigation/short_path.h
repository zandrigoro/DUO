#pragma once

#include <QChar>
#include <QString>

#include <functional>

namespace duo::core {

// A path shortened to fit `maxWidth` for display (task 018-fix-2): the root ("C:\",
// "\\server\share\", "/"), then "…", then as many of the LAST folders as fit, so
// "C:\Users\me\Projects\DUO\src" becomes "C:\…\Projects\DUO\src". A folder name is cut only
// when even root + "…" + the last name does not fit; then the last name is elided at its end.
// `width` measures a text (font metrics in the app, a character count in tests). Both "/" and
// "\" are taken as separators (the text is a display path); the result uses `separator`.
// Names are put in NFC.
QString shortPath(const QString &path, int maxWidth,
                  const std::function<int(const QString &)> &width, QChar separator);

} // namespace duo::core
