#define _CRT_SECURE_NO_WARNINGS
#define ERROR_FUNCTION 1
#define PORT "1234"

#pragma comment(lib, "rpcrt4.lib")

#include <iostream>
#include "FileManagerRPC_h.h"
#include <Windows.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace std;

HANDLE hToken = NULL;              // токен для имперсонации
char UserName[128] = { 0 };

// ==== RPC alloc/free ====
void* __RPC_USER MIDL_user_allocate(size_t size) {
    return malloc(size);
}
void __RPC_USER MIDL_user_free(void* p) {
    free(p);
}

void Exit_User() {
    cout << "User " << UserName << " has finished the session!" << endl;
    memset(UserName, 0, sizeof(UserName));
}


long Get_Size_File(handle_t hBinding, unsigned char* Path) {
    if (!ImpersonateLoggedOnUser(hToken)) {
        Exit_User();
        return 0;
    }

    ifstream File((const char*)Path, ios::binary);
    if (File.is_open()) {
        File.seekg(0, ios::end);
        long Size = (long)File.tellg();
        File.close();

        cout << "The file " << Path << " has a size of " << Size << endl;
        RevertToSelf();
        return Size;
    }
    else {
        cout << "Access error when getting file size " << Path << " by " << UserName << endl;
        RevertToSelf();
        return 0;
    }
}

int Upload_File(handle_t hBinding, unsigned char* Path, unsigned char* Arr, long Size) {
    if (!ImpersonateLoggedOnUser(hToken)) {
        Exit_User();
        return 0;
    }

    ofstream File((const char*)Path, ios::binary);
    if (File.is_open()) {
        File.write((char*)Arr, (streamsize)Size);
        File.close();
        cout << "The file " << Path << " has been uploaded successfully by " << UserName << "!" << endl;
        RevertToSelf();
        return 1;
    }
    else {
        cout << "Access error when uploading file " << Path << " by " << UserName << endl;
        RevertToSelf();
        return 0;
    }
}

int Download_File(handle_t hBinding, unsigned char* Path, unsigned char* Arr, long Size) {
    if (!ImpersonateLoggedOnUser(hToken)) {
        Exit_User();
        return 0;
    }

    ifstream File((const char*)Path, ios::binary);
    if (File.is_open()) {
        File.read((char*)Arr, (streamsize)Size);
        File.close();
        cout << "The file " << Path << " has been copied successfully by " << UserName << "!" << endl;
        RevertToSelf();
        return 1;
    }
    else {
        cout << "Access error when downloading file " << Path << " by " << UserName << endl;
        RevertToSelf();
        return 0;
    }
}

int Delete_File(handle_t hBinding, const unsigned char* Path) {
    if (!ImpersonateLoggedOnUser(hToken)) {
        Exit_User();
        return 0;
    }

    int Status = remove((const char*)Path);
    if (Status == 0) {
        cout << "File " << Path << " was deleted by " << UserName << "!" << endl;
        RevertToSelf();
        return 1;
    }
    else {
        cout << "Access error when deleting file " << Path << " by " << UserName << endl;
        RevertToSelf();
        return 0;
    }
}

int Authentication(handle_t hBinding, unsigned char* Login, unsigned char* Password) {
    strncpy_s(UserName, (const char*)Login, sizeof(UserName) - 1);

    // попытка войти в систему
    if (LogonUserA((LPCSTR)Login, NULL, (LPCSTR)Password,
        LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &hToken))
    {
        cout << "The user " << Login << " has connected!" << endl;
        return 1;
    }
    else {
        cout << "Error when entering user data" << endl;
        return 0;
    }
}

// Реализация Exit из IDL
int Exit(handle_t hBinding) {
    Exit_User();
    if (hToken) {
        RevertToSelf();
        CloseHandle(hToken);
        hToken = NULL;
    }
    return 0;
}

// ==== RPC утилита ====
void Check_Status(RPC_STATUS Status) {
    if (Status != RPC_S_OK) {
        cout << "Error code: " << Status << endl;
        exit(Status);
    }
}

int main(void) {
    system("color F3");
    RPC_STATUS Status = 0;

    // регистрация протокола
    Status = RpcServerUseProtseqEpA(
        (RPC_CSTR)("ncacn_ip_tcp"),
        RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
        (RPC_CSTR)(PORT),
        NULL);
    Check_Status(Status);

    // регистрация интерфейса
    Status = RpcServerRegisterIf2(
        Interface_v1_0_s_ifspec,
        NULL,
        NULL,
        RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
        RPC_C_LISTEN_MAX_CALLS_DEFAULT,
        -1,
        NULL);
    Check_Status(Status);

    cout << "The server is waiting for connection..." << endl;

    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, 0);
    return Status;
}
