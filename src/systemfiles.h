#pragma once

#include <QString>

bool storage_granted();
void request_storage();
void announce_written_file(const QString& path);
bool can_send_files();
bool send_file(const QString& path);
