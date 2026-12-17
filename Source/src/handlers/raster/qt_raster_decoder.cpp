#include "vove/handlers/raster/qt_raster_decoder.hpp"

#include "vove/color/color_transform.h"
#include "vove/handlers/raster/profile_fingerprint.hpp"

#include <QByteArray>
#include <QByteArrayView>
#include <QBuffer>
#include <QIODevice>
#include <QImageIOHandler>
#include <QImageReader>
#include <QList>
#include <QSize>
#include <QtEndian>
#include <QtTypes>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace vove::handlers::raster {
namespace {

[[nodiscard]] QtRasterDecodeErrorCode source_error_code(const NativeSourceError &error) noexcept {
    return error.code == NativeSourceErrorCode::disconnected
               ? QtRasterDecodeErrorCode::source_disconnected
               : QtRasterDecodeErrorCode::source_io_error;
}

constexpr qsizetype kMaximumErrorDetailCharacters = 256;

[[nodiscard]] QtRasterDecodeResult failure(const QtRasterDecodeErrorCode code,
                                           QString detail = {}) {
    QtRasterDecodeResult result;
    result.error = {.code = code, .detail = std::move(detail).left(kMaximumErrorDetailCharacters)};
    return result;
}

class NativeSourceDevice final : public QIODevice {
  public:
    explicit NativeSourceDevice(const NativeSource &source) : source_(source) {
        open(QIODevice::ReadOnly);
    }

    [[nodiscard]] bool isSequential() const override {
        return false;
    }

    [[nodiscard]] qint64 size() const override {
        constexpr auto maximum = static_cast<std::uint64_t>(std::numeric_limits<qint64>::max());
        return source_.size() <= maximum ? static_cast<qint64>(source_.size()) : -1;
    }

    bool seek(const qint64 position) override {
        if (position < 0 || static_cast<std::uint64_t>(position) > source_.size()) {
            return false;
        }
        return QIODevice::seek(position);
    }

    [[nodiscard]] const NativeSourceError &last_source_error() const noexcept {
        return last_source_error_;
    }

  protected:
    qint64 readData(char *data, const qint64 maximum_size) override {
        if (maximum_size <= 0) {
            return 0;
        }
        const auto current_position = pos();
        if (current_position < 0 || static_cast<std::uint64_t>(current_position) > source_.size()) {
            return -1;
        }

        const auto bounded_size = static_cast<std::size_t>(
            std::min<quint64>(static_cast<quint64>(maximum_size),
                              static_cast<quint64>(std::numeric_limits<std::size_t>::max())));
        const auto read_result = source_.read_at(
            static_cast<std::uint64_t>(current_position),
            std::span<std::byte>(reinterpret_cast<std::byte *>(data), bounded_size));
        if (!read_result.ok()) {
            last_source_error_ = read_result.error;
            return -1;
        }
        return static_cast<qint64>(read_result.bytes_read);
    }

    qint64 writeData(const char *, qint64) override {
        return -1;
    }

