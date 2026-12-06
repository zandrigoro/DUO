#pragma once

#include <QObject>

namespace duo::core {

// App-wide list settings shared by both panes. In memory only (not saved between runs yet).
class ListSettings : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // "Show hidden": one switch for hidden and system objects. Default off.
    bool showHidden() const { return m_showHidden; }
    // Emits showHiddenChanged() once for a real change, nothing for the current value.
    void setShowHidden(bool show);

signals:
    void showHiddenChanged(bool show);

private:
    bool m_showHidden = false;
};

} // namespace duo::core
