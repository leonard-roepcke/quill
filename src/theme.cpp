#include "theme.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <cmath>

namespace {

QString default_hyprctl(const QString& directory, const QString& hyprctl)
{
    if (!hyprctl.isEmpty())
        return hyprctl;
    if (!directory.isEmpty() || qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
        return {};
    return QStandardPaths::findExecutable("hyprctl");
}

double linear_channel(double value)
{
    return value <= .04045 ? value / 12.92 : std::pow((value + .055) / 1.055, 2.4);
}

}

Theme::Theme(const QString& directory, QObject* parent, const QString& hyprctl)
    : QObject(parent)
    , m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory)
    , m_hyprctl(default_hyprctl(directory, hyprctl))
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    m_rounding_timeout.setSingleShot(true);
    m_rounding_timeout.setInterval(500);
    connect(&m_rounding_timeout, &QTimer::timeout, &m_rounding_process, &QProcess::kill);
    connect(&m_rounding_process, &QProcess::errorOccurred, this, [this] { m_rounding_timeout.stop(); });
    connect(&m_rounding_process, &QProcess::finished, this, &Theme::handle_rounding);
    m_rounding_poll.setInterval(1000);
    connect(&m_rounding_poll, &QTimer::timeout, this, &Theme::refresh_rounding);
    if (!m_hyprctl.isEmpty())
        m_rounding_poll.start();
    reload();
}

Theme::~Theme()
{
    if (m_rounding_process.state() == QProcess::NotRunning)
        return;
    m_rounding_process.kill();
    m_rounding_process.waitForFinished(1000);
}

void Theme::handle_rounding(int code, QProcess::ExitStatus status)
{
    m_rounding_timeout.stop();
    const auto value = QJsonDocument::fromJson(m_rounding_process.readAllStandardOutput()).object().value("int");
    if (code != 0 || status != QProcess::NormalExit || !value.isDouble() || value.toInt(-1) < 0)
        return;
    if (value.toInt() == m_radius)
        return;
    m_radius = value.toInt();
    emit changed();
}

void Theme::refresh_rounding()
{
    if (m_hyprctl.isEmpty() || m_rounding_process.state() != QProcess::NotRunning)
        return;
    m_rounding_process.start(m_hyprctl, { "-j", "getoption", "decoration:rounding" });
    m_rounding_timeout.start();
}

QString Theme::read_accent(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return "#FFD60A";
    static const QRegularExpression expression(R"re(^\s*accent\s*=\s*["'](#[0-9a-fA-F]{6})["'])re",
        QRegularExpression::MultilineOption);
    const auto match = expression.match(QString::fromUtf8(file.readAll()));
    return match.hasMatch() ? match.captured(1) : "#FFD60A";
}

QString Theme::accentForeground() const
{
    const QColor color(m_accent);
    const double luminance = .2126 * linear_channel(color.redF()) + .7152 * linear_channel(color.greenF())
        + .0722 * linear_channel(color.blueF());
    return luminance > .179 ? "black" : "white";
}

void Theme::reload()
{
    refresh_rounding();
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates { ancestor, QFileInfo(ancestor).absolutePath(), m_directory, m_directory + "/theme",
        m_directory + "/theme/colors.toml" };
    candidates.removeDuplicates();
    for (const auto& path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    const auto accent = read_accent(m_directory + "/theme/colors.toml");
    if (accent == m_accent)
        return;
    m_accent = accent;
    emit changed();
}
