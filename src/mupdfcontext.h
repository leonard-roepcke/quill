#pragma once

#include <QString>
#include <memory>
#include <optional>

extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
}

template <auto Drop>
struct FzDeleter {
    fz_context* ctx = nullptr;
    template <typename T>
    void operator()(T* object) const
    {
        Drop(ctx, object);
    }
};

template <typename T, auto Drop>
using FzPtr = std::unique_ptr<T, FzDeleter<Drop>>;

template <auto Drop, typename T>
FzPtr<T, Drop> fz_own(fz_context* ctx, T* object)
{
    return FzPtr<T, Drop>(object, FzDeleter<Drop>{ctx});
}

template <typename Fn>
std::optional<QString> fz_guarded(fz_context* ctx, Fn&& body)
{
    std::optional<QString> error;
    fz_try(ctx) {
        body();
    }
    fz_catch(ctx) {
        error = QString::fromUtf8(fz_caught_message(ctx));
        fz_report_error(ctx);
    }
    return error;
}

fz_context* thread_context();

fz_document* thread_document(const QString& path);
