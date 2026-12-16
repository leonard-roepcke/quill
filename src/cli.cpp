#include "cli.h"

#include "exporter.h"
#include "storage.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <cstdio>

namespace {

const QStringList headless_commands { "export", "info", "help", "--help", "-h", "--version", "skill" };

QString json_text(const QJsonObject& object)
{
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented));
}

CliResult failure(const CliRequest& request, const QString& message)
{
    if (!request.json)
        return { 1, {}, message + "\n" };
    return { 1, json_text({ { "ok", false }, { "error", message } }), message + "\n" };
}

int stroke_count(const Page& page)
{
    return static_cast<int>(page.strokes.size());
}

QJsonObject page_json(const Page& page)
{
    static const QStringList templates { "blank", "lined", "grid", "dotted" };
    return {
        { "pdf_index", page.pdf_index },
        { "template", templates.value(static_cast<int>(page.page_template)) },
        { "width_pt", page.width_pt },
        { "height_pt", page.height_pt },
        { "strokes", stroke_count(page) },
    };
}

QJsonObject document_json(const Document& document)
{
    QJsonArray pages;
    int strokes = 0;
    for (const auto& page : document.pages) {
        pages.append(page_json(page));
        strokes += stroke_count(page);
    }
    return {
        { "ok", true },
        { "pdf", document.pdf_path.isEmpty() ? QJsonValue() : QJsonValue(document.pdf_path) },
        { "sidecar", document.sidecar_path },
        { "sidecar_exists", QFileInfo::exists(document.sidecar_path) },
        { "page_count", static_cast<int>(document.pages.size()) },
        { "stroke_count", strokes },
        { "pages", pages },
    };
}

QString document_text(const Document& document)
{
    const QJsonObject summary = document_json(document);
    return QString("%1\npages: %2\nstrokes: %3\nsidecar: %4\n")
        .arg(document.pdf_path.isEmpty() ? document.sidecar_path : document.pdf_path)
        .arg(summary.value("page_count").toInt())
        .arg(summary.value("stroke_count").toInt())
        .arg(document.sidecar_path);
}

QString source_path(const QString& file)
{
    const QString absolute = QFileInfo(file).absoluteFilePath();
    const QString pdf = pdf_path_for_sidecar(absolute);
    return pdf.isEmpty() ? absolute : pdf;
}

CliResult run_info(const CliRequest& request)
{
    const auto document = load_document(request.file);
    if (!document)
        return failure(request, QString("Cannot open %1").arg(request.file));
    if (request.json)
        return { 0, json_text(document_json(*document)), {} };
    return { 0, document_text(*document), {} };
}

CliResult run_export(const CliRequest& request)
{
    const auto document = load_document(source_path(request.file));
    if (!document)
        return failure(request, QString("Cannot open %1").arg(request.file));
    const QString output
        = request.output.isEmpty() ? export_path_for(*document) : QFileInfo(request.output).absoluteFilePath();
    if (const auto error = export_pdf(*document, output))
        return failure(request, *error);
    if (request.json)
        return { 0, json_text({ { "ok", true }, { "output", output }, { "pages", int(document->pages.size()) } }), {} };
    return { 0, output + "\n", {} };
}

CliResult run_skill_install()
{
    QFile bundled(":/skill/SKILL.md");
    if (!bundled.open(QIODevice::ReadOnly))
        return { 1, {}, "The bundled skill is missing\n" };
    const QString target = QDir::homePath() + "/.claude/skills/quill/SKILL.md";
    if (const auto error = write_file_atomically(target, bundled.readAll()))
        return { 1, {}, *error + "\n" };
    return { 0, "Installed " + target + "\n", {} };
}

CliRequest with_error(CliRequest request, const QString& error)
{
    request.error = error;
    return request;
}

CliRequest parse_options(CliRequest request, const QStringList& rest)
{
    for (int i = 0; i < rest.size(); ++i) {
        const QString& word = rest[i];
        if (word == "--json") {
            request.json = true;
        } else if (word == "-o" || word == "--output") {
            if (i + 1 >= rest.size())
                return with_error(std::move(request), "Missing value for " + word);
            request.output = rest[++i];
        } else if (word.startsWith('-')) {
            return with_error(std::move(request), "Unknown option " + word);
        } else if (request.file.isEmpty()) {
            request.file = word;
        } else {
            return with_error(std::move(request), "Unexpected argument " + word);
        }
    }
    return request;
}

}

QString cli_usage()
{
    return "Usage:\n"
           "  quill [open] [file.pdf|file.quill]   open the editor\n"
           "  quill export <file> [-o out.pdf] [--json]\n"
           "  quill info <file> [--json]\n"
           "  quill skill install\n";
}

bool is_headless_command(const QStringList& arguments)
{
    return arguments.size() > 1 && headless_commands.contains(arguments[1]);
}

QString gui_file_argument(const QStringList& arguments)
{
    const QStringList rest = arguments.mid(1);
    const QStringList files = !rest.isEmpty() && rest.first() == "open" ? rest.mid(1) : rest;
    for (const auto& word : files)
        if (!word.startsWith('-'))
            return word;
    return {};
}

CliRequest parse_cli(const QStringList& arguments)
{
    CliRequest request;
    request.command = arguments.value(1);
    if (request.command == "--help" || request.command == "-h")
        request.command = "help";
    request = parse_options(std::move(request), arguments.mid(2));
    if (!request.error.isEmpty())
        return request;
    const bool needs_file = request.command == "export" || request.command == "info";
    if (needs_file && request.file.isEmpty())
        request.error = "Missing file for " + request.command;
    if (request.command == "skill" && request.file != "install")
        request.error = "Unknown skill command";
    return request;
}

CliResult run_cli_request(const CliRequest& request)
{
    if (!request.error.isEmpty())
        return failure(request, request.error + "\n" + cli_usage());
    if (request.command == "help")
        return { 0, cli_usage(), {} };
    if (request.command == "--version")
        return { 0, "quill 0.1.0\n", {} };
    if (request.command == "info")
        return run_info(request);
    if (request.command == "export")
        return run_export(request);
    if (request.command == "skill")
        return run_skill_install();
    return failure(request, "Unknown command " + request.command + "\n" + cli_usage());
}

int run_cli(const QStringList& arguments)
{
    const CliResult result = run_cli_request(parse_cli(arguments));
    fputs(result.out.toUtf8().constData(), stdout);
    fputs(result.err.toUtf8().constData(), stderr);
    return result.exit_code;
}
