#pragma once

#include "duo/core/platform/default_app_launcher.h"

#include <QList>
#include <QObject>
#include <QStringList>
#include <QThreadPool>

#include <memory>

namespace duo::core {

// What the user chose to open with their programs.
struct ItemsToOpen
{
    QStringList files = {}; // full paths
    int folders = 0;        // chosen with them; a folder opens in the pane, one at a time
};

// What came of it.
struct OpenReport
{
    struct Failure
    {
        QString path = {};
        platform::OpenResult result = {};
    };
    int files = 0;   // chosen
    int folders = 0; // chosen too, left out
    int opened = 0;
    QList<Failure> failures = {};

    bool overLimit() const;
};

// Opens files with the programs the system has for them (task 027), on worker threads, so a
// slow disk or a question of the system does not stop the window.
class FileOpener : public QObject
{
    Q_OBJECT

public:
    static constexpr int kMaxAtOnce = 10;

    explicit FileOpener(std::shared_ptr<platform::DefaultAppLauncher> launcher, QObject *parent = nullptr);
    // Waits for what is being opened.
    ~FileOpener() override;

    // The first kMaxAtOnce files, one after the other. Nothing chosen: no report either.
    void open(const ItemsToOpen &items);

signals:
    void finished(const duo::core::OpenReport &report);

private:
    std::shared_ptr<platform::DefaultAppLauncher> m_launcher;
    QThreadPool m_pool; // its own: one that waits for an answer does not hold up the lists
};

} // namespace duo::core
