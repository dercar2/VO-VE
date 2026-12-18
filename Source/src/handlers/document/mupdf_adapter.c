#include "mupdf_adapter.h"
#include "illustrator_profile.h"
#include "vove/color/pdf_paint.h"

#include <mupdf/fitz.h>
#include <mupdf/pdf.h>

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
static int seek_file(FILE *source, int64_t offset, int origin) {
    return _fseeki64(source, offset, origin);
}

static int64_t tell_file(FILE *source) {
    return _ftelli64(source);
}
#else
static int seek_file(FILE *source, int64_t offset, int origin) {
    return fseek(source, (long)offset, origin);
}

static int64_t tell_file(FILE *source) {
    return (int64_t)ftell(source);
}
#endif

static void copy_text(char *destination, size_t capacity, const char *source) {
    size_t length;
    if (capacity == 0)
        return;
    if (source == NULL)
        source = "";
    length = strlen(source);
    if (length >= capacity)
        length = capacity - 1;
    for (size_t index = 0; index < length; ++index)
        destination[index] = source[index];
    destination[length] = '\0';
}

static void discard_message(void *user, const char *message) {
    (void)user;
    (void)message;
}

enum { VECTOR = 1, IMAGE = 2 };

enum { VOVE_PDF_AUDIT_MAX_NAMES = 8 };

struct vove_audit_name {
    char label[sizeof(((struct vove_mupdf_result *)0)->color_profile)];
    unsigned char digest[16];
    unsigned int usage;
};

struct vove_color_audit_device {
    fz_device super;
    fz_default_colorspaces *defaults;
    unsigned int color_spaces;
    unsigned int vector_paint;
    unsigned int image_paint;
    unsigned int mask_depth;
    fz_colorspace *document_profile;
    unsigned char document_digest[16];
    size_t name_count;
    int omitted_names;
    struct vove_audit_name names[VOVE_PDF_AUDIT_MAX_NAMES];
};

static void copy_profile_label(char *out, size_t capacity, const char *name) {
    size_t written = 0;
    size_t remaining = strlen(name);
    // MuPDF wraps the embedded ICC description as ICCBased(model,description).
    if (strncmp(name, "ICCBased(", 9) == 0 && name[remaining - 1U] == ')') {
        const char *separator = strchr(name + 9, ',');
        if (separator != NULL && separator[1] != ')') {
            remaining -= (size_t)(separator + 1 - name) + 1U;
            name = separator + 1;
        }
    }
    while (remaining != 0) {
        int rune;
        char bytes[FZ_UTFMAX];
        const size_t consumed = (size_t)fz_chartorunen(&rune, name, remaining);
        if (rune < 32 || (rune >= 127 && rune <= 159) || (rune >= 0x202A && rune <= 0x202E) ||
            (rune >= 0x2066 && rune <= 0x2069))
            rune = ' ';
        const size_t length = (size_t)fz_runetochar(bytes, rune);
        if (length >= capacity - written)
            break;
        memcpy(out + written, bytes, length);
        written += length;
        name += consumed;
        remaining -= consumed;
    }
    out[written] = '\0';
}

static void audit_icc(struct vove_color_audit_device *audit, unsigned int usage, const char *name,
                      const unsigned char digest[16]) {
    char label[sizeof(audit->names[0].label)];
    if (name == NULL || name[0] == '\0')
        return;
    for (size_t index = 0; index < audit->name_count; ++index) {
        if (memcmp(audit->names[index].digest, digest, sizeof(audit->names[index].digest)) == 0) {
            audit->names[index].usage |= usage;
            return;
        }
    }
    copy_profile_label(label, sizeof(label), name);
    if (audit->name_count == VOVE_PDF_AUDIT_MAX_NAMES) {
        audit->omitted_names |= (int)usage;
        return;
    }
    struct vove_audit_name *entry = &audit->names[audit->name_count++];
    entry->usage = usage;
    copy_text(entry->label, sizeof(entry->label), label);
    memcpy(entry->digest, digest, sizeof(entry->digest));
}

static void format_object_profiles(char *out, size_t capacity, int usage,
                                   const struct vove_color_audit_device *audit) {
    int omitted = usage == 0 ? audit->omitted_names : (usage == audit->omitted_names);
    int added = 0;
    size_t length = 0;
    for (size_t index = 0; index < audit->name_count; ++index) {
        if (usage && audit->names[index].usage != (unsigned int)usage)
            continue;
        const char *name = audit->names[index].label;
        const size_t name_length = strlen(name);
        const size_t tail = index + 1U < audit->name_count || omitted ? sizeof(", ...") : 1U;
        if (length + 2U + name_length + tail > capacity) {
            omitted = 1;
            continue;
        }
        length += (size_t)snprintf(out + length, capacity - length, "%s%s", added ? ", " : "", name);
        added = 1;
    }
    if (omitted)
        copy_text(out + length, capacity - length, added ? ", ..." : "...");
}

