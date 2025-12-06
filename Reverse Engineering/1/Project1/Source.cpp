#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>
#include <string>
#include <fstream>
#include <iostream>

// считывает весь файл (байт-за-байтом) в std::string
static bool read_all(const std::wstring& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    size_t sz = (size_t)f.tellg();
    f.seekg(0, std::ios::beg);
    out.resize(sz);
    if (sz > 0) f.read(&out[0], sz);
    return true;
}

static void trim_newlines(std::string& s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back();
}

int main() {
    puts("=== Password Checker ===");

    // читаем эталонный пароль из password.txt
    std::string expected;
    if (!read_all(L"password.txt", expected)) {
        std::cerr << "password.txt not found in current directory\n";
        return 1;
    }
    trim_newlines(expected);

    // вводим пароль с консоли
    std::cout << "Enter password: ";
    std::string entered;
    if (!std::getline(std::cin, entered)) {
        std::cerr << "Failed to read input\n";
        return 2;
    }
    trim_newlines(entered);

    // сравнение
    if (entered == expected) {
        std::cout << "Password correct.\n";
        return 0;
    }
    else {
        std::cout << "Password incorrect.\n";
        return 3;
    }
}
