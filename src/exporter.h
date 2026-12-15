#pragma once

#include "model.h"
#include <QString>
#include <optional>

std::optional<QString> export_pdf(const Document& document, const QString& out_path);
