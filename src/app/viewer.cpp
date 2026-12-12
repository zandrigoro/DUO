#include "viewer.h"

#include <QAbstractScrollArea>
#include <QBoxLayout>
#include <QComboBox>
#include <QFileInfo>
#include <QFile>
#include <QDateTime>
#include <QFontDatabase>
#include <QFuture>
#include <QImageReader>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QWheelEvent>
#include <cmath>

namespace duo::app {

namespace {

QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QString fields(const QStringList &parts)
{
    return parts.join(QStringLiteral(" · "));
}

struct Preview
{
    QFileInfo info;
    QImage image;
    core::PreviewKind kind = core::PreviewKind::Card;
    core::Encoding encoding = core::Encoding::Utf8;
};

Preview load(const QString &path, const std::atomic_bool &cancel)
{
    Preview result;
    QFile file(path);
    result.info = QFileInfo(path);
    if (cancel || !result.info.isFile() || !file.open(QIODevice::ReadOnly))
        return result;
    const auto bytes = file.peek(8192);
    result.kind = core::previewKind(result.info.suffix(), bytes);
    QImageReader reader(&file);
    reader.setAutoTransform(true);
    if (result.kind == core::PreviewKind::Picture || reader.canRead()) {
        if (!cancel)
            result.image = reader.read();
        result.kind = result.image.isNull() ? core::PreviewKind::Card : core::PreviewKind::Picture;
    } else if (result.kind == core::PreviewKind::Text) {
        result.encoding = core::detectEncoding(bytes);
    }
    result.info.stat();
    return result;
}

} // namespace

// Scroll in image pixels or logical text lines. Only the visible text is laid out.
class PreviewArea final : public QAbstractScrollArea
{
public:
    explicit PreviewArea(QWidget *parent) : QAbstractScrollArea(parent)
    {
        setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        setFrameShape(NoFrame);
        connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { requestPage(); });
    }

    QImage picture;
    double zoom = 0; // zero means fit
    bool wrap = false;
    std::function<void()> zoomChanged;
    std::shared_ptr<core::TextIndex> index;
    QStringList page;
    int first = 0;
    bool painted = false;

    ~PreviewArea() override
    {
        if (m_read)
            *m_read = true;
    }

    void clear()
    {
        if (m_read)
            *m_read = true;
        picture = {};
        index.reset();
        page.clear();
        painted = false;
        first = 0;
        zoom = 0;
        verticalScrollBar()->setRange(0, 0);
        horizontalScrollBar()->setRange(0, 0);
        viewport()->update();
    }

    void sync()
    {
        const int height = viewport()->height();
        const int width = viewport()->width();
        int content = 0;
        int rows = 0;
        int step = height;
        if (!picture.isNull()) {
            const QSize scaled = picture.size() * scale();
            content = scaled.width();
            rows = scaled.height();
        } else if (index) {
            step = qMax(1, height / fontMetrics().lineSpacing());
            rows = int(qMin<qint64>(INT_MAX, qMax(index->lines(), qint64(page.size()))));
            if (!wrap) {
                const QFontMetrics metrics = fontMetrics();
                for (const auto &line : std::as_const(page))
                    content = qMax(content, gutter() + metrics.size(Qt::TextExpandTabs, line).width() + 12);
            }
        }
        horizontalScrollBar()->setPageStep(width);
        horizontalScrollBar()->setRange(0, qMax(0, content - width));
        verticalScrollBar()->setPageStep(step);
        verticalScrollBar()->setRange(0, qMax(0, rows - (wrap && index ? 1 : step)));
        viewport()->update();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QAbstractScrollArea::resizeEvent(event);
        sync();
    }

    void wheelEvent(QWheelEvent *event) override
    {
        if (!picture.isNull() && event->modifiers().testFlag(Qt::ControlModifier)) {
            zoom = qBound(0.01, scale() * std::pow(1.2, event->angleDelta().y() / 120.0), 16.0);
            zoomChanged();
            event->accept();
        } else {
            QAbstractScrollArea::wheelEvent(event);
        }
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(viewport());
        const QRect box = viewport()->rect();
        painter.fillRect(box, palette().base());
        const int x = horizontalScrollBar()->value();
        if (!picture.isNull()) {
            const QSize size = picture.size() * scale();
            const QPoint top(qMax(0, (box.width() - size.width()) / 2) - x,
                             qMax(0, (box.height() - size.height()) / 2) - verticalScrollBar()->value());
            painter.setRenderHint(QPainter::SmoothPixmapTransform, scale() < 1);
            painter.drawImage(QRect(top, size), picture);
        } else if (index) {
            painted = !page.isEmpty();
            const int margin = gutter();
            const int lineHeight = fontMetrics().lineSpacing();
            const int flags = int(Qt::AlignLeft) | int(Qt::TextExpandTabs) | (wrap ? int(Qt::TextWrapAnywhere) : 0);
            int y = 4;
            int number = first;
            for (const auto &line : std::as_const(page)) {
                if (y >= box.height())
                    break;
                painter.setPen(palette().placeholderText().color());
                painter.drawText(0, y, margin - 12, lineHeight, Qt::AlignRight, QString::number(++number));
                painter.save();
                painter.setClipRect(margin, y, box.width(), box.height());
                painter.setPen(palette().text().color());
                QRect bounds;
                painter.drawText(QRect(margin - x, y, qMax(1, box.width() - margin + x), box.height()),
                                 flags, line, &bounds);
                painter.restore();
                y += qMax(lineHeight, bounds.height());
            }
        }
    }

private:
    int gutter() const
    {
        return 20 + fontMetrics().horizontalAdvance(u'0') * int(qMax<qsizetype>(3, QString::number(index->lines()).size()));
    }