static void audit_colorspace(fz_context *ctx, fz_device *device, fz_colorspace *space, unsigned int usage) {
    struct vove_color_audit_device *audit = (struct vove_color_audit_device *)device;
    if (audit->mask_depth)
        return;
    space = fz_base_colorspace(ctx, space);
    if (space == NULL)
        return;
    if (audit->defaults && fz_colorspace_is_device(ctx, space)) {
        fz_colorspace *input = NULL;
        if (space == fz_device_cmyk(ctx))
            input = fz_default_cmyk(ctx, audit->defaults);
        else if (space == fz_device_rgb(ctx))
            input = fz_default_rgb(ctx, audit->defaults);
        else if (space == fz_device_gray(ctx))
            input = fz_default_gray(ctx, audit->defaults);
        // MuPDF may inject the very same OutputIntent when no Default* is set.
        if (input && input != fz_default_output_intent(ctx, audit->defaults))
            space = input;
    }
    unsigned int *paint = usage == VECTOR ? &audit->vector_paint : &audit->image_paint;
    unsigned int model;
    switch (fz_colorspace_type(ctx, space)) {
    case FZ_COLORSPACE_GRAY:
        model = VOVE_COLOR_GRAY;
        break;
    case FZ_COLORSPACE_RGB:
    case FZ_COLORSPACE_BGR:
        model = VOVE_COLOR_RGB;
        break;
    case FZ_COLORSPACE_CMYK:
        model = VOVE_COLOR_CMYK;
        break;
    case FZ_COLORSPACE_LAB:
        model = VOVE_COLOR_LAB;
        break;
    case FZ_COLORSPACE_SEPARATION:
        // A CMYK alternate is not evidence that process inks were painted.
        if (fz_colorspace_device_n_has_cmyk(ctx, space)) {
            audit->color_spaces |= VOVE_COLOR_CMYK;
            *paint |= VOVE_COLOR_PROCESS_INK;
        }
        if (!fz_colorspace_device_n_has_only_cmyk(ctx, space)) {
            for (int i = 0; i < fz_colorspace_n(ctx, space); ++i) {
                const char *ink = fz_colorspace_colorant(ctx, space, i);
                if (ink && strcmp(ink, "None") && strcmp(ink, "All") && strcmp(ink, "Cyan") &&
                    strcmp(ink, "Magenta") && strcmp(ink, "Yellow") && strcmp(ink, "Black")) {
                    *paint |= VOVE_COLOR_SPOT;
                    break;
                }
            }
        }
        return;
    case FZ_COLORSPACE_NONE:
    case FZ_COLORSPACE_INDEXED:
    default:
        return;
    }
    audit->color_spaces |= model;
    if (fz_colorspace_is_icc(ctx, space) && !fz_colorspace_is_device(ctx, space)) {
        const char *icc_name = fz_colorspace_name(ctx, space);
        if (icc_name && (strcmp(icc_name, "CalRGB") == 0 || strcmp(icc_name, "CalGray") == 0)) {
            *paint |= model == VOVE_COLOR_GRAY ? VOVE_COLOR_CAL_GRAY : VOVE_COLOR_CAL_RGB;
            return;
        }
        *paint |= model << VOVE_COLOR_ICC_SHIFT;
        unsigned char digest[16];
        fz_colorspace_digest(ctx, space, digest);
        if (audit->document_profile == NULL || memcmp(audit->document_digest, digest, sizeof(digest)) != 0)
            audit_icc(audit, usage, icc_name, digest);
    } else {
        *paint |= model;
    }
}

static void audit_fill_path(fz_context *ctx, fz_device *device, const fz_path *path, int even_odd,
                            fz_matrix matrix, fz_colorspace *space, const float *color, float alpha,
                            fz_color_params params) {
    (void)path;
    (void)even_odd;
    (void)matrix;
    (void)color;
    (void)alpha;
    (void)params;
    audit_colorspace(ctx, device, space, VECTOR);
}

static void audit_stroke_path(fz_context *ctx, fz_device *device, const fz_path *path,
                              const fz_stroke_state *stroke, fz_matrix matrix, fz_colorspace *space,
                              const float *color, float alpha, fz_color_params params) {
    (void)path;
    (void)stroke;
    (void)matrix;
    (void)color;
    (void)alpha;
    (void)params;
    audit_colorspace(ctx, device, space, VECTOR);
}

static void audit_fill_text(fz_context *ctx, fz_device *device, const fz_text *text,
                            fz_matrix matrix, fz_colorspace *space, const float *color, float alpha,
                            fz_color_params params) {
    (void)text;
    (void)matrix;
    (void)color;
    (void)alpha;
    (void)params;
    audit_colorspace(ctx, device, space, VECTOR);
}

static void audit_stroke_text(fz_context *ctx, fz_device *device, const fz_text *text,
                              const fz_stroke_state *stroke, fz_matrix matrix, fz_colorspace *space,
                              const float *color, float alpha, fz_color_params params) {
    (void)text;
    (void)stroke;
    (void)matrix;
    (void)color;
    (void)alpha;
    (void)params;
    audit_colorspace(ctx, device, space, VECTOR);
}

static void audit_fill_shade(fz_context *ctx, fz_device *device, fz_shade *shade, fz_matrix matrix,
                             float alpha, fz_color_params params) {
    (void)matrix;
    (void)alpha;
    (void)params;
    audit_colorspace(ctx, device, shade != NULL ? shade->colorspace : NULL, VECTOR);
}

