#include "systemfiles.h"

#ifndef Q_OS_ANDROID
bool storage_granted()
{
    return true;
}

void request_storage()
{
}

void announce_written_file(const QString&)
{
}

bool can_send_files()
{
    return false;
}

bool send_file(const QString&)
{
    return false;
}
#endif
