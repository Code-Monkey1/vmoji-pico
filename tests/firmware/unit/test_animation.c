#include "test_harness.h"

#include "animation.h"
#include "geometry.h"

#include <string.h>

#define FRAMES 3
static uint8_t g_blob[ANIM_HEADER_MIN + FRAMES * ANIM_FRAME_BYTES];

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void seal(uint8_t *blob, size_t len)
{
    uint32_t crc = animation_crc32(0, blob, 32);
    crc = animation_crc32(crc, blob + blob[5], len - blob[5]);
    for (int i = 0; i < 4; i++) {
        blob[32 + i] = (uint8_t)(crc >> (8 * i));
    }
}

/* A valid blob: frame f lights slice f, column f, height f (and nothing else). */
static size_t make_blob(void)
{
    memset(g_blob, 0, sizeof(g_blob));
    memcpy(g_blob, "VMA1", 4);
    g_blob[4] = 1;
    g_blob[5] = ANIM_HEADER_MIN;
    g_blob[6] = ANGULAR_SLICES;
    g_blob[7] = NB_COL;
    g_blob[8] = NB_ROW;
    put_u16(g_blob + 10, FRAMES);
    put_u16(g_blob + 12, 40);
    g_blob[14] = 2;
    memcpy(g_blob + 16, "demo", 4);
    for (int f = 0; f < FRAMES; f++) {
        g_blob[ANIM_HEADER_MIN + f * ANIM_FRAME_BYTES + f * NB_COL + f] = (uint8_t)(1u << f);
    }
    seal(g_blob, sizeof(g_blob));
    return sizeof(g_blob);
}

static void test_crc_matches_zlib(void)
{
    /* The standard check value of CRC-32 (what zlib.crc32 returns). */
    TEST_CHECK_EQ_U32(animation_crc32(0, (const uint8_t *)"123456789", 9), 0xCBF43926u);
    /* Continuation, as the reader uses it (header, then frames). */
    uint32_t part = animation_crc32(0, (const uint8_t *)"1234", 4);
    TEST_CHECK_EQ_U32(animation_crc32(part, (const uint8_t *)"56789", 5), 0xCBF43926u);
    TEST_CHECK_EQ_U32(animation_crc32(0, NULL, 0), 0u);
}

static void test_parse_ok(void)
{
    size_t len = make_blob();
    AnimClip clip;
    TEST_CHECK_EQ_INT(animation_parse(g_blob, len, &clip), ANIM_OK);
    TEST_CHECK_EQ_INT(clip.frame_count, FRAMES);
    TEST_CHECK_EQ_INT(clip.frame_ms, 40);
    TEST_CHECK_EQ_INT(clip.loops, 2);
    TEST_CHECK(strcmp(clip.name, "demo") == 0);
    TEST_CHECK(clip.frames == g_blob + ANIM_HEADER_MIN);
    TEST_CHECK_EQ_INT(clip.flags, 0);
    g_blob[15] = ANIM_FLAG_MANUAL;
    seal(g_blob, len);
    TEST_CHECK_EQ_INT(animation_parse(g_blob, len, &clip), ANIM_OK);
    TEST_CHECK_EQ_INT(clip.flags, ANIM_FLAG_MANUAL);
}

static void expect(AnimStatus want, size_t len)
{
    AnimClip clip;
    memset(&clip, 0x5A, sizeof(clip));
    TEST_CHECK_EQ_INT(animation_parse(g_blob, len, &clip), want);
    /* A failed parse leaves the output alone. */
    TEST_CHECK(clip.frame_count == 0x5A5A);
}

