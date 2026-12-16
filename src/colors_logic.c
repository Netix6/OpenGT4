/* See colors_logic.h. */

#include "colors_logic.h"

#include "settings_logic.h"

_Static_assert(COLORS_LEDS * 3u == 4u * COLORS_FRAME_WORDS, "24 colors in 6 words");
_Static_assert(COLORS_MIN_WINDOW <= COLORS_MAX_FRAMES, "window shorter than the longest loop");

static uint8_t get_byte(const uint32_t frame[COLORS_FRAME_WORDS], unsigned i)
{
    return (uint8_t)(frame[i / 4u] >> (8u * (i % 4u)));
}

void colors_pack(const volatile uint8_t rgb[LED_COUNT][3], uint32_t frame[COLORS_FRAME_WORDS])
{
    for (unsigned w = 0; w < COLORS_FRAME_WORDS; w++) {
        frame[w] = 0;
    }
    for (unsigned i = 0; i < 3u * COLORS_LEDS; i++) {
        frame[i / 4u] |= (uint32_t)rgb[i / 3u][i % 3u] << (8u * (i % 4u));
    }
}

void colors_unpack(const uint32_t frame[COLORS_FRAME_WORDS], volatile uint8_t rgb[LED_COUNT][3])
{
    for (unsigned led = 0; led < LED_COUNT; led++) {
        for (unsigned c = 0; c < 3u; c++) {
            uint8_t v = 0;
            if (led < COLORS_LEDS) {
                v = get_byte(frame, 3u * led + c);
                if (v > LED_PWM_MAX) {
                    v = LED_PWM_MAX;
                }
            }
            rgb[led][c] = v;
        }
    }
}

bool colors_close(const uint32_t a[COLORS_FRAME_WORDS], const uint32_t b[COLORS_FRAME_WORDS])
{
    for (unsigned i = 0; i < 3u * COLORS_LEDS; i++) {
        uint8_t x = get_byte(a, i);
        uint8_t y = get_byte(b, i);
        if ((x > y ? x - y : y - x) > (int)COLORS_TOLERANCE) {
            return false;
        }
    }
    return true;
}

void colors_finder_init(colors_finder_t *f)
{
    for (unsigned i = 0; i < sizeof f->dead; i++) {
        f->dead[i] = 0;
    }
}

static bool same_frame(const uint32_t *a, const uint32_t *b)
{
    for (unsigned w = 0; w < COLORS_FRAME_WORDS; w++) {
        if (a[w] != b[w]) {
            return false;
        }
    }
    return true;
}

/* Frame k matches one of frames lo to hi - 1 around c (+/- COLORS_JITTER, nearest first). */
static bool close_around(const uint32_t *buf, unsigned k, unsigned c, unsigned lo, unsigned hi)
{
    const uint32_t *frame = &buf[COLORS_FRAME_WORDS * k];
    for (unsigned j = 0; j <= 2u * COLORS_JITTER; j++) {
        unsigned step = (j + 1u) / 2u;
        if (j % 2u != 0u ? c + step >= hi : c < lo + step) {
            continue;
        }
        unsigned ref = j % 2u != 0u ? c + step : c - step;
        if (ref != k && colors_close(frame, &buf[COLORS_FRAME_WORDS * ref])) {
            return true;
        }
    }
    return false;
}

/* Same within the first loop, wrapping around. */
static bool close_first(const uint32_t *buf, unsigned k, unsigned p)
{
    const uint32_t *frame = &buf[COLORS_FRAME_WORDS * k];
    unsigned r = k % p;
    for (unsigned j = 0; j <= 2u * COLORS_JITTER; j++) {
        unsigned step = (j + 1u) / 2u % p;
        unsigned ref = (j % 2u != 0u) ? (r + step) % p : (r + p - step) % p;
        if (colors_close(frame, &buf[COLORS_FRAME_WORDS * ref])) {
            return true;
        }
    }
    return false;
}

/* Every frame k (except the last loop, not judged yet) matches the same place in one of the COLORS_LOOKBACK
   loops before or after it. SimHub sometimes drops a step and the previous frame stays shown, so a frame
   equal to the previous one is accepted, COLORS_HOLD_MAX times in a row at most. Nearby loops rather than
   only the first, so one dropped step does not spoil everything. REPEATS_WAIT: a frame does not match yet,
   but a later loop not recorded yet could still match it. */
typedef enum { REPEATS_OK, REPEATS_WAIT, REPEATS_NEVER } repeats_t;

static repeats_t repeats(const uint32_t *buf, unsigned n, unsigned p)
{
    unsigned held = 0;
    for (unsigned k = 0; k + p < n; k++) {
        bool found = false;
        for (unsigned m = 1; m <= COLORS_LOOKBACK && !found; m++) {
            if (k + m * p < n) {
                found = close_around(buf, k, k + m * p, 0, n);
            }
            if (!found && m * p <= k) {
                found = close_around(buf, k, k - m * p, 0, n);
            }
        }
        if (found) {
            held = 0;
        } else if (k > 0u && held < COLORS_HOLD_MAX
                   && same_frame(&buf[COLORS_FRAME_WORDS * k], &buf[COLORS_FRAME_WORDS * (k - 1u)])) {
            held++;
        } else {
            return k + COLORS_LOOKBACK * p < n ? REPEATS_NEVER : REPEATS_WAIT;
        }
    }
    return REPEATS_OK;
}

