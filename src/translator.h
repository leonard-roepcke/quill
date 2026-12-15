#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonValue>
#include <QLocale>
#include <QTimer>
#include <QTranslator>

class Translator : public QTranslator {
    Q_OBJECT
    Q_PROPERTY(QString language READ language NOTIFY changed)

public:
    explicit Translator(const QString& language_file = {}, const QString& catalog_directory = ":/i18n",
        QObject* parent = nullptr);

    QString language() const { return m_language; }
    bool isEmpty() const override { return m_strings.isEmpty(); }
    QString translate(const char* context, const char* source_text, const char* disambiguation = nullptr,
        int count = -1) const override;

    static QString read_language(const QString& path);
    static QString plural_category(const QString& language, long long count);
    static QLocale format_locale(const QString& language);
    static QHash<QString, QJsonValue> read_catalogs(const QString& directory, const QString& language);

signals:
    void changed();

private:
    void reload();
    void rearm_watcher();

    QString m_language_file;
    QString m_catalog_directory;
    QString m_language;
    QHash<QString, QJsonValue> m_strings;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};
