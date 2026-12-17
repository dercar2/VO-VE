#include "illustrator_profile.h"

#include <zstd.h>

#include <stdio.h>
#include <string.h>

// The document dictionary precedes the artwork. Never walk the rest of the
// editable stream or allocate according to NumBlock / a Zstd frame size.
enum {
    block_size = 65536,
    max_blocks = 64,
    max_plain = 12 * 1024 * 1024,
    max_icc = 4 * 1024 * 1024
};

struct ai_blocks {
    pdf_obj *dict;
    int index;
    int count;
    unsigned char data[block_size];
};

static int next_block(fz_context *ctx, fz_stream *input, size_t max) {
    (void)max;
    struct ai_blocks *blocks = input->state;
    if (blocks->index >= blocks->count || blocks->index >= max_blocks)
        return EOF;
    char key[32];
    snprintf(key, sizeof(key), "AIPrivateData%d", ++blocks->index);
    pdf_obj *obj = pdf_dict_gets(ctx, blocks->dict, key);
    const int64_t length = pdf_dict_get_int64(ctx, obj, PDF_NAME(Length));
    pdf_obj *filter = pdf_dict_get(ctx, obj, PDF_NAME(Filter));
    if (filter && pdf_is_array(ctx, filter) && pdf_array_len(ctx, filter) == 1)
        filter = pdf_array_get(ctx, filter, 0);
    if (length <= 0 || length > block_size + 1024 ||
        (filter && !pdf_name_eq(ctx, filter, PDF_NAME(FlateDecode))) ||
        pdf_dict_get(ctx, obj, PDF_NAME(DecodeParms)))
        return EOF;
    fz_stream *stream = pdf_open_stream(ctx, obj);
    size_t count = 0;
    fz_var(count);
    fz_try(ctx) {
        count = fz_read(ctx, stream, blocks->data, block_size);
        if (count == block_size && fz_read_byte(ctx, stream) != EOF)
            count = 0;
    }
    fz_always(ctx) {
        fz_drop_stream(ctx, stream);
    }
    fz_catch(ctx) {
        fz_rethrow(ctx);
    }
    if (!count || (!filter && count != (size_t)length))
        return EOF;
    input->rp = blocks->data;
    input->wp = blocks->data + count;
    input->pos += (int64_t)count;
    return *input->rp++;
}

static fz_colorspace *decode_icc(fz_context *ctx, unsigned char *data, size_t length, size_t size) {
    fz_stream *raw = NULL;
    fz_stream *decoder = NULL;
    fz_buffer *profile = NULL;
    fz_colorspace *space = NULL;
    fz_var(raw);
    fz_var(decoder);
    fz_var(profile);
    fz_var(space);
    fz_try(ctx) {
        raw = fz_open_memory(ctx, data, length);
        decoder = fz_open_a85d(ctx, raw);
        profile = fz_new_buffer(ctx, size + 1);
        profile->len = fz_read(ctx, decoder, profile->data, size + 1);
        const unsigned char *h = profile->data;
        if (profile->len == size && !memcmp(h + 36, "acsp", 4) &&
            ((size_t)h[0] << 24 | (size_t)h[1] << 16 | (size_t)h[2] << 8 | h[3]) == size)
            space = fz_new_icc_colorspace(ctx, FZ_COLORSPACE_NONE, 0, NULL, profile);
    }
    fz_always(ctx) {
        fz_drop_buffer(ctx, profile);
        fz_drop_stream(ctx, decoder);
        fz_drop_stream(ctx, raw);
    }
    fz_catch(ctx) {
        fz_rethrow(ctx);
    }
    return space;
}

static fz_colorspace *parse_dictionary(fz_context *ctx, char *doc, int *untagged) {
    static const char size_key[] = " /Int (AI12 Document Profile Size) ,";
    static const char encoding[] = "%_/Binary : /ASCII85Decode ,";
    static const char data_key[] = "%_; (AI12 Document Profile Data) ,";
    const int off = strstr(doc, "\n%_0 /Int (kAIParametersEmbedProfileKey) ,") != NULL;
    const int on = strstr(doc, "\n%_1 /Int (kAIParametersEmbedProfileKey) ,") != NULL;
    if (off && on)
        return NULL;
    char *key = strstr(doc, size_key);
    if (!key) {
        if (!strstr(doc, "Document Profile Data") && !strstr(doc, "Document Profile Size")) {
            *untagged = off - on;
        }
        return NULL;
    }
    char *digits = key;
    while (digits > doc && digits[-1] >= '0' && digits[-1] <= '9')
        --digits;
    if (digits - doc < 3 || memcmp(digits - 3, "\n%_", 3) || key - digits > 7 ||
        strstr(key + 1, size_key))
        return NULL;
    size_t size = 0;
    for (; digits < key; ++digits)
        size = size * 10 + (size_t)(*digits - '0');
    if (size < 132 || size > max_icc)
        return NULL;
    // The fields in this dictionary are unordered. Match only the ASCII85 block
    // terminated by the document-profile key, not another binary resource.
    char *data = strstr(doc, data_key);
    if (off || !data || strstr(data + 1, data_key))
        return NULL;
    char *p = NULL;
    for (char *entry = doc; (entry = strstr(entry, encoding)) != NULL && entry < data; ++entry) {
        if (entry > doc && entry[-1] == '\n')
            p = entry;
    }
    if (!p)
        return NULL;
    p += sizeof(encoding) - 1;
    // Illustrator prefixes every ASCII85 line with a single comment sign.
    char *out = p;
    char *start = out;
    while (*p) {
        p += strspn(p, "\r\n");
        if (*p != '%')
            break;
        ++p;
        size_t n = strcspn(p, "\r\n");
        if (!n || n > 1024)
            return NULL;
        memmove(out, p, n);
        out += n;
        p += n;
        if (out - start >= 2 && out[-2] == '~' && out[-1] == '>') {
            p += strspn(p, "\r\n");
            if (p != data)
                return NULL;
            return decode_icc(ctx, (unsigned char *)start, (size_t)(out - start), size);
        }
    }
    return NULL;
}

