#include "duo/core/state/state_store.h"

#include <utility>

namespace duo::core {

StateStore::StateStore(QString filePath, QObject *parent)
    : QObject(parent)
    , m_file(std::move(filePath))
{
    connect(&m_file, &JsonFileStore::writeFailed, this, &StateStore::writeFailed);
}

void StateStore::setSnapshot(std::function<SavedState()> snapshot)
{
    if (!snapshot) {
        m_file.setSnapshot({});
        return;
    }
    m_file.setSnapshot([snapshot = std::move(snapshot)] { return json::toJson(snapshot()); });
}

StateStore::LoadResult StateStore::load(const SavedState &defaults)
{
    LoadResult result;
    result.state = defaults;
    if (!isEnabled())
        return result;

    const JsonFileStore::ReadResult file = JsonFileStore::read(filePath());
    if (file.broken) {
        result.broken = true;
        result.brokenCopy = file.brokenCopy;
        return result;
    }
    if (!file.object)
        return result; // no file

    json::StateReadResult read = json::StateReadResult::Invalid;
    SavedState state = json::savedStateFromJson(*file.object, defaults, &read);
    if (read == json::StateReadResult::Invalid) {
        result.broken = true;
        result.brokenCopy = JsonFileStore::renameBroken(filePath());
        return result;
    }
    result.state = std::move(state);
    result.fromFile = true;
    result.newerVersion = read == json::StateReadResult::NewerVersion;
    // What the file holds, in the form this DUO writes: a save of the same state is skipped,
    // so a newer version's file is only replaced after a real change.
    m_file.setOnDisk(json::toJson(result.state));
    return result;
}

} // namespace duo::core
