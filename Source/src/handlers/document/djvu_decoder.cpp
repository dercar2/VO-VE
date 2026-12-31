#include "djvu_decoder.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include <ByteStream.h>
#include <DjVmDir.h>
#include <DjVuFile.h>
#include <DjVuImage.h>
#include <GBitmap.h>
#include <GPixmap.h>
#include <GRect.h>

namespace vove::handlers::document {
namespace {

using worker::ResultStatus;
using Bytes = std::vector<unsigned char>;
using View = std::span<const unsigned char>;
constexpr auto malformed = ResultStatus::malformed_source;
constexpr auto limit = ResultStatus::resource_limit;
constexpr auto unsupported = ResultStatus::unsupported;
constexpr std::size_t mib = 1024U * 1024U;

std::uint32_t be32(const unsigned char *p) {
    return (std::uint32_t{p[0]} << 24) | (std::uint32_t{p[1]} << 16) |
           (std::uint32_t{p[2]} << 8) | p[3];
}

bool tag(View bytes, std::string_view expected) {
    return bytes.size() >= expected.size() &&
           std::memcmp(bytes.data(), expected.data(), expected.size()) == 0;
}

// DIRM offsets name components of this handle, never filenames to open. Only
// materialize the selected page and its dictionary, not the surrounding book.
class PageReader {
  public:
    PageReader(std::FILE *input, std::uint64_t size) : input_(input), end_(size) {}

    Bytes load(std::uint32_t index, std::uint32_t &pages) {
        const auto header = read(0, 24);
        if (!tag(header, "AT&TFORM")) throw malformed;
        const auto end = std::uint64_t{be32(header.data() + 8)} + 12;
        if (end < 24 || end > end_) throw malformed;
        end_ = end;
        const View form = View{header}.subspan(12);
        if (tag(form, "DJVU")) {
            pages = 1;
            if (index != 0) throw malformed;
            append(read(4, end - 4), 0);
        } else if (tag(form, "DJVM")) {
            if (!tag(form.subspan(4), "DIRM")) throw unsupported;
            const auto length = be32(header.data() + 20);
            if (length < 3) throw malformed;
            if (length > 4 * mib) throw limit;
            const auto directory = read(24, length);
            if ((directory.front() & 0x80U) == 0) throw unsupported;
            dir_ = DJVU::DjVmDir::create();
            dir_->decode(DJVU::ByteStream::create_static(directory.data(), directory.size()));
            const int count = dir_->get_pages_num();
            if (count < 1 || index >= static_cast<unsigned>(count)) throw malformed;
            pages = static_cast<std::uint32_t>(count);
            first_component_ = 24U + length;
            append(component(dir_->page_to_file(static_cast<int>(index))), 0);
        } else {
            throw unsupported;
        }
        if (!info_) throw malformed;
        for (std::size_t i = 0; i < 4; ++i)
            page_[7 - i] = static_cast<unsigned char>((page_.size() - 8) >> (8 * i));
        return std::move(page_);
    }

  private:
    Bytes read(std::uint64_t offset, std::uint64_t count) {
        if (offset > end_ || count > end_ - offset) throw malformed;
        if (count > remaining_) throw limit;
        remaining_ -= count;
        Bytes result(static_cast<std::size_t>(count));
#ifdef _WIN32
        if (_fseeki64(input_, static_cast<__int64>(offset), SEEK_SET) != 0)
#else
        if (fseeko(input_, static_cast<off_t>(offset), SEEK_SET) != 0)
#endif
            throw ResultStatus::source_unavailable;
        if (std::fread(result.data(), 1, result.size(), input_) != result.size())
            throw ResultStatus::source_unavailable;
        return result;
    }

    Bytes component(const DJVU::GP<DJVU::DjVmDir::File> &file) {
        if (file && file->offset < 0) throw limit;
        if (!file || static_cast<unsigned>(file->offset) < first_component_ ||
            file->size < 12)
            throw malformed;
        return read(static_cast<unsigned>(file->offset), static_cast<unsigned>(file->size));
    }

    void include(View id, std::size_t depth) {
        if (!dir_) throw unsupported;
        if (depth >= stack_.size() || ++includes_ > 32 || id.size() > 1024) throw limit;
        while (!id.empty() && (id.back() == '\n' || id.back() == '\r' || !id.back()))
            id = id.first(id.size() - 1);
        if (id.empty() || std::ranges::find(id, 0) != id.end()) throw malformed;
        const std::string name(reinterpret_cast<const char *>(id.data()), id.size());
        const auto child = dir_->id_to_file(DJVU::GUTF8String(name.c_str()));
        if (!child || (!child->is_include() && !child->is_shared_anno())) throw malformed;
        for (std::size_t i = 0; i < depth; ++i)
            if (stack_[i] == child->offset) throw malformed;
        stack_[depth] = child->offset;
        append(component(child), depth + 1);
    }