static fz_colorspace *read_dictionary(fz_context *ctx, fz_stream *input_stream,
                                      fz_stream **inflated, ZSTD_DCtx *decoder, char *plain,
                                      int *untagged) {
    static const char prefix[] = "%AI24_ZStandard_Data";
    static const char flate[] = "%AI12_CompressedData";
    size_t cursor = 0;
    size_t scanned = 0;
    size_t used = 0;
    size_t image_start = 0;
    size_t image_bytes = 0;
    int expect_end_image = 0;
    char *doc = NULL;
    size_t n = fz_available(ctx, input_stream, block_size);
    // CS exports prefix the editable stream with a separate ASCII thumbnail.
    if (n >= 13 && !memcmp(input_stream->rp, "%%BoundingBox", 13)) {
        input_stream->rp += n;
        n = fz_available(ctx, input_stream, block_size);
    }
    const int compressed =
        n >= sizeof(prefix) - 1 && !memcmp(input_stream->rp, prefix, sizeof(prefix) - 1);
    if (compressed) {
        input_stream->rp += sizeof(prefix) - 1;
    } else if (n >= sizeof(flate) - 1 && !memcmp(input_stream->rp, flate, sizeof(flate) - 1)) {
        input_stream->rp += sizeof(flate) - 1;
        *inflated = fz_open_flated(ctx, input_stream, 15);
        input_stream = *inflated;
    } else if (n < 4 || memcmp(input_stream->rp, "%!PS", 4)) {
        return NULL;
    }
    while (used < max_plain && (n = fz_available(ctx, input_stream, block_size)) != 0) {
        const size_t previous = used;
        ZSTD_inBuffer input = {input_stream->rp, n, 0};
        if (compressed) {
            ZSTD_outBuffer output = {plain, max_plain, used};
            const size_t before = input.pos;
            const size_t rc = ZSTD_decompressStream(decoder, &output, &input);
            if (ZSTD_isError(rc) || (input.pos == before && output.pos == used))
                return NULL;
            used = output.pos;
        } else {
            if (n > max_plain - used)
                return NULL;
            memcpy(plain + used, input.src, n);
            used += n;
            input.pos = n;
        }
        input_stream->rp += input.pos;
        // Classic Mac CR and CRLF occur even in recent compatibility exports.
        for (size_t i = previous; i < used; ++i)
            if (plain[i] == '\r') plain[i] = '\n';
        // Binary resources can contain NULs before the text dictionary.
        while (cursor < used) {
            char *line = plain + cursor;
            char *end = memchr(plain + scanned, '\n', used - scanned);
            if (!end) {
                scanned = used;
                break;
            }
            cursor = (size_t)(end - plain) + 1;
            scanned = cursor;
            size_t len = (size_t)(end - line);
            // Illustrator XI images can precede the document dictionary. Their
            // binary bytes are not lines of DSC, even if they contain our keys.
            if (image_start) {
                if (len >= 9 && !memcmp(end - 9, "%%EndData", 9)) {
                    char *begin = plain + image_start;
                    const int crlf = *begin == '\n';
                    if (crlf) ++begin; // CRLF, normalized above
                    const size_t span = (size_t)(end - 9 - begin);
                    // Some exports count the XI line with the document's EOL
                    // and omit one extra channel per RGB/CMYK pixel from the count.
                    const size_t channels = image_bytes - (crlf ? 4U : 3U);
                    const int rgb = channels % 3 == 0 && span == 3 + channels / 3 * 4;
                    const int cmyk = channels % 4 == 0 && span == 3 + channels / 4 * 5;
                    if (span < 3 || memcmp(begin, "XI\n", 3) ||
                        (span != image_bytes + 1 && !rgb && !cmyk))
                        return NULL;
                    image_start = 0;
                    expect_end_image = 1;
                }
                continue;
            }
            if (expect_end_image) {
                if (!len) continue;
                if (len != 2 || memcmp(line, "XH", 2)) return NULL;
                expect_end_image = 0;
                continue;
            }
            if (len >= 11 && !memcmp(line, "%%BeginData", 11)) {
                if (doc || len <= 13 || len > 21 || memcmp(line + 11, ": ", 2))
                    return NULL;
                image_bytes = 0;
                for (size_t k = 13; k < len; ++k) {
                    if (line[k] < '0' || line[k] > '9') return NULL;
                    image_bytes = image_bytes * 10 + (size_t)(line[k] - '0');
                }
                if (image_bytes < 4 || image_bytes > max_plain) return NULL;
                image_start = cursor;
                continue;
            }
            // A placed EPS, font or resource can contain a valid Illustrator
            // dictionary of its own. Stop at unknown nested content rather than
            // treating a dictionary found inside it as the outer document.
            if ((len >= 15 && !memcmp(line, "%%BeginDocument", 15)) ||
                (len >= 13 && !memcmp(line, "%%BeginBinary", 13)) ||
                (len >= 11 && !memcmp(line, "%%BeginFile", 11)) ||
                (len >= 15 && !memcmp(line, "%%BeginResource", 15)) ||
                (len >= 11 && !memcmp(line, "%%BeginFont", 11)) ||
                (len >= 14 && !memcmp(line, "%%BeginProcSet", 14)))
                return NULL;
            if (len == sizeof("%AI9_BeginDocumentData") - 1 &&
                !memcmp(line, "%AI9_BeginDocumentData", len)) {
                if (doc)
                    return NULL;
                doc = end + 1;
            } else if (doc && len == sizeof("%AI9_EndDocumentData") - 1 &&
                       !memcmp(line, "%AI9_EndDocumentData", len)) {
                while (doc < line && *doc == '\n') ++doc;
                if (line - doc < 13 || memchr(doc, 0, (size_t)(line - doc)) ||
                    strncmp(doc, "%_/Document :", 13))
                    return NULL;
                *line = 0;
                return parse_dictionary(ctx, doc, untagged);
            }
        }
    }
    return NULL;
}

