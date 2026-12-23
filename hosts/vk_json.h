/* Optional JSON body service. Include once in the Host C implementation
 * that owns the async port. No transport, VM calls or allocations in Wuffs.
 * Provide wuffs-v0.3.c from the pinned release on the include path. */
#ifndef VK_JSON_H
#define VK_JSON_H

#include <stddef.h>
#include <string.h>
#include "viewkiln/vm/vk_async.h"

#ifdef WUFFS_INCLUDE_GUARD
#error Include vk_json.h in a dedicated translation unit without another Wuffs configuration
#endif
#define WUFFS_IMPLEMENTATION
#define WUFFS_CONFIG__STATIC_FUNCTIONS
#define WUFFS_CONFIG__MODULES
#define WUFFS_CONFIG__MODULE__BASE__CORE
#define WUFFS_CONFIG__MODULE__JSON
#include <wuffs-v0.3.c>
#if WUFFS_VERSION != 0x000030006
#error Revalidate JSON token boundaries and Unicode handling before upgrading Wuffs 0.3.6
#endif
#undef WUFFS_CONFIG__MODULE__JSON
#undef WUFFS_CONFIG__MODULE__BASE__CORE
#undef WUFFS_CONFIG__MODULES
#undef WUFFS_CONFIG__STATIC_FUNCTIONS
#undef WUFFS_IMPLEMENTATION

typedef enum {
    VK_JSON_MORE,
    VK_JSON_SYNTAX,
    VK_JSON_LIMIT,
    VK_JSON_ROOT,
    VK_JSON_MISSING,
    VK_JSON_NULL,
    VK_JSON_TYPE,
    VK_JSON_RANGE,
    VK_JSON_INTEGER,
    VK_JSON_ERROR,
    VK_JSON_STALE
} vk_json_result_t;

/* One per simultaneous body. Initialize to zero. No pointer into the package
 * or an input chunk survives begin/feed. The Host owns the field copy. */
typedef struct {
    wuffs_json__decoder parser;
    const char *field;
    size_t pos, used;
    int32_t number;
    vk_json_result_t value;
    uint32_t ticket;
    uint16_t step, depth;
    uint8_t bom;
    bool key, hit, done;
    uint8_t window[WUFFS_JSON__DECODER_SRC_IO_BUFFER_LENGTH_MIN_INCL];
} vk_json_stream_t;

static bool vk_json_space(uint8_t c)
{
    return c == 32 || c == 9 || c == 10 || c == 13;
}
static bool vk_json_digit(uint8_t c)
{
    return c >= '0' && c <= '9';
}

/* Common projection policy. Preserve exact decimal integers, not all binary64
 * roundings. Classify unrepresentable tokens separately from JSON syntax. */
static vk_json_result_t vk_json_decimal(const uint8_t *p, size_t n, int32_t *out)
{
    size_t i = 0;
    bool neg = n && p[0] == '-';
    i += neg;
    if(i >= n || !vk_json_digit(p[i]) || (p[i] == '0' && i + 1 < n && vk_json_digit(p[i + 1])))
        return VK_JSON_RANGE;
    bool point = false;
    int fraction = 0, zeros = 0, exponent = 0;
    uint32_t v = 0, cap = neg ? 2147483648u : INT32_MAX;
    for(; i < n; i++) {
        if(p[i] == '.' && !point && i + 1 < n && vk_json_digit(p[i + 1])) {
            point = true;
            continue;
        }
        if(!vk_json_digit(p[i])) break;
        fraction += point;
        unsigned d = p[i] - '0';
        if(!d) {
            if(v) ++zeros;
            continue;
        }
        while(zeros) {
            if(v > cap / 10) return VK_JSON_RANGE;
            v *= 10;
            --zeros;
        }
        if(v > (cap - d) / 10) return VK_JSON_RANGE;
        v = v * 10 + d;
    }
    if(i < n && (p[i] == 'e' || p[i] == 'E')) {
        i++;
        bool minus = i < n && p[i] == '-';
        if(i < n && (minus || p[i] == '+')) ++i;
        if(i == n) return VK_JSON_RANGE;
        /* Beyond the token length plus ten decimal places, no non-zero
         * significand can bring the result back into the i32 contract. */
        for(; i < n && vk_json_digit(p[i]); i++)
            if(exponent <= (int)n + 10) exponent = 10 * exponent + p[i] - '0';
        if(minus) exponent = -exponent;
    }
    if(i != n) return VK_JSON_RANGE;
    int shift = exponent + zeros - fraction;
    if(v && (shift < 0 || shift > 9)) return VK_JSON_RANGE;
    while(v && shift-- > 0) {
        if(v > cap / 10) return VK_JSON_RANGE;
        v *= 10;
    }
    *out = v > INT32_MAX ? INT32_MIN : neg ? -(int32_t)v : (int32_t)v;
    return VK_JSON_INTEGER;
}

