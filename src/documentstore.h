#pragma once

#include "model.h"
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QTransform>
#include <QTimer>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

struct ImageRectChange {
    std::uint64_t id = 0;
    QRectF before;
    QRectF after;
};

struct Command {
    enum class Kind { AddStrokes, RemoveStrokes, MoveStrokes, ReplaceStrokes, InsertPage, DeletePage, ResizeImages };
    Kind kind = Kind::AddStrokes;
    int page = 0;
    std::vector<std::pair<std::size_t, Stroke>> strokes;
    std::vector<Stroke> previous;
    std::vector<std::uint64_t> ids;
    QPointF delta_pt;
    Page inserted_page;
    std::vector<std::pair<std::size_t, PageImage>> images;
    std::vector<ImageRectChange> image_rects;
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
    using SaveFunction = std::function<std::optional<QString>(const Document&)>;
    explicit DocumentStore(QObject* parent = nullptr);
    ~DocumentStore() override;
    const Document& document() const;
    int page_count() const;
    bool can_undo() const;
    bool can_redo() const;
    bool dirty() const;
    bool being_edited() const;
    void set_save_function_inplace(SaveFunction save);
    void set_edit_probe_inplace(std::function<bool()> probe);
    void reset_inplace(Document document);
    std::uint64_t add_stroke_inplace(int page, Stroke stroke);
    void remove_strokes_inplace(int page, const std::vector<std::uint64_t>& ids);
    std::vector<std::uint64_t> add_strokes_inplace(int page, std::vector<Stroke> strokes);
    std::vector<std::uint64_t> duplicate_strokes_inplace(int page, const std::vector<std::uint64_t>& ids, QPointF offset_pt);
    void replace_strokes_inplace(int page, std::vector<Stroke> strokes);
    void transform_strokes_inplace(int page, const std::vector<std::uint64_t>& ids, const QTransform& transform);
    void move_strokes_inplace(int page, const std::vector<std::uint64_t>& ids, QPointF delta_pt);
    std::uint64_t add_image_inplace(int page, PageImage image);
    void resize_image_inplace(int page, std::uint64_t id, QRectF rect_pt);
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
    void replace_items_inplace(int page, std::vector<Stroke> strokes, std::vector<ImageRectChange> image_rects);
    std::vector<std::uint64_t> add_items_inplace(int page, std::vector<Stroke> strokes, std::vector<PageImage> images);
    void announce(const Command& command);
    bool valid_page(int page) const;

    Document m_document;
    std::vector<Command> m_undo;
    std::vector<Command> m_redo;
    QTimer m_autosave;
    bool m_dirty = false;
    SaveFunction m_save;
    std::function<bool()> m_edit_probe;
};