static void audit_fill_image(fz_context *ctx, fz_device *device, fz_image *image, fz_matrix matrix,
                             float alpha, fz_color_params params) {
    (void)matrix;
    (void)alpha;
    (void)params;
    audit_colorspace(ctx, device, image != NULL ? image->colorspace : NULL, IMAGE);
}

static void audit_fill_image_mask(fz_context *ctx, fz_device *device, fz_image *image,
                                  fz_matrix matrix, fz_colorspace *space, const float *color,
                                  float alpha, fz_color_params params) {
    (void)image;
    (void)matrix;
    (void)color;
    (void)alpha;
    (void)params;
    audit_colorspace(ctx, device, space, IMAGE);
}

// Follow page and Form XObject defaults, but never count the blending space
// of a transparency group or the mask itself as a painted source.
static void audit_defaults(fz_context *ctx, fz_device *device, fz_default_colorspaces *defaults) {
    struct vove_color_audit_device *audit = (struct vove_color_audit_device *)device;
    fz_default_colorspaces *old = audit->defaults;
    audit->defaults = fz_keep_default_colorspaces(ctx, defaults);
    fz_drop_default_colorspaces(ctx, old);
}

static void audit_begin_mask(fz_context *ctx, fz_device *device, fz_rect area, int luminosity,
                             fz_colorspace *space, const float *background, fz_color_params params) {
    (void)ctx;
    (void)area;
    (void)luminosity;
    (void)space;
    (void)background;
    (void)params;
    ++((struct vove_color_audit_device *)device)->mask_depth;
}

static void audit_end_mask(fz_context *ctx, fz_device *device, fz_function *fn) {
    (void)ctx;
    (void)fn;
    struct vove_color_audit_device *audit = (struct vove_color_audit_device *)device;
    if (audit->mask_depth)
        --audit->mask_depth;
}

static void audit_drop(fz_context *ctx, fz_device *device) {
    struct vove_color_audit_device *audit = (struct vove_color_audit_device *)device;
    fz_drop_default_colorspaces(ctx, audit->defaults);
}

static struct vove_color_audit_device *new_color_audit_device(fz_context *ctx) {
    struct vove_color_audit_device *audit = (struct vove_color_audit_device *)fz_new_device_of_size(
        ctx, (int)sizeof(struct vove_color_audit_device));
    audit->super.fill_path = audit_fill_path;
    audit->super.stroke_path = audit_stroke_path;
    audit->super.fill_text = audit_fill_text;
    audit->super.stroke_text = audit_stroke_text;
    audit->super.fill_shade = audit_fill_shade;
    audit->super.fill_image = audit_fill_image;
    audit->super.fill_image_mask = audit_fill_image_mask;
    audit->super.begin_mask = audit_begin_mask;
    audit->super.end_mask = audit_end_mask;
    audit->super.set_default_colorspaces = audit_defaults;
    audit->super.drop_device = audit_drop;
    return audit;
}

static enum vove_mupdf_color_model audited_color_model(unsigned int spaces) {
    const unsigned int gray = (unsigned int)VOVE_COLOR_GRAY;
    if ((spaces & ~gray) != 0)
        spaces &= ~gray;
    if (spaces == 0)
        return VOVE_MUPDF_COLOR_UNKNOWN;
    if ((spaces & (spaces - 1U)) != 0)
        return VOVE_MUPDF_COLOR_MIXED;
    if ((spaces & VOVE_COLOR_GRAY) != 0)
        return VOVE_MUPDF_COLOR_GRAY;
    if ((spaces & VOVE_COLOR_RGB) != 0)
        return VOVE_MUPDF_COLOR_RGB;
    if ((spaces & VOVE_COLOR_CMYK) != 0)
        return VOVE_MUPDF_COLOR_CMYK;
    if ((spaces & VOVE_COLOR_LAB) != 0)
        return VOVE_MUPDF_COLOR_LAB;
    return VOVE_MUPDF_COLOR_UNKNOWN;
}

static enum vove_mupdf_color_model color_model(fz_context *ctx, fz_colorspace *space) {
    if (space == NULL)
        return VOVE_MUPDF_COLOR_UNKNOWN;
    switch (fz_colorspace_type(ctx, space)) {
    case FZ_COLORSPACE_GRAY:
        return VOVE_MUPDF_COLOR_GRAY;
    case FZ_COLORSPACE_RGB:
    case FZ_COLORSPACE_BGR:
        return VOVE_MUPDF_COLOR_RGB;
    case FZ_COLORSPACE_CMYK:
    case FZ_COLORSPACE_SEPARATION:
        return VOVE_MUPDF_COLOR_CMYK;
    case FZ_COLORSPACE_LAB:
        return VOVE_MUPDF_COLOR_LAB;
    case FZ_COLORSPACE_NONE:
    case FZ_COLORSPACE_INDEXED:
        return VOVE_MUPDF_COLOR_UNKNOWN;
    }
    return VOVE_MUPDF_COLOR_UNKNOWN;
}

