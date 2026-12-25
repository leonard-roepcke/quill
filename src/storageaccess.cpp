#include "storageaccess.h"

StorageAccess::StorageAccess(StorageProbe probe, QObject* parent)
    : QObject(parent)
    , m_probe(std::move(probe))
    , m_granted(m_probe.granted())
{
}

bool StorageAccess::granted() const
{
    return m_granted;
}

void StorageAccess::request()
{
    refresh();
    if (!m_granted)
        m_probe.request();
}

void StorageAccess::refresh()
{
    const bool granted = m_probe.granted();
    if (granted == m_granted)
        return;
    m_granted = granted;
    emit grantedChanged();
}