fz_colorspace *vove_illustrator_profile(fz_context *ctx, pdf_obj *page, pdf_obj *private_dict,
                                        int *untagged) {
    *untagged = 0;
    const int version = pdf_to_int(ctx, pdf_dict_gets(ctx, private_dict, "RoundtripVersion"));
    struct ai_blocks *blocks = NULL;
    fz_stream *input = NULL;
    fz_stream *inflated = NULL;
    char *plain = NULL;
    fz_colorspace *space = NULL;
    ZSTD_DCtx *decoder = ZSTD_createDCtx();
    if (!decoder)
        return NULL;
    fz_var(blocks);
    fz_var(input);
    fz_var(inflated);
    fz_var(plain);
    fz_var(space);
    fz_try(ctx) {
        if (!ZSTD_isError(ZSTD_DCtx_setParameter(decoder, ZSTD_d_windowLogMax, 23))) {
            blocks = fz_malloc_struct(ctx, struct ai_blocks);
            blocks->dict = private_dict;
            pdf_obj *count = pdf_dict_gets(ctx, private_dict, "NumBlock");
            blocks->count = count ? pdf_to_int(ctx, count) : max_blocks;
            input = fz_new_stream(ctx, blocks, next_block, NULL);
            plain = fz_malloc(ctx, max_plain);
            space = read_dictionary(ctx, input, &inflated, decoder, plain, untagged);
        }
    }
    fz_always(ctx) {
        fz_free(ctx, plain);
        fz_drop_stream(ctx, inflated);
        fz_drop_stream(ctx, input);
        fz_free(ctx, blocks);
        ZSTD_freeDCtx(decoder);
    }
    fz_catch(ctx) {
        // Private data is optional. Its failure must not discard a valid PDF preview.
        fz_report_error(ctx);
    }
    if (*untagged < 0) {
        *untagged = 0;
        // Only use a single PDF default with the explicit legacy AI embedding flag.
        if (version >= 9 && version <= 11) {
            pdf_obj *resources = pdf_dict_get_inheritable(ctx, page, PDF_NAME(Resources));
            pdf_obj *spaces = pdf_dict_get(ctx, resources, PDF_NAME(ColorSpace));
            pdf_obj *rgb = pdf_dict_gets(ctx, spaces, "DefaultRGB");
            pdf_obj *cmyk = pdf_dict_gets(ctx, spaces, "DefaultCMYK");
            pdf_obj *cs = rgb ? rgb : cmyk;
            if ((rgb && cmyk) || !cs ||
                !pdf_name_eq(ctx, pdf_array_get(ctx, cs, 0), PDF_NAME(ICCBased)))
                return NULL;
            // pdf_load_colorspace can replace an invalid ICC with its Alternate.
            space = vove_pdf_icc(ctx, pdf_array_get(ctx, cs, 1));
            if (!space)
                return NULL;
            if (!fz_colorspace_is_icc(ctx, space) || fz_colorspace_is_device(ctx, space) ||
                fz_colorspace_type(ctx, space) != (rgb ? FZ_COLORSPACE_RGB : FZ_COLORSPACE_CMYK)) {
                fz_drop_colorspace(ctx, space);
                return NULL;
            }
        }
    }
    return space;
}
