#include "translator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {

struct Digits {
    long long amount;
    long long last;
    long long last_two;
    bool millions;
    bool teens;
};

Digits digits_of(long long count)
{
    const long long amount = count < 0 ? -count : count;
    const long long last_two = amount % 100;
    return { amount, amount % 10, last_two, amount != 0 && amount % 1000000 == 0, last_two >= 12 && last_two <= 14 };
}

bool is_one_of(const QString& code, std::initializer_list<const char*> codes)
{
    for (const char* candidate : codes)
        if (code == QLatin1String(candidate))
            return true;
    return false;
}

QString slavic_category(const QString& code, const Digits& digits)
{
    const bool one = digits.last == 1 && digits.last_two != 11;
    const bool few = digits.last >= 2 && digits.last <= 4 && !digits.teens;
    if (code == "pl")
        return digits.amount == 1 ? "one" : few ? "few" : "many";
    if (is_one_of(code, { "ru", "uk" }))
        return one ? "one" : few ? "few" : "many";
    return one ? "one" : few ? "few" : "other";
}

QString semitic_category(const QString& code, const Digits& digits)
{
    if (code == "he")
        return digits.amount == 1 ? "one" : digits.amount == 2 ? "two" : "other";
    if (digits.amount <= 2)
        return digits.amount == 0 ? "zero" : digits.amount == 1 ? "one" : "two";
    return digits.last_two >= 3 && digits.last_two <= 10 ? "few" : digits.last_two >= 11 ? "many" : "other";
}

QString baltic_category(const QString& code, const Digits& digits)
{
    const bool eleven_to_nineteen = digits.last_two >= 11 && digits.last_two <= 19;
    if (code == "lt")
        return eleven_to_nineteen ? "other" : digits.last == 1 ? "one" : digits.last >= 2 ? "few" : "other";
    return digits.last == 0 || eleven_to_nineteen ? "zero" : digits.last == 1 ? "one" : "other";
}

QString irish_category(const Digits& digits)
{
    const auto amount = digits.amount;
    if (amount <= 2)
        return amount == 1 ? "one" : amount == 2 ? "two" : "other";
    return amount <= 6 ? "few" : amount <= 10 ? "many" : "other";
}

QString fallback_language()
{
#ifdef Q_OS_ANDROID
    return QLocale::languageToCode(QLocale::system().language());
#else
    return "en";
#endif
}

QString other_category(const QString& code, const Digits& digits)
{
    if (code == "fil")
        return digits.last == 4 || digits.last == 6 || digits.last == 9 ? "other" : "one";
    if (code == "is")
        return digits.last == 1 && digits.last_two != 11 ? "one" : "other";
    if (is_one_of(code, { "cs", "sk" }))
        return digits.amount == 1 ? "one" : digits.amount >= 2 && digits.amount <= 4 ? "few" : "other";
    if (code == "sl")
        return digits.last_two == 1 ? "one" : digits.last_two == 2 ? "two" : digits.last_two <= 4 && digits.last_two >= 3 ? "few" : "other";
    if (code == "ro")
        return digits.amount == 1 ? "one" : digits.amount == 0 || (digits.last_two >= 1 && digits.last_two <= 19) ? "few" : "other";
    if (code == "ga")
        return irish_category(digits);
    return digits.amount == 1 ? "one" : "other";
}

}

Translator::Translator(const QString& language_file, const QString& catalog_directory, QObject* parent)
    : QTranslator(parent)
    , m_language_file(language_file.isEmpty() ? QDir::homePath() + "/.config/omarchy/language" : language_file)
    , m_catalog_directory(catalog_directory)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Translator::reload);
    reload();
}

QString Translator::read_language(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fallback_language();
    const QString code = QString::fromUtf8(file.readLine()).trimmed();
    static const QRegularExpression valid("^[a-z]{2,3}(-[A-Za-z]{2})?$");
    return valid.match(code).hasMatch() ? code : "en";
}

QString Translator::plural_category(const QString& language, long long count)
{
    const Digits digits = digits_of(count);
    if (is_one_of(language, { "ja", "ko", "zh-CN", "zh-TW", "th", "vi", "id", "ms" }))
        return "other";
    if (is_one_of(language, { "hi", "bn", "fa", "si" }))
        return digits.amount <= 1 ? "one" : "other";
    if (is_one_of(language, { "fr", "pt-BR" }))
        return digits.amount <= 1 ? "one" : digits.millions ? "many" : "other";
    if (is_one_of(language, { "ca", "es-MX", "it", "pt" }))
        return digits.amount == 1 ? "one" : digits.millions ? "many" : "other";
    if (is_one_of(language, { "pl", "ru", "uk", "hr", "sr" }))
        return slavic_category(language, digits);
    if (is_one_of(language, { "ar", "he" }))
        return semitic_category(language, digits);
    if (is_one_of(language, { "lt", "lv" }))
        return baltic_category(language, digits);
    return other_category(language, digits);
}

QLocale Translator::format_locale(const QString& language)
{
    QFile registry(qEnvironmentVariable("OMARCHY_PATH") + "/default/i18n/locales.json");
    if (!registry.open(QIODevice::ReadOnly))
        return QLocale(language);
    const QString name = QJsonDocument::fromJson(registry.readAll())
                             .object()
                             .value(language)
                             .toObject()
                             .value("formatLocale")
                             .toString();
    return name.isEmpty() ? QLocale(language) : QLocale(name);
}

QHash<QString, QJsonValue> Translator::read_catalogs(const QString& directory, const QString& language)
{
    QHash<QString, QJsonValue> strings;
    QStringList codes { "en", language.section('-', 0, 0), language };
    codes.removeDuplicates();
    for (const auto& code : codes) {
        QFile catalog(directory + "/" + code + ".json");
        if (!catalog.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject object = QJsonDocument::fromJson(catalog.readAll()).object();
        for (auto entry = object.begin(); entry != object.end(); ++entry) {
            const bool usable = (entry.value().isString() && !entry.value().toString().isEmpty()) || entry.value().isObject();
            if (usable)
                strings.insert(entry.key(), entry.value());
        }
    }
    return strings;
}

QString Translator::translate(const char*, const char* source_text, const char*, int count) const
{
    const QJsonValue value = m_strings.value(QString::fromUtf8(source_text));
    if (value.isString())
        return value.toString();
    if (!value.isObject())
        return {};
    const QJsonObject forms = value.toObject();
    const QString form = forms.value(count < 0 ? "other" : plural_category(m_language, count)).toString();
    return form.isEmpty() ? forms.value("other").toString() : form;
}

void Translator::rearm_watcher()
{
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);
    const QString directory = QFileInfo(m_language_file).absolutePath();
    if (QFileInfo::exists(directory))
        m_watcher.addPath(directory);
    if (QFileInfo::exists(m_language_file))
        m_watcher.addPath(m_language_file);
}

void Translator::reload()
{
    rearm_watcher();
    const QString language = read_language(m_language_file);
    if (language == m_language)
        return;
    m_language = language;
    m_strings = read_catalogs(m_catalog_directory, language);
    const QLocale locale = format_locale(language);
    QLocale::setDefault(locale);
    QGuiApplication::setLayoutDirection(locale.textDirection());
    emit changed();
}
