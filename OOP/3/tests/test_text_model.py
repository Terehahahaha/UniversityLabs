import pytest
from model.text_model import TextModel


def make_model(text: str) -> TextModel:
    return TextModel(text)


def test_load_and_get_text():
    m = make_model("Hello\nWorld")
    assert m.line_count() == 2
    assert m.get_text() == "Hello\nWorld"


def test_insert_char_middle():
    m = make_model("Hello")
    m.set_cursor(0, 2)  # He|llo
    m.insert_char("X")
    assert m.get_text() == "HeXllo"
    assert (m.cursor_y, m.cursor_x) == (0, 3)


def test_insert_char_end():
    m = make_model("Hi")
    m.set_cursor(0, 2)  # Hi|
    m.insert_char("!")
    assert m.get_text() == "Hi!"
    assert (m.cursor_y, m.cursor_x) == (0, 3)


def test_delete_char_middle():
    m = make_model("abcde")
    m.set_cursor(0, 2)  # ab|cde
    m.delete_char()
    assert m.get_text() == "abde"
    assert (m.cursor_y, m.cursor_x) == (0, 2)


def test_delete_char_at_line_end_merges_next():
    m = make_model("abc\nDEF")
    m.set_cursor(0, 3)  # abc|
    m.delete_char()
    assert m.get_text() == "abcDEF"
    assert m.line_count() == 1


def test_insert_newline_splits_line():
    m = make_model("abcDEF")
    m.set_cursor(0, 3)  # abc|DEF
    m.insert_newline()
    assert m.line_count() == 2
    assert m.get_text() == "abc\nDEF"
    assert (m.cursor_y, m.cursor_x) == (1, 0)


def test_delete_line_middle():
    m = make_model("line1\nline2\nline3")
    m.set_cursor(1, 0)  # на второй строке
    m.delete_line()
    assert m.line_count() == 2
    assert m.get_text() == "line1\nline3"
    assert m.cursor_y == 1  # остался на "line3"


def test_delete_only_line_makes_empty():
    m = make_model("single")
    m.delete_line()
    assert m.line_count() == 1
    assert m.get_text() == ""
    assert (m.cursor_y, m.cursor_x) == (0, 0)
