import curses
from mystring import MyString

class ControllerStub:
    MODE_NORMAL = "NORMAL"
    MODE_INSERT = "INSERT"
    MODE_COMMAND = "COMMAND"
    MODE_SEARCH_FWD = "SEARCH_FWD"
    MODE_SEARCH_BWD = "SEARCH_BWD"

    def __init__(self):
        self.mode = self.MODE_NORMAL
        self.command_buffer: str = ""
        self.search_buffer: str = ""
        self.status_message: str = ""

        self.filename: str | None = None
        self.modified: bool = False

        self.show_line_numbers: bool = False
        self.syntax_on: bool = False

        self.last_search: str = ""
        self.last_search_dir: int = 1

        self.yank_text: str = ""
        self.yank_type: str = ""

        self.undo_stack: list[tuple[list[MyString], int, int]] = []

        self.pending_op: str | None = None

    # ============== ВСПОМОГАТЕЛЬНЫЕ МЕТОДЫ ==============

    def _save_undo(self, model):
        """Сохраняем полное состояние текста перед изменением."""
        snapshot_lines = [MyString(str(line)) for line in model.lines]
        self.undo_stack.append((snapshot_lines, model.cursor_y, model.cursor_x))

    def _set_modified(self):
        self.modified = True
        self.status_message = ""

    # ---------- Работа со словами ----------

    def _word_bounds_under_cursor(self, line: str, idx: int) -> tuple[int, int]:
        n = len(line)
        if n == 0:
            return idx, idx
        if idx >= n:
            idx = n - 1

        if line[idx].isspace():
            i = idx
            while i < n and line[i].isspace():
                i += 1
            if i >= n:
                return idx, idx
            start = i
            while i < n and not line[i].isspace():
                i += 1
            end = i
        else:
            start = idx
            while start > 0 and not line[start - 1].isspace():
                start -= 1
            end = idx + 1
            while end < n and not line[end].isspace():
                end += 1

        if end < n and line[end].isspace():
            end += 1
        return start, end

    def _move_w(self, model):
        line = str(model.current_line())
        idx = model.cursor_x
        n = len(line)

        if n == 0:
            return

        i = idx

        while i < n and not line[i].isspace():
            i += 1

        while i < n and line[i].isspace():
            i += 1

        model.set_cursor(model.cursor_y, i)





    def _move_b(self, model):
        line = str(model.current_line())
        idx = model.cursor_x
        n = len(line)

        if n == 0:
            model.set_cursor(model.cursor_y, 0)
            return

        i = idx

        if i > 0 and not line[i - 1].isspace():
            i -= 1
            while i > 0 and not line[i - 1].isspace():
                i -= 1
            model.set_cursor(model.cursor_y, i)
            return

        while i > 0 and line[i - 1].isspace():
            i -= 1

        if i == 0:
            model.set_cursor(model.cursor_y, 0)
            return

        i -= 1
        while i > 0 and not line[i - 1].isspace():
            i -= 1

        model.set_cursor(model.cursor_y, i)



    # ---------- Поиск ----------

    def _search(self, model, pattern: str, direction: int) -> bool:
        if not pattern:
            return False
        lines = model.lines
        y = model.cursor_y
        x = model.cursor_x

        if direction > 0:
            # Вперёд

            start_y = y
            start_x = x + 1

            for i in range(start_y, len(lines)):
                line_str = str(lines[i])
                start = start_x if i == start_y else 0
                pos = line_str.find(pattern, start)
                if pos != -1:
                    model.set_cursor(i, pos)
                    return True

        else:
            # Назад
            start_y = y
            start_x = x - 1

            for i in range(start_y, -1, -1):
                line_str = str(lines[i])
                if i == start_y:
                    end = max(0, start_x + 1)
                    sub = line_str[:end]
                else:
                    sub = line_str
                pos = sub.rfind(pattern)
                if pos != -1:
                    model.set_cursor(i, pos)
                    return True
        return False

    def _delete_line(self, model):
        self._save_undo(model)
        text = str(model.current_line())
        self.yank_text = text + "\n"
        self.yank_type = "line"
        model.delete_line()

    def _delete_word_inner(self, model):
        self._save_undo(model)
        line = str(model.current_line())
        start, end = self._word_bounds_under_cursor(line, model.cursor_x)
        if start == end:
            return
        new_line = line[:start] + line[end:]
        model.lines[model.cursor_y] = MyString(new_line)
        model.set_cursor(model.cursor_y, start)
        self.yank_text = line[start:end]
        self.yank_type = "word"
        self._set_modified()

    def _yank_line(self, model):
        line = str(model.current_line())
        self.yank_text = line + "\n"
        self.yank_type = "line"
        self.status_message = "Yanked line"

    def _yank_word(self, model):
        line = str(model.current_line())
        start, end = self._word_bounds_under_cursor(line, model.cursor_x)
        if start == end:
            return
        self.yank_text = line[start:end]
        self.yank_type = "word"
        self.status_message = "Yanked word"

    def _paste(self, model):
        if not self.yank_text:
            return
        self._save_undo(model)
        if self.yank_type == "line":
            new_line = self.yank_text.rstrip("\n")
            model.lines.insert(model.cursor_y + 1, MyString(new_line))
            model.set_cursor(model.cursor_y + 1, 0)
        else:
            line = str(model.current_line())
            insert_pos = min(model.cursor_x + 1, len(line))
            new_line = line[:insert_pos] + self.yank_text + line[insert_pos:]
            model.lines[model.cursor_y] = MyString(new_line)
            model.set_cursor(model.cursor_y, insert_pos + len(self.yank_text) - 1)
        self._set_modified()

    # ---------- Undo ----------

    def _undo(self, model):
        if not self.undo_stack:
            self.status_message = "Nothing to undo"
            return
        lines, cy, cx = self.undo_stack.pop()
        model.lines = [MyString(str(l)) for l in lines]
        model.cursor_y = cy
        model.cursor_x = cx
        # если стек опустел, считаем, что изменений нет
        if not self.undo_stack:
            self.modified = False
        self.status_message = "Undone"

    # ============== ОБРАБОТКА КЛАВИШ ==============

    def handle_key(self, key, model):
        """Главная точка входа из main. Возвращает False, если нужно завершить программу."""
        if key not in (curses.ERR, ):
            if self.status_message and self.mode == self.MODE_NORMAL:
                self.status_message = ""

        if self.mode == self.MODE_INSERT:
            return self._handle_insert(key, model)
        if self.mode == self.MODE_COMMAND:
            return self._handle_command_mode(key, model)
        if self.mode == self.MODE_SEARCH_FWD or self.mode == self.MODE_SEARCH_BWD:
            return self._handle_search_mode(key, model)
        return self._handle_normal(key, model)

    # ---------- NORMAL MODE ----------

    def _handle_normal(self, key, model):
        if key == 27:
            self.pending_op = None
            return True

        if self.pending_op:
            return self._handle_pending_op(key, model)

        if key == curses.KEY_LEFT:
            model.set_cursor(model.cursor_y, model.cursor_x - 1)
            return True
        if key == curses.KEY_RIGHT:
            model.set_cursor(model.cursor_y, model.cursor_x + 1)
            return True
        if key == curses.KEY_UP:
            model.set_cursor(model.cursor_y - 1, model.cursor_x)
            return True
        if key == curses.KEY_DOWN:
            model.set_cursor(model.cursor_y + 1, model.cursor_x)
            return True

        if key in (ord('h'), ord('р')):
            model.set_cursor(model.cursor_y, model.cursor_x - 1)
            return True
        if key in (ord('l'), ord('д')):
            model.set_cursor(model.cursor_y, model.cursor_x + 1)
            return True
        if key in (ord('k'), ord('л')):
            model.set_cursor(model.cursor_y - 1, model.cursor_x)
            return True
        if key in (ord('j'), ord('о')):
            model.set_cursor(model.cursor_y + 1, model.cursor_x)
            return True

        if key in (ord('0'), ord('^')):
            model.set_cursor(model.cursor_y, 0)
            return True
        if key == ord('$'):
            line_len = len(str(model.current_line()))
            model.set_cursor(model.cursor_y, line_len)
            return True

        if key == ord('w'):
            self._move_w(model)
            return True
        if key == ord('b'):
            self._move_b(model)
            return True


        if key == ord('g'):
            self.pending_op = 'g'
            return True
        if key == curses.KEY_PPAGE:
            model.set_cursor(max(0, model.cursor_y - 20), model.cursor_x)
            return True
        if key == curses.KEY_NPAGE:
            model.set_cursor(min(model.line_count() - 1, model.cursor_y + 20), model.cursor_x)
            return True

        if key == ord('x'):
            self._save_undo(model)
            model.delete_char()
            self._set_modified()
            return True

        if key == ord('d'):
            self.pending_op = 'd'
            return True
        if key == ord('y'):
            self.pending_op = 'y'
            return True
        if key == ord('p'):
            self._paste(model)
            return True
        if key == ord('u'):
            self._undo(model)
            return True
        if key == ord('U'):
            self._undo(model)
            return True

        if key == ord('/'):
            self.mode = self.MODE_SEARCH_FWD
            self.search_buffer = ""
            return True
        if key == ord('?'):
            self.mode = self.MODE_SEARCH_BWD
            self.search_buffer = ""
            return True
        if key == ord('n'):
            if self.last_search:
                found = self._search(model, self.last_search, self.last_search_dir)
                if not found:
                    self.status_message = "Pattern not found"
            return True
        if key == ord('N'):
            if self.last_search:
                found = self._search(model, self.last_search, -self.last_search_dir)
                if not found:
                    self.status_message = "Pattern not found"
            return True

        if key in (ord('i'), ord('I'), ord('A'), ord('S'), ord('o')):
            self._enter_insert_mode_from_command(key, model)
            return True
        if key == ord('r'):
            self.pending_op = 'r'
            return True

        if key == ord(':'):
            self.mode = self.MODE_COMMAND
            self.command_buffer = ""
            return True

        return True

    def _handle_pending_op(self, key, model):
        if self.pending_op == 'g':
            if key == ord('g'):
                model.set_cursor(0, 0)
            self.pending_op = None
            return True

        if self.pending_op == 'd':
            if key == ord('d'):
                self._delete_line(model)
                self._set_modified()
            elif key == ord('i'):
                self.pending_op = 'di'
                return True
            self.pending_op = None
            return True

        if self.pending_op == 'di':
            if key == ord('w'):
                self._delete_word_inner(model)
            self.pending_op = None
            return True

        if self.pending_op == 'y':
            if key == ord('y'):
                self._yank_line(model)
            elif key == ord('w'):
                self._yank_word(model)
            self.pending_op = None
            return True

        if self.pending_op == 'r':
            self._save_undo(model)
            line = str(model.current_line())
            idx = model.cursor_x
            if 0 <= idx < len(line):
                ch = chr(key) if 0 <= key < 256 else ''
                if ch:
                    new_line = line[:idx] + ch + line[idx + 1:]
                    model.lines[model.cursor_y] = MyString(new_line)
                    self._set_modified()
            self.pending_op = None
            return True

        self.pending_op = None
        return True

    def _enter_insert_mode_from_command(self, key, model):
        if key == ord('i'):
            self.mode = self.MODE_INSERT
            return
        if key == ord('I'):
            model.set_cursor(model.cursor_y, 0)
            self.mode = self.MODE_INSERT
            return
        if key == ord('A'):
            line_len = len(str(model.current_line()))
            model.set_cursor(model.cursor_y, line_len)
            self.mode = self.MODE_INSERT
            return
        if key == ord('S'):
            self._save_undo(model)
            model.delete_line(model.cursor_y)
            model.lines.insert(model.cursor_y, MyString(""))
            model.set_cursor(model.cursor_y, 0)
            self._set_modified()
            self.mode = self.MODE_INSERT
            return
        if key == ord('o'):
            self._save_undo(model)
            model.lines.insert(model.cursor_y + 1, MyString(""))
            model.set_cursor(model.cursor_y + 1, 0)
            self._set_modified()
            self.mode = self.MODE_INSERT
            return

    # ---------- INSERT MODE ----------

    def _handle_insert(self, key, model):
        if key == 27:
            self.mode = self.MODE_NORMAL
            return True

        if key in (10, 13, curses.KEY_ENTER):
            self._save_undo(model)
            model.insert_newline()
            self._set_modified()
            return True

        if key in (curses.KEY_BACKSPACE, 127, 8):
            self._save_undo(model)
            y, x = model.cursor_y, model.cursor_x
            if x > 0:
                model.set_cursor(y, x - 1)
                model.delete_char()
            else:
                if y > 0:
                    prev_line = str(model.lines[y - 1])
                    curr_line = str(model.lines[y])
                    model.lines[y - 1] = MyString(prev_line + curr_line)
                    del model.lines[y]
                    model.set_cursor(y - 1, len(prev_line))
            self._set_modified()
            return True

        if 0 <= key < 256:
            ch = chr(key)
            if ch.isprintable():
                self._save_undo(model)
                model.insert_char(ch)
                self._set_modified()
        return True

    # ---------- COMMAND MODE (:) ----------

    def _handle_command_mode(self, key, model):
        if key == 27:
            self.mode = self.MODE_NORMAL
            self.command_buffer = ""
            return True

        if key in (10, 13, curses.KEY_ENTER):
            cmd = self.command_buffer.strip()
            self.command_buffer = ""
            self.mode = self.MODE_NORMAL
            return self._execute_command(cmd, model)

        if key in (curses.KEY_BACKSPACE, 127, 8):
            if self.command_buffer:
                self.command_buffer = self.command_buffer[:-1]
            return True

        if 0 <= key < 256:
            ch = chr(key)
            if ch.isprintable():
                self.command_buffer += ch
        return True

    def _execute_command(self, cmd: str, model):
        if not cmd:
            return True

        if cmd.startswith('o '):
            filename = cmd[2:].strip()
            try:
                with open(filename, 'r', encoding='utf-8') as f:
                    text = f.read()
                model.load_from_text(text)
                self.filename = filename
                self.modified = False
                self.undo_stack.clear()
                self.status_message = f"Opened {filename}"
            except OSError as e:
                self.status_message = f"Error opening {filename}: {e}"
            return True

        if cmd == 'x' or cmd == 'wq':
            if not self._write_file(model, self.filename):
                return True
            return False
        if cmd == 'wq!':
            if not self._write_file(model, self.filename, force=True):
                return True
            return False

        if cmd == 'w':
            if not self._write_file(model, self.filename):
                return True
            return True
        if cmd.startswith('w '):
            filename = cmd[2:].strip()
            if not self._write_file(model, filename, force=True):
                return True
            self.filename = filename
            return True

        if cmd == 'q':
            if self.modified:
                self.status_message = "No write since last change (add ! to override)"
                return True
            return False
        if cmd == 'q!':
            return False

        if cmd == 'e!':
            if self.filename:
                try:
                    with open(self.filename, 'r', encoding='utf-8') as f:
                        text = f.read()
                    model.load_from_text(text)
                    self.modified = False
                    self.undo_stack.clear()
                    self.status_message = "File reloaded"
                except OSError as e:
                    self.status_message = f"Error reloading: {e}"
            else:
                self.modified = False
            return True

        if cmd.isdigit():
            line_num = int(cmd)
            if line_num <= 0:
                line_num = 1
            if line_num > model.line_count():
                line_num = model.line_count()
            model.set_cursor(line_num - 1, model.cursor_x)
            return True

        if cmd == 'set num':
            self.show_line_numbers = not self.show_line_numbers
            return True

        if cmd == 'sy':
            self.syntax_on = not self.syntax_on
            self.status_message = f"syntax {'on' if self.syntax_on else 'off'}"
            return True

        if cmd == 'h':
            self.status_message = "Commands: :w, :wq, :q, :q!, :set num, :sy, /, ? etc."
            return True

        self.status_message = f"Unknown command: {cmd}"
        return True

    def _write_file(self, model, filename: str | None, force: bool = False) -> bool:
        if not filename:
            self.status_message = "No file name"
            return False
        try:
            with open(filename, 'w', encoding='utf-8') as f:
                f.write(model.get_text())
            self.modified = False
            self.status_message = f"Written {filename}"
            return True
        except OSError as e:
            self.status_message = f"Error writing {filename}: {e}"
            return False

    # ---------- SEARCH MODE (/ , ?) ----------

    def _handle_search_mode(self, key, model):
        if key == 27:
            self.mode = self.MODE_NORMAL
            self.search_buffer = ""
            return True

        if key in (10, 13, curses.KEY_ENTER):
            pattern = self.search_buffer
            self.search_buffer = ""
            direction = 1 if self.mode == self.MODE_SEARCH_FWD else -1
            self.mode = self.MODE_NORMAL
            self.last_search = pattern
            self.last_search_dir = direction
            if not pattern:
                return True
            found = self._search(model, pattern, direction)
            if not found:
                self.status_message = "Pattern not found"
            return True

        if key in (curses.KEY_BACKSPACE, 127, 8):
            if self.search_buffer:
                self.search_buffer = self.search_buffer[:-1]
            return True

        if 0 <= key < 256:
            ch = chr(key)
            if ch.isprintable():
                self.search_buffer += ch
        return True
