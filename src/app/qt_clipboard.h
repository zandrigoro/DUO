#pragma once

#include <QClipboard>
#include <QGuiApplication>

#include "duo/core/actions/file_clipboard.h"

namespace duo::app {

// Qt's clipboard for Core (task 026).
class QtClipboard : public core::SystemClipboard
{
public:
    const QMimeData *data() const override { return QGuiApplication::clipboard()->mimeData(); }
    void setData(std::unique_ptr<QMimeData> data) override
    {
        QGuiApplication::clipboard()->setMimeData(data.release()); // takes ownership
    }
    void clear() override { QGuiApplication::clipboard()->clear(); }
};

} // namespace duo::app
