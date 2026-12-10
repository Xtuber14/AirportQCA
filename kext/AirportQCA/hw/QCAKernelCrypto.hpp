#ifndef QCA_KERNEL_CRYPTO_HPP
#define QCA_KERNEL_CRYPTO_HPP

#include "QCAWpa2.hpp"

namespace QCAKernelCrypto {

extern const QCAWpa2::Crypto provider;
void generateSNonce(uint8_t (&nonce)[32]);

} // namespace QCAKernelCrypto

#endif
