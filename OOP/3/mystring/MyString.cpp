#include "MyString.h"
#include <cstring>
#include <limits>

// ======= ВСПОМОГАТЕЛЬНОЕ =======
static char g_empty_zero = '\0';

char* MyString::empty_cstr() {
    return &g_empty_zero;
}

int MyString::safe_len(const char* s) {
    if (!s) return 0;
    size_t l = std::strlen(s);
    if (l > static_cast<size_t>(std::numeric_limits<int>::max()))
        throw std::length_error("too long c-string");
    return static_cast<int>(l);
}

int MyString::clamp_nonneg(int v) {
    if (v < 0) throw std::out_of_range("negative value");
    return v;
}

void MyString::allocate_exact(int new_capacity) {
    if (new_capacity < 0) throw std::out_of_range("capacity<0");
    if (new_capacity == 0) {
        delete[] data_;
        data_ = nullptr;
        capacity_ = 0;
        size_ = 0;
        return;
    }
    char* nb = new char[new_capacity];
    int to_copy = (size_ < new_capacity - 1) ? size_ : (new_capacity - 1);
    if (data_ && to_copy > 0)
        std::memcpy(nb, data_, static_cast<size_t>(to_copy));
    nb[to_copy] = '\0';
    delete[] data_;
    data_ = nb;
    capacity_ = new_capacity;
    size_ = to_copy;
}

void MyString::ensure_capacity_for_growth(int target_size) {
    if (target_size < 0) throw std::out_of_range("target_size<0");
    int need = (target_size == 0) ? 0 : (target_size + 1);

    if (need <= capacity_ && capacity_ != 0)
        return;

    if (need == 0) {
        delete[] data_;
        data_ = nullptr;
        capacity_ = 0;
        size_ = 0;
        return;
    }

    char* nb = new char[need];
    if (size_ > 0)
        std::memcpy(nb, c_str(), static_cast<size_t>(size_));
    nb[size_] = '\0';
    delete[] data_;
    data_ = nb;
    capacity_ = need;
}

void MyString::assign_raw(const char* src, int len) {
    if (len < 0) throw std::out_of_range("assign len<0");
    if (len == 0) {
        if (capacity_ > 0) {
            data_[0] = '\0';
        }
        else {
            delete[] data_;
            data_ = nullptr;
        }
        size_ = 0;
        return;
    }
    ensure_capacity_for_growth(len);
    std::memcpy(data_, src, static_cast<size_t>(len));
    data_[len] = '\0';
    size_ = len;
}

void MyString::insert_raw(int index, const char* src, int len) {
    check_index_range_inclusive(index);
    if (len < 0) throw std::out_of_range("insert len<0");
    if (len == 0) return;
    int new_size = size_ + len;
    ensure_capacity_for_growth(new_size);
    if (index < size_) {
        std::memmove(data_ + index + len, data_ + index, static_cast<size_t>(size_ - index));
    }
    std::memcpy(data_ + index, src, static_cast<size_t>(len));
    size_ = new_size;
    data_[size_] = '\0';
}

void MyString::replace_raw(int index, int count, const char* src, int len) {
    check_index_range_inclusive(index);
    if (count < 0 || len < 0) throw std::out_of_range("replace bad lens");
    if (index > size_) throw std::out_of_range("replace index>size");
    if (count > size_ - index) count = size_ - index;

    int new_size = size_ - count + len;
    ensure_capacity_for_growth(new_size);

    int tail_len = size_ - (index + count);
    if (len != count && tail_len > 0) {
        std::memmove(data_ + index + len, data_ + index + count, static_cast<size_t>(tail_len));
    }
    if (len > 0) {
        std::memcpy(data_ + index, src, static_cast<size_t>(len));
    }
    size_ = new_size;
    data_[size_] = '\0';
}

int MyString::lexcmp(const char* a, int alen, const char* b, int blen) {
    int minl = (alen < blen) ? alen : blen;
    int r = std::memcmp(a, b, static_cast<size_t>(minl));
    if (r != 0) return (r < 0) ? -1 : 1;
    if (alen == blen) return 0;
    return (alen < blen) ? -1 : 1;
}

int MyString::find_raw(const char* hay, int hlen, const char* needle, int nlen, int from) {
    if (nlen <= 0) return (from <= hlen) ? from : -1;
    if (from < 0) from = 0;
    if (from > hlen - nlen) {
        if (from == hlen - nlen) return from;
        return -1;
    }
    for (int i = from; i <= hlen - nlen; ++i) {
        if (hay[i] == needle[0]) {
            if (std::memcmp(hay + i, needle, static_cast<size_t>(nlen)) == 0)
                return i;
        }
    }
    return -1;
}

