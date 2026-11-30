#include "QCAKernelCrypto.hpp"
#include "QCARfc3394Unwrap.hpp"

#include <libkern/crypto/sha1.h>
#include <sys/random.h>

namespace QCAKernelCrypto {
namespace {

bool hmacSha1(void *, const uint8_t *key, size_t keyLength, const uint8_t *bytes,
              size_t length, uint8_t *digest)
{
    // The WPA2 PRF uses a 32-byte PMK. EAPOL MICs use its 16-byte KCK.
    if (!key || (keyLength != 16 && keyLength != 32) || !bytes || !digest)
        return false;

    uint8_t pad[64] = {};
    uint8_t inner[SHA1_RESULTLEN] = {};
    SHA1_CTX context = {};
    memcpy(pad, key, keyLength);
    for (auto &byte : pad) byte ^= 0x36;

    SHA1Init(&context);
    SHA1Update(&context, pad, sizeof(pad));
    SHA1Update(&context, bytes, length);
    SHA1Final(inner, &context);
    for (auto &byte : pad) byte ^= 0x36 ^ 0x5c;

    SHA1Init(&context);
    SHA1Update(&context, pad, sizeof(pad));
    SHA1Update(&context, inner, sizeof(inner));
    SHA1Final(digest, &context);

    QCAWpa2::wipe(reinterpret_cast<uint8_t *>(&context), sizeof(context));
    QCAWpa2::wipe(pad, sizeof(pad));
    QCAWpa2::wipe(inner, sizeof(inner));
    return true;
}

bool unwrapAes128(void *, const uint8_t *key, const uint8_t *wrapped, size_t length,
                   uint8_t *plaintext, size_t plaintextLength)
{
    // The WPA2 parser limits wrapped EAPOL key data to 512 bytes.
    if (!key || !wrapped || !plaintext || length < 24 || length > 512 ||
        length % 8 || plaintextLength != length - 8)
        return false;
    return QCARfc3394Unwrap::unwrapAes128(key, wrapped, length, plaintext, plaintextLength);
}

} // namespace

const QCAWpa2::Crypto provider = {nullptr, hmacSha1, unwrapAes128};

void generateSNonce(uint8_t (&nonce)[32])
{
    read_random(nonce, sizeof(nonce));
}

} // namespace QCAKernelCrypto
