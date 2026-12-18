#pragma once

// Evidence from painted PDF objects only. The low four bits are process models;
// shifted bits distinguish a real input ICC from a device or calibrated space.
enum vove_pdf_paint {
    VOVE_COLOR_GRAY = 1U,
    VOVE_COLOR_RGB = 2U,
    VOVE_COLOR_CMYK = 4U,
    VOVE_COLOR_LAB = 8U,
    VOVE_COLOR_ICC_SHIFT = 4,
    VOVE_COLOR_CAL_GRAY = 0x100U,
    VOVE_COLOR_CAL_RGB = 0x200U,
    VOVE_COLOR_PROCESS_INK = 0x400U,
    VOVE_COLOR_SPOT = 0x800U
};