void MyString::check_index_range_inclusive(int index) const {
    if (index < 0 || index > size_) throw std::out_of_range("index out of range");
}

void MyString::check_index_range(int index) const {
    if (index < 0 || index >= size_) throw std::out_of_range("index out of range");
}

// ======= КОНСТРУКТОРЫ/ДЕСТРУКТОР =======
MyString::MyString() : data_(nullptr), size_(0), capacity_(0) {}

MyString::MyString(const char* cstr) : data_(nullptr), size_(0), capacity_(0) {
    int len = safe_len(cstr);
    if (len == 0) return;
    ensure_capacity_for_growth(len);
    std::memcpy(data_, cstr, static_cast<size_t>(len));
    data_[len] = '\0';
    size_ = len;
}

MyString::MyString(const std::string& s) : MyString(s.c_str()) {}

MyString::MyString(const MyString& other) : data_(nullptr), size_(0), capacity_(0) {
    if (other.size_ == 0) return;
    ensure_capacity_for_growth(other.size_);
    std::memcpy(data_, other.c_str(), static_cast<size_t>(other.size_));
    data_[other.size_] = '\0';
    size_ = other.size_;
}

MyString::MyString(const char* cstr, int count) : data_(nullptr), size_(0), capacity_(0) {
    count = clamp_nonneg(count);
    int len = safe_len(cstr);
    if (count > len) count = len;
    assign_raw(cstr, count);
}

MyString::MyString(const std::string& s, int count) : MyString(s.c_str(), count) {}

MyString::MyString(const MyString& s, int count) : data_(nullptr), size_(0), capacity_(0) {
    count = clamp_nonneg(count);
    if (count > s.size_) count = s.size_;
    assign_raw(s.c_str(), count);
}

MyString::MyString(int count, char ch) : data_(nullptr), size_(0), capacity_(0) {
    count = clamp_nonneg(count);
    if (count == 0) return;
    ensure_capacity_for_growth(count);
    for (int i = 0; i < count; ++i) data_[i] = ch;
    data_[count] = '\0';
    size_ = count;
}

MyString::~MyString() {
    delete[] data_;
}

// ======= ОЧИСТКА/ПАМЯТЬ =======
void MyString::clear() {
    if (capacity_ > 0) data_[0] = '\0';
    size_ = 0;
}

void MyString::shrink_to_fit() {
    int newcap = (size_ == 0) ? 0 : (size_ + 1);
    if (newcap == capacity_) return;
    allocate_exact(newcap);
}

// ======= ПРИСВАИВАНИЕ =======
MyString& MyString::operator=(const char* cstr) {
    assign_raw(cstr, safe_len(cstr));
    return *this;
}

MyString& MyString::operator=(const std::string& s) {
    assign_raw(s.c_str(), safe_len(s.c_str()));
    return *this;
}

MyString& MyString::operator=(const MyString& s) {
    if (this == &s) return *this;
    assign_raw(s.c_str(), s.size_);
    return *this;
}

MyString& MyString::operator=(char ch) {
    char tmp[2] = { ch, '\0' };
    assign_raw(tmp, 1);
    return *this;
}

// ======= ГЕТТЕРЫ =======
const char* MyString::c_str() const { return (capacity_ == 0) ? empty_cstr() : data_; }
int MyString::size() const { return size_; }
int MyString::capacity() const { return capacity_; }
bool MyString::empty() const { return size_ == 0; }

// ======= ВСТАВКИ =======
void MyString::insert(int index, int count, char ch) {
    check_index_range_inclusive(index);
    count = clamp_nonneg(count);
    if (count == 0) return;
    ensure_capacity_for_growth(size_ + count);
    if (index < size_) {
        std::memmove(data_ + index + count, data_ + index, static_cast<size_t>(size_ - index));
    }
    for (int i = 0; i < count; ++i) data_[index + i] = ch;
    size_ += count;
    data_[size_] = '\0';
}

void MyString::insert(int index, const char* cstr) { insert_raw(index, cstr, safe_len(cstr)); }
void MyString::insert(int index, const std::string& s) { insert_raw(index, s.c_str(), safe_len(s.c_str())); }
void MyString::insert(int index, const MyString& s) { insert_raw(index, s.c_str(), s.size_); }

