#include "documentshare.h"

DocumentShare::DocumentShare(FileSender sender, QObject* parent)
    : QObject(parent)
    , m_sender(std::move(sender))
{
}

bool DocumentShare::available() const
{
    return m_sender.available();
}

bool DocumentShare::share(const QString& path)
{
    return available() && m_sender.send(path);
}

void DocumentShare::exportAndShare(Backend* backend)
{
    if (!available() || !backend || !backend->has_document() || backend->exporting())
        return;
    auto* waiting = new QObject(this);
    connect(backend, &Backend::exported, waiting, [this, waiting, backend](const QString& path) {
        waiting->deleteLater();
        share_from_inplace(backend, path);
    });
    connect(backend, &Backend::exportFailed, waiting, &QObject::deleteLater);
    connect(backend, &QObject::destroyed, waiting, &QObject::deleteLater);
    backend->exportPdf();
}

void DocumentShare::share_from_inplace(Backend* backend, const QString& path)
{
    if (!share(path))
        backend->report(tr("No app can receive this file"));
}
