#include "crypto.h"
#include <stdio.h>

BOOL crypto_init(CRYPTO_CTX* ctx)
{
    ZeroMemory(ctx, sizeof(*ctx));

    if (!CryptAcquireContextA(&ctx->hProv,
        NULL,
        MS_ENH_RSA_AES_PROV_A,
        PROV_RSA_AES,
        CRYPT_VERIFYCONTEXT))
    {
        printf("CryptAcquireContext failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

void crypto_free(CRYPTO_CTX* ctx)
{
    if (ctx->hSessionKey) CryptDestroyKey(ctx->hSessionKey);
    if (ctx->hRsaKey)     CryptDestroyKey(ctx->hRsaKey);
    if (ctx->hProv)       CryptReleaseContext(ctx->hProv, 0);
    ZeroMemory(ctx, sizeof(*ctx));
}

// ---------- CLIENT ----------

BOOL crypto_client_gen_rsa(CRYPTO_CTX* ctx)
{
    if (!CryptGenKey(ctx->hProv,
        AT_KEYEXCHANGE,
        CRYPT_EXPORTABLE,
        &ctx->hRsaKey))
    {
        printf("CryptGenKey RSA failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

BOOL crypto_client_export_public(const CRYPTO_CTX* ctx, BYTE** blob, DWORD* blob_len)
{
    if (!CryptExportKey(ctx->hRsaKey, 0, PUBLICKEYBLOB, 0, NULL, blob_len))
    {
        printf("CryptExportKey(pub) size failed: %lu\n", GetLastError());
        return FALSE;
    }

    *blob = (BYTE*)LocalAlloc(LPTR, *blob_len);
    if (!*blob) return FALSE;

    if (!CryptExportKey(ctx->hRsaKey, 0, PUBLICKEYBLOB, 0, *blob, blob_len))
    {
        printf("CryptExportKey(pub) failed: %lu\n", GetLastError());
        LocalFree(*blob);
        *blob = NULL;
        return FALSE;
    }
    return TRUE;
}

BOOL crypto_client_import_session(CRYPTO_CTX* ctx, const BYTE* blob, DWORD blob_len)
{
    if (!CryptImportKey(ctx->hProv,
        blob,
        blob_len,
        ctx->hRsaKey, // נאסרטפנמגûגאוע RSA-ךכ‏קמל
        0,
        &ctx->hSessionKey))
    {
        printf("CryptImportKey(session) failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

// ---------- SERVER ----------

BOOL crypto_server_import_client_pub(CRYPTO_CTX* ctx, const BYTE* blob, DWORD blob_len)
{
    if (!CryptImportKey(ctx->hProv,
        blob,
        blob_len,
        0,
        0,
        &ctx->hRsaKey))
    {
        printf("CryptImportKey(client pub) failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

BOOL crypto_server_gen_session_key(CRYPTO_CTX* ctx)
{
    if (!CryptGenKey(ctx->hProv,
        CALG_AES_256,
        CRYPT_EXPORTABLE,
        &ctx->hSessionKey))
    {
        printf("CryptGenKey(AES) failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

BOOL crypto_server_export_session_encrypted(const CRYPTO_CTX* ctx, BYTE** blob, DWORD* blob_len)
{
    if (!CryptExportKey(ctx->hSessionKey,
        ctx->hRsaKey,
        SIMPLEBLOB,
        0,
        NULL,
        blob_len))
    {
        printf("CryptExportKey(session) size failed: %lu\n", GetLastError());
        return FALSE;
    }

    *blob = (BYTE*)LocalAlloc(LPTR, *blob_len);
    if (!*blob) return FALSE;

    if (!CryptExportKey(ctx->hSessionKey,
        ctx->hRsaKey,
        SIMPLEBLOB,
        0,
        *blob,
        blob_len))
    {
        printf("CryptExportKey(session) failed: %lu\n", GetLastError());
        LocalFree(*blob);
        *blob = NULL;
        return FALSE;
    }
    return TRUE;
}

// ---------- Symmetric ----------

BOOL crypto_encrypt(const CRYPTO_CTX* ctx, BYTE* buf, DWORD* len, DWORD buf_size)
{
    if (!CryptEncrypt(ctx->hSessionKey,
        0,
        TRUE,
        0,
        buf,
        len,
        buf_size))
    {
        printf("CryptEncrypt failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

BOOL crypto_decrypt(const CRYPTO_CTX* ctx, BYTE* buf, DWORD* len)
{
    if (!CryptDecrypt(ctx->hSessionKey,
        0,
        TRUE,
        0,
        buf,
        len))
    {
        printf("CryptDecrypt failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}
