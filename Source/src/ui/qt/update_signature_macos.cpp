#include "update_signature.hpp"
#include "../../platform/posix/cf_ref.hpp"

#include <Security/Security.h>

namespace vove::ui::updates {
namespace {

using platform::CFRef;

CFRef<CFDataRef> data_view(const QByteArray &bytes) noexcept {
    return CFRef<CFDataRef>(CFDataCreateWithBytesNoCopy(
        nullptr, reinterpret_cast<const UInt8 *>(bytes.constData()),
        static_cast<CFIndex>(bytes.size()), kCFAllocatorNull));
}

} // namespace

SignatureStatus verify_p256_sha256(const QByteArray &message, const QByteArray &public_key,
                                   const QByteArray &signature) noexcept {
    if (public_key.size() != 65 || public_key.front() != '\x04' || signature.size() != 64) {
        return SignatureStatus::invalid;
    }

    const void *keys[]{kSecAttrKeyType, kSecAttrKeyClass};
    const void *values[]{kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeyClassPublic};
    const CFRef<CFDictionaryRef> attributes(CFDictionaryCreate(
        nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    const auto encoded = data_view(public_key);
    const auto payload = data_view(message);
    const auto raw = data_view(signature);
    if (!attributes || !encoded || !payload || !raw) {
        return SignatureStatus::unsupported;
    }
    const CFRef<SecKeyRef> key(SecKeyCreateWithData(encoded.get(), attributes.get(), nullptr));
    if (!key) {
        return SignatureStatus::invalid;
    }
    // The manifest stores fixed-width r || s, not an X9.62 DER sequence.
    const auto algorithm = kSecKeyAlgorithmECDSASignatureMessageRFC4754SHA256;
    if (!SecKeyIsAlgorithmSupported(key.get(), kSecKeyOperationTypeVerify, algorithm)) {
        return SignatureStatus::unsupported;
    }
    return SecKeyVerifySignature(key.get(), algorithm, payload.get(), raw.get(), nullptr)
               ? SignatureStatus::verified
               : SignatureStatus::invalid;
}

} // namespace vove::ui::updates
