#pragma once

#include "syncfolder.h"
#include <QByteArray>
#include <QString>

QString safe_file_name(const QString& name);
QString incoming_file_name(const QString& display_name, const QByteArray& content_start);
ImportResult adopt_incoming_file(const QString& temporary_path, const QString& display_name, const QString& folder);