static void vk_json_match(vk_json_stream_t *r, unsigned c)
{
    if(r->pos != SIZE_MAX) {
        if(!r->field[r->pos] || c != (uint8_t)r->field[r->pos])
            r->pos = SIZE_MAX;
        else
            ++r->pos;
    }
}
static void vk_json_end_key(vk_json_stream_t *r)
{
    r->hit = r->pos != SIZE_MAX && !r->field[r->pos];
    r->pos = 0;
}

static vk_json_result_t vk_json_tail(vk_json_stream_t *r, const uint8_t *p, size_t n, bool last)
{
    for(size_t i = 0; i < n; i++)
        if(!vk_json_space(p[i])) return VK_JSON_SYNTAX;
    return last ? r->value : VK_JSON_MORE;
}
/* Match decoded root keys only. Later duplicate keys replace the previous
 * candidate, even with an unsupported type. Validate all nested bytes. */
static void vk_json_token(vk_json_stream_t *r, wuffs_base__token *t, const uint8_t *p)
{
    int cat = wuffs_base__token__value_base_category(t);
    unsigned d = wuffs_base__token__value_base_detail(t);
    size_t n = wuffs_base__token__length(t);
    if(cat == WUFFS_BASE__TOKEN__VBC__FILLER) return;
    if(cat == WUFFS_BASE__TOKEN__VBC__STRUCTURE) {
        if(d & WUFFS_BASE__TOKEN__VBD__STRUCTURE__PUSH) {
            if(!r->depth) {
                r->key = !!(d & WUFFS_BASE__TOKEN__VBD__STRUCTURE__TO_DICT);
                if(!r->key) r->value = VK_JSON_ROOT;
            } else if(r->depth == 1) {
                if(r->hit) r->value = VK_JSON_TYPE;
                r->hit = false;
                r->key = true;
            }
            ++r->depth;
        } else
            --r->depth;
        return;
    }
    if(!r->depth) r->value = VK_JSON_ROOT;
    if(r->depth != 1 || r->value == VK_JSON_ROOT) return;
    if(r->key) {
        if(cat == WUFFS_BASE__TOKEN__VBC__UNICODE_CODE_POINT)
            vk_json_match(r, d);
        else if(d & WUFFS_BASE__TOKEN__VBD__STRING__CONVERT_1_DST_1_SRC_COPY)
            for(size_t i = 0; i < n && r->pos != SIZE_MAX; i++)
                vk_json_match(r, p[i]);
        if(!wuffs_base__token__continued(t)) {
            vk_json_end_key(r);
            r->key = false;
        }
    } else if(!wuffs_base__token__continued(t)) {
        if(r->hit)
            r->value =
                cat == WUFFS_BASE__TOKEN__VBC__NUMBER ? vk_json_decimal(p, n, &r->number)
                : cat == WUFFS_BASE__TOKEN__VBC__LITERAL && (d & WUFFS_BASE__TOKEN__VBD__LITERAL__NULL)
                    ? VK_JSON_NULL
                    : VK_JSON_TYPE;
        r->key = true;
        r->hit = false;
    }
}
static vk_json_result_t vk_json_stream(vk_json_stream_t *r, const uint8_t *p, size_t n, bool last)
{
    if(r->done) return vk_json_tail(r, p, n, last);
    do {
        size_t len = sizeof(r->window) - r->used;
        if(len > n) len = n;
        if(len) memcpy(r->window + r->used, p, len);
        r->used += len;
        p += len;
        n -= len;
        wuffs_base__io_buffer src = wuffs_base__ptr_u8__reader(r->window, sizeof(r->window), !n && last);
        src.meta.wi = r->used;
        for(;;) {
            size_t token_start = src.meta.ri;
            /* Small stack batch. short_write resumes without losing input
             * and imposes no limit on the number of keys in an object. */
            wuffs_base__token tokens[8];
            wuffs_base__token_buffer dst =
                wuffs_base__slice_token__writer(wuffs_base__make_slice_token(tokens, 8));
            wuffs_base__status rc =
                wuffs_json__decoder__decode_tokens(&r->parser, &dst, &src, wuffs_base__empty_slice_u8());
            for(size_t k = 0; k < dst.meta.wi; k++) {
                /* REPLACE_INVALID_UNICODE in 0.3.6 also replaces malformed
                 * backslash-u sequences. Check those original bytes only. */
                if(wuffs_base__token__value_base_category(&tokens[k]) ==
                       WUFFS_BASE__TOKEN__VBC__UNICODE_CODE_POINT &&
                   wuffs_base__token__value_base_detail(&tokens[k]) == 0xfffd &&
                   wuffs_base__token__length(&tokens[k]) == 6) {
                    for(size_t i = 2; i < 6; i++) {
                        unsigned c = r->window[token_start + i];
                        if(!vk_json_digit(c) && ((c | 32) < 'a' || (c | 32) > 'f')) return VK_JSON_SYNTAX;
                    }
                }
                vk_json_token(r, &tokens[k], r->window + token_start);
                token_start += wuffs_base__token__length(&tokens[k]);
            }
            if(token_start != src.meta.ri) return VK_JSON_ERROR;
            if(!rc.repr) {
                r->done = true;
                if(vk_json_tail(r, r->window + token_start, r->used - token_start, false) == VK_JSON_SYNTAX)
                    return VK_JSON_SYNTAX;
                return vk_json_tail(r, p, n, last);
            }
            if(rc.repr == wuffs_base__suspension__short_write && dst.meta.wi) continue;
            if(rc.repr != wuffs_base__suspension__short_read)
                return rc.repr == wuffs_json__error__unsupported_number_length ||
                               rc.repr == wuffs_json__error__unsupported_recursion_depth
                           ? VK_JSON_LIMIT
                           : VK_JSON_SYNTAX;
            if(src.meta.closed || (!src.meta.ri && r->used == sizeof(r->window))) return VK_JSON_ERROR;
            r->used -= src.meta.ri;
            if(r->used) memmove(r->window, r->window + src.meta.ri, r->used);
            break;
        }
    } while(n);
    return VK_JSON_MORE;
}
static vk_json_result_t vk_json_consume(vk_json_stream_t *r, const uint8_t *p, size_t n, bool last)
{
    /* Fetch's leading UTF-8 BOM rule, including splits in the prefix. */
    while(n && r->bom < 3) {
        if(!r->bom && *p != 0xef) {
            r->bom = 3;
            break;
        }
        if(*p++ != (uint8_t)"\xef\xbb\xbf"[r->bom++]) return VK_JSON_SYNTAX;
        n--;
    }
    return vk_json_stream(r, p, n, last);
}
/* Pure preflight for "json <ASCII identifier>". Capacity includes NUL. */
static inline bool vk_json_accepts(const char *op, size_t capacity)
{
    if(!op || strncmp(op, "json ", 5)) return false;
    const char *field = op + 5;
    size_t n = 0;
    for(; field[n]; ++n) {
        unsigned c = (uint8_t)field[n];
        if(n >= capacity ||
           !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || (n && vk_json_digit(c))))
            return false;
    }
    return n && n < capacity;
}

