#ifndef MYSTRING_H
#define MYSTRING_H


#include <cstddef>
#include <stdexcept>
#include <string>
#include <ostream>
#include <limits>

// Класс-обёртка над С-строкой без использования контейнеров STL внутри.
// Инварианты:
//  - size_ — количество полезных символов (без финального '\0');
//  - capacity_ — общий размер буфера, ВКЛЮЧАЯ нуль-терминатор; для пустой строки == 0;
//  - data_ либо nullptr (пустая строка), либо указывает на буфер длиной capacity_ байт,
//    где data_[size_] == '\0'.
class MyString {
public:
    // --- Конструкторы/деструктор ---
    MyString();                              // 1
    MyString(const char* cstr);              // 2
    MyString(const std::string& s);          // 3
    MyString(const MyString& other);         // 4

    MyString(const char* cstr, int count);   // 5
    MyString(const std::string& s, int count);// 6
    MyString(const MyString& s, int count);  // 7

    MyString(int count, char ch);            // 8

    ~MyString();                             // 9

    // --- Очистка и управление памятью ---
    void clear();                            // 10
    void shrink_to_fit();                    // 11

    // --- Присваивание ---
    MyString& operator=(const char* cstr);   // 12
    MyString& operator=(const std::string& s);// 12
    MyString& operator=(const MyString& s);  // 12
    MyString& operator=(char ch);            // 13

    // --- Геттеры ---
    const char* c_str() const;               // 14
    int size() const;                        // 15
    int capacity() const;                    // 16
    bool empty() const;                      // 17

    // --- Вставки по индексу ---
    void insert(int index, int count, char ch);                                   // 18
    void insert(int index, const char* cstr);                                     // 19
    void insert(int index, const std::string& s);                                 // 20
    void insert(int index, const MyString& s);                                    // 21
    void insert(int index, const char* cstr, int count);                          // 22
    void insert(int index, const std::string& s, int count);                      // 23
    void insert(int index, const MyString& s, int count);                         // 24
    void insert(int index, const char* cstr, int s_index, int count);             // 25
    void insert(int index, const std::string& s, int s_index, int count);         // 26
    void insert(int index, const MyString& s, int s_index, int count);            // 27

    // --- Добавление в конец ---
    void append(int count, char ch);                                              // 28
    void append(const char* cstr);                                                // 29
    void append(const std::string& s);                                            // 30
    void append(const MyString& s);                                               // 31
    void append(const char* cstr, int count);                                     // 32
    void append(const std::string& s, int count);                                 // 33
    void append(const MyString& s, int count);                                    // 34
    void append(const char* cstr, int s_index, int count);                        // 35
    void append(const std::string& s, int s_index, int count);                    // 36
    void append(const MyString& s, int s_index, int count);                       // 37

    // --- Удаление ---
    void erase(int index, int count);                                             // 38

    // --- Замена ---
    void replace(int index, int count, const char* cstr);                         // 39
    void replace(int index, int count, const std::string& s);                     // 40
    void replace(int index, int count, const MyString& s);                        // 41
    void replace(int index, int count, const char* cstr, int s_count);            // 42
    void replace(int index, int count, const std::string& s, int s_count);        // 43
    void replace(int index, int count, const MyString& s, int s_count);           // 44
    void replace(int index, int count, const char* cstr, int s_index, int s_count);// 45
    void replace(int index, int count, const std::string& s, int s_index, int s_count);// 46
    void replace(int index, int count, const MyString& s, int s_index, int s_count);// 47

    // --- Подстроки ---
    MyString substr(int index) const;                                             // 48
    MyString substr(int index, int count) const;                                  // 49

    // --- Конкатенация ---
    MyString operator+(const char* cstr) const;                                   // 50
    MyString operator+(const std::string& s) const;                               // 51
    MyString operator+(const MyString& s) const;                                  // 52

    MyString& operator+=(const char* cstr);                                       // 53
    MyString& operator+=(const std::string& s);                                   // 54
    MyString& operator+=(const MyString& s);                                      // 55

    // --- Индексация ---
    char& operator[](int index);                                                  // 56
    const char& operator[](int index) const;

    // --- Сравнение ---
    int compare(const MyString& other) const;                                     // 57

    bool operator==(const MyString& other) const;                                 // 58-60
    bool operator!=(const MyString& other) const;
    bool operator<(const MyString& other) const;
    bool operator<=(const MyString& other) const;
    bool operator>(const MyString& other) const;
    bool operator>=(const MyString& other) const;

    // --- Поиск ---
    int find(const char* needle) const;                                           // 61
    int find(const std::string& needle) const;                                    // 62
    int find(const MyString& needle) const;                                       // 63

    int find(const char* needle, int from_index) const;                           // 64
    int find(const std::string& needle, int from_index) const;                    // 65
    int find(const MyString& needle, int from_index) const;                       // 66

    // --- Ввод/вывод ---
    friend std::ostream& operator<<(std::ostream& os, const MyString& s);

private:
    char* data_;
    int   size_;
    int   capacity_;

    static char* empty_cstr();

    // helpers
    static int safe_len(const char* s);
    static int clamp_nonneg(int v);
    void allocate_exact(int new_capacity); // new_capacity: включая нуль-терминатор; 0 допускается
    void ensure_capacity_for_growth(int target_size); // выделяет >= target_size+1
    void assign_raw(const char* src, int len);
    void insert_raw(int index, const char* src, int len);
    void replace_raw(int index, int count, const char* src, int len);
    static int lexcmp(const char* a, int alen, const char* b, int blen);
    static int find_raw(const char* hay, int hlen, const char* needle, int nlen, int from);
    void check_index_range_inclusive(int index) const; // [0..size_]
    void check_index_range(int index) const;           // [0..size_-1]
};

#endif
