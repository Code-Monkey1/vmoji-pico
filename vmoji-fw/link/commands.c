#include "commands.h"

#include <stdio.h>
#include <string.h>

#include "board_pins.h"
#include "boot_demo.h"
#include "matrix.h"
#include "telemetry_flags.h"
#include "volumes_builtin.h"

#ifndef VMOJI_HOST_TEST
#include "pico/stdlib.h"
#include "pico/time.h"
#include "pov_runtime.h"
#include "telemetry.h"
#endif

#define LINE_MAX 48
#define LINE_IDLE_RESET_US 250000ULL

/** Longest acknowledgement any handler produces, plus room to grow. */
#define ACK_MAX 80
#define ACTIVITY_SCORE_US 1500000u
#define ACTIVITY_HEARTBEAT_US 800000u

#ifndef count_of
#define count_of(a) (sizeof(a) / sizeof((a)[0]))
#endif

static char line_buf[LINE_MAX];
static size_t line_len;
static bool line_overflow;
static uint64_t line_last_byte_us;
static bool scan_paused;
static CommandsDeps g_deps;

bool commands_scan_paused(void)
{
    return scan_paused;
}

void commands_set_deps(const CommandsDeps *deps)
{
    g_deps = *deps;
}

#ifndef VMOJI_HOST_TEST
static uint64_t default_now_us(void)
{
    return time_us_64();
}
static void default_draw_score(int home, int away)
{
    matrix_draw_score(home, away);
}
static void default_arm_activity(uint32_t us, bool extend)
{
    matrix_arm_activity(us, extend);
}
static void default_draw_glyph(int id)
{
    matrix_draw_glyph(id);
}
static void default_draw_pixel(int row, int col)
{
    matrix_draw_pixel(row, col);
}
static void default_set_dwell(uint16_t us)
{
    matrix_set_row_dwell(us);
}
static uint16_t default_get_dwell(void)
{
    return matrix_row_dwell();
}
static void default_clear(void)
{
    matrix_clear();
}
static void default_blank(void)
{
    matrix_blank();
}
static void default_set_mode(AppMode m)
{
    pov_runtime_set_mode(m);
}
static AppMode default_get_mode(void)
{
    return pov_runtime_mode();
}
static void default_set_volume(int id)
{
    pov_runtime_set_volume(id);
}
static int default_get_volume(void)
{
    return pov_runtime_volume_id();
}
static const char *default_volume_name(int id)
{
    return volumes_builtin_name(id);
}
static RotationSnapshot default_get_rotation(void)
{
    return pov_runtime_rotation();
}
static void default_host_takeover(void)
{
    boot_demo_stop();         /* The host's display beats the boot demo, */
    pov_runtime_autoshow_off(); /* and auto-show, until `A auto`. */
}

void commands_init_default(void)
{
    CommandsDeps d = {
        .now_us = default_now_us,
        .draw_score = default_draw_score,
        .arm_activity = default_arm_activity,
        .draw_glyph = default_draw_glyph,
        .draw_pixel = default_draw_pixel,
        .set_dwell = default_set_dwell,
        .get_dwell = default_get_dwell,
        .clear_matrix = default_clear,
        .blank_matrix = default_blank,
        .set_mode = default_set_mode,
        .get_mode = default_get_mode,
        .set_volume = default_set_volume,
        .get_volume = default_get_volume,
        .volume_name = default_volume_name,
        .get_rotation = default_get_rotation,
        .set_glyph_telemetry = telemetry_set_glyph,
        .set_dwell_telemetry = telemetry_set_row_dwell,
        .set_flag = telemetry_set_flag,
        .reset_counters = telemetry_reset_counters,
        .send_identity = telemetry_send_identity,
        .ack = telemetry_ack,
        .note_command = telemetry_note_command,
        .host_takeover = default_host_takeover,
        .anim_count = pov_runtime_anim_count,
        .anim_name = pov_runtime_anim_name,
        .anim_play = pov_runtime_play_anim,
        .anim_play_all = pov_runtime_play_all,
        .anim_stop = pov_runtime_stop_anim,
        .anim_current = pov_runtime_anim_index,
        .autoshow_enable = pov_runtime_autoshow_enable,
    };
    commands_set_deps(&d);
}
#endif

/**
 * Parse a non-negative decimal integer, returning -1 if there are no digits.
 * Advances *cursor past the digits, so several arguments can be read in turn.
 */
static int parse_uint_next(const char **cursor)
{
    const char *p = *cursor;
    while (*p == ' ') {
        p++;
    }
    if (*p < '0' || *p > '9') {
        *cursor = p;
        return -1;
    }
    int value = 0;
    while (*p >= '0' && *p <= '9') {
        value = value * 10 + (*p - '0');
        if (value > 1000000) {
            value = 1000000;
        }
        p++;
    }
    *cursor = p;
    return value;
}

