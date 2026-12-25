#pragma once

#include "documentstore.h"
#include "laser.h"
#include "model.h"
#include "overlaystate.h"
#include "penoverlay.h"
#include "strokegeometry.h"
#include "strokerecovery.h"
#include "touchgestures.h"
#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QTransform>
#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class PageRenderer;
class QTabletEvent;
class CanvasNode;

enum class PointerRole { Draw, Erase };
enum class LiveMode { Ink, Shape, Fill };
enum class LassoMode { Freeform, Rectangle };
enum class HandleKind { Shape, Corner };

struct Handle {
    HandleKind kind = HandleKind::Corner;
    int index = 0;
    QPointF page_point;
};

struct HandleDrag {
    bool active = false;
    Handle handle;
    QPointF press_point;
    bool keep_aspect = false;
    std::vector<Stroke> originals;
    std::vector<Stroke> preview;
    std::vector<PageImage> image_originals;
    std::vector<PageImage> image_preview;
    QRectF start_bounds;
    QTransform transform;
    bool moved = false;
};

struct LiveStroke {
    bool active = false;
    int page = -1;
    std::uint64_t generation = 0;
    Stroke stroke;
    TessStyle style;
    TessTail tail;
    std::vector<InkVertex> vertices;
    std::vector<InkVertex> cap;
    LiveMode mode = LiveMode::Ink;
    bool flash = false;
    QPointF hold_anchor;
};

struct EraseGesture {
    bool active = false;
    int page = -1;
    QPointF last_page_point;
    std::map<int, std::vector<std::uint64_t>> hits;
    std::vector<std::pair<std::uint64_t, QRectF>> bounds;
};

struct LassoGesture {
    bool active = false;
    int page = -1;
    LassoMode mode = LassoMode::Freeform;
    std::vector<QPointF> points;
    double reach = 0;
};

struct Selection {
    int page = -1;
    std::vector<std::uint64_t> ids;
    QRectF bounds;
    QPointF offset;
    bool dragging = false;
    QPointF drag_start;
};

struct TouchGesture {
    int fingers = 0;
    QPointF last_center;
    double start_distance = 0;
    double start_zoom = 1;
    std::vector<std::pair<qint64, QPointF>> samples;
    QPointF held_center;
    double held_distance = 0;
    qint64 applied_ms = 0;
};

struct PageRaster {
    float shown_ppp = 0;
    float requested_ppp = 0;
    QImage pending;
    float pending_ppp = 0;
};

struct OverlayLink {
    QPointer<PenOverlay> overlay;
    OverlayState state;
    OverlayRegion region;
    bool drawing = false;
    bool swallowing = false;
    std::vector<PenSample> swallowed;
    std::vector<std::vector<PenSample>> unconfirmed;
    std::vector<TimeSpan> delivered;
    std::vector<TimeSpan> recovered;
    int misses = 0;
    std::uint64_t synced_frames = 0;
    std::atomic<std::uint64_t> awaited_frame = 0;
};

struct LatencyStamp {
    qint64 handled_ns = 0;
    qint64 event_ms = 0;
};

struct LatencyProbe {
    bool enabled = false;
    QElapsedTimer clock;
    std::vector<LatencyStamp> pending;
    std::vector<LatencyStamp> synced;
    std::vector<double> handler_ms;
    std::vector<double> event_ms;
    qint64 last_report = 0;
};

class InkCanvas : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(DocumentStore* store READ store WRITE set_store NOTIFY storeChanged)
    Q_PROPERTY(int tool READ tool WRITE set_tool NOTIFY toolChanged)
    Q_PROPERTY(QColor color READ color WRITE set_color NOTIFY colorChanged)
    Q_PROPERTY(qreal penWidth READ pen_width WRITE set_pen_width NOTIFY penWidthChanged)
    Q_PROPERTY(qreal zoom READ zoom WRITE set_zoom NOTIFY zoomChanged)
    Q_PROPERTY(qreal contentY READ content_y WRITE set_content_y NOTIFY contentYChanged)
    Q_PROPERTY(qreal contentX READ content_x WRITE set_content_x NOTIFY contentXChanged)
    Q_PROPERTY(qreal contentHeight READ content_height NOTIFY contentHeightChanged)
    Q_PROPERTY(int currentPage READ current_page NOTIFY currentPageChanged)
    Q_PROPERTY(bool hasSelection READ has_selection NOTIFY hasSelectionChanged)
    Q_PROPERTY(QRectF selectionRect READ selection_rect NOTIFY selectionRectChanged)
    Q_PROPERTY(int lassoMode READ lasso_mode WRITE set_lasso_mode NOTIFY lassoModeChanged)
    Q_PROPERTY(QColor accentColor READ accent_color WRITE set_accent_color NOTIFY accentColorChanged)
    Q_PROPERTY(bool keepAspect READ keep_aspect WRITE set_keep_aspect NOTIFY keepAspectChanged)
    Q_PROPERTY(bool penLocksAspect READ pen_locks_aspect WRITE set_pen_locks_aspect NOTIFY penLocksAspectChanged)
    Q_PROPERTY(bool eink READ eink WRITE set_eink NOTIFY einkChanged)