static int allocation_failure_message(int code, const char *message) {
    if (code != FZ_ERROR_SYSTEM || message == NULL)
        return 0;
    return strncmp(message, "malloc (", 8) == 0 || strncmp(message, "malloc array (", 14) == 0 ||
           strncmp(message, "realloc (", 9) == 0 || strncmp(message, "realloc array (", 15) == 0 ||
           strncmp(message, "calloc (", 8) == 0 ||
           strstr(message, "hash table resize failed; out of memory (") == message;
}

static enum vove_mupdf_status caught_status(int code, int system_errno, const char *message) {
    if (allocation_failure_message(code, message)) {
        /* MuPDF also reports checked allocation-size overflow as FZ_ERROR_SYSTEM. */
        return strstr(message, "(overflow)") != NULL ? VOVE_MUPDF_RESOURCE_LIMIT
                                                     : VOVE_MUPDF_MEMORY_LIMIT;
    }
    if (code == FZ_ERROR_SYSTEM && system_errno == ENOMEM)
        return VOVE_MUPDF_MEMORY_LIMIT;
    switch (code) {
    case FZ_ERROR_FORMAT:
    case FZ_ERROR_SYNTAX:
    case FZ_ERROR_ARGUMENT:
        return VOVE_MUPDF_MALFORMED;
    case FZ_ERROR_LIMIT:
        return VOVE_MUPDF_RESOURCE_LIMIT;
    case FZ_ERROR_UNSUPPORTED:
        return VOVE_MUPDF_UNSUPPORTED;
    default:
        return VOVE_MUPDF_INTERNAL_ERROR;
    }
}

void vove_mupdf_result_init(struct vove_mupdf_result *result) {
    if (result == NULL)
        return;
    *result = (struct vove_mupdf_result){0};
    result->status = VOVE_MUPDF_INTERNAL_ERROR;
}

void vove_mupdf_result_drop(struct vove_mupdf_result *result) {
    if (result == NULL)
        return;
    free(result->rgba8);
    vove_mupdf_result_init(result);
}

static int init_render(const void *source, const struct vove_mupdf_request *request,
                       struct vove_mupdf_result *result) {
    if (result == NULL)
        return 0;
    vove_mupdf_result_init(result);
    if (source == NULL || request == NULL || request->maximum_input_bytes == 0 ||
        request->memory_limit_bytes == 0 || request->canonical_edge == 0 ||
        request->canonical_edge > 4096) {
        copy_text(result->diagnostic, sizeof(result->diagnostic), "invalid document limits");
        return 0;
    }
    return 1;
}

static fz_context *new_render_context(const struct vove_mupdf_request *request,
                                      struct vove_mupdf_result *result) {
    /* The process limit also covers pixmaps, fonts and allocator overhead. Giving the
       MuPDF store the entire budget makes a healthy document fail at the OS limit. */
    const size_t store_limit = (size_t)(request->memory_limit_bytes / 2U);
    fz_context *ctx = fz_new_context(NULL, NULL, store_limit);
    if (ctx == NULL) {
        result->status = VOVE_MUPDF_MEMORY_LIMIT;
        copy_text(result->diagnostic, sizeof(result->diagnostic), "MuPDF context is unavailable");
        return NULL;
    }
    fz_set_error_callback(ctx, discard_message, NULL);
    fz_set_warning_callback(ctx, discard_message, NULL);
    return ctx;
}

static void render_error(fz_context *ctx, struct vove_mupdf_result *result) {
    const int code = fz_caught(ctx);
    const int system_errno = code == FZ_ERROR_SYSTEM ? fz_caught_errno(ctx) : 0;
    vove_mupdf_result_drop(result);
    copy_text(result->diagnostic, sizeof(result->diagnostic), fz_caught_message(ctx));
    result->status = caught_status(code, system_errno, result->diagnostic);
    fz_ignore_error(ctx);
}

fz_colorspace *vove_pdf_icc(fz_context *ctx, pdf_obj *profile) {
    const int limit = 4 * 1024 * 1024;
    if (!pdf_is_stream(ctx, profile) || pdf_dict_get_int64(ctx, profile, PDF_NAME(Length)) > limit)
        return NULL;
    fz_stream *stream = pdf_open_stream(ctx, profile);
    fz_buffer *buffer = NULL;
    fz_colorspace *space = NULL;
    fz_var(buffer);
    fz_var(space);
    fz_try(ctx) {
        unsigned char h[132];
        if (fz_read(ctx, stream, h, sizeof(h)) == sizeof(h) && !memcmp(h + 36, "acsp", 4)) {
            const size_t size = (size_t)h[0] << 24 | (size_t)h[1] << 16 | (size_t)h[2] << 8 | h[3];
            if (size >= sizeof(h) && size <= (size_t)limit) {
                buffer = fz_new_buffer(ctx, size);
                memcpy(buffer->data, h, sizeof(h));
                buffer->len = sizeof(h) + fz_read(ctx, stream, buffer->data + sizeof(h), size - sizeof(h));
                if (buffer->len == size && fz_read_byte(ctx, stream) == EOF)
                    space = fz_new_icc_colorspace(ctx, FZ_COLORSPACE_NONE, 0, NULL, buffer);
            }
        }
    }
    fz_always(ctx) {
        fz_drop_stream(ctx, stream);
        fz_drop_buffer(ctx, buffer);
    }
    fz_catch(ctx) {
        fz_rethrow(ctx);
    }
    return space;
}

