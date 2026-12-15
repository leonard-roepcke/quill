#include "mupdfcontext.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>
#include <array>
#include <map>
#include <mutex>

namespace {

using ContextPtr = std::unique_ptr<fz_context, void (*)(fz_context*)>;
using DocumentPtr = FzPtr<fz_document, fz_drop_document>;

constexpr std::size_t max_cached_documents = 4;

void lock_mutex(void* user, int lock)
{
    static_cast<std::array<std::mutex, FZ_LOCK_MAX>*>(user)->at(lock).lock();
}

void unlock_mutex(void* user, int lock)
{
    static_cast<std::array<std::mutex, FZ_LOCK_MAX>*>(user)->at(lock).unlock();
}

ContextPtr new_base_context(fz_locks_context* locks)
{
    ContextPtr ctx(fz_new_context(nullptr, locks, FZ_STORE_DEFAULT), fz_drop_context);
    if (!ctx)
        return ctx;
    if (fz_guarded(ctx.get(), [&] { fz_register_document_handlers(ctx.get()); }))
        return ContextPtr(nullptr, fz_drop_context);
    return ctx;
}

struct BaseContext {
    std::array<std::mutex, FZ_LOCK_MAX> mutexes;
    fz_locks_context locks{&mutexes, lock_mutex, unlock_mutex};
    ContextPtr ctx = new_base_context(&locks);
};

BaseContext& base_context()
{
    static BaseContext base;
    return base;
}

struct CachedDocument {
    DocumentPtr document;
    QDateTime modified;
};

struct ThreadState {
    ContextPtr ctx{nullptr, fz_drop_context};
    std::map<QString, CachedDocument> documents;
};

ContextPtr clone_base_context()
{
    BaseContext& base = base_context();
    if (!base.ctx)
        return ContextPtr(nullptr, fz_drop_context);
    return ContextPtr(fz_clone_context(base.ctx.get()), fz_drop_context);
}

ThreadState& thread_state()
{
    thread_local ThreadState state{clone_base_context(), {}};
    return state;
}

DocumentPtr open_document(fz_context* ctx, const QString& path)
{
    const QByteArray encoded = QFile::encodeName(path);
    fz_document* raw = nullptr;
    fz_guarded(ctx, [&] { raw = fz_open_document(ctx, encoded.constData()); });
    return fz_own<fz_drop_document>(ctx, raw);
}

}

fz_context* thread_context()
{
    return thread_state().ctx.get();
}

fz_document* thread_document(const QString& path)
{
    ThreadState& state = thread_state();
    if (!state.ctx)
        return nullptr;
    const QDateTime modified = QFileInfo(path).lastModified(QTimeZone::UTC);
    const auto found = state.documents.find(path);
    if (found != state.documents.end() && found->second.modified == modified)
        return found->second.document.get();
    if (found != state.documents.end())
        state.documents.erase(found);
    DocumentPtr document = open_document(state.ctx.get(), path);
    if (!document)
        return nullptr;
    if (state.documents.size() >= max_cached_documents)
        state.documents.clear();
    fz_document* borrowed = document.get();
    state.documents.insert_or_assign(path, CachedDocument{std::move(document), modified});
    return borrowed;
}