void MyString::insert(int index, const char* cstr, int count) {
    count = clamp_nonneg(count);
    int len = safe_len(cstr);
    if (count > len) count = len;
    insert_raw(index, cstr, count);
}

void MyString::insert(int index, const std::string& s, int count) { insert(index, s.c_str(), count); }
void MyString::insert(int index, const MyString& s, int count) {
    count = clamp_nonneg(count);
    if (count > s.size_) count = s.size_;
    insert_raw(index, s.c_str(), count);
}

void MyString::insert(int index, const char* cstr, int s_index, int count) {
    s_index = clamp_nonneg(s_index); count = clamp_nonneg(count);
    int len = safe_len(cstr);
    if (s_index > len) throw std::out_of_range("s_index>len");
    if (s_index + count > len) count = len - s_index;
    insert_raw(index, cstr + s_index, count);
}

void MyString::insert(int index, const std::string& s, int s_index, int count) {
    insert(index, s.c_str(), s_index, count);
}

void MyString::insert(int index, const MyString& s, int s_index, int count) {
    s_index = clamp_nonneg(s_index); count = clamp_nonneg(count);
    if (s_index > s.size_) throw std::out_of_range("s_index>size");
    if (s_index + count > s.size_) count = s.size_ - s_index;
    insert_raw(index, s.c_str() + s_index, count);
}

// ======= APPEND =======
void MyString::append(int count, char ch) { insert(size_, count, ch); }
void MyString::append(const char* cstr) { insert_raw(size_, cstr, safe_len(cstr)); }
void MyString::append(const std::string& s) { append(s.c_str()); }
void MyString::append(const MyString& s) { insert_raw(size_, s.c_str(), s.size_); }

void MyString::append(const char* cstr, int count) {
    count = clamp_nonneg(count);
    int len = safe_len(cstr);
    if (count > len) count = len;
    insert_raw(size_, cstr, count);
}
void MyString::append(const std::string& s, int count) { append(s.c_str(), count); }
void MyString::append(const MyString& s, int count) {
    count = clamp_nonneg(count);
    if (count > s.size_) count = s.size_;
    insert_raw(size_, s.c_str(), count);
}

void MyString::append(const char* cstr, int s_index, int count) {
    s_index = clamp_nonneg(s_index); count = clamp_nonneg(count);
    int len = safe_len(cstr);
    if (s_index > len) throw std::out_of_range("s_index>len");
    if (s_index + count > len) count = len - s_index;
    insert_raw(size_, cstr + s_index, count);
}
void MyString::append(const std::string& s, int s_index, int count) { append(s.c_str(), s_index, count); }
void MyString::append(const MyString& s, int s_index, int count) {
    s_index = clamp_nonneg(s_index); count = clamp_nonneg(count);
    if (s_index > s.size_) throw std::out_of_range("s_index>size");
    if (s_index + count > s.size_) count = s.size_ - s_index;
    insert_raw(size_, s.c_str() + s_index, count);
}

// ======= ERASE/REPLACE =======
void MyString::erase(int index, int count) {
    check_index_range_inclusive(index);
    count = clamp_nonneg(count);
    if (index > size_) throw std::out_of_range("erase index>size");
    if (count == 0) return;
    if (index + count > size_) count = size_ - index;
    int tail = size_ - (index + count);
    if (tail > 0) std::memmove(data_ + index, data_ + index + count, static_cast<size_t>(tail));
    size_ -= count;
    if (capacity_ > 0) data_[size_] = '\0';
}

void MyString::replace(int index, int count, const char* cstr) {
    replace_raw(index, count, cstr, safe_len(cstr));
}
void MyString::replace(int index, int count, const std::string& s) { replace(index, count, s.c_str()); }
void MyString::replace(int index, int count, const MyString& s) { replace_raw(index, count, s.c_str(), s.size_); }

void MyString::replace(int index, int count, const char* cstr, int s_count) {
    s_count = clamp_nonneg(s_count);
    int len = safe_len(cstr);
    if (s_count > len) s_count = len;
    replace_raw(index, count, cstr, s_count);
}
void MyString::replace(int index, int count, const std::string& s, int s_count) { replace(index, count, s.c_str(), s_count); }
void MyString::replace(int index, int count, const MyString& s, int s_count) {
    s_count = clamp_nonneg(s_count);
    if (s_count > s.size_) s_count = s.size_;
    replace_raw(index, count, s.c_str(), s_count);
}

