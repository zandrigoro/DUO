#pragma once

#include "duo/core/list/file_list_model.h"
#include "duo/core/search/column_filters.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QToolButton>
#include <QWidget>

#include <array>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QListView;
class QVBoxLayout;

namespace duo::core {
class PaneList;
}

namespace duo::app {

// The "Filters" button of the search row (task 036): "Filters" or "Filters (3)" with a painted
// ▾ after it (no glyph: the UI font has none, see DropArrowButton).
class FiltersButton : public QToolButton
{
    Q_OBJECT

public:
    explicit FiltersButton(QWidget *parent = nullptr);
    void setCount(int count);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// Paints a small ✕ (two lines) and a › chevron, in `color`, centred in `box`.
void paintCross(QPainter &painter, const QRectF &box, const QColor &color);
void paintChevron(QPainter &painter, const QRectF &box, const QColor &color, bool left = false);

// The rows of the Filters menu: one per column of PaneList::filterColumns(), each with its
// name, its filter (accent colour, right aligned, cut with …), ✕ when set and ›; a grey
// "(not shown)" for a column the pane does not show. Under a line, "Clear all filters" when
// any is set. Painted in one widget.
// Keys: ↑ ↓ move, → and Enter open the options, Esc closes the menu. Pointing at a row opens
// its options too.
class FilterMenuList : public QWidget
{
    Q_OBJECT

public:
    struct Row
    {
        std::optional<core::FileListColumn> column; // empty: "Clear all filters"
        QString name;
        QString value;
        bool notShown = false;
    };

    explicit FilterMenuList(QWidget *parent = nullptr);

    void setRows(std::vector<Row> rows);
    const std::vector<Row> &rows() const { return m_rows; }
    int currentRow() const { return m_current; }
    void setCurrentRow(int row);
    // The row of a column; -1 when it is not in the menu.
    int rowOf(core::FileListColumn column) const;
    QRect rowRect(int row) const;
    // The ✕ of a row (empty when its filter is not set).
    QRect crossRect(int row) const;

    QSize sizeHint() const override;

signals:
    void currentChanged(int row);   // by the mouse or a key
    void openRequested(int row);    // → or Enter on a column row, or a click
    void removeRequested(core::FileListColumn column);
    void clearAllRequested();
    void closeRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    int rowAt(const QPoint &point) const;
    int rowHeight() const;

    std::vector<Row> m_rows;
    int m_current = -1;
};

// The ticks of a list filter (Ext, Folder, Attributes): one row per value, with its count.
// A model, not an item widget, so 10,000 folders of search results open at once; "Find in the
// list" leaves out the rows that do not contain its text.
class CheckListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    static constexpr int KeyRole = Qt::UserRole + 1;
    static constexpr int CountRole = Qt::UserRole + 2;

    struct Entry
    {
        QString key;
        QString label;
        QString count; // as shown
        bool ticked = false;
    };

    using QAbstractListModel::QAbstractListModel;

    // New values reset the model; the same values update only the ticks and counts.
    void setEntries(std::vector<Entry> entries);
    void setFind(const QString &text);
    int allCount() const { return static_cast<int>(m_entries.size()); }
    int rowOfKey(const QString &key) const;
    void toggle(int row);
    void tickShown(); // every row shown now
    QSet<QString> tickedKeys() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;

private:
    void filterRows();

    std::vector<Entry> m_entries;
    std::vector<int> m_rows; // the entries shown
    QString m_find;
};

// The Filters menu and the options of one column beside it, in one popup (task 036). The
// options open to the right of the menu, or to the left when the screen has no room there.
// Every change goes to the pane's PaneList at once; the popup follows its state (refresh()).
// Keys in the options: ↑ ↓ move between the fields, ← (at the start of a field) and Esc go
// back to the menu, Space ticks. Deletes itself when closed.
class FilterPopup : public QWidget
{
    Q_OBJECT

public:
    FilterPopup(core::PaneList &list, QWidget *parent);
    ~FilterPopup() override;

    // Shows the menu with its top-left corner at `globalTopLeft`; with `column`, its options
    // are open too.
    void popup(const QPoint &globalTopLeft, std::optional<core::FileListColumn> column = std::nullopt);
    // Reads the pane's filters and counts again.
    void refresh();

    FilterMenuList *menu() const { return m_menu; }
    // The options shown now; nullptr when none are open.
    QWidget *options() const;
    std::optional<core::FileListColumn> optionsColumn() const { return m_column; }
    // Opens the options of a menu row; `focus`: the keyboard goes into them.
    void openOptions(int row, bool focus);
    // Closes the options; the keyboard goes back to the menu.
    void closeOptions();

    // The fields of the options, for tests (nullptr when the open options have none).
    QLineEdit *containsField() const { return m_contains; }
    QLineEdit *withoutField() const { return m_without; }
    QLineEdit *findField() const { return m_find; }
    QListView *listView() const { return m_listView; }
    CheckListModel *listModel() const { return m_listModel; }
    QCheckBox *groupBox(int group) const;
    QLineEdit *rangeField(bool to) const { return to ? m_sizeTo : m_sizeFrom; }
    QComboBox *unitBox(bool to) const { return to ? m_unitTo : m_unitFrom; }
    QDateEdit *dateField(bool to) const { return to ? m_dateTo : m_dateFrom; }
    QToolButton *clearLink() const { return m_clearLink; }
    QToolButton *allLink() const { return m_allLink; }
    QToolButton *noneLink() const { return m_noneLink; }

signals:
    void closed();

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void refreshMenu();
    void buildOptions();
    void refreshOptions();
    void place();
    // The options' widgets made into a filter, sent to the pane.
    void applyOptions();
    void setFilter(const core::ColumnFilter &filter);
    QToolButton *makeLink(const QString &text, QWidget *parent);
    QString startFolderName() const;

    core::PaneList &m_list;
    FilterMenuList *m_menu = nullptr;
    QWidget *m_optionsBox = nullptr;
    QPoint m_menuTopLeft; // global
    std::optional<core::FileListColumn> m_column;
    bool m_refreshing = false;
    bool m_refreshedNow = false; // by searchChanged, in this turn of the event loop

    // The fields of the open options (owned by m_optionsBox).
    QLineEdit *m_contains = nullptr;
    QLineEdit *m_without = nullptr;
    QLineEdit *m_find = nullptr;
    QListView *m_listView = nullptr;
    CheckListModel *m_listModel = nullptr;
    QToolButton *m_allLink = nullptr;
    QToolButton *m_noneLink = nullptr;
    std::array<QCheckBox *, 6> m_groups{};
    std::array<QLabel *, 6> m_groupCounts{};
    QLineEdit *m_sizeFrom = nullptr;
    QLineEdit *m_sizeTo = nullptr;
    QComboBox *m_unitFrom = nullptr;
    QComboBox *m_unitTo = nullptr;
    QDateEdit *m_dateFrom = nullptr;
    QDateEdit *m_dateTo = nullptr;
    QToolButton *m_clearLink = nullptr;
};

} // namespace duo::app
