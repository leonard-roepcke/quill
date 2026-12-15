#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

struct CliRequest {
    QString command;
    QString file;
    QString output;
    bool json = false;
    QString error;
};

struct CliResult {
    int exit_code = 0;
    QString out;
    QString err;
};

bool is_headless_command(const QStringList& arguments);
QString gui_file_argument(const QStringList& arguments);
CliRequest parse_cli(const QStringList& arguments);
CliResult run_cli_request(const CliRequest& request);
QString cli_usage();
int run_cli(const QStringList& arguments);