static inline bool vk_json_begin(vk_json_stream_t *r, vk_async_key_t key, const char *op, char *field,
                                 size_t capacity)
{
    if(!r || r->ticket || !key.ticket || !field || !vk_json_accepts(op, capacity)) return false;
    memset(r, 0, sizeof(*r));
    if(wuffs_json__decoder__initialize(&r->parser, sizeof(r->parser), WUFFS_VERSION,
                                       WUFFS_INITIALIZE__ALREADY_ZEROED)
           .repr)
        return false;
    wuffs_json__decoder__set_quirk_enabled(&r->parser, WUFFS_JSON__QUIRK_REPLACE_INVALID_UNICODE, true);
    memcpy(field, op + 5, strlen(op + 5) + 1);
    r->field = field;
    r->value = VK_JSON_MISSING;
    r->ticket = key.ticket;
    r->step = key.step;
    return true;
}

static inline bool vk_json_active(const vk_json_stream_t *r, vk_async_key_t key)
{
    return r && key.ticket && r->ticket == key.ticket && r->step == key.step;
}

/* In finish(cancel=true) invalidate the reader first. The producer still
 * owes the port a separate acknowledgement after it has stopped. */
static inline bool vk_json_stop(vk_json_stream_t *r, vk_async_key_t key)
{
    if(!vk_json_active(r, key)) return false;
    r->ticket = 0;
    r->field = NULL;
    return true;
}

/* UI context only. last means a clean EOF, including a separate zero-byte EOF.
 * On transport failure stop, then complete the pending wait with its failure.
 * A terminal parser result queues exactly one completion. Diagnostics outside
 * the i32 contract go to generic failure, never to the syntax or success arm. */
static inline vk_json_result_t vk_json_feed(vk_json_stream_t *r, vk_async_port_t *service_port, vk_async_key_t key,
                                            const uint8_t *bytes, size_t n, bool last)
{
    if(!service_port || !vk_json_active(r, key)) return VK_JSON_STALE;
    vk_json_result_t rc =
        !bytes && n ? VK_JSON_ERROR : vk_json_consume(r, bytes ? bytes : r->window, n, last);
    if(rc == VK_JSON_MORE) return rc;
    vk_json_stop(r, key);
    /* 5 is outside the Web error names understood by the 3A compiler. */
    uint8_t outcome = rc == VK_JSON_INTEGER ? 0 : rc == VK_JSON_SYNTAX ? 2 : rc == VK_JSON_MISSING ? 3 : 5;
    if(!vk_async_complete(service_port, key, outcome, rc == VK_JSON_INTEGER ? r->number : 0)) return VK_JSON_STALE;
    return rc;
}
#endif
