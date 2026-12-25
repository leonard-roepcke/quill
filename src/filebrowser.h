#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QStringList>
#include <QVariantList>
#include <vector>

struct BrowserEntry {
    QString name;
    QString path;
    bool is_folder = false;
    qint64 size = 0;
    QDateTime modified;
};

struct BrowserShortcut {
    QString name;
    QString path;
};

struct BrowserPlaces {
    QString root;
    QString state_file;
    std::vector<BrowserShortcut> shortcuts;
};

std::vector<BrowserEntry> browser_entries(const QString& folder, const QStringList& suffixes);
bool is_within_root(const QString& path, const QString& root);
QString nearest_folder(const QString& folder, const QString& root);
QString notebook_name(const QString& typed);

class FileBrowser : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int mode READ mode NOTIFY activeChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY activeChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QString folderName READ folder_name NOTIFY folderChanged)
    Q_PROPERTY(bool canGoUp READ can_go_up NOTIFY folderChanged)
    Q_PROPERTY(int count READ count NOTIFY folderChanged)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY activeChanged)
    Q_PROPERTY(QString fileName READ file_name WRITE setFileName NOTIFY fileNameChanged)
    Q_PROPERTY(bool overwriting READ overwriting NOTIFY overwritingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    enum Mode { OpenDocument, SaveNotebook, ChooseImage };
    Q_ENUM(Mode)
    enum Role { NameRole = Qt::UserRole + 1, PathRole, IsFolderRole, DetailRole };

    explicit FileBrowser(BrowserPlaces places, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int mode() const;
    bool active() const;
    bool saving() const;
    QString folder() const;
    QString folder_name() const;
    bool can_go_up() const;
    int count() const;
    QVariantList shortcuts() const;
    QString file_name() const;
    bool overwriting() const;
    QString error() const;

    void open_document_inplace();
    void save_notebook_inplace(const QString& folder, const QString& file_name);

    Q_INVOKABLE void chooseImage();
    Q_INVOKABLE void enter(const QString& folder);
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void choose(int row);
    Q_INVOKABLE bool createFolder(const QString& name);
    Q_INVOKABLE void setFileName(const QString& name);
    Q_INVOKABLE void save();
    Q_INVOKABLE void confirmOverwrite();
    Q_INVOKABLE void declineOverwrite();
    Q_INVOKABLE void cancel();

signals:
    void activeChanged();
    void folderChanged();
    void fileNameChanged();
    void overwritingChanged();
    void errorChanged();
    void documentChosen(const QString& path);
    void saveChosen(const QString& path);
    void imageChosen(const QString& path);

private:
    void start_inplace(Mode mode, const QString& folder);
    void finish_inplace(const QString& path);
    void set_error_inplace(const QString& error);
    void set_overwriting_inplace(bool overwriting);
    QString last_folder() const;
    QString target_path() const;

    BrowserPlaces m_places;
    std::vector<BrowserEntry> m_entries;
    Mode m_mode = OpenDocument;
    bool m_active = false;
    QString m_folder;
    QString m_file_name;
    bool m_overwriting = false;
    QString m_error;
};