static void audit_output(fz_context *ctx, pdf_document *pdf, pdf_obj *page,
                         struct vove_mupdf_result *result) {
    pdf_obj *intents = pdf_dict_get(ctx, page, PDF_NAME(OutputIntents));
    result->output_role = VOVE_OUTPUT_UNKNOWN;
    if (intents && !pdf_is_array(ctx, intents))
        return;
    const int page_intent = pdf_array_len(ctx, intents) > 0;
    result->page_intent = page_intent;
    if (!page_intent)
        intents = pdf_dict_getp(ctx, pdf_trailer(ctx, pdf), "Root/OutputIntents");
    const int count = pdf_array_len(ctx, intents);
    if (count > 16 || (intents && !pdf_is_array(ctx, intents)))
        return;
    if (count == 0) {
        result->output_role = VOVE_OUTPUT_NONE;
        return;
    }
    pdf_obj *profile = NULL;
    char intent_kind = '-';
    for (int i = 0; i < count; ++i) {
        pdf_obj *intent = pdf_array_get(ctx, intents, i);
        if (!pdf_is_dict(ctx, intent))
            return;
        const char *subtype = pdf_to_name(ctx, pdf_dict_get(ctx, intent, PDF_NAME(S)));
        const char kind = !strcmp(subtype, "GTS_PDFX") ? 'X' : !strcmp(subtype, "GTS_PDFA1") ? 'A' : '-';
        intent_kind = i && intent_kind != kind ? '-' : kind;
        if (pdf_dict_gets(ctx, intent, "DestOutputProfileRef"))
            return; // No external profile resolution, even for a known condition.
        pdf_obj *candidate = pdf_dict_get(ctx, intent, PDF_NAME(DestOutputProfile));
        if (!candidate) {
            if (count != 1)
                return;
            const char *id = pdf_to_text_string(ctx, pdf_dict_gets(ctx, intent, "OutputConditionIdentifier"));
            if (id && *id && strcmp(id, "Custom") != 0) {
                copy_profile_label(result->output_profile, sizeof(result->output_profile), id);
                result->output_role = VOVE_OUTPUT_NAMED;
                result->intent_kind = intent_kind;
            }
            return;
        }
        if (profile && pdf_objcmp(ctx, profile, candidate) != 0)
            return;
        profile = candidate;
    }
    // Output evidence is never a substitute for an input profile or the page's color model.
    fz_colorspace *target = vove_pdf_icc(ctx, profile);
    if (target && fz_colorspace_is_icc(ctx, target) && !fz_colorspace_is_device(ctx, target)) {
        const char *name = fz_colorspace_name(ctx, target);
        copy_profile_label(result->output_profile, sizeof(result->output_profile),
                           name && *name ? name : "ICC");
        result->output_role = page_intent ? VOVE_OUTPUT_PAGE : VOVE_OUTPUT_DOCUMENT;
        result->intent_kind = intent_kind;
    }
    fz_drop_colorspace(ctx, target);
}

static void audit_document(fz_context *ctx, pdf_document *pdf, const struct vove_mupdf_request *request,
                           struct vove_color_audit_device *audit, struct vove_mupdf_result *result) {
    pdf_obj *page = pdf_lookup_page_obj(ctx, pdf, (int)request->page_index);
    pdf_obj *first = request->page_index ? pdf_lookup_page_obj(ctx, pdf, 0) : page;
    pdf_obj *dict = pdf_dict_getp(ctx, first, "PieceInfo/Illustrator/Private");
    // AIPDFPrivateData is an editable copy, not the input color of the printable PDF.
    const int native_ai = dict && !pdf_dict_gets(ctx, dict, "AIPDFPrivateData1");
    if (native_ai && request->catalog_preview) {
        result->source_role = VOVE_SOURCE_DEFERRED;
        return;
    }
    fz_try(ctx) {
        audit_output(ctx, pdf, page, result);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        result->output_role = VOVE_OUTPUT_UNKNOWN;
    }
    if (!native_ai) {
        result->source_role = VOVE_SOURCE_OBJECTS;
        return;
    }
    int untagged = 0;
    audit->document_profile = vove_illustrator_profile(ctx, first, dict, &untagged);
    if (untagged)
        result->source_role = VOVE_SOURCE_ABSENT;
}