    double scale() const
    {
        if (zoom > 0)
            return zoom;
        return qMin(1.0, qMin(double(viewport()->width()) / picture.width(),
                              double(viewport()->height()) / picture.height()));
    }

    void requestPage()
    {
        if (!index)
            return;
        if (m_read)
            *m_read = true;
        m_read = std::make_shared<std::atomic_bool>(false);
        const int row = verticalScrollBar()->value();
        QtFuture::makeReadyVoidFuture().then(QtFuture::Launch::Async, [text = index, row, stop = m_read] {
            return text->page(row, 256, *stop);
        }).then(this, [this, row, stop = m_read](QStringList lines) {
            if (!*stop) {
                first = row;
                page = std::move(lines);
                sync();
            }
        });
    }

    std::shared_ptr<std::atomic_bool> m_read;
};

Viewer::Viewer(QWidget *parent) : QWidget(parent)
{
    setFocusPolicy(Qt::ClickFocus);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    auto *header = new QHBoxLayout;
    layout->addLayout(header);
    m_name = new QLabel(this);
    m_name->setTextFormat(Qt::PlainText);
    m_name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget(m_name, 1);
    const auto button = [this, header](const QString &text) {
        auto *b = new QPushButton(text, this);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCheckable(true);
        b->setMinimumWidth(0);
        b->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        header->addWidget(b);
        return b;
    };
    m_fit = button(tr("Fit"));
    m_actual = button(tr("100%"));
    m_wrap = button(tr("Wrap lines"));
    m_encodingLabel = new QLabel(tr("Encoding"), this);
    header->addWidget(m_encodingLabel);
    m_encoding = new QComboBox(this);
    m_encoding->addItems({QStringLiteral("UTF-8"), QStringLiteral("UTF-16 LE"), QStringLiteral("UTF-16 BE"),
                          tr("System"), QStringLiteral("Windows-1251")});
    m_encoding->setFocusPolicy(Qt::NoFocus);
    m_encoding->setToolTip(tr("Encoding"));
    header->addWidget(m_encoding);
    auto *close = button(QStringLiteral("✕"));
    close->setFixedWidth(30);
    close->setToolTip(tr("Close viewer (Esc)"));
    close->setCheckable(false);
    connect(close, &QPushButton::clicked, this, &Viewer::dismissed);
    m_area = new PreviewArea(this);
    m_area->setFocusPolicy(Qt::NoFocus);
    m_area->zoomChanged = [this] { updateZoom(); };
    layout->addWidget(m_area, 1);
    m_card = new QWidget(this);
    auto *card = new QVBoxLayout(m_card);
    card->addStretch();
    auto *icon = new QLabel(m_card);
    icon->setPixmap(style()->standardIcon(QStyle::SP_FileIcon).pixmap(64));
    card->addWidget(icon, 0, Qt::AlignCenter);
    m_details = new QLabel(m_card);
    m_details->setTextFormat(Qt::PlainText);
    m_details->setWordWrap(true);
    m_details->setAlignment(Qt::AlignCenter);
    card->addWidget(m_details);
    auto *open = new QPushButton(tr("Open (Enter)"), m_card);
    open->setFocusPolicy(Qt::NoFocus);
    card->addWidget(open, 0, Qt::AlignCenter);
    card->addStretch();
    layout->addWidget(m_card, 1);
    connect(open, &QPushButton::clicked, this, &Viewer::openRequested);
    m_status = new QLabel(this);
    layout->addWidget(m_status);
    connect(m_fit, &QPushButton::clicked, this, [this] { m_area->zoom = 0; updateZoom(); });
    connect(m_actual, &QPushButton::clicked, this, [this] { m_area->zoom = 1; updateZoom(); });
    connect(m_wrap, &QPushButton::toggled, this, [this](bool on) { m_area->wrap = on; m_area->sync(); });
    connect(m_encoding, &QComboBox::activated, this, [this](int which) { startText(core::Encoding(which)); });
}

