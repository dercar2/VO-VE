#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

enum vove_mupdf_status {
    VOVE_MUPDF_SUCCESS = 0,
    VOVE_MUPDF_UNSUPPORTED,
    VOVE_MUPDF_MALFORMED,
    VOVE_MUPDF_RESOURCE_LIMIT,
    VOVE_MUPDF_PASSWORD_REQUIRED,
    VOVE_MUPDF_AUTHENTICATION_FAILED,
    VOVE_MUPDF_INTERNAL_ERROR,
    VOVE_MUPDF_MEMORY_LIMIT,
};

enum vove_mupdf_color_model {
    VOVE_MUPDF_COLOR_UNKNOWN = 0,
    VOVE_MUPDF_COLOR_GRAY,
    VOVE_MUPDF_COLOR_RGB,
    VOVE_MUPDF_COLOR_CMYK,
    VOVE_MUPDF_COLOR_LAB,
    VOVE_MUPDF_COLOR_MIXED,
};

enum vove_source_profile {
    VOVE_SOURCE_UNKNOWN, VOVE_SOURCE_ABSENT, VOVE_SOURCE_ICC, VOVE_SOURCE_OBJECTS, VOVE_SOURCE_DEFERRED
};
enum vove_output_profile {
    VOVE_OUTPUT_NONE, VOVE_OUTPUT_DOCUMENT, VOVE_OUTPUT_PAGE, VOVE_OUTPUT_NAMED, VOVE_OUTPUT_UNKNOWN
};

struct vove_mupdf_result {
    enum vove_mupdf_status status;
    enum vove_mupdf_color_model color_model;
    uint32_t width;
    uint32_t height;
    uint32_t page_index;
    uint32_t page_count;
    unsigned char *rgba8;
    size_t rgba8_bytes;
    char color_profile[97];
    enum vove_source_profile source_role;
    enum vove_output_profile output_role;
    char object_profiles[161];
    char vector_profiles[161];
    char image_profiles[161];
    unsigned int vector_paint;
    unsigned int image_paint;
    char intent_kind;
    int page_intent;
    char output_profile[97];
    char diagnostic[513];
};

struct vove_mupdf_request {
    uint64_t maximum_input_bytes;
    uint64_t memory_limit_bytes;
    uint32_t page_index;
    uint32_t canonical_edge;
    int catalog_preview;
};

void vove_mupdf_result_init(struct vove_mupdf_result *result);
void vove_mupdf_result_drop(struct vove_mupdf_result *result);

void vove_mupdf_render_pdf(FILE *source, const struct vove_mupdf_request *request,
                           const char *password_utf8, struct vove_mupdf_result *result);

void vove_mupdf_render_tiff_preview(const unsigned char *data, size_t size,
                                    const struct vove_mupdf_request *request,
                                    struct vove_mupdf_result *result);

#ifdef __cplusplus
}
#endif