void vove_mupdf_render_pdf(FILE *source, const struct vove_mupdf_request *request,
                           const char *password_utf8, struct vove_mupdf_result *result) {
    fz_document *document = NULL;
    fz_page *page = NULL;
    fz_pixmap *pixmap = NULL;
    fz_stream *stream = NULL;
    struct vove_color_audit_device *audit = NULL;
    unsigned char *rgba8 = NULL;
    size_t rgba8_bytes = 0;

    if (!init_render(source, request, result))
        return;
    fz_context *ctx = new_render_context(request, result);
    if (ctx == NULL)
        return;
    fz_var(document);
    fz_var(page);
    fz_var(pixmap);
    fz_var(stream);
    fz_var(audit);
    fz_var(rgba8);
    fz_var(rgba8_bytes);
    fz_try(ctx) {
        int64_t source_length;
        int page_count;
        int needs_password;
        fz_rect bounds;
        float scale;
        fz_matrix transform;
        int width;
        int height;
        int components;
        int alpha;
        int stride;
        unsigned char *samples;
        size_t row_bytes;
        size_t row;

        if (seek_file(source, 0, SEEK_END) != 0)
            fz_throw(ctx, FZ_ERROR_SYSTEM, "document size is unavailable");
        source_length = tell_file(source);
        if (source_length < 0 || (uint64_t)source_length > request->maximum_input_bytes) {
            result->status = VOVE_MUPDF_RESOURCE_LIMIT;
            copy_text(result->diagnostic, sizeof(result->diagnostic),
                      "document exceeds the input limit");
        } else if (seek_file(source, 0, SEEK_SET) != 0)
            fz_throw(ctx, FZ_ERROR_SYSTEM, "document rewind failed");
        else {
            stream = fz_open_file_ptr_no_close(ctx, source);
            document = (fz_document *)pdf_open_document_with_stream(ctx, stream);
            needs_password = fz_needs_password(ctx, document);
            if (needs_password && (password_utf8 == NULL || password_utf8[0] == '\0')) {
                result->status = VOVE_MUPDF_PASSWORD_REQUIRED;
                copy_text(result->diagnostic, sizeof(result->diagnostic), "password required");
            } else if (needs_password && !fz_authenticate_password(ctx, document, password_utf8)) {
                result->status = VOVE_MUPDF_AUTHENTICATION_FAILED;
                copy_text(result->diagnostic, sizeof(result->diagnostic), "password rejected");
            } else {
                page_count = fz_count_pages(ctx, document);
                if (page_count <= 0 || page_count > 1000000 ||
                    request->page_index >= (uint32_t)page_count)
                    fz_throw(ctx, FZ_ERROR_LIMIT, "document page count is outside limits");
                page = fz_load_page(ctx, document, (int)request->page_index);
                audit = new_color_audit_device(ctx);
                fz_try(ctx) {
                    audit_document(ctx, (pdf_document *)document, request, audit, result);
                }
                fz_catch(ctx) {
                    fz_report_error(ctx);
                    result->source_role = VOVE_SOURCE_UNKNOWN;
                }
                if (audit->document_profile &&
                    (!fz_colorspace_is_icc(ctx, audit->document_profile) ||
                     fz_colorspace_is_device(ctx, audit->document_profile))) {
                    fz_drop_colorspace(ctx, audit->document_profile);
                    audit->document_profile = NULL;
                }
                if (audit->document_profile)
                    fz_colorspace_digest(ctx, audit->document_profile, audit->document_digest);
                fz_run_page(ctx, page, &audit->super, fz_identity, NULL);
                fz_close_device(ctx, &audit->super);
                bounds = fz_bound_page(ctx, page);
                if (!isfinite(bounds.x0) || !isfinite(bounds.y0) || !isfinite(bounds.x1) ||
                    !isfinite(bounds.y1) || bounds.x1 <= bounds.x0 || bounds.y1 <= bounds.y0)
                    fz_throw(ctx, FZ_ERROR_FORMAT, "document page bounds are invalid");
                scale = (float)(request->canonical_edge > 1 ? request->canonical_edge - 1 : 1) /
                        fmaxf(bounds.x1 - bounds.x0, bounds.y1 - bounds.y0);
                if (!isfinite(scale) || scale <= 0)
                    fz_throw(ctx, FZ_ERROR_FORMAT, "document page scale is invalid");
                transform = fz_scale(scale, scale);
                pixmap = fz_new_pixmap_from_page(ctx, page, transform, fz_device_rgb(ctx), 0);
                width = fz_pixmap_width(ctx, pixmap);
                height = fz_pixmap_height(ctx, pixmap);
                components = fz_pixmap_components(ctx, pixmap);
                alpha = fz_pixmap_alpha(ctx, pixmap);
                stride = fz_pixmap_stride(ctx, pixmap);
                if (width <= 0 || height <= 0 || width > (int)request->canonical_edge ||
                    height > (int)request->canonical_edge || components < 3 || stride <= 0)
                    fz_throw(ctx, FZ_ERROR_LIMIT, "rendered page exceeds pixel limits");
                row_bytes = (size_t)width * 4U;
                if ((size_t)height > SIZE_MAX / row_bytes)
                    fz_throw(ctx, FZ_ERROR_LIMIT, "rendered page byte count overflows");
                rgba8_bytes = row_bytes * (size_t)height;
                rgba8 = (unsigned char *)malloc(rgba8_bytes);
                if (rgba8 == NULL) {
                    errno = ENOMEM;
                    fz_throw(ctx, FZ_ERROR_SYSTEM, "rendered page allocation failed");
                }
                samples = fz_pixmap_samples(ctx, pixmap);
                for (row = 0; row < (size_t)height; ++row) {
                    const unsigned char *input = samples + row * (size_t)stride;
                    unsigned char *output = rgba8 + row * row_bytes;
                    int column;
                    for (column = 0; column < width; ++column) {
                        output[column * 4 + 0] = input[column * components + 0];
                        output[column * 4 + 1] = input[column * components + 1];
                        output[column * 4 + 2] = input[column * components + 2];
                        output[column * 4 + 3] =
                            alpha ? input[column * components + components - 1] : 255;
                    }
                }

                result->color_model = audit->document_profile != NULL
                                          ? color_model(ctx, audit->document_profile)
                                          : audited_color_model(audit->color_spaces);
                if (audit->document_profile) {
                    const char *name = fz_colorspace_name(ctx, audit->document_profile);
                    copy_profile_label(result->color_profile, sizeof(result->color_profile),
                                       name && *name ? name : "ICC");
                    result->source_role = VOVE_SOURCE_ICC;
                }
                const int pdf_page = result->source_role == VOVE_SOURCE_OBJECTS;
                format_object_profiles(result->object_profiles, sizeof(result->object_profiles),
                                       pdf_page ? VECTOR | IMAGE : 0, audit);
                if (pdf_page) {
                    result->vector_paint = audit->vector_paint;
                    result->image_paint = audit->image_paint;
                    format_object_profiles(result->vector_profiles, sizeof(result->vector_profiles), VECTOR, audit);
                    format_object_profiles(result->image_profiles, sizeof(result->image_profiles), IMAGE, audit);
                }
                result->status = VOVE_MUPDF_SUCCESS;
                result->width = (uint32_t)width;
                result->height = (uint32_t)height;
                result->page_index = request->page_index;
                result->page_count = (uint32_t)page_count;
                result->rgba8 = rgba8;
                result->rgba8_bytes = rgba8_bytes;
                rgba8 = NULL;
                rgba8_bytes = 0;
            }
        }
    }
    fz_always(ctx) {
        fz_drop_pixmap(ctx, pixmap);
        fz_drop_page(ctx, page);
        fz_drop_colorspace(ctx, audit ? audit->document_profile : NULL);
        fz_drop_device(ctx, audit != NULL ? &audit->super : NULL);
        fz_drop_document(ctx, document);
        fz_drop_stream(ctx, stream);
    }
    fz_catch(ctx) {
        free(rgba8);
        render_error(ctx, result);
    }
    fz_drop_context(ctx);
}