  private:
    const NativeSource &source_;
    NativeSourceError last_source_error_;
};

[[nodiscard]] bool valid_limits(const QtRasterDecodeLimits &limits) noexcept {
    if (limits.maximum_source_bytes == 0 || limits.maximum_source_pixels == 0 ||
        limits.maximum_source_bytes > kMaximumQtRasterSourceBytes ||
        limits.maximum_source_pixels > kMaximumQtRasterSourcePixels ||
        limits.maximum_output_edge == 0 ||
        limits.maximum_output_edge > kMaximumCanonicalRasterEdge ||
        limits.maximum_output_bytes == 0) {
        return false;
    }
    return limits.maximum_source_bytes <=
           static_cast<std::uint64_t>(std::numeric_limits<qint64>::max());
}

[[nodiscard]] QByteArray reader_format(const RasterFormat format) {
    switch (format) {
    case RasterFormat::Jpeg:
        return QByteArrayLiteral("jpeg");
    case RasterFormat::Png:
        return QByteArrayLiteral("png");
    case RasterFormat::Bmp:
        return QByteArrayLiteral("bmp");
    case RasterFormat::Gif:
        return QByteArrayLiteral("gif");
    case RasterFormat::Ico:
        return QByteArrayLiteral("ico");
    case RasterFormat::Tiff:
        return QByteArrayLiteral("tiff");
    case RasterFormat::Webp:
        return QByteArrayLiteral("webp");
    case RasterFormat::Unknown:
    case RasterFormat::Heif:
    case RasterFormat::Avif:
    case RasterFormat::Psd:
    case RasterFormat::Jpegxl:
        return {};
    }
    return {};
}

[[nodiscard]] bool format_available(const RasterFormat format) {
    const auto expected = reader_format(format);
    if (expected.isEmpty()) {
        return false;
    }
    const auto formats = QImageReader::supportedImageFormats();
    return std::any_of(formats.cbegin(), formats.cend(), [&expected](const QByteArray &candidate) {
        if (candidate.compare(expected, Qt::CaseInsensitive) == 0) {
            return true;
        }
        return expected == QByteArrayLiteral("jpeg") &&
               candidate.compare(QByteArrayLiteral("jpg"), Qt::CaseInsensitive) == 0;
    });
}

[[nodiscard]] bool detected_format_matches(const RasterFormat expected,
                                           const QByteArray &detected) {
    const auto canonical = reader_format(expected);
    if (canonical.isEmpty()) {
        return false;
    }
    if (detected.compare(canonical, Qt::CaseInsensitive) == 0) {
        return true;
    }
    return canonical == QByteArrayLiteral("jpeg") &&
           detected.compare(QByteArrayLiteral("jpg"), Qt::CaseInsensitive) == 0;
}

[[nodiscard]] QString color_model_name(const QColorSpace::ColorModel model) {
    switch (model) {
    case QColorSpace::ColorModel::Rgb:
        return QStringLiteral("RGB");
    case QColorSpace::ColorModel::Gray:
        return QStringLiteral("GRAY");
    case QColorSpace::ColorModel::Cmyk:
        return QStringLiteral("CMYK");
    case QColorSpace::ColorModel::Undefined:
        return QStringLiteral("COLOR");
    }
    return QStringLiteral("COLOR");
}

[[nodiscard]] QString transfer_name(const QColorSpace::TransferFunction transfer) {
    switch (transfer) {
    case QColorSpace::TransferFunction::Linear:
        return QStringLiteral("linear");
    case QColorSpace::TransferFunction::Gamma:
        return QStringLiteral("gamma");
    case QColorSpace::TransferFunction::SRgb:
        return QStringLiteral("sRGB");
    case QColorSpace::TransferFunction::ProPhotoRgb:
        return QStringLiteral("ProPhoto RGB");
    case QColorSpace::TransferFunction::Bt2020:
        return QStringLiteral("BT.2020");
    case QColorSpace::TransferFunction::St2084:
        return QStringLiteral("PQ/ST 2084");
    case QColorSpace::TransferFunction::Hlg:
        return QStringLiteral("HLG");
    case QColorSpace::TransferFunction::Custom:
        return QStringLiteral("ICC");
    }
    return QStringLiteral("ICC");
}

[[nodiscard]] QString color_summary(const QColorSpace &space, const bool gray = false) {
    auto description = space.description().trimmed();
    if (description.isEmpty()) {
        description = transfer_name(space.transferFunction());
    }
    description = description.simplified();
    for (auto &character : description) {
        if (!character.isPrint()) {
            character = QLatin1Char('?');
        }
    }
    const auto model = gray ? QColorSpace::ColorModel::Gray : space.colorModel();
    return QStringLiteral("%1: %2").arg(color_model_name(model), description.left(96));
}

[[nodiscard]] bool is_unsupported_hdr(const QColorSpace &space) noexcept {
    return space.transferFunction() == QColorSpace::TransferFunction::St2084 ||
           space.transferFunction() == QColorSpace::TransferFunction::Hlg;
}

[[nodiscard]] QSize canonical_size(const QSize &source_size, const std::uint32_t edge) {
    QSize result = source_size;
    const auto maximum_edge = static_cast<int>(edge);
    if (result.width() > maximum_edge || result.height() > maximum_edge) {
        result.scale(maximum_edge, maximum_edge, Qt::KeepAspectRatio);
    }
    return result;
}

enum class IccTag { unknown, absent, present };

struct ColorHeader {
    IccTag tag{IccTag::unknown};
    bool gray{};
    bool adobe_polarity{};
    std::optional<quint32> png_checksum{};
};

constexpr qint64 kHeaderLimit = 16 * 1024 * 1024;
constexpr int kHeaderBlock = 16 * 1024;

// Inspect only after reader.read(). Reuse the signature peek (or the entire memory
// view); sparse headers get a few buffered reads, never a round trip per marker.
class HeaderReader {
  public:
    HeaderReader(QIODevice &device, QByteArrayView prefix, bool check_polarity)
        : device_(device), window_(prefix),
          reads_left_(check_polarity ? kHeaderLimit / kHeaderBlock : 4) {}

