#pragma once

#include "model.h"
#include <QObject>
#include <QPointF>
#include <QTimer>
#include <utility>
#include <vector>

struct Command {
    enum class Kind { AddStrokes, RemoveStrokes, MoveStrokes, InsertPage, DeletePage };
    Kind kind = Kind::AddStrokes;
    int page = 0;
    std::vector<std::pair<std::size_t, Stroke>> strokes;
    std::vector<std::uint64_t> ids;
    QPointF delta_pt;
    Page inserted_page;
};

Document apply_command(Document document, const Command& command);
Document revert_command(Document document, const Command& command);
Page inserted_page_after(const Document& document, int after_page, PageTemplate page_template);
bool page_deletable(const Document& document, int page);

class DocumentStore : public QObject {
    Q_OBJECT
    Q_PROPERTY(int pageCount READ page_count NOTIFY pageCountChanged)
    Q_PROPERTY(bool canUndo READ can_undo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ can_redo NOTIFY historyChanged)
public:
    explicit DocumentStore(QObject* parent = nullptr);
    ~DocumentStore() override;
    const Document& document() const;
    int page_count() const;
    bool can_undo() const;
    bool can_redo() const;
    bool dirty() const;
    void reset_inplace(Document document);
    std::uint64_t add_stroke_inplace(int page, Stroke stroke);
    void remove_strokes_inplace(int page, const std::vector<std::uint64_t>& ids);
    std::vector<std::uint64_t> add_strokes_inplace(int page, std::vector<Stroke> strokes);
    std::vector<std::uint64_t> duplicate_strokes_inplace(int page, const std::vector<std::uint64_t>& ids, QPointF offset_pt);
    void move_strokes_inplace(int page, const std::vector<std::uint64_t>& ids, QPointF delta_pt);
    void set_autosave_delay_inplace(int milliseconds);
    Q_INVOKABLE void insertBlankPage(int after_page, int page_template);
    Q_INVOKABLE bool canDeletePage(int page) const;
    Q_INVOKABLE void deletePage(int page);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE bool flush();
    Q_INVOKABLE int pageTemplateAt(int page) const;
signals:
    void documentReset();
    void pagesChanged();
    void pageChanged(int page);
    void pageCountChanged();
    void historyChanged();
    void changed();
    void saved();
    void saveFailed(const QString& message);
private:
    void record_inplace(Command command);
    void announce(const Command& command);
    bool valid_page(int page) const;

    Document m_document;
    std::vector<Command> m_undo;
    std::vector<Command> m_redo;
    QTimer m_autosave;
    bool m_dirty = false;
};