static uint32_t tiff_field(const unsigned char *src, unsigned bytes, int little) {
    uint32_t value = 0;
    for (unsigned i = 0; i < bytes; ++i)
        value = (value << 8) | src[little ? bytes - 1 - i : i];
    return value;
}

/* Restrict the first directory before MuPDF normalizes unsupported bit depths
   or accepts incomplete subsampled YCbCr strips. No second read of the source. */
static enum vove_mupdf_status tiff_layout(const unsigned char *data, size_t size,
                                         uint64_t memory_limit, unsigned dimensions[2]) {
    const int little = data[0] == 'I';
    const size_t offset = tiff_field(data + 4, 4, little);
    if (offset < 8 || offset > size - 6)
        return VOVE_MUPDF_MALFORMED;
    const unsigned count = tiff_field(data + offset, 2, little);
    if (count > (size - offset - 6) / 12)
        return VOVE_MUPDF_MALFORMED;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *tag = data + offset + 2 + i * 12;
        const unsigned id = tiff_field(tag, 2, little);
        const unsigned n = tiff_field(tag + 4, 4, little);
        const unsigned type = tiff_field(tag + 2, 2, little);
        if (id == 256 || id == 257) {
            if (n != 1 || (type != 3 && type != 4) || dimensions[id - 256] != 0)
                return VOVE_MUPDF_MALFORMED;
            const unsigned length = tiff_field(tag + 8, type == 3 ? 2 : 4, little);
            if (!length || length > 4096)
                return VOVE_MUPDF_RESOURCE_LIMIT;
            dimensions[id - 256] = length;
            continue;
        }
        if (id >= 322 && id <= 325)
            return VOVE_MUPDF_UNSUPPORTED; /* tiled images need separate scratch buffers */
        if (id != 258 && id != 262 && id != 277)
            continue;
        if (type != 3 || !n || n > (id == 258 ? 5U : 1U))
            return VOVE_MUPDF_UNSUPPORTED;
        const size_t pos = n <= 2 ? (size_t)(tag + 8 - data) : tiff_field(tag + 8, 4, little);
        if (pos > size || 2U * n > size - pos)
            return VOVE_MUPDF_MALFORMED;
        const unsigned value = tiff_field(data + pos, 2, little);
        if (id == 262 && value != 0 && value != 1 && value != 2 && value != 3 && value != 5)
            return VOVE_MUPDF_UNSUPPORTED;
        if (id == 277 && (!value || value > 5))
            return VOVE_MUPDF_UNSUPPORTED;
        if (id == 258) {
            if (value != 1 && value != 2 && value != 4 && value != 8 && value != 16)
                return VOVE_MUPDF_UNSUPPORTED;
            for (unsigned channel = 1; channel < n; ++channel)
                if (tiff_field(data + pos + 2U * channel, 2, little) != value)
                    return VOVE_MUPDF_UNSUPPORTED;
        }
    }
    const uint64_t pixels = (uint64_t)dimensions[0] * dimensions[1];
    if (!pixels) return VOVE_MUPDF_MALFORMED;
    if (pixels > 16000000) return VOVE_MUPDF_RESOURCE_LIMIT;
    /* Budget before MuPDF allocates strip tables: source samples, scratch, pixmap,
       conversion and RGBA output (never enlarged). The worker also has a process limit. */
    if (size + 36 * pixels + 8ULL * 1024 * 1024 > memory_limit)
        return VOVE_MUPDF_MEMORY_LIMIT;
    return VOVE_MUPDF_SUCCESS;
}