public:
    explicit InkCanvas(QQuickItem* parent = nullptr);
    ~InkCanvas() override;

    DocumentStore* store() const;
    void set_store(DocumentStore* store);
    int tool() const;
    void set_tool(int tool);
    QColor color() const;
    void set_color(const QColor& color);
    qreal pen_width() const;
    void set_pen_width(qreal width);
    qreal zoom() const;
    void set_zoom(qreal zoom);
    qreal content_y() const;
    void set_content_y(qreal content_y);
    qreal content_x() const;
    void set_content_x(qreal content_x);
    qreal content_height() const;
    int current_page() const;
    bool has_selection() const;
    QRectF selection_rect() const;
    int lasso_mode() const;
    void set_lasso_mode(int mode);
    QColor accent_color() const;
    void set_accent_color(const QColor& color);
    bool keep_aspect() const;
    void set_keep_aspect(bool keep_aspect);
    bool pen_locks_aspect() const;
    void set_pen_locks_aspect(bool locks);
    bool eink() const;
    void set_eink(bool eink);
    static void set_shared_pen_overlay(PenOverlay* overlay);
    OverlayPhase overlay_phase() const;
    const PageLayout& page_layout() const;
    QPointF item_to_page(int page, QPointF item_point) const;

    Q_INVOKABLE void scrollToPage(int page);
    Q_INVOKABLE void deleteSelection();
    Q_INVOKABLE void duplicateSelection();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void fitWidth();
    Q_INVOKABLE void zoomBy(qreal factor, QPointF anchor);
    Q_INVOKABLE bool pasteImage();
    Q_INVOKABLE bool insertImageFile(const QString& path);
    int insert_images_inplace(const std::vector<QImage>& images, QPointF item_point);
    QPointF paste_point() const;

signals:
    void storeChanged();
    void toolChanged();
    void colorChanged();
    void penWidthChanged();
    void zoomChanged();
    void contentYChanged();
    void contentXChanged();
    void contentHeightChanged();
    void currentPageChanged();
    void hasSelectionChanged();
    void selectionRectChanged();
    void lassoModeChanged();
    void accentColorChanged();
    void keepAspectChanged();
    void penLocksAspectChanged();
    void einkChanged();
    void gestureUndo();
    void gestureRedo();

