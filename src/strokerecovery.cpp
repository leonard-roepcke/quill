#include "strokerecovery.h"

#include <algorithm>

TimeSpan span_of(const std::vector<PenSample>& samples)
{
    if (samples.empty())
        return {};
    return {samples.front().time_ms, samples.back().time_ms};
}

bool overlaps_any(const std::vector<TimeSpan>& spans, const TimeSpan& span)
{
    return std::any_of(spans.begin(), spans.end(), [&span](const TimeSpan& other) {
        return other.begin_ms <= span.end_ms + span_slop_ms && span.begin_ms <= other.end_ms + span_slop_ms;
    });
}

std::vector<TimeSpan> with_span(std::vector<TimeSpan> spans, const TimeSpan& span)
{
    if (spans.size() >= remembered_spans)
        spans.erase(spans.begin());
    spans.push_back(span);
    return spans;
}

std::vector<std::vector<PenSample>> unmatched_strokes(std::vector<std::vector<PenSample>> strokes,
    const std::vector<TimeSpan>& delivered)
{
    std::erase_if(strokes, [&delivered](const auto& stroke) { return overlaps_any(delivered, span_of(stroke)); });
    return strokes;
}