void Viewer::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        emit neighbourActivated();
    else
        QWidget::mousePressEvent(event);
}

void Viewer::keyPressEvent(QKeyEvent *event)
{
    if (m_card->isVisible() && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        if (!event->isAutoRepeat())
            emit openRequested();
        return;
    }
    QWidget::keyPressEvent(event);
}

bool Viewer::textPainted() const
{
    return m_area->painted;
}

void Viewer::updateZoom()
{
    const double zoom = m_area->zoom;
    m_fit->setChecked(!zoom);
    m_actual->setChecked(zoom == 1);
    m_area->sync();
    m_status->setText(fields({m_dimensions, zoom ? tr("%1%").arg(QLocale().toString(qRound(zoom * 100))) : tr("fitted")}));
}

void Viewer::cancel()
{
    if (m_cancel)
        *m_cancel = true;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_area->clear();
}

Viewer::~Viewer()
{
    if (m_cancel)
        *m_cancel = true;
}

void Viewer::follow(const QString &path, bool folder)
{
    if (path == m_path && folder == m_folder)
        return;
    cancel();
    m_path = path;
    m_folder = folder;
    m_status->clear();
    m_name->setText(QFileInfo(path).fileName());
    m_name->setToolTip(m_name->text());
    for (QWidget *widget : QList<QWidget *>{m_card, m_fit, m_actual, m_wrap, m_encoding, m_encodingLabel})
        widget->hide();
    m_area->show();
    if (path.isEmpty())
        return;
    if (folder) {
        emit folderStatus(tr("Counting items in “%1”…").arg(m_name->text()));
        QtFuture::makeReadyVoidFuture().then(QtFuture::Launch::Async, [path, stop = m_cancel] {
            return core::countFolder(path, *stop);
        }).then(this, [this, stop = m_cancel](std::optional<core::FolderTotals> totals) {
            if (*stop || !totals)
                return;
            const auto [files, folders, bytes] = *totals;
            emit folderStatus(tr("“%1”: %2, %3, %4").arg(m_name->text(), tr("%Ln file(s)", nullptr, int(files)),
                                                       tr("%Ln folder(s)", nullptr, int(folders)), sizeText(bytes)));
        });
        return;
    }
    QtFuture::makeReadyVoidFuture().then(QtFuture::Launch::Async, [path, stop = m_cancel] {
        return load(path, *stop);
    }).then(this, [this, stop = m_cancel](Preview result) {
        if (*stop)
            return;
        const auto &info = result.info;
        if (result.kind == core::PreviewKind::Picture) {
            m_area->picture = std::move(result.image);
            m_dimensions = fields({tr("%1×%2").arg(m_area->picture.width()).arg(m_area->picture.height()),
                                   sizeText(info.size())});
            m_fit->show();
            m_actual->show();
            updateZoom();
        } else if (result.kind == core::PreviewKind::Text) {
            m_wrap->show();
            m_encoding->show();
            m_encodingLabel->show();
            startText(result.encoding);
        } else {
            const auto date = [](const QDateTime &time) {
                return QLocale::system().toString(time, QLocale::ShortFormat);
            };
            const QString why = info.suffix().isEmpty() ? tr("No preview available")
                                                        : tr("No preview for .%1 files").arg(info.suffix());
            QStringList metadata{sizeText(info.size()), tr("Modified %1").arg(date(info.lastModified()))};
            if (info.birthTime().isValid())
                metadata << tr("Created %1").arg(date(info.birthTime()));
            m_details->setText(QStringList{info.fileName(), why, fields(metadata)}.join(u'\n'));
            m_area->hide();
            m_card->show();
        }
    });
}

void Viewer::startText(core::Encoding encoding)
{
    cancel();
    m_encoding->setCurrentIndex(int(encoding));
    m_status->setText(tr("Counting lines…"));
    auto index = std::make_shared<core::TextIndex>(m_path, encoding);
    m_area->index = index;
    QtFuture::makeReadyVoidFuture().then(QtFuture::Launch::Async, [index, stop = m_cancel] {
        return index->page(0, 256, *stop);
    }).then(this, [this, index, stop = m_cancel](QStringList lines) {
        if (*stop)
            return;
        m_area->page = std::move(lines);
        m_area->sync();
        auto *progress = new QTimer(this);
        connect(progress, &QTimer::timeout, this, [this, stop, progress] {
            if (*stop)
                progress->deleteLater();
            else
                m_area->sync();
        });
        progress->start(200);
        QtFuture::makeReadyVoidFuture().then(QtFuture::Launch::Async, [index, stop] {
            index->scan(*stop);
        }).then(this, [this, index, stop, progress] {
            if (*stop)
                return;
            progress->deleteLater();
            m_area->sync();
            m_status->setText(fields({tr("%Ln line(s)", nullptr, int(index->lines())), m_encoding->currentText()}));
        });
    });
}

} // namespace duo::app