static void tiff_warning(void *user, const char *message) {
    /* MuPDF can return a partially filled pixmap for a short TIFF strip. */
    struct vove_mupdf_result *result = user;
    copy_text(result->diagnostic, sizeof(result->diagnostic), message);
}

void vove_mupdf_render_tiff_preview(const unsigned char *data, size_t size,
                                    const struct vove_mupdf_request *request,
                                    struct vove_mupdf_result *result) {
    fz_buffer *buffer = NULL;
    fz_image *image = NULL;
    fz_pixmap *pixmap = NULL;
    fz_device *device = NULL;

    if (!init_render(data, request, result))
        return;
    if (size > 8U * 1024U * 1024U || size > request->maximum_input_bytes ||
        request->page_index != 0) {
        result->status = VOVE_MUPDF_RESOURCE_LIMIT;
        copy_text(result->diagnostic, sizeof(result->diagnostic), "TIFF preview exceeds limits");
        return;
    }
    if (size < 8 || (memcmp(data, "II*\0", 4) != 0 && memcmp(data, "MM\0*", 4) != 0)) {
        result->status = VOVE_MUPDF_MALFORMED;
        copy_text(result->diagnostic, sizeof(result->diagnostic), "invalid TIFF preview header");
        return;
    }
    unsigned dimensions[2] = {0, 0};
    const enum vove_mupdf_status layout =
        tiff_layout(data, size, request->memory_limit_bytes, dimensions);
    if (layout != VOVE_MUPDF_SUCCESS) {
        result->status = layout;
        copy_text(result->diagnostic, sizeof(result->diagnostic),
                  layout == VOVE_MUPDF_MEMORY_LIMIT ? "TIFF preview exceeds memory limit" :
                  layout == VOVE_MUPDF_RESOURCE_LIMIT ? "TIFF preview exceeds pixel limits" :
                  "invalid or unsupported TIFF preview layout");
        return;
    }

    fz_context *ctx = new_render_context(request, result);
    if (ctx == NULL)
        return;
    fz_set_warning_callback(ctx, tiff_warning, result);
    fz_var(buffer);
    fz_var(image);
    fz_var(pixmap);
    fz_var(device);
    fz_try(ctx) {
        /* TIFF pixels are decoded lazily by fz_fill_image, after these metadata checks. */
        buffer = fz_new_buffer_from_shared_data(ctx, data, size);
        image = fz_new_image_from_buffer(ctx, buffer);
        if (result->diagnostic[0] != '\0')
            fz_throw(ctx, FZ_ERROR_FORMAT, "%s", result->diagnostic);
        if (image->w != (int)dimensions[0] || image->h != (int)dimensions[1])
            fz_throw(ctx, FZ_ERROR_FORMAT, "inconsistent TIFF preview dimensions");
        if (image->colorspace == NULL)
            fz_throw(ctx, FZ_ERROR_UNSUPPORTED, "TIFF preview has no color space");

        const int longest = fz_maxi(image->w, image->h);
        const int edge = fz_mini(longest, (int)request->canonical_edge);
        const int width = fz_maxi(1, (image->w * edge + longest / 2) / longest);
        const int height = fz_maxi(1, (image->h * edge + longest / 2) / longest);
        const size_t bytes = (size_t)width * (size_t)height * 4U;

        /* The pixmap borrows the final RGBA buffer; white is opaque in all four channels. */
        result->rgba8 = (unsigned char *)malloc(bytes);
        if (result->rgba8 == NULL) {
            errno = ENOMEM;
            fz_throw(ctx, FZ_ERROR_SYSTEM, "TIFF preview allocation failed");
        }
        memset(result->rgba8, 255, bytes);
        pixmap = fz_new_pixmap_with_data(ctx, fz_device_rgb(ctx), width, height, NULL, 1,
                                         width * 4, result->rgba8);
        device = fz_new_draw_device(ctx, fz_identity, pixmap);
        fz_fill_image(ctx, device, image, fz_scale((float)width, (float)height), 1.0f,
                      fz_default_color_params);
        fz_close_device(ctx, device);
        if (result->diagnostic[0] != '\0')
            fz_throw(ctx, FZ_ERROR_FORMAT, "%s", result->diagnostic);
        result->width = (uint32_t)width;
        result->height = (uint32_t)height;
        result->page_count = 1;
        result->rgba8_bytes = bytes;
        result->status = VOVE_MUPDF_SUCCESS;
    }
    fz_always(ctx) {
        fz_drop_device(ctx, device);
        fz_drop_pixmap(ctx, pixmap);
        fz_drop_image(ctx, image);
        fz_drop_buffer(ctx, buffer);
    }
    fz_catch(ctx) {
        render_error(ctx, result);
    }
    fz_drop_context(ctx);
}
