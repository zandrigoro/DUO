#pragma once

#include <QSet>
#include <QString>
#include <QStyledItemDelegate>

namespace duo::app {

// A row of the "All tabs" and the history lists: the name, drawn by the style (hover,
// selection), then the full path in the placeholder (grey) colour, elided in the middle.
// `boldRole` (0: none): a bool role that makes the name bold. `openedBehind` (may be null):
// the paths (`pathRole`) opened in a tab behind from this open of the list; those rows get a
// small grey dot at the right edge, painted (no font glyph: a character missing in the UI font
// costs the full font scan).
class NamePathDelegate : public QStyledItemDelegate
{
public:
    static constexpr int kPathGap = 16;        // between the name and the path
    static constexpr int kOpenedMarkRoom = 12; // at the right edge, for the dot

    NamePathDelegate(int pathRole, int boldRole, const QSet<QString> *openedBehind,
                     QObject *parent);

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override;

private:
    int m_pathRole;
    int m_boldRole;
    const QSet<QString> *m_openedBehind;
};

} // namespace duo::app
