// Inside JPEGDecoder::decode. MuPDF's bundled libjpeg requires client_data.
jpeg_decompress_struct cinfo{};
djvu_error_mgr errors{};
jpeg_cust_mem_data memory{};
auto alloc = [](j_common_ptr, size_t bytes) -> void * { return std::malloc(bytes); };
auto release = [](j_common_ptr, void *p, size_t) { std::free(p); };
cinfo.client_data = jpeg_cust_mem_init(&memory, nullptr, nullptr, nullptr, nullptr,
                                       alloc, release, alloc, release, nullptr);
cinfo.err = jpeg_std_error(&errors.pub);
errors.pub.error_exit = djvu_error_exit;
errors.pub.emit_message = [](j_common_ptr ctx, int level) {
    // In particular, never accept a synthetic end marker for a short stream.
    if (level < 0) djvu_error_exit(ctx);
};
struct Cleanup {
    jpeg_decompress_struct *decoder;
    ~Cleanup() { jpeg_destroy_decompress(decoder); }
} cleanup{&cinfo};
// Keep mutable decoder state outside the frame that handles longjmp.
[&] {
    if (setjmp(errors.setjmp_buffer)) {
        if (errors.pub.msg_code == JERR_OUT_OF_MEMORY) throw std::bad_alloc{};
        G_THROW("DjVu: invalid JPEG layer");
    }
    jpeg_create_decompress(&cinfo);
    Impl::jpeg_byte_stream_src(&cinfo, bs);
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK ||
        (cinfo.num_components != 1 && cinfo.num_components != 3))
        G_THROW("DjVu: unsupported JPEG layer");
    if (static_cast<unsigned long long>(cinfo.image_width) * cinfo.image_height > 64000000ULL)
        throw std::length_error("DjVu: JPEG layer too large");
    cinfo.out_color_space = JCS_RGB;
    if (!jpeg_start_decompress(&cinfo) || cinfo.output_components != 3)
        G_THROW("DjVu: JPEG layer decoding failed");
    pix.init(cinfo.output_height, cinfo.output_width);
    auto row = (*cinfo.mem->alloc_sarray)(reinterpret_cast<j_common_ptr>(&cinfo),
                                         JPOOL_IMAGE, cinfo.output_width * 3, 1);
    while (cinfo.output_scanline < cinfo.output_height) {
        auto *dst = pix[cinfo.output_height - cinfo.output_scanline - 1];
        if (jpeg_read_scanlines(&cinfo, row, 1) != 1) G_THROW("DjVu: incomplete JPEG row");
        for (unsigned x = 0; x < cinfo.output_width; ++x) {
            dst[x].r = row[0][3 * x];
            dst[x].g = row[0][3 * x + 1];
            dst[x].b = row[0][3 * x + 2];
        }
    }
    if (!jpeg_finish_decompress(&cinfo)) G_THROW("DjVu: incomplete JPEG layer");
}();
