#ifndef VK_SERIES_H
#define VK_SERIES_H
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

/* Caller-owned ring. Time deltas are unsigned, valid across a 32-bit wrap.
 * Advance from one monotonic clock at least once per half-wrap. */
typedef struct {
    uint32_t ms;
    int32_t value;
} vk_sample_t;

typedef struct {
    vk_sample_t *points;
    uint32_t capacity, start, count, window_ms;
} vk_series_t;

static inline const vk_sample_t *vk_series_at(const vk_series_t *s, uint32_t i)
{
    if(!s || !s->points || i >= s->count || !s->capacity) return NULL;
    return &s->points[(s->start + i) % s->capacity];
}

static inline bool vk_series_expire(vk_series_t *s, uint32_t now)
{
    if(!s || !s->points || !s->capacity) return false;
    uint32_t before = s->count;
    while(s->count && now - s->points[s->start].ms >= s->window_ms) {
        s->start = (s->start + 1) % s->capacity;
        --s->count;
    }
    return before != s->count;
}

static inline bool vk_series_push(vk_series_t *s, uint32_t now, int32_t value)
{
    if(!s || !s->points || !s->capacity || !s->window_ms) return false;
    vk_series_expire(s, now);
    vk_sample_t sample = {now, value};
    s->points[(s->start + s->count) % s->capacity] = sample;
    if(s->count == s->capacity) s->start = (s->start + 1) % s->capacity;
    else ++s->count;
    return true;
}

static inline bool vk_series_max(const vk_series_t *s, int32_t *out)
{
    const vk_sample_t *first = vk_series_at(s, 0);
    if(!first || !out) return false;
    int32_t peak = first->value;
    for(uint32_t i = 1; i < s->count; ++i) {
        int32_t v = vk_series_at(s, i)->value;
        if(v > peak) peak = v;
    }
    *out = peak;
    return true;
}
#endif