protected:
    QSGNode* updatePaintNode(QSGNode* old_node, UpdatePaintNodeData* data) override;
    void geometryChange(const QRectF& new_geometry, const QRectF& old_geometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void touchEvent(QTouchEvent* event) override;
    void touchUngrabEvent() override;
    void wheelEvent(QWheelEvent* event) override;
    void hoverEnterEvent(QHoverEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void releaseResources() override;

private:
    void attach_window_inplace(QQuickWindow* window);
    void visibility_changed_inplace(bool visible);
    bool handle_tablet(QTabletEvent* event);
    bool accepts_pen_at(QPointF scene_point) const;
    bool pen_near() const;
    void pointer_press_inplace(QPointF item_point, float pressure, PointerRole role);
    void pointer_move_inplace(QPointF item_point, float pressure);
    void pointer_release_inplace();
    bool pointer_active() const;
    void mark_input_inplace(qint64 event_ms);

    void stroke_begin_inplace(int page, QPointF page_point, float pressure);
    void stroke_extend_inplace(QPointF page_point, float pressure);
    void stroke_commit_inplace();
    void hold_track_inplace(QPointF item_point);
    void hold_elapsed_inplace();
    void snap_live_inplace(LiveMode mode, Stroke stroke);
    void flash_done_inplace();
    void erase_begin_inplace(int page, QPointF page_point);
    void erase_extend_inplace(QPointF item_point);
    void erase_commit_inplace();
    void lasso_begin_inplace(int page, QPointF page_point);
    void lasso_extend_inplace(QPointF page_point);
    void lasso_commit_inplace();
    void drag_extend_inplace(QPointF page_point);
    void drag_commit_inplace();
    void tap_select_inplace(int page, QPointF page_point, bool keep_when_missed);
    std::vector<Stroke> shown_selection() const;
    std::vector<PageImage> shown_images() const;
    std::vector<Handle> selection_handles() const;
    std::optional<Handle> handle_at(QPointF item_point) const;
    QRectF shown_bounds() const;
    void handle_begin_inplace(const Handle& handle, QPointF page_point);
    void handle_extend_inplace(QPointF page_point);
    void handle_commit_inplace();
    void set_selection_inplace(Selection selection);
    Selection selection_of(int page, const std::vector<std::uint64_t>& ids) const;
    QRectF selection_item_rect() const;
    void refresh_selection_rect_inplace();

    void touch_update_inplace(const QList<QEventPoint>& points);
    void touch_apply_inplace(QPointF center, double spread);
    void touch_end_inplace();
    void touch_drop_inplace();
    void tap_track_inplace(const QTouchEvent& event);
    void apply_tap_inplace(TapAction action);
    void laser_press_inplace(QPointF item_point);
    void laser_release_inplace();
    void laser_tick_inplace();
    void flick_step_inplace();
    void scroll_by_inplace(QPointF delta);
    void set_view_inplace(double zoom, QPointF content_origin);

    void overlay_attach_inplace();
    void overlay_event_inplace(OverlayEvent event);
    void overlay_apply_inplace(const OverlayActions& actions);
    void overlay_schedule_inplace();
    void overlay_refresh_inplace();
    void overlay_region_changed_inplace();
    void overlay_samples_inplace(const std::vector<PenSample>& samples);
    void overlay_sample_inplace(const PenSample& sample);
    void overlay_begin_inplace(const PenSample& sample, QPointF item_point);
    void overlay_finish_inplace();
    bool overlay_swallows_inplace(const QTabletEvent& event);
    void overlay_recover_inplace();
    void overlay_replay_inplace(const std::vector<PenSample>& stroke);
    PenSample swallowed_sample(const QTabletEvent& event) const;
    void overlay_frame_swapped_inplace();
    bool overlay_wanted() const;
    bool overlay_owned() const;
    OverlayStyle overlay_style() const;
    QColor ink_color() const;
    double pixel_ratio() const;
    void gesture_start_inplace();
    void gesture_end_inplace();
    void repaint_inplace();
    void update_when_quiet_inplace();

    void document_reset_inplace();
    void pages_changed_inplace();
    void page_changed_inplace(int page);
    void relayout_inplace();
    void update_current_page_inplace();
    void request_rasters_inplace();
    void raster_ready_inplace(const QString& path, int page, float pixels_per_point, const QImage& image);
    std::vector<QSizeF> page_sizes() const;
    std::pair<int, int> visible_pages() const;
    float raster_target(int page) const;
    int page_for_point(QPointF item_point) const;
    std::vector<std::uint64_t> hidden_ids(int page) const;

    void sync_pages_inplace(CanvasNode& root);
    void sync_page_strokes_inplace(CanvasNode& root, int page);
    void sync_page_images_inplace(CanvasNode& root, int page);
    void prune_textures_inplace(CanvasNode& root);
    void sync_raster_inplace(CanvasNode& root, int page);
    void sync_live_inplace(CanvasNode& root);
    void upload_live_inplace(CanvasNode& root);
    void sync_overlay_inplace(CanvasNode& root);
    void sync_latency_inplace();
    void frame_swapped_inplace();

    QPointer<DocumentStore> m_store;
    std::unique_ptr<PageRenderer> m_renderer;
    Tool m_tool = Tool::Pen;
    QColor m_color = Qt::black;
    QColor m_accent = QColor(0x3b, 0x82, 0xf6);
    double m_pen_width = 1.5;
    double m_zoom = 1.0;
    QPointF m_origin;
    bool m_fit_mode = true;
    int m_current_page = 0;
    PageLayout m_layout;

    PointerRole m_role = PointerRole::Draw;
    bool m_mouse_drawing = false;
    bool m_tablet_drawing = false;
    Qt::KeyboardModifiers m_modifiers;
    qint64 m_last_tablet_ms = -100000;
    QElapsedTimer m_clock;
    LiveStroke m_live;
    EraseGesture m_erase;
    LassoGesture m_lasso;
    LassoMode m_lasso_mode = LassoMode::Freeform;
    Selection m_selection;
    HandleDrag m_handle;
    std::optional<QPointF> m_pointer_point;
    QRectF m_selection_rect;
    QTimer m_hold_timer;
    QTimer m_flash_timer;
    std::uint64_t m_overlay_generation = 0;
    TouchGesture m_touch;
    TapGesture m_tap;
    LaserTrail m_laser;
    QTimer m_laser_timer;
    QPointF m_flick_velocity;
    qint64 m_flick_last_ms = 0;
    QTimer m_flick_timer;
    QTimer m_settle_timer;
    QTimer m_idle_timer;
    QTimer m_repaint_timer;
    qint64 m_last_repaint_ms = -100000;
    bool m_keep_aspect = false;
    bool m_pen_locks_aspect = true;
    bool m_eink = false;
    OverlayLink m_overlay;
    QTimer m_overlay_timer;
    QTimer m_recovery_timer;
    qint64 m_last_input_ms = 0;

    std::set<int> m_dirty_pages;
    bool m_render_reset = true;
    std::map<int, PageRaster> m_rasters;
    LatencyProbe m_latency;
    QPointer<QQuickWindow> m_window;
};
