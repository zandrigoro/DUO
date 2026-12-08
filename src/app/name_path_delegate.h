#pragma once

#include <QSet>
#include <QString>
#include <QStyledItemDelegate>

namespace duo::app {

// A row of the "All tabs" and the history lists, two lines (task 018-fix-2): the name, drawn
// by the style (hover, selection), and under it the path in a smaller placeholder (grey) text,
// shortened to the root and the last folders (`shortPath`: "C:\…\Projects\DUO\src"). The
// full path is the row's tooltip.
// `boldRole` (0: none): a bool role that makes the name bold. `openedBehind` (may be null):
// the paths (`pathRole`) opened in a tab behind from this open of the list; those rows get a
// small grey dot at the right edge, painted (no font glyph: a character missing in the UI font
// costs the full font scan).
class NamePathDelegate : public QStyledItemDelegate
{
public:
    static constexpr int kOpenedMarkRoom = 12; // at the right edge, for the dot
    static constexpr int kLineGap = 1;         // between the name and the path line
    static constexpr int kPaddingCutDivisor = 3; // a third of the style's row padding goes

    NamePathDelegate(int pathRole, int boldRole, const QSet<QString> *openedBehind,
                     QObject *parent);

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    // The font of the path line: about 1 pt smaller than `font`.
    static QFont pathFont(const QFont &font);

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override;

private:
    int m_pathRole;
    int m_boldRole;
    const QSet<QString> *m_openedBehind;
};

} // namespace duo::app
