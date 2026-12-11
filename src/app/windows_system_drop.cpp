#include "system_drop.h"

#include <QMimeData>
#include <QWindowsMimeConverter>
#include <QtEndian>

#include <algorithm>
#include <cstring>

#include "duo/core/platform/clipboard_files.h"
#include "file_action_texts.h"

#include <qt_windows.h>
#include <objidl.h>
#include <shlobj.h>

namespace duo::app {

namespace {

const QString kHintMime = QStringLiteral("application/x-duo-windows-drop-hint");
const QString kShowsText = QStringLiteral("application/x-qt-windows-mime;value=\"IsShowingText\"");

FORMATETC formatOf(UINT format)
{
    return {static_cast<CLIPFORMAT>(format), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
}

// Qt hands the data object of Windows to the converters of mime types and to nobody else. This one
// - gives CF_HDROP as it is;
// - writes m_hint into the data object when it is asked whether it has kHintMime.
class DropConverter : public QWindowsMimeConverter
{
public:
    bool setHint(const QMimeData &data, const DROPDESCRIPTION &hint)
    {
        m_hint = hint;
        return data.hasFormat(kHintMime);
    }

    bool canConvertFromMime(const FORMATETC &, const QMimeData *) const override { return false; }
    bool convertFromMime(const FORMATETC &, const QMimeData *, STGMEDIUM *) const override { return false; }
    QList<FORMATETC> formatsForMime(const QString &, const QMimeData *) const override { return {}; }
    QString mimeForFormat(const FORMATETC &) const override { return {}; }

    bool canConvertToMime(const QString &mime, IDataObject *data) const override
    {
        if (mime == kHintMime)
            return writeHint(data);
        FORMATETC format = formatOf(CF_HDROP);
        return mime == QLatin1String(core::platform::kWindowsFileList) && data->QueryGetData(&format) == S_OK;
    }

    QVariant convertToMime(const QString &mime, IDataObject *data, QMetaType) const override
    {
        FORMATETC format = formatOf(CF_HDROP);
        STGMEDIUM medium = {};
        if (mime != QLatin1String(core::platform::kWindowsFileList) || data->GetData(&format, &medium) != S_OK)
            return {};
        QByteArray block;
        if (const void *bytes = GlobalLock(medium.hGlobal)) {
            block = QByteArray(static_cast<const char *>(bytes), static_cast<qsizetype>(GlobalSize(medium.hGlobal)));
            GlobalUnlock(medium.hGlobal);
        }
        ReleaseStgMedium(&medium);
        return block;
    }

private:
    bool writeHint(IDataObject *data) const
    {
        static const UINT format = RegisterClipboardFormatW(CFSTR_DROPDESCRIPTION);
        const HGLOBAL memory = GlobalAlloc(GHND, sizeof(DROPDESCRIPTION));
        if (!memory)
            return false;
        if (void *bytes = GlobalLock(memory)) {
            std::memcpy(bytes, &m_hint, sizeof(m_hint));
            GlobalUnlock(memory);
        }
        FORMATETC description = formatOf(format);
        STGMEDIUM medium = {};
        medium.tymed = TYMED_HGLOBAL;
        medium.hGlobal = memory;
        if (data->SetData(&description, &medium, TRUE) == S_OK)
            return true; // the memory is the object's now
        GlobalFree(memory);
        return false;
    }

    DROPDESCRIPTION m_hint = {DROPIMAGE_INVALID, L"", L""};
};

DropConverter *systemDrop = nullptr;

void put(wchar_t (&to)[MAX_PATH], const QString &text)
{
    const qsizetype length = std::min<qsizetype>(text.size(), MAX_PATH - 1);
    text.left(length).toWCharArray(to);
    to[length] = L'\0';
}

} // namespace

SystemDrop::SystemDrop()
{
    systemDrop = new DropConverter; // known to Qt from here on
}

SystemDrop::~SystemDrop()
{
    delete systemDrop; // leaves Qt's list of converters while Qt is still there
    systemDrop = nullptr;
}

bool showSystemDropHint(const QMimeData &data, core::DropEffect effect, const QString &folder)
{
    // Only the drags made with the shell's helper draw a text, and only when the user has it on.
    if (!systemDrop || !data.hasFormat(kShowsText))
        return false;
    const QByteArray shows = data.data(kShowsText);
    if (shows.size() < qsizetype(sizeof(quint32)) || qFromLittleEndian<quint32>(shows.constData()) == 0)
        return false;
    DROPDESCRIPTION hint = {DROPIMAGE_INVALID, L"", L""};
    if (effect != core::DropEffect::None) {
        hint.type = effect == core::DropEffect::Copy ? DROPIMAGE_COPY : DROPIMAGE_MOVE;
        // "%1" is where Windows puts the name, in the accent colour.
        put(hint.szMessage, FileActionTexts::dropHint(effect, folder.isEmpty() ? QString() : QStringLiteral("%1")));
        put(hint.szInsert, folder);
    }
    return systemDrop->setHint(data, hint);
}

} // namespace duo::app