    [[nodiscard]] qint64 size() const { return device_.size(); }

    // The returned view is valid until the next call.
    [[nodiscard]] QByteArrayView get(qint64 offset, qsizetype count) {
        if (offset < 0 || count <= 0 || count > kHeaderBlock || offset > size() - count)
            return {};
        if (offset < start_ || offset - start_ > window_.size() - count) {
            if (reads_left_ == 0 || !device_.seek(offset)) return {};
            --reads_left_;
            storage_ = device_.read(kHeaderBlock);
            window_ = storage_;
            start_ = offset;
            if (window_.size() < count) return {};
        }
        return window_.sliced(static_cast<qsizetype>(offset - start_), count);
    }

  private:
    QIODevice &device_;
    QByteArrayView window_;
    qint64 reads_left_;
    QByteArray storage_;
    qint64 start_{};
};

[[nodiscard]] ColorHeader jpeg_header(HeaderReader &input) {
    ColorHeader result;
    bool saw_adobe = false;
    qint64 pos = 2; // SOI checked by the signature probe.
    const auto limit = std::min(input.size(), kHeaderLimit);
    for (unsigned segments = 0; segments < 4096 && pos + 2 <= limit; ++segments) {
        auto marker = input.get(pos, 2);
        if (marker.isEmpty() || uchar(marker[0]) != 0xffU) return {};
        while (uchar(marker[1]) == 0xffU) {
            const auto count = std::min<qint64>(4096, limit - pos - 1);
            const auto fill = input.get(pos + 1, static_cast<qsizetype>(count));
            if (fill.isEmpty()) return {};
            const auto end = std::find_if(fill.begin(), fill.end(), [](char c) {
                return uchar(c) != 0xffU;
            });
            pos += end - fill.begin();
            if (pos + 2 > limit) return {};
            marker = input.get(pos, 2);
            if (marker.isEmpty()) return {};
        }
        const auto type = uchar(marker[1]);
        pos += 2;
        if (type == 0xdaU) {
            result.tag = IccTag::absent;
            return result;
        }
        if (type == 0 || type == 0xd8U || type == 0xd9U) return {};
        if (type == 1 || (type >= 0xd0U && type <= 0xd7U)) continue;
        const auto bytes = input.get(pos, 2);
        if (bytes.isEmpty()) return {};
        const auto length = qFromBigEndian<quint16>(bytes.data());
        if (length < 2 || pos + length > limit) return {};
        if (type == 0xe2U && length >= 14) {
            const auto app = input.get(pos + 2, std::min<int>(length - 2, 14));
            if (app.isEmpty()) return {};
            if (app.startsWith(QByteArrayView("ICC_PROFILE\0", 12))) {
                // Qt assembles the possibly multi-segment profile. Do not reread it.
                if (length <= 16 || app[12] == 0 || uchar(app[12]) > uchar(app[13])) return {};
                return {.tag = IccTag::present};
            }
        } else if (type == 0xeeU && length >= 14) {
            const auto app = input.get(pos + 2, 12);
            if (app.isEmpty()) return {};
            if (app.startsWith("Adobe")) {
                // Transform 1 is legitimate for YCbCr but not for CMYK approximation.
                result.adobe_polarity = !saw_adobe && (app[11] == 0 || app[11] == 2);
                saw_adobe = true;
            }
        } else if (type >= 0xc0U && type <= 0xcfU && type != 0xc4U && type != 0xc8U &&
                   type != 0xccU && length >= 8) {
            const auto components = input.get(pos + 7, 1);
            if (components.isEmpty()) return {};
            result.gray = components[0] == 1;
        }
        pos += length;
    }
    return {};
}

[[nodiscard]] ColorHeader png_header(HeaderReader &input) {
    const auto ihdr = input.get(8, 25);
    if (ihdr.isEmpty() || ihdr.sliced(4, 4) != "IHDR" ||
        qFromBigEndian<quint32>(ihdr.data()) != 13) return {};
    ColorHeader result{.gray = ihdr[17] == 0 || ihdr[17] == 4};
    qint64 pos = 33;
    bool srgb = false;
    for (unsigned chunks = 0; chunks < 4096 && pos + 8 <= kHeaderLimit; ++chunks) {
        const auto header = input.get(pos, 8);
        if (header.isEmpty()) return result;
        const qint64 length = qFromBigEndian<quint32>(header.data());
        const auto type = header.sliced(4);
        if (pos + length + 12 > input.size()) return result;
        if (type == "IDAT") {
            if (!result.png_checksum)
                result.tag = IccTag::absent;
            else if (!srgb)
                result.tag = IccTag::present;
            return result;
        }
        if (pos + length + 12 > kHeaderLimit) return result;
        if (type == "sRGB") srgb = true;
        if (type == "iCCP") {
            if (result.png_checksum || length < 10) return result;
            const auto trailer = input.get(pos + 8 + length - 4, 4);
            if (trailer.isEmpty()) return result;
            result.png_checksum = qFromBigEndian<quint32>(trailer.data());
        }
        pos += length + 12;
    }
    return result;
}

[[nodiscard]] ColorHeader tiff_header(HeaderReader &input) {
    const auto header = input.get(0, 8);
    if (header.isEmpty()) return {};
    const bool le = header[0] == 'I';
    const auto u16 = [le](const char *p) {
        return le ? qFromLittleEndian<quint16>(p) : qFromBigEndian<quint16>(p);
    };
    const auto u32 = [le](const char *p) {
        return le ? qFromLittleEndian<quint32>(p) : qFromBigEndian<quint32>(p);
    };
    if (u16(header.data() + 2) != 42) return {}; // Not a classic TIFF directory.
    const qint64 ifd = u32(header.data() + 4);
    const auto count = input.get(ifd, 2);
    if (ifd < 8 || count.isEmpty()) return {};
    const auto entries = input.get(ifd + 2, u16(count.data()) * 12);
    if (entries.isEmpty()) return {};
    ColorHeader result{.tag = IccTag::absent};
    for (qsizetype i = 0; i < entries.size(); i += 12) {
        const char *entry = entries.data() + i;
        if (u16(entry) == 262 && u16(entry + 2) == 3 && u32(entry + 4) == 1)
            result.gray = u16(entry + 8) <= 1; // PhotometricInterpretation
        if (u16(entry) == 34675) {
            const qint64 length = u32(entry + 4);
            if (result.tag != IccTag::absent || u16(entry + 2) != 7 || length < 128 ||
                length > kHeaderLimit || u32(entry + 8) > input.size() - length) return {};
            result.tag = IccTag::present;
        }
    }
    return result;
}

[[nodiscard]] ColorHeader color_header(HeaderReader &input, RasterFormat format) {
    switch (format) {
    case RasterFormat::Jpeg: return jpeg_header(input);
    case RasterFormat::Png: return png_header(input);
    case RasterFormat::Tiff: return tiff_header(input);
    case RasterFormat::Bmp: {
        const auto dib = input.get(14, 4);
        if (dib.isEmpty()) return {};
        if (qFromLittleEndian<quint32>(dib.data()) < 124) return {IccTag::absent};
        const auto type = input.get(14 + 56, 4);
        if (type.isEmpty() || type == "KNIL") return {}; // Never follow a linked profile.
        return {type == "DEBM" ? IccTag::present : IccTag::absent};
    }
    case RasterFormat::Webp: {
        const auto chunk = input.get(12, 9);
        if (chunk.isEmpty()) return {};
        if (!chunk.startsWith("VP8X") || !(chunk[8] & 0x20)) return {IccTag::absent};
        return {input.get(30, 4) == "ICCP" ? IccTag::present : IccTag::unknown};
    }
    default: return {};
    }
}

// Qt may reject iCCP but synthesize a space from gAMA/cHRM. Match the zlib
// trailer to the returned ICC bytes without inflating the profile again.
[[nodiscard]] quint32 adler32(QByteArrayView bytes) {
    quint32 a = 1, b = 0;
    while (!bytes.isEmpty()) {
        const auto block = bytes.first(std::min<qsizetype>(4096, bytes.size()));
        for (const char byte : block) {
            a += uchar(byte);
            b += a;
        }
        a %= 65521U;
        b %= 65521U;
        bytes = bytes.sliced(block.size());
    }
    return (b << 16U) | a;
}

[[nodiscard]] QtRasterDecodeResult
decode_qt_raster_device(QIODevice &device, QByteArrayView prefix, const RasterFormat format,
                        const QtRasterDecodeLimits &limits,
                        const NativeSourceDevice *const native_device) {
    if (!format_available(format)) {
        return failure(QtRasterDecodeErrorCode::decoder_unavailable,
                       QString::fromLatin1(reader_format(format)));
    }

    QImageReader reader(&device);
    reader.setFormat(reader_format(format));
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(limits.apply_orientation);
    if (!reader.canRead()) {
        if (native_device != nullptr && native_device->last_source_error()) {
            return failure(source_error_code(native_device->last_source_error()));
        }
        return failure(QtRasterDecodeErrorCode::malformed_input, reader.errorString());
    }
    if (!detected_format_matches(format, reader.format())) {
        return failure(QtRasterDecodeErrorCode::malformed_input,
                       QStringLiteral("signature/decoder format mismatch"));
    }

    const auto source_size = reader.size();
    if (!source_size.isValid() || source_size.isEmpty()) {
        return failure(QtRasterDecodeErrorCode::malformed_input, reader.errorString());
    }
    const auto source_width = static_cast<std::uint64_t>(source_size.width());
    const auto source_height = static_cast<std::uint64_t>(source_size.height());
    if (source_width > limits.maximum_source_pixels ||
        source_height > limits.maximum_source_pixels ||
        source_width > limits.maximum_source_pixels / source_height) {
        return failure(QtRasterDecodeErrorCode::dimension_limit_exceeded);
    }

    const auto requested_size = canonical_size(source_size, limits.maximum_output_edge);
    if (requested_size != source_size) {
        reader.setScaledSize(requested_size);
    }

    auto decoded = reader.read();
    if (decoded.isNull()) {
        if (native_device != nullptr && native_device->last_source_error()) {
            return failure(source_error_code(native_device->last_source_error()));
        }
        return failure(QtRasterDecodeErrorCode::decode_failed, reader.errorString());
    }

    const auto source_color_space = decoded.colorSpace();
    const auto unprofiled_cmyk =
        !source_color_space.isValid() && decoded.format() == QImage::Format_CMYK8888;
    if (source_color_space.isValid() && is_unsupported_hdr(source_color_space)) {
        return failure(QtRasterDecodeErrorCode::unsupported_color,
                       color_summary(source_color_space));
    }

    const QColorSpace output_color_space(QColorSpace::SRgb);
    const auto approximate_cmyk =
        unprofiled_cmyk && limits.fallback_cmyk_icc.empty() && format == RasterFormat::Jpeg;
    HeaderReader input(device, prefix, approximate_cmyk);
    const auto header = color_header(input, format);
    const bool gray_source = header.gray || decoded.format() == QImage::Format_Grayscale8 ||
                             decoded.format() == QImage::Format_Grayscale16;
    if (approximate_cmyk && (header.tag != IccTag::absent || !header.adobe_polarity)) {
        if (native_device != nullptr && native_device->last_source_error()) {
            return failure(source_error_code(native_device->last_source_error()));
        }
        return failure(QtRasterDecodeErrorCode::unsupported_color,
                       QStringLiteral("CMYK JPEG profile or channel polarity is unsupported"));
    }
    if (unprofiled_cmyk && limits.fallback_cmyk_icc.empty() && !approximate_cmyk) {
        return failure(QtRasterDecodeErrorCode::color_profile_required,
                       QStringLiteral("CMYK: profile not specified"));
    }
    const auto output_size = canonical_size(decoded.size(), limits.maximum_output_edge);
    if (decoded.size() != output_size) {
        decoded = decoded.scaled(output_size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    const auto assigned_default_cmyk = unprofiled_cmyk && !approximate_cmyk;
    const auto assumed_srgb = !source_color_space.isValid() && !unprofiled_cmyk;
    QString decoded_color_summary;
    if (approximate_cmyk) {
        // Qt converts normalized CMYK channels, including JPEG's Adobe/YCCK polarity.
        // No printing profile is invented; only the approximate output is tagged sRGB.
        decoded = decoded.convertToFormat(QImage::Format_RGBA8888);
        decoded.setColorSpace(output_color_space);
        decoded_color_summary =
            QStringLiteral("CMYK: ") + QString::fromLatin1(color::kUnprofiledCmykApproximation);
    } else if (assigned_default_cmyk) {
        const auto pixels =
            std::span<const std::byte>(reinterpret_cast<const std::byte *>(decoded.constBits()),
                                       static_cast<std::size_t>(decoded.sizeInBytes()));
        auto transformed = color::to_srgb_rgba8({
            .width = static_cast<std::uint32_t>(decoded.width()),
            .height = static_cast<std::uint32_t>(decoded.height()),
            .source_stride = static_cast<std::size_t>(decoded.bytesPerLine()),
            .source_format = color::PixelFormat::cmyk8,
            .source_pixels = pixels,
            .embedded_icc = {},
            .fallback_cmyk_icc = limits.fallback_cmyk_icc,
        });
        if (!transformed.ok()) {
            return failure(QtRasterDecodeErrorCode::unsupported_color,
                           QString::fromStdString(transformed.detail));
        }
        const QImage borrowed(
            reinterpret_cast<const uchar *>(transformed.rgba_pixels.data()),
            static_cast<int>(transformed.width), static_cast<int>(transformed.height),
            static_cast<qsizetype>(transformed.rgba_stride), QImage::Format_RGBA8888);
        decoded = borrowed.copy();
        decoded.setColorSpace(output_color_space);
        decoded_color_summary =
            QStringLiteral("CMYK: %1 (default)")
                .arg(QString::fromStdString(transformed.metadata.source_profile));
    } else if (assumed_srgb) {
        decoded.setColorSpace(output_color_space);
        decoded = decoded.convertToFormat(QImage::Format_RGBA8888);
        decoded_color_summary = gray_source ? QStringLiteral("GRAY: sRGB tone (assumed)")
                                            : QStringLiteral("RGB: sRGB (assumed)");
    } else {
        decoded = decoded.convertedToColorSpace(output_color_space, QImage::Format_RGBA8888);
        decoded_color_summary = color_summary(source_color_space, gray_source);
    }
    if (decoded.isNull() || decoded.format() != QImage::Format_RGBA8888) {
        return failure(QtRasterDecodeErrorCode::unsupported_color,
                       QStringLiteral("color conversion to sRGB failed"));
    }

    const auto output_bytes = static_cast<std::uint64_t>(decoded.sizeInBytes());
    if (decoded.width() <= 0 || decoded.height() <= 0 ||
        decoded.width() > static_cast<int>(limits.maximum_output_edge) ||
        decoded.height() > static_cast<int>(limits.maximum_output_edge) ||
        output_bytes > limits.maximum_output_bytes) {
        return failure(QtRasterDecodeErrorCode::output_limit_exceeded);
    }

    std::string fingerprint;
    if (assigned_default_cmyk) {
        fingerprint = profile_sha256(limits.fallback_cmyk_icc);
    } else if (header.tag == IccTag::present && source_color_space.isValid()) {
        const auto profile = source_color_space.iccProfile();
        if (static_cast<std::size_t>(profile.size()) <= color::kMaximumIccProfileBytes &&
            (!header.png_checksum || *header.png_checksum == adler32(profile))) {
            fingerprint = profile_sha256(std::as_bytes(std::span(profile)));
        }
    }
    const bool embedded = !assigned_default_cmyk && !fingerprint.empty();
    QtRasterDecodeResult result;
    result.image.rgba8 = std::move(decoded);
    result.image.metadata = {
        .format = format,
        .source_width = static_cast<std::uint32_t>(source_width),
        .source_height = static_cast<std::uint32_t>(source_height),
        .page_count = 1,
        .source_color_space = source_color_space,
        .output_color_space = output_color_space,
        .color_summary = std::move(decoded_color_summary),
        .source_profile_fingerprint = std::move(fingerprint),
        .assumed_srgb = assumed_srgb,
        .used_fallback_icc = assigned_default_cmyk,
        .approximate_cmyk = approximate_cmyk,
        .profile_unavailable = header.tag != IccTag::absent && !embedded,
        .used_embedded_icc = embedded,
    };
    return result;
}

} // namespace

QtRasterDecodeResult decode_qt_raster(const NativeSource &source,
                                      const QtRasterDecodeLimits &limits) {
    if (!valid_limits(limits)) {
        return failure(QtRasterDecodeErrorCode::invalid_limits);
    }
    if (source.size() > limits.maximum_source_bytes) {
        return failure(QtRasterDecodeErrorCode::source_limit_exceeded);
    }

    NativeSourceDevice device(source);
    const auto prefix_size = std::min<qint64>(device.size(), kMaxSignatureProbeBytes);
    const auto prefix = device.peek(prefix_size);
    if (prefix.size() != prefix_size) {
        return failure(source_error_code(device.last_source_error()));
    }

    const auto probe = probe_raster_signature(std::as_bytes(std::span(prefix)));
    if (probe.format == RasterFormat::Heif) {
        return failure(QtRasterDecodeErrorCode::unsupported_heif,
                       QStringLiteral("HEIF requires the isolated HEIF decoder"));
    }
    if (probe.format == RasterFormat::Avif) {
        return failure(QtRasterDecodeErrorCode::unsupported_format,
                       QStringLiteral("AVIF is not enabled"));
    }
    if (probe.status == ProbeStatus::Truncated) {
        return failure(QtRasterDecodeErrorCode::truncated_input);
    }
    if (probe.status == ProbeStatus::Malformed) {
        return failure(QtRasterDecodeErrorCode::malformed_input);
    }
    if (!probe.matched() || reader_format(probe.format).isEmpty()) {
        return failure(QtRasterDecodeErrorCode::unsupported_format);
    }

    return decode_qt_raster_device(device, prefix, probe.format, limits, &device);
}

QtRasterDecodeResult decode_qt_raster_bytes(const std::span<const std::byte> encoded,
                                            const QtRasterDecodeLimits &limits) {
    if (!valid_limits(limits)) {
        return failure(QtRasterDecodeErrorCode::invalid_limits);
    }
    if (encoded.empty() || encoded.size() > limits.maximum_source_bytes ||
        encoded.size() > static_cast<std::size_t>(std::numeric_limits<qsizetype>::max())) {
        return failure(QtRasterDecodeErrorCode::source_limit_exceeded);
    }
    const auto prefix = encoded.first(std::min(encoded.size(), kMaxSignatureProbeBytes));
    const auto probe = probe_raster_signature(prefix);
    if (probe.status == ProbeStatus::Truncated) {
        return failure(QtRasterDecodeErrorCode::truncated_input);
    }
    if (probe.status == ProbeStatus::Malformed) {
        return failure(QtRasterDecodeErrorCode::malformed_input);
    }
    if (!probe.matched() ||
        (probe.format != RasterFormat::Jpeg && probe.format != RasterFormat::Png &&
         probe.format != RasterFormat::Bmp)) {
        return failure(QtRasterDecodeErrorCode::unsupported_format);
    }
    auto bytes = QByteArray::fromRawData(reinterpret_cast<const char *>(encoded.data()),
                                         static_cast<qsizetype>(encoded.size()));
    QBuffer device(&bytes);
    if (!device.open(QIODevice::ReadOnly)) {
        return failure(QtRasterDecodeErrorCode::source_io_error);
    }
    return decode_qt_raster_device(device, bytes, probe.format, limits, nullptr);
}

} // namespace vove::handlers::raster
