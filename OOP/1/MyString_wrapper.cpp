#include <pybind11/pybind11.h>
#include <pybind11/operators.h>
#include <string>
#include "MyString.h"

namespace py = pybind11;

static std::string to_std(const MyString& s) {
    return std::string(s.c_str(), s.size());
}

PYBIND11_MODULE(mystring, m) {
    m.doc() = "Python bindings for MyString (ООП1 ЛР1)";

    py::class_<MyString>(m, "MyString")
        // --- Конструкторы ---
        .def(py::init<>())
        .def(py::init<const char*>())
        .def(py::init<const std::string&>())
        .def(py::init<const MyString&>())
        .def(py::init<int,char>())
        .def(py::init<const char*, int>())

        // --- Методы ---
        .def("c_str", &MyString::c_str)
        .def("size", &MyString::size)
        .def("capacity", &MyString::capacity)
        .def("empty", &MyString::empty)
        .def("clear", &MyString::clear)
        .def("shrink_to_fit", &MyString::shrink_to_fit)

        // --- Вставка ---
        .def("insert", py::overload_cast<int,int,char>(&MyString::insert))
        .def("insert", py::overload_cast<int,const char*>(&MyString::insert))
        .def("insert", py::overload_cast<int,const std::string&>(&MyString::insert))
        .def("insert", py::overload_cast<int,const char*,int>(&MyString::insert))


        // --- Добавление (append) ---
        .def("append", py::overload_cast<int,char>(&MyString::append))
        .def("append", py::overload_cast<const char*>(&MyString::append))
        .def("append", py::overload_cast<const std::string&>(&MyString::append))
        .def("append", py::overload_cast<const MyString&>(&MyString::append))
        .def("append", py::overload_cast<const char*,int,int>(&MyString::append))
        .def("append", py::overload_cast<const std::string&,int,int>(&MyString::append))
        .def("append", py::overload_cast<const MyString&,int,int>(&MyString::append))


        .def("erase", &MyString::erase)

        // --- Замена (replace) ---
        .def("replace", py::overload_cast<int,int,const char*>(&MyString::replace))         // replace(index, count, "text")
        .def("replace", py::overload_cast<int,int,const std::string&>(&MyString::replace))  // replace(index, count, std::string)
        .def("replace", py::overload_cast<int,int,const MyString&>(&MyString::replace))     // replace(index, count, MyString)


        .def("substr", py::overload_cast<int>(&MyString::substr, py::const_))
        .def("substr", py::overload_cast<int,int>(&MyString::substr, py::const_))

        .def("compare", &MyString::compare)

        // --- Поиск (основные find) ---
        .def("find", py::overload_cast<const char*>(&MyString::find, py::const_))
        .def("find", py::overload_cast<const std::string&>(&MyString::find, py::const_))
        .def("find", py::overload_cast<const MyString&>(&MyString::find, py::const_))
        .def("find", py::overload_cast<const char*, int>(&MyString::find, py::const_))
        .def("find", py::overload_cast<const std::string&, int>(&MyString::find, py::const_))
        .def("find", py::overload_cast<const MyString&, int>(&MyString::find, py::const_))

        // --- Алиасы find_from (для совместимости с тестом) ---
        .def("find_from", py::overload_cast<const char*, int>(&MyString::find, py::const_))
        .def("find_from", py::overload_cast<const std::string&, int>(&MyString::find, py::const_))
        .def("find_from", py::overload_cast<const MyString&, int>(&MyString::find, py::const_))

        // --- Python-style поведение ---
        .def("__len__", &MyString::size)
        .def("__str__", [](const MyString& s){ return to_std(s); })
        .def("__repr__", [](const MyString& s){ return std::string("MyString(\"") + to_std(s) + "\")"; })

        // Индексация []
        .def("__getitem__", [](const MyString& s, int i) {
            if (i < 0 || i >= s.size()) throw py::index_error();
            return s[i];
        })
        .def("__setitem__", [](MyString& s, int i, char c) {
            if (i < 0 || i >= s.size()) throw py::index_error();
            s[i] = c;
        })

        // Операторы
        .def(py::self + py::self)
        .def(py::self += py::self)
        .def(py::self == py::self)
        // --- Оператор += со строками ---
        .def("__iadd__", [](MyString& self, const char* rhs) -> MyString& {
            self += MyString(rhs);
            return self;
        })
        .def("__iadd__", [](MyString& self, const std::string& rhs) -> MyString& {
            self += MyString(rhs);
            return self;
        })

        .def(py::self != py::self)
        .def(py::self <  py::self)
        .def(py::self <= py::self)
        .def(py::self >  py::self)
        .def(py::self >= py::self);
}