void MyString::replace(int index, int count, const char* cstr, int s_index, int s_count) {
    s_index = clamp_nonneg(s_index); s_count = clamp_nonneg(s_count);
    int len = safe_len(cstr);
    if (s_index > len) throw std::out_of_range("s_index>len");
    if (s_index + s_count > len) s_count = len - s_index;
    replace_raw(index, count, cstr + s_index, s_count);
}
void MyString::replace(int index, int count, const std::string& s, int s_index, int s_count) {
    replace(index, count, s.c_str(), s_index, s_count);
}
void MyString::replace(int index, int count, const MyString& s, int s_index, int s_count) {
    s_index = clamp_nonneg(s_index); s_count = clamp_nonneg(s_count);
    if (s_index > s.size_) throw std::out_of_range("s_index>size");
    if (s_index + s_count > s.size_) s_count = s.size_ - s_index;
    replace_raw(index, count, s.c_str() + s_index, s_count);
}

// ======= SUBSTR =======
MyString MyString::substr(int index) const {
    check_index_range_inclusive(index);
    int len = size_ - index;
    return MyString(c_str() + index, len);
}

MyString MyString::substr(int index, int count) const {
    check_index_range_inclusive(index);
    count = clamp_nonneg(count);
    if (index + count > size_) count = size_ - index;
    return MyString(c_str() + index, count);
}

// ======= CONCAT =======
MyString MyString::operator+(const char* cstr) const {
    int rhs = safe_len(cstr);
    MyString r;
    r.ensure_capacity_for_growth(size_ + rhs);
    if (size_ > 0) std::memcpy(r.data_, c_str(), static_cast<size_t>(size_));
    if (rhs > 0) std::memcpy(r.data_ + size_, cstr, static_cast<size_t>(rhs));
    r.size_ = size_ + rhs;
    r.data_[r.size_] = '\0';
    return r;
}
MyString MyString::operator+(const std::string& s) const { return *this + s.c_str(); }
MyString MyString::operator+(const MyString& s) const { return *this + s.c_str(); }

MyString& MyString::operator+=(const char* cstr) { insert_raw(size_, cstr, safe_len(cstr)); return *this; }
MyString& MyString::operator+=(const std::string& s) { return (*this += s.c_str()); }
MyString& MyString::operator+=(const MyString& s) { insert_raw(size_, s.c_str(), s.size_); return *this; }

// ======= INDEX =======
char& MyString::operator[](int index) { check_index_range(index); return data_[index]; }
const char& MyString::operator[](int index) const { check_index_range(index); return data_[index]; }

// ======= COMPARE/RELATIONS =======
int MyString::compare(const MyString& other) const {
    return lexcmp(c_str(), size_, other.c_str(), other.size_);
}

bool MyString::operator==(const MyString& other) const { return size_ == other.size_ && std::memcmp(c_str(), other.c_str(), static_cast<size_t>(size_)) == 0; }
bool MyString::operator!=(const MyString& other) const { return !(*this == other); }
bool MyString::operator<(const MyString& other)  const { return compare(other) < 0; }
bool MyString::operator<=(const MyString& other) const { return compare(other) <= 0; }
bool MyString::operator>(const MyString& other)  const { return compare(other) > 0; }
bool MyString::operator>=(const MyString& other) const { return compare(other) >= 0; }

// ======= FIND =======
int MyString::find(const char* needle) const {
    return find_raw(c_str(), size_, needle, safe_len(needle), 0);
}
int MyString::find(const std::string& needle) const {
    return find_raw(c_str(), size_, needle.c_str(), static_cast<int>(needle.size()), 0);
}
int MyString::find(const MyString& needle) const {
    return find_raw(c_str(), size_, needle.c_str(), needle.size_, 0);
}

int MyString::find(const char* needle, int from_index) const {
    return find_raw(c_str(), size_, needle, safe_len(needle), from_index);
}
int MyString::find(const std::string& needle, int from_index) const {
    return find_raw(c_str(), size_, needle.c_str(), static_cast<int>(needle.size()), from_index);
}
int MyString::find(const MyString& needle, int from_index) const {
    return find_raw(c_str(), size_, needle.c_str(), needle.size_, from_index);
}

// ======= STREAM OUT =======
std::ostream& operator<<(std::ostream& os, const MyString& s) {
    os << s.c_str();
    return os;
}
