#pragma once

#include <mupdf/fitz.h>
#include <mupdf/pdf.h>

// Returns an owned colorspace, or NULL. Only a complete, explicitly untagged
// document dictionary is evidence of absence; unreadable data is inconclusive.
fz_colorspace *vove_illustrator_profile(fz_context *ctx, pdf_obj *page, pdf_obj *private_dict,
                                        int *untagged);
fz_colorspace *vove_pdf_icc(fz_context *ctx, pdf_obj *profile);