/** Parse a non-negative decimal integer, returning -1 if there are no digits. */
static int parse_uint(const char *cursor)
{
    return parse_uint_next(&cursor);
}

/*
 * Each handler renders its own acknowledgement and returns whether the command
 * was accepted; the dispatcher below is the single place that sends the ack and
 * counts the outcome. Every arm used to repeat that pair, which is how one of
 * them - a malformed score - came to answer with silence.
 */
typedef bool (*command_fn)(const char *args, char *ack, size_t ack_size);

static bool cmd_score(const char *args, char *ack, size_t ack_size)
{
    while (*args == ' ') {
        args++;
    }
    if (*args < '0' || *args > '9') {
        snprintf(ack, ack_size, "ERR bad score");
        return false;
    }
    int home = *args++ - '0';
    while (*args == ' ') {
        args++;
    }
    if (*args < '0' || *args > '9') {
        snprintf(ack, ack_size, "ERR bad score");
        return false;
    }
    int away = *args - '0';

    g_deps.draw_score(home, away);
    g_deps.arm_activity(ACTIVITY_SCORE_US, true);
    g_deps.set_glyph_telemetry(0);
    snprintf(ack, ack_size, "OK %d-%d", home, away);
    return true;
}

static bool cmd_heartbeat(const char *args, char *ack, size_t ack_size)
{
    (void)args;
    /* Restart the pulse from this moment, so every H is visibly its own blink. */
    g_deps.arm_activity(ACTIVITY_HEARTBEAT_US, false);
    snprintf(ack, ack_size, "OK heartbeat");
    return true;
}

static bool cmd_glyph(const char *args, char *ack, size_t ack_size)
{
    int glyph_id = parse_uint(args);
    if (glyph_id < 0 || glyph_id >= GLYPH_COUNT) {
        snprintf(ack, ack_size, "ERR glyph");
        return false;
    }
    g_deps.draw_glyph(glyph_id);
    g_deps.set_glyph_telemetry((uint8_t)glyph_id);
    snprintf(ack, ack_size, "OK glyph %d", glyph_id);
    return true;
}

static bool cmd_pixel(const char *args, char *ack, size_t ack_size)
{
    int row = parse_uint_next(&args);
    int col = parse_uint_next(&args);
    if (row < 0 || row >= NB_ROW || col < 0 || col >= NB_COL) {
        snprintf(ack, ack_size, "ERR pixel row 0-%d col 0-%d", NB_ROW - 1, NB_COL - 1);
        return false;
    }
    g_deps.draw_pixel(row, col);
    g_deps.set_glyph_telemetry(0);
    /* Name the two GPIOs: a dim or dead pixel is then traceable to a pin and
     * its solder joint without opening board_pins.h. */
    snprintf(ack, ack_size, "OK pixel r%d c%d row=GP%u col=GP%u", row, col,
             (unsigned)board_row_pins()[row], (unsigned)board_col_pins()[col]);
    return true;
}

static bool cmd_dwell(const char *args, char *ack, size_t ack_size)
{
    int dwell = parse_uint(args);
    if (dwell < DWELL_MIN_US || dwell > DWELL_MAX_US) {
        // Built from the constants, so the message cannot outlive the range.
        snprintf(ack, ack_size, "ERR dwell %d-%d", DWELL_MIN_US, DWELL_MAX_US);
        return false;
    }
    g_deps.set_dwell((uint16_t)dwell);
    g_deps.set_dwell_telemetry((uint16_t)dwell);
    snprintf(ack, ack_size, "OK dwell %d us", dwell);
    return true;
}

static bool cmd_blank(const char *args, char *ack, size_t ack_size)
{
    (void)args;
    g_deps.clear_matrix();
    g_deps.set_glyph_telemetry(0);
    snprintf(ack, ack_size, "OK blank");
    return true;
}

static bool cmd_pause(const char *args, char *ack, size_t ack_size)
{
    (void)args;
    scan_paused = !scan_paused;
    g_deps.set_flag(VMOJI_FLAG_PAUSED, scan_paused);
    if (scan_paused) {
        g_deps.blank_matrix();
    }
    snprintf(ack, ack_size, "%s", scan_paused ? "OK paused" : "OK running");
    return true;
}

static bool cmd_reset_counters(const char *args, char *ack, size_t ack_size)
{
    (void)args;
    g_deps.reset_counters();
    snprintf(ack, ack_size, "OK counters cleared");
    return true;
}

/* True if `args` is exactly `word`, optionally followed by spaces. A plain
 * prefix match would also accept "simulate" or "povx". */
