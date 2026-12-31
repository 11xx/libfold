#include "fold_links.h"

static uint32_t read_u24(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
}

static uint32_t count_bits(uint32_t v) {
    v -= (v >> 1) & 0x55555555u;
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    return (((v + (v >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24;
}

/* CRC-32, a nibble at a time. */
uint32_t fold_internal_links_digest(const unsigned char *data, size_t size) {
    static const uint32_t table[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
    };
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        crc = (crc >> 4) ^ table[crc & 15u];
        crc = (crc >> 4) ^ table[crc & 15u];
    }
    return ~crc;
}

size_t fold_links_storage_size(void) {
    return sizeof(fold_links);
}

size_t fold_links_storage_align(void) {
    return alignof(fold_links);
}

/* Take a section of count records from the buffer. */
static bool take(const unsigned char **section, const unsigned char *data, size_t size, size_t *at, uint64_t count,
                 uint32_t record) {
    if (count > (size - *at) / record) {
        return false;
    }
    *section = data + *at;
    *at += (size_t)count * record;
    return true;
}

static bool valid_codes(const fold_links *links) {
    if (links->spellings == 0 || fold_read_u16(links->codes, 0) != 0) {
        return false;
    }
    for (uint32_t i = 1; i < links->spellings; i++) {
        uint32_t code = fold_read_u16(links->codes, 2u * i);
        if (code <= fold_read_u16(links->codes, 2u * (i - 1u)) || code >= FOLD_LINK_CODES || code < FOLD_LINK_SYMBOLS) {
            return false;
        }
    }
    return true;
}

/* Every language has the empty spelling, as many rows as spellings, and own values that follow its rows' masks. */
static bool valid_languages(const fold_links *links, uint32_t owns) {
    uint32_t row = 0;
    uint32_t own = 0;
    for (uint32_t l = 0; l < links->languages; l++) {
        const unsigned char *entry = links->language + (size_t)l * FOLD_LINKS_LANGUAGE;
        const unsigned char *present = links->present + (size_t)l * links->bitmap;
        if (fold_read_u32(entry, 4) != row || fold_read_u32(entry, 8) != own || (present[0] & 1u) == 0) {
            return false;
        }
        uint32_t end = row;
        for (uint32_t i = 0; i < links->bitmap; i++) {
            end += count_bits(present[i]);
        }
        if ((links->spellings & 7u) != 0 && present[links->bitmap - 1u] >> (links->spellings & 7u) != 0) {
            return false;
        }
        for (uint32_t first = own; row < end; row++) {
            if (row >= links->rows || fold_read_u16(links->starts, 2u * (size_t)row) != own - first) {
                return false;
            }
            uint32_t mask = fold_read_u32(links->masks, 4u * (size_t)row);
            own += count_bits(mask);
            if (mask >> FOLD_LINK_CLASSES != 0 || own > owns) {
                return false;
            }
        }
        for (size_t k = 0; k < FOLD_LINK_CLASSES; k++) {
            uint32_t scale = fold_read_u32(links->scales, ((size_t)l * FOLD_LINK_CLASSES + k) * 4u);
            if (scale > FOLD_LINK_CAP) {
                return false;
            }
        }
    }
    return row == links->rows && own == owns;
}

static int32_t read_i32(const unsigned char *p) {
    uint32_t bits = fold_read_u32(p, 0);
    int32_t value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

/* Whatever passes for a match has to pass for a review as well. */
static bool valid_cutoffs(const fold_links *links) {
    for (uint32_t i = 0; i < links->kinds; i++) {
        const unsigned char *entry = links->cutoffs + (size_t)i * FOLD_LINKS_CUTOFFS;
        if (read_i32(entry + 8) > read_i32(entry + 12)) {
            return false;
        }
    }
    return true;
}

fold_status fold_links_from_memory(const unsigned char *data, size_t size, void *storage, size_t storage_size,
                                   const fold_links **out) {
    if (data == NULL || storage == NULL || out == NULL || storage_size < sizeof(fold_links)) {
        return FOLD_INVALID_ARGUMENT;
    }
#ifdef UINTPTR_MAX
    if (((uintptr_t)storage % alignof(fold_links)) != 0u) {
        return FOLD_INVALID_ARGUMENT;
    }
#endif
    if (size < FOLD_LINKS_HEADER || memcmp(data, "MZFK", 4) != 0 || fold_read_u32(data, 4) != FOLD_LINKS_VERSION ||
        fold_read_u32(data, 28) != ((uint32_t)FOLD_LINK_CLASSES | (uint32_t)FOLD_LINK_SHIFT << 8)) {
        return FOLD_INVALID_TABLES;
    }
    fold_links links = {
        .digest = fold_read_u32(data, 8),
        .languages = fold_read_u32(data, 12),
        .spellings = fold_read_u32(data, 16),
        .rows = fold_read_u32(data, 20),
        .kinds = fold_read_u32(data, 32),
        .charge = fold_read_u32(data, 36),
    };
    uint32_t owns = fold_read_u32(data, 24);
    links.bitmap = links.spellings / 8u + ((links.spellings & 7u) != 0 ? 1u : 0u);
    size_t at = FOLD_LINKS_HEADER;
    if (links.charge > FOLD_LINKS_MOST_CHARGE || links.languages > UINT16_MAX || links.spellings > FOLD_LINK_CODES ||
        !take(&links.language, data, size, &at, links.languages, FOLD_LINKS_LANGUAGE) ||
        !take(&links.codes, data, size, &at, links.spellings, 2) ||
        !take(&links.present, data, size, &at, (uint64_t)links.languages * links.bitmap, 1) ||
        !take(&links.scales, data, size, &at, (uint64_t)links.languages * FOLD_LINK_CLASSES, 4) ||
        !take(&links.general, data, size, &at, (uint64_t)links.spellings * FOLD_LINK_CLASSES, 3) ||
        !take(&links.masks, data, size, &at, links.rows, 4) || !take(&links.starts, data, size, &at, links.rows, 2) ||
        !take(&links.background, data, size, &at, links.rows, 1) || !take(&links.own, data, size, &at, owns, 3) ||
        !take(&links.cutoffs, data, size, &at, links.kinds, FOLD_LINKS_CUTOFFS) || at != size || !valid_codes(&links) ||
        !valid_languages(&links, owns) || !valid_cutoffs(&links) ||
        fold_internal_links_digest(data + 12, size - 12) != links.digest) {
        return FOLD_INVALID_TABLES;
    }
    memcpy(storage, &links, sizeof links);
    *out = (const fold_links *)storage;
    return FOLD_OK;
}

fold_status fold_links_language(const fold_links *links, const char *code, size_t len, uint32_t *number) {
    if (links == NULL || code == NULL || number == NULL || len == 0 || len > 4 || memchr(code, '\0', len) != NULL) {
        return FOLD_INVALID_ARGUMENT;
    }
    char key[4] = {0};
    memcpy(key, code, len);
    for (uint32_t l = 0; l < links->languages; l++) {
        if (memcmp(links->language + (size_t)l * FOLD_LINKS_LANGUAGE, key, sizeof key) == 0) {
            *number = l;
            return FOLD_OK;
        }
    }
    return FOLD_INVALID_ARGUMENT;
}

fold_status fold_links_cutoffs(const fold_links *links, const char *kind, size_t len, fold_match_cutoffs *out) {
    if (links == NULL || kind == NULL || out == NULL || len == 0 || len > 8 || memchr(kind, 0, len) != NULL) {
        return FOLD_INVALID_ARGUMENT;
    }
    char key[8] = {0};
    memcpy(key, kind, len);
    for (uint32_t i = 0; i < links->kinds; i++) {
        const unsigned char *entry = links->cutoffs + (size_t)i * FOLD_LINKS_CUTOFFS;
        if (memcmp(entry, key, sizeof key) == 0) {
            *out = (fold_match_cutoffs){.review = read_i32(entry + 8), .match = read_i32(entry + 12)};
            return FOLD_OK;
        }
    }
    return FOLD_INVALID_ARGUMENT;
}

/* The place of a code in the list of spellings, or UINT32_MAX. */
static uint32_t find_spelling(const fold_links *links, uint32_t code) {
    uint32_t low = 0;
    uint32_t high = links->spellings;
    while (low < high) {
        uint32_t mid = low + (high - low) / 2u;
        uint32_t found = fold_read_u16(links->codes, 2u * (size_t)mid);
        if (found == code) {
            return mid;
        }
        if (found < code) {
            low = mid + 1u;
        } else {
            high = mid;
        }
    }
    return UINT32_MAX;
}

uint32_t fold_internal_links_row(const fold_links *links, uint32_t language, uint32_t code) {
    uint32_t spelling = find_spelling(links, code);
    const unsigned char *present = links->present + (size_t)language * links->bitmap;
    if (spelling == UINT32_MAX || (present[spelling / 8u] >> (spelling & 7u) & 1u) == 0) {
        return UINT32_MAX;
    }
    uint32_t row = fold_read_u32(links->language, (size_t)language * FOLD_LINKS_LANGUAGE + 4u);
    for (uint32_t i = 0; i < spelling / 8u; i++) {
        row += count_bits(present[i]);
    }
    return row + count_bits(present[spelling / 8u] & ((1u << (spelling & 7u)) - 1u));
}

uint32_t fold_internal_links_expand(const fold_links *links, uint32_t language, uint32_t row, uint32_t code,
                                    uint32_t lanes[FOLD_LINK_LANES]) {
    const unsigned char *general = links->general + (size_t)find_spelling(links, code) * FOLD_LINK_CLASSES * 3u;
    const unsigned char *scales = links->scales + (size_t)language * FOLD_LINK_CLASSES * 4u;
    uint32_t mask = fold_read_u32(links->masks, 4u * (size_t)row);
    size_t own = (size_t)fold_read_u32(links->language, (size_t)language * FOLD_LINKS_LANGUAGE + 8u) +
                 fold_read_u16(links->starts, 2u * (size_t)row);
    for (size_t k = 0; k < FOLD_LINK_LANES; k++) {
        uint32_t value = FOLD_LINK_CAP;
        if (k < FOLD_LINK_CLASSES) {
            if ((mask >> k & 1u) != 0) {
                value = read_u24(links->own + 3u * own++);
            } else {
                value = read_u24(general + 3u * k) + fold_read_u32(scales, 4u * k);
            }
        }
        lanes[k] = value < FOLD_LINK_CAP ? value : FOLD_LINK_CAP;
    }
    return links->background[row];
}
