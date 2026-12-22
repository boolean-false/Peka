#ifndef PEKA_CRYPTO_H
#define PEKA_CRYPTO_H

#include <d2.h>

typedef struct { unsigned op,data,bytes,digest_or_key,signature; } d2_crypto_request;

static inline int d2_sha256(const void *data,unsigned bytes,void *digest) {
    d2_crypto_request req={1,(unsigned)(__UINTPTR_TYPE__)data,bytes,(unsigned)(__UINTPTR_TYPE__)digest,0};
    return d2_sys(D2_CRYPTO,(int)(__UINTPTR_TYPE__)&req);
}

/* Успех только при результате 1 */
static inline int d2_ed25519_verify(const void *key,const void *data,unsigned bytes,const void *sig) {
    d2_crypto_request req={2,(unsigned)(__UINTPTR_TYPE__)data,bytes,
                           (unsigned)(__UINTPTR_TYPE__)key,(unsigned)(__UINTPTR_TYPE__)sig};
    return d2_sys(D2_CRYPTO,(int)(__UINTPTR_TYPE__)&req);
}

#endif