static bool args_are_word(const char *args, const char *word)
{
    size_t n = strlen(word);
    if (strncmp(args, word, n) != 0) {
        return false;
    }
    for (args += n; *args == ' '; args++) {
    }
    return *args == '\0';
}

static bool cmd_mode(const char *args, char *ack, size_t ack_size)
{
    while (*args == ' ') {
        args++;
    }
    AppMode mode;
    if (args_are_word(args, "static")) {
        mode = APP_MODE_STATIC;
    } else if (args_are_word(args, "pov")) {
        mode = APP_MODE_POV;
    } else if (args_are_word(args, "sim")) {
        mode = APP_MODE_SIM;
    } else {
        snprintf(ack, ack_size, "ERR mode static|pov|sim");
        return false;
    }
    g_deps.set_mode(mode);
    const char *name = mode == APP_MODE_STATIC ? "static"
                       : mode == APP_MODE_POV   ? "pov"
                                                : "sim";
    snprintf(ack, ack_size, "OK mode %s", name);
    return true;
}

static bool cmd_volume(const char *args, char *ack, size_t ack_size)
{
    int id = parse_uint(args);
    if (id < 0 || id >= BUILTIN_VOLUME_COUNT) {
        snprintf(ack, ack_size, "ERR volume 0-%d", BUILTIN_VOLUME_COUNT - 1);
        return false;
    }
    g_deps.set_volume(id);
    snprintf(ack, ack_size, "OK volume %d %s", id, g_deps.volume_name(id));
    return true;
}

static int anim_count(void)
{
    return g_deps.anim_count != NULL ? g_deps.anim_count() : 0;
}

static const char *anim_name(int index)
{
    const char *name = g_deps.anim_name != NULL ? g_deps.anim_name(index) : NULL;
    return name != NULL ? name : "?";
}

static int anim_current(void)
{
    return g_deps.anim_current != NULL ? g_deps.anim_current() : -1;
}

/* Animations are only scanned in pov/sim mode; say so instead of failing. */
static const char *anim_mode_hint(void)
{
    return g_deps.get_mode() == APP_MODE_STATIC ? " (static: M pov or M sim to show)" : "";
}

static bool cmd_anim(const char *args, char *ack, size_t ack_size)
{
    while (*args == ' ') {
        args++;
    }
    int count = anim_count();

    if (*args == '\0' || args_are_word(args, "?")) {
        /* One line per animation, then the summary as the ack. */
        for (int i = 0; i < count; i++) {
            char line[ACK_MAX];
            snprintf(line, sizeof(line), "ANIM %d %s", i, anim_name(i));
            g_deps.ack(line);
        }
        int cur = anim_current();
        if (cur >= 0) {
            snprintf(ack, ack_size, "OK %d anims, playing %d %s", count, cur, anim_name(cur));
        } else {
            snprintf(ack, ack_size, "OK %d anims, none playing", count);
        }
        return true;
    }

    /* Everything but the listing changes what is shown: take the display over
     * first, like the other display verbs (the listing is a query, so a
     * dashboard can ask without switching auto-show off). */
    if (g_deps.host_takeover != NULL) {
        g_deps.host_takeover();
    }
    if (args_are_word(args, "auto")) {
        if (g_deps.autoshow_enable != NULL) {
            g_deps.autoshow_enable();
        }
        snprintf(ack, ack_size, "OK anim auto: plays when the rotor spins");
        return true;
    }
    if (args_are_word(args, "off")) {
        if (g_deps.anim_stop != NULL) {
            g_deps.anim_stop();
        }
        snprintf(ack, ack_size, "OK anim off");
        return true;
    }
    if (args_are_word(args, "all")) {
        if (g_deps.anim_play_all == NULL || !g_deps.anim_play_all()) {
            snprintf(ack, ack_size, "ERR no animations");
            return false;
        }
        snprintf(ack, ack_size, "OK anim all (%d)%s", count, anim_mode_hint());
        return true;
    }

    /* A number, or a name. */
    int index = -1;
    if (*args >= '0' && *args <= '9') {
        const char *cursor = args;
        index = parse_uint_next(&cursor);
        while (*cursor == ' ') {
            cursor++;
        }
        if (*cursor != '\0') {
            index = -1;
        }
    } else {
        for (int i = 0; i < count; i++) {
            if (args_are_word(args, anim_name(i))) {
                index = i;
                break;
            }
        }
    }
    if (index < 0 || index >= count || g_deps.anim_play == NULL || !g_deps.anim_play(index)) {
        if (count == 0) {
            snprintf(ack, ack_size, "ERR no animations");
        } else {
            snprintf(ack, ack_size, "ERR anim 0-%d|name|all|auto|off|?", count - 1);
        }
        return false;
    }
    snprintf(ack, ack_size, "OK anim %d %s%s", index, anim_name(index), anim_mode_hint());
    return true;
}