static void test_parse_rejects(void)
{
    size_t len = make_blob();
    expect(ANIM_ERR_SHORT, 10);
    TEST_CHECK_EQ_INT(animation_parse(NULL, 100, NULL), ANIM_ERR_SHORT);

    g_blob[0] = 'X';
    expect(ANIM_ERR_MAGIC, len);
    make_blob();
    g_blob[4] = 2;
    expect(ANIM_ERR_VERSION, len);
    make_blob();
    g_blob[5] = 20;
    expect(ANIM_ERR_HEADER, len);
    make_blob();
    g_blob[9] = 1;
    expect(ANIM_ERR_ENCODING, len);
    make_blob();
    g_blob[6] = ANGULAR_SLICES / 2; /* made for another slice count */
    expect(ANIM_ERR_GEOMETRY, len);
    make_blob();
    g_blob[8] = 7;
    expect(ANIM_ERR_GEOMETRY, len);
    make_blob();
    put_u16(g_blob + 12, 0);
    expect(ANIM_ERR_EMPTY, len);
    make_blob();
    g_blob[14] = 0;
    expect(ANIM_ERR_EMPTY, len);
    make_blob();
    expect(ANIM_ERR_SIZE, len - 1);
    make_blob();
    g_blob[len - 1] ^= 1; /* one flipped bit in the last frame */
    expect(ANIM_ERR_CRC, len);
    make_blob();
    memset(g_blob + 16, 'x', 16); /* no terminator */
    seal(g_blob, len);
    expect(ANIM_ERR_NAME, len);
    make_blob();
    g_blob[17] = 0x07; /* control character */
    seal(g_blob, len);
    expect(ANIM_ERR_NAME, len);
    make_blob();
    memset(g_blob + 16, 0, 16); /* empty name */
    seal(g_blob, len);
    expect(ANIM_ERR_NAME, len);
    TEST_CHECK(strcmp(animation_status_str(ANIM_ERR_CRC), "CRC mismatch") == 0);
    TEST_CHECK(strcmp(animation_status_str((AnimStatus)99), "unknown") == 0);
}

static void test_header_can_grow(void)
{
    /* A longer header (a future version's extra fields) is skipped. */
    static uint8_t big[ANIM_HEADER_MIN + 4 + FRAMES * ANIM_FRAME_BYTES];
    size_t len = make_blob();
    memcpy(big, g_blob, ANIM_HEADER_MIN);
    memcpy(big + ANIM_HEADER_MIN + 4, g_blob + ANIM_HEADER_MIN, len - ANIM_HEADER_MIN);
    big[5] = ANIM_HEADER_MIN + 4;
    seal(big, sizeof(big));
    AnimClip clip;
    TEST_CHECK_EQ_INT(animation_parse(big, sizeof(big), &clip), ANIM_OK);
    TEST_CHECK(clip.frames == big + ANIM_HEADER_MIN + 4);
}

static int lit(const VolumeFrame *f)
{
    int n = 0;
    for (int k = 0; k < ANGULAR_SLICES; k++) {
        for (int r = 0; r < NB_ROW; r++) {
            for (int c = 0; c < NB_COL; c++) {
                n += f->slice[k].voxel[r][c];
            }
        }
    }
    return n;
}

static void test_decode(void)
{
    size_t len = make_blob();
    AnimClip clip;
    TEST_CHECK_EQ_INT(animation_parse(g_blob, len, &clip), ANIM_OK);
    VolumeFrame frame;
    memset(&frame, 1, sizeof(frame)); /* decode must clear what it does not set */

    animation_decode_frame(&clip, 2, true, &frame);
    TEST_CHECK_EQ_INT(lit(&frame), 1);
    /* Bit z is height z: z = 2 is matrix row NB_ROW - 1 - 2. */
    TEST_CHECK(volume_get(&frame, 2, 2, 2));
    TEST_CHECK(frame.slice[2].voxel[NB_ROW - 3][2]);

    /* Frame index wraps. */
    animation_decode_frame(&clip, FRAMES + 1, true, &frame);
    TEST_CHECK(volume_get(&frame, 1, 1, 1));
    TEST_CHECK_EQ_INT(lit(&frame), 1);

    /* Clockwise: scene slice k is played at time slot S - 1 - k. */
    animation_decode_frame(&clip, 1, false, &frame);
    TEST_CHECK(volume_get(&frame, ANGULAR_SLICES - 2, 1, 1));
    TEST_CHECK(!volume_get(&frame, 1, 1, 1));
    TEST_CHECK_EQ_INT(lit(&frame), 1);
}

int main(void)
{
    test_crc_matches_zlib();
    test_parse_ok();
    test_parse_rejects();
    test_header_can_grow();
    test_decode();
    return test_finish("animation");
}
