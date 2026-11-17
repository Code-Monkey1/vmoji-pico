#include "animation.h"

#include "geometry.h"

#include <string.h>

static uint16_t read_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

uint32_t animation_crc32(uint32_t crc, const uint8_t *data, size_t len)
{
    /* Nibble table: 64 bytes of flash instead of 1 KB, fast enough for a
     * one-off check of every clip at boot. Reflected polynomial 0xEDB88320. */
    static const uint32_t kTable[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
        0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
        0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
    };
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        crc = (crc >> 4) ^ kTable[crc & 0x0Fu];
        crc = (crc >> 4) ^ kTable[crc & 0x0Fu];
    }
    return ~crc;
}

AnimStatus animation_parse(const uint8_t *blob, size_t len, AnimClip *out)
{
    if (blob == NULL || len < ANIM_HEADER_MIN) {
        return ANIM_ERR_SHORT;
    }
    if (memcmp(blob, "VMA1", 4) != 0) {
        return ANIM_ERR_MAGIC;
    }
    if (blob[4] != 1) {
        return ANIM_ERR_VERSION;
    }
    size_t header = blob[5];
    if (header < ANIM_HEADER_MIN || header > len) {
        return ANIM_ERR_HEADER;
    }
    if (blob[9] != 0) {
        return ANIM_ERR_ENCODING;
    }
    if (blob[6] != ANGULAR_SLICES || blob[7] != NB_COL || blob[8] != NB_ROW) {
        return ANIM_ERR_GEOMETRY;
    }
    uint16_t count = read_u16(blob + 10);
    uint16_t frame_ms = read_u16(blob + 12);
    uint8_t loops = blob[14];
    if (count == 0 || frame_ms == 0 || loops == 0) {
        return ANIM_ERR_EMPTY;
    }
    if (len - header != (size_t)count * ANIM_FRAME_BYTES) {
        return ANIM_ERR_SIZE;
    }
    uint32_t crc = animation_crc32(0, blob, 32);
    crc = animation_crc32(crc, blob + header, len - header);
    if (crc != read_u32(blob + 32)) {
        return ANIM_ERR_CRC;
    }
    const uint8_t *name = blob + 16;
    size_t n = 0;
    while (n < 16 && name[n] != '\0') {
        if (name[n] < 0x20 || name[n] > 0x7E) {
            return ANIM_ERR_NAME;
        }
        n++;
    }
    if (n == 0 || n > ANIM_NAME_MAX) {
        return ANIM_ERR_NAME;
    }

    out->frames = blob + header;
    out->frame_count = count;
    out->frame_ms = frame_ms;
    out->loops = loops;
    out->flags = blob[15];
    memcpy(out->name, name, n);
    out->name[n] = '\0';
    return ANIM_OK;
}

const char *animation_status_str(AnimStatus status)
{
    switch (status) {
    case ANIM_OK:
        return "ok";
    case ANIM_ERR_SHORT:
        return "too short";
    case ANIM_ERR_MAGIC:
        return "bad magic";
    case ANIM_ERR_VERSION:
        return "unsupported version";
    case ANIM_ERR_HEADER:
        return "bad header size";
    case ANIM_ERR_ENCODING:
        return "unsupported encoding";
    case ANIM_ERR_GEOMETRY:
        return "made for another geometry";
    case ANIM_ERR_EMPTY:
        return "empty";
    case ANIM_ERR_SIZE:
        return "size mismatch";
    case ANIM_ERR_CRC:
        return "CRC mismatch";
    case ANIM_ERR_NAME:
        return "bad name";
    }
    return "unknown";
}

void animation_decode_frame(const AnimClip *clip, uint32_t index, bool spin_ccw,
                            VolumeFrame *out)
{
    const uint8_t *frame = clip->frames + (size_t)(index % clip->frame_count) * ANIM_FRAME_BYTES;
    for (int k = 0; k < ANGULAR_SLICES; k++) {
        /* A clockwise rotor meets scene slice S-1-k at time slot k. */
        const uint8_t *src = frame + (size_t)(spin_ccw ? k : ANGULAR_SLICES - 1 - k) * NB_COL;
        VolumeSlice *slice = &out->slice[k];
        for (int c = 0; c < NB_COL; c++) {
            uint8_t bits = src[c];
            for (int z = 0; z < NB_ROW; z++) {
                slice->voxel[geometry_z_to_row(z)][c] = (bits >> z) & 1u;
            }
        }
    }
}