static bool cmd_query(const char *args, char *ack, size_t ack_size)
{
    (void)args;
    AppMode mode = g_deps.get_mode();
    const char *mode_name = mode == APP_MODE_STATIC ? "static"
                            : mode == APP_MODE_POV   ? "pov"
                                                     : "sim";
    RotationSnapshot rot = g_deps.get_rotation();
    snprintf(ack, ack_size,
             "CFG mode=%s vol=%d dwell=%u paused=%d rpm=%u period=%lu anim=%d",
             mode_name, g_deps.get_volume(), g_deps.get_dwell(),
             (int)scan_paused, (unsigned)rot.rpm,
             (unsigned long)rot.period_us, anim_current());
    return true;
}

static bool cmd_identity(const char *args, char *ack, size_t ack_size)
{
    (void)args;
    (void)ack_size;
    /* Answers with its own framed Log line, so there is no ack to render. */
    g_deps.send_identity();
    ack[0] = '\0';
    return true;
}

/* `takes_display`: the verb changes what is shown, so it takes the display
 * over from the boot demo before running (see commands.h). */
static const struct {
    char verb;
    command_fn handle;
    bool takes_display;
} kCommands[] = {
    {'S', cmd_score, true},
    {'H', cmd_heartbeat, false},
    {'G', cmd_glyph, true},
    {'X', cmd_pixel, true},
    {'D', cmd_dwell, false},
    {'B', cmd_blank, true},
    {'P', cmd_pause, true},
    {'Z', cmd_reset_counters, false},
    {'M', cmd_mode, true},
    {'V', cmd_volume, true},
    {'A', cmd_anim, false}, /* takes over itself, except for the listing */
    {'?', cmd_query, false},
    {'I', cmd_identity, false},
};

size_t commands_verbs(char *buf, size_t size)
{
    if (size == 0) {
        return 0;
    }
    size_t len = 0;
    for (size_t i = 0; i < sizeof(kCommands) / sizeof(kCommands[0]); i++) {
        /* "X" for the first verb, " X" after; stop before overflowing. */
        size_t need = (i == 0) ? 1 : 2;
        if (len + need >= size) {
            break;
        }
        if (i > 0) {
            buf[len++] = ' ';
        }
        buf[len++] = kCommands[i].verb;
    }
    buf[len] = '\0';
    return len;
}

void commands_dispatch_line(const char *line)
{
    while (*line == ' ') {
        line++;
    }

    char ack[ACK_MAX];
    bool accepted = false;
    command_fn handler = NULL;
    bool takes_display = false;

    for (size_t i = 0; i < count_of(kCommands); i++) {
        if (kCommands[i].verb == *line) {
            handler = kCommands[i].handle;
            takes_display = kCommands[i].takes_display;
            break;
        }
    }

    if (takes_display && g_deps.host_takeover != NULL) {
        g_deps.host_takeover();
    }

    if (handler != NULL) {
        accepted = handler(line + 1, ack, sizeof(ack));
    } else {
        /* A silent drop is indistinguishable from a dead link, and this is the
         * rejection a single stray byte can push a valid command into. */
        snprintf(ack, sizeof(ack), "ERR unknown");
    }

    if (ack[0] != '\0') {
        g_deps.ack(ack);
    }
    g_deps.note_command(accepted);
}

void commands_feed_byte(uint8_t ch)
{
    uint64_t now = g_deps.now_us ? g_deps.now_us() : 0;

    /* A byte arriving long after the previous one cannot belong to the same
     * line. Without this a single stray byte - line noise, or a leftover from
     * another program that had the port open - sits in the buffer indefinitely
     * and silently corrupts whatever command is sent next, which then fails
     * with no clue as to why. */
    if ((line_len > 0 || line_overflow) &&
        (now - line_last_byte_us) > LINE_IDLE_RESET_US) {
        line_len = 0;
        line_overflow = false;
    }
    line_last_byte_us = now;

    if (ch == '\r') {
        return;
    }
    if (ch == '\n') {
        if (line_overflow) {
            g_deps.ack("ERR line too long");
            g_deps.note_command(false);
        } else if (line_len > 0) {
            line_buf[line_len] = '\0';
            commands_dispatch_line(line_buf);
        }
        line_len = 0;
        line_overflow = false;
        return;
    }
    if (line_overflow) {
        return;  /* swallow the rest of the line rather than parsing its tail */
    }
    if (line_len < LINE_MAX - 1) {
        line_buf[line_len++] = (char)ch;
    } else {
        line_overflow = true;
        line_len = 0;
    }
}
