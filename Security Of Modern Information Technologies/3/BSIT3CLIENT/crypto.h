#ifndef CRYPTO_H
#define CRYPTO_H

#include <windows.h>
#include <wincrypt.h>

typedef struct _CRYPTO_CTX {
    HCRYPTPROV hProv;
    HCRYPTKEY  hRsaKey;      // у клиента: пара RSA; у сервера: публичный клиента
    HCRYPTKEY  hSessionKey;  // общий сеансовый ключ AES
} CRYPTO_CTX;

BOOL crypto_init(CRYPTO_CTX* ctx);
void crypto_free(CRYPTO_CTX* ctx);

// CLIENT
BOOL crypto_client_gen_rsa(CRYPTO_CTX* ctx);
BOOL crypto_client_export_public(const CRYPTO_CTX* ctx, BYTE** blob, DWORD* blob_len);
BOOL crypto_client_import_session(CRYPTO_CTX* ctx, const BYTE* blob, DWORD blob_len);

// SERVER
BOOL crypto_server_import_client_pub(CRYPTO_CTX* ctx, const BYTE* blob, DWORD blob_len);
BOOL crypto_server_gen_session_key(CRYPTO_CTX* ctx);
BOOL crypto_server_export_session_encrypted(const CRYPTO_CTX* ctx, BYTE** blob, DWORD* blob_len);

// Symmetric encryption/decryption with session key
BOOL crypto_encrypt(const CRYPTO_CTX* ctx, BYTE* buf, DWORD* len, DWORD buf_size);
BOOL crypto_decrypt(const CRYPTO_CTX* ctx, BYTE* buf, DWORD* len);

#endif
