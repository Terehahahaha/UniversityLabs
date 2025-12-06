from setuptools import setup, Extension
import pybind11

ext = Extension(
    name="mystring",
    sources=["MyString_wrapper.cpp", "mystring.cpp"],
    include_dirs=[pybind11.get_include()],
    language="c++",
    extra_compile_args=["/std:c++17"],
)

setup(
    name="mystring",
    version="0.1",
    author="Student",
    description="MyString C++ class wrapped for Python (ООП1 ЛР1)",
    ext_modules=[ext],
)