    // Replace INCL records by their in-file DJVI chunks. Do not feed any
    // external references to the decoder or silently drop unsupported layers.
    void append(View form, std::size_t depth) {
        if (form.size() < 12 || !tag(form, "FORM") ||
            !tag(form.subspan(8), depth == 0 ? "DJVU" : "DJVI"))
            throw malformed;
        const auto size = be32(form.data() + 4);
        if (size < 4 || size > form.size() - 8) throw malformed;
        auto rest = form.subspan(12, size - 4);
        while (!rest.empty()) {
            if (rest.size() < 8) throw malformed;
            if (++chunks_ > 4096) throw limit;
            const auto length = be32(rest.data() + 4);
            if (length > rest.size() - 8) throw malformed;
            const auto payload = rest.subspan(8, length);
            if (tag(rest, "INCL")) {
                include(payload, depth);
            } else {
                if (tag(rest, "BG2k") || tag(rest, "FG2k")) throw unsupported;
                if (tag(rest, "INFO")) {
                    if (depth || info_ || length < 5) throw malformed;
                    const auto pixels = std::uint64_t{payload[0] * 256U + payload[1]} *
                                        (payload[2] * 256U + payload[3]);
                    if (!pixels) throw malformed;
                    if (pixels > 256U * mib) throw limit;
                    info_ = true;
                }
                if (page_.size() % 2) page_.push_back(0);
                page_.insert(page_.end(), rest.data(), rest.data() + 8 + length);
            }
            rest = rest.subspan(8 + length);
            if (length % 2 && !rest.empty()) rest = rest.subspan(1);
        }
    }

    std::FILE *input_;
    std::uint64_t end_;
    std::uint64_t remaining_{64 * mib};
    DJVU::GP<DJVU::DjVmDir> dir_;
    unsigned first_component_{};
    std::array<int, 8> stack_{};
    unsigned includes_{};
    unsigned chunks_{};
    bool info_{};
    Bytes page_{'F', 'O', 'R', 'M', 0, 0, 0, 0, 'D', 'J', 'V', 'U'};
};

void draw(DjvuPage &result, const Bytes &page, std::uint32_t edge) {
    const auto file = DJVU::DjVuFile::create(DJVU::ByteStream::create_static(page.data(), page.size()));
    file->start_decode();
    if (!file->is_decode_ok()) throw malformed;
    const auto image = DJVU::DjVuImage::create(file);
    const int width = image->get_width();
    const int height = image->get_height();
    if (width <= 0 || height <= 0) throw malformed;
    const auto longest = std::max(width, height);
    const auto target = std::min(longest, static_cast<int>(edge));
    const auto fit = [=](int value) { return std::max(1, (value * target + longest / 2) / longest); };
    const int w = fit(width);
    const int h = fit(height);
    const DJVU::GRect rect(0, 0, static_cast<unsigned>(w), static_cast<unsigned>(h));
    const auto color = image->get_pixmap(rect, rect, 2.2);
    DJVU::GP<DJVU::GBitmap> gray;
    if (!color) {
        if (!image->is_legal_bilevel()) throw malformed;
        gray = image->get_bitmap(rect, rect);
        if (!gray || gray->get_grays() < 2) throw malformed;
    }
    result.width = static_cast<unsigned>(w);
    result.height = static_cast<unsigned>(h);
    result.rgba.resize(static_cast<std::size_t>(w) * result.height * 4U);
    auto *dest = result.rgba.data();
    // DjVuLibre rows start at the bottom. Match ddjvu's grayscale rounding.
    for (int y = h - 1; y >= 0; --y) {
        const auto *pixels = color ? (*color)[y] : nullptr;
        const auto *mask = gray ? (*gray)[y] : nullptr;
        const int levels = gray ? gray->get_grays() - 1 : 0;
        for (int x = 0; x < w; ++x) {
            if (pixels) {
                *dest++ = std::byte{pixels[x].r};
                *dest++ = std::byte{pixels[x].g};
                *dest++ = std::byte{pixels[x].b};
            } else {
                const int ink = std::min<int>(mask[x], levels);
                const auto tone = static_cast<std::byte>(255 - (ink * 255 + levels / 2) / levels);
                *dest++ = tone;
                *dest++ = tone;
                *dest++ = tone;
            }
            *dest++ = std::byte{255};
        }
    }
}

} // namespace

DjvuPage render_djvu(std::FILE *input, std::uint64_t size, std::uint32_t index,
                     std::uint32_t edge) noexcept {
    DjvuPage result;
    try {
        if (!input || !edge || edge > worker::kMaximumThumbnailEdge) throw limit;
        const auto page = PageReader(input, size).load(index, result.pages);
        draw(result, page, edge);
        result.status = ResultStatus::success;
    } catch (ResultStatus status) {
        result.status = status;
    } catch (const std::bad_alloc &) {
        result.status = ResultStatus::memory_limit;
    } catch (const std::length_error &) {
        result.status = limit;
    } catch (const DJVU::GException &) {
        result.status = malformed;
    } catch (...) {
        result.status = ResultStatus::internal_error;
    }
    return result;
}

} // namespace vove::handlers::document