/* Frames lo to n - 1 that do not match the first loop. */
static unsigned unlike_first(const uint32_t *buf, unsigned lo, unsigned n, unsigned p)
{
    unsigned bad = 0;
    for (unsigned k = lo; k < n; k++) {
        if (!close_first(buf, k, p)) {
            bad++;
        }
    }
    return bad;
}

/* The loop really comes back to the same place: at most a quarter of the frames differ from the first loop,
   over the whole recording and over its end (one loop, at least COLORS_MIN_WINDOW / 4 frames). A slow fade
   always matches the loop before it but not the first one for long, and a slow blink is not taken for fixed
   colors. */
static bool like_first(const uint32_t *buf, unsigned n, unsigned p)
{
    unsigned m = p > COLORS_MIN_WINDOW / 4u ? p : COLORS_MIN_WINDOW / 4u;
    if (m > n - p) {
        m = n - p;
    }
    return 4u * unlike_first(buf, p, n, p) <= n - p && 4u * unlike_first(buf, n - m, n, p) <= m;
}

/* Enough frames to trust period p: a second full loop and the window. */
static bool seen_enough(unsigned n, unsigned p)
{
    return n > p && n - p >= p && n - p >= COLORS_MIN_WINDOW;
}

/* Mean difference (x16 per frame) between each frame k >= p and frame k mod p, no shift. */
static uint32_t mismatch(const uint32_t *buf, unsigned n, unsigned p)
{
    uint32_t sum = 0;
    for (unsigned k = p; k < n; k++) {
        const uint32_t *a = &buf[COLORS_FRAME_WORDS * k];
        const uint32_t *b = &buf[COLORS_FRAME_WORDS * (k % p)];
        for (unsigned i = 0; i < 3u * COLORS_LEDS; i++) {
            uint8_t x = get_byte(a, i);
            uint8_t y = get_byte(b, i);
            sum += (uint32_t)(x > y ? x - y : y - x);
        }
    }
    return sum * 16u / (n - p);
}

static bool alive(colors_finder_t *f, const uint32_t *buf, unsigned n, unsigned p)
{
    uint8_t bit = (uint8_t)(1u << (p % 8u));
    if ((f->dead[p / 8u] & bit) != 0u) {
        return false;
    }
    repeats_t r = repeats(buf, n, p);
    if (r == REPEATS_NEVER) {
        f->dead[p / 8u] |= bit;
    }
    return r == REPEATS_OK;
}

/* The shortest repeating period can be a bit short for a slow animation (jitter and repeated frames allow
   it). Once found, wait until the next COLORS_SPREAD periods can be judged too, then keep the one that fits
   best frame by frame, so the loop joins without a jump. */
unsigned colors_finder_run(colors_finder_t *f, const uint32_t *buf, unsigned n)
{
    if (n > COLORS_MAX_SAMPLES) {
        n = COLORS_MAX_SAMPLES;
    }
    for (unsigned p = 1; p <= COLORS_MAX_FRAMES && p < n; p++) {
        if (!alive(f, buf, n, p)) {
            continue;
        }
        if (!seen_enough(n, p) || !like_first(buf, n, p)) {
            continue;
        }
        unsigned last = p + COLORS_SPREAD;
        if (last > COLORS_MAX_FRAMES) {
            last = COLORS_MAX_FRAMES;
        }
        if (!seen_enough(n, last) && n < COLORS_MAX_SAMPLES) {
            return 0;
        }
        unsigned best = p;
        uint32_t best_err = mismatch(buf, n, p);
        for (unsigned q = p + 1u; q <= last && q < n; q++) {
            if (alive(f, buf, n, q) && like_first(buf, n, q)) {
                uint32_t err = mismatch(buf, n, q);
                if (err < best_err) {
                    best = q;
                    best_err = err;
                }
            }
        }
        return best;
    }
    return 0;
}

unsigned colors_best_start(const uint32_t *buf, unsigned n, unsigned p)
{
    unsigned best = 1;
    unsigned best_bad = n + 1u;
    for (unsigned s = 1; s + p <= n; s += p) {
        unsigned bad = 0;
        for (unsigned k = s; k < s + p; k++) {
            bool prev = k >= p && close_around(buf, k, k - p, 0, n);
            bool next = k + p < n && close_around(buf, k, k + p, 0, n);
            if (!prev && !next) {
                bad++;
            }
        }
        if (bad < best_bad) {
            best = s;
            best_bad = bad;
        }
    }
    return best;
}

void colors_header(uint32_t header[COLORS_HEADER_WORDS], const uint32_t *frames, unsigned count)
{
    header[0] = COLORS_MAGIC;
    header[1] = COLORS_VERSION;
    header[2] = count;
    header[3] = settings_crc32(frames, (size_t)COLORS_FRAME_WORDS * count);
}

unsigned colors_header_count(const uint32_t header[COLORS_HEADER_WORDS])
{
    if (header[0] != COLORS_MAGIC || header[1] != COLORS_VERSION || header[2] == 0u
        || header[2] > COLORS_MAX_FRAMES) {
        return 0;
    }
    return (unsigned)header[2];
}

bool colors_image_valid(const uint32_t header[COLORS_HEADER_WORDS], const uint32_t *frames)
{
    unsigned count = colors_header_count(header);
    return count != 0u && settings_crc32(frames, (size_t)COLORS_FRAME_WORDS * count) == header[3];
}
