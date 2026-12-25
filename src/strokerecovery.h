#pragma once

#include "penoverlay.h"
#include <vector>

struct TimeSpan {
    qint64 begin_ms = 0;
    qint64 end_ms = 0;
};

inline constexpr qint64 span_slop_ms = 30;
inline constexpr std::size_t remembered_spans = 8;

TimeSpan span_of(const std::vector<PenSample>& samples);
bool overlaps_any(const std::vector<TimeSpan>& spans, const TimeSpan& span);
std::vector<TimeSpan> with_span(std::vector<TimeSpan> spans, const TimeSpan& span);
std::vector<std::vector<PenSample>> unmatched_strokes(std::vector<std::vector<PenSample>> strokes,
    const std::vector<TimeSpan>& delivered);
