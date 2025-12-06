from mystring import MyString


class TextModel:

    def __init__(self, text: str = ""):
        self.lines: list[MyString] = []
        self.cursor_y: int = 0
        self.cursor_x: int = 0
        self.load_from_text(text)

    # ---------- Базовые сервисные методы ----------

    def load_from_text(self, text: str) -> None:
        raw_lines = text.splitlines()
        if not raw_lines:
            raw_lines = [""]

        self.lines = [MyString(line) for line in raw_lines]
        self.cursor_y = 0
        self.cursor_x = 0

    def get_text(self) -> str:
        return "\n".join(str(line) for line in self.lines)

    def line_count(self) -> int:
        return len(self.lines)

    def get_line(self, i: int) -> MyString:
        return self.lines[i]

    def current_line(self) -> MyString:
        return self.lines[self.cursor_y]

    # ---------- Курсор ----------

    def set_cursor(self, y: int, x: int) -> None:
        y = max(0, min(y, len(self.lines) - 1))

        line_str = str(self.lines[y])
        line_len = len(line_str)

        x = max(0, min(x, line_len))

        self.cursor_y = y
        self.cursor_x = x

    # ---------- Операции редактирования ----------

    def insert_char(self, ch: str) -> None:
        if not ch:
            return

        line_str = str(self.current_line())
        idx = self.cursor_x
        new_line = line_str[:idx] + ch + line_str[idx:]
        self.lines[self.cursor_y] = MyString(new_line)
        self.cursor_x += len(ch)

    def delete_char(self) -> None:
        line_str = str(self.current_line())
        idx = self.cursor_x

        if idx >= len(line_str):
            if self.cursor_y < len(self.lines) - 1:
                next_str = str(self.lines[self.cursor_y + 1])
                merged = line_str + next_str
                self.lines[self.cursor_y] = MyString(merged)
                del self.lines[self.cursor_y + 1]
            return

        new_line = line_str[:idx] + line_str[idx + 1:]
        self.lines[self.cursor_y] = MyString(new_line)
        self.cursor_x = min(self.cursor_x, len(new_line))

    def insert_newline(self) -> None:
        line_str = str(self.current_line())
        idx = self.cursor_x

        before = line_str[:idx]
        after = line_str[idx:]

        self.lines[self.cursor_y] = MyString(before)
        self.lines.insert(self.cursor_y + 1, MyString(after))

        self.cursor_y += 1
        self.cursor_x = 0

    def delete_line(self, y: int | None = None) -> None:
        if y is None:
            y = self.cursor_y

        if len(self.lines) == 1:
            self.lines[0] = MyString("")
            self.cursor_x = 0
            self.cursor_y = 0
            return

        y = max(0, min(y, len(self.lines) - 1))
        del self.lines[y]

        if self.cursor_y >= len(self.lines):
            self.cursor_y = len(self.lines) - 1

        line_len = len(str(self.lines[self.cursor_y]))
        self.cursor_x = min(self.cursor_x, line_len)
