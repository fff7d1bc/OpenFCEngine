#ifndef FC_POSIX_DIGEST_H
#define FC_POSIX_DIGEST_H

/* The menu loader, asset identities and texture cache all use SHA-256.
   The host provides the implementation. Always release a started digest. */
#include <stdint.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
typedef CC_SHA256_CTX fc_digest;
static inline int fc_digest_begin(fc_digest *d){
    return CC_SHA256_Init(d);
}
static inline int fc_digest_write(fc_digest *d,const void *bytes,unsigned size){
    return CC_SHA256_Update(d,bytes,size);
}
static inline int fc_digest_finish(fc_digest *d,uint8_t out[32]){
    return CC_SHA256_Final(out,d);
}
#else
#include <openssl/evp.h>
typedef EVP_MD_CTX *fc_digest;
static inline int fc_digest_begin(fc_digest *d){
    *d=EVP_MD_CTX_new();
    if(*d && EVP_DigestInit_ex(*d,EVP_sha256(),NULL))return 1;
    EVP_MD_CTX_free(*d);
    return 0;
}
static inline int fc_digest_write(fc_digest *d,const void *bytes,unsigned size){
    return EVP_DigestUpdate(*d,bytes,size);
}
static inline int fc_digest_finish(fc_digest *d,uint8_t out[32]){
    int ok=EVP_DigestFinal_ex(*d,out,NULL);
    EVP_MD_CTX_free(*d);
    return ok;
}
#endif
#endif
