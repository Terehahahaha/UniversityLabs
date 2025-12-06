import re
import curses
from abc import ABC, abstractmethod


class BaseView(ABC):
    """
    Базовый интерфейс представления.
    Нужен, чтобы реализовать паттерн «Декоратор» для View.
    """

    @abstractmethod
    def set_controller(self, controller) -> None:
        """Назначить контроллер для представления."""
        raise NotImplementedError

    @abstractmethod
    def render(self, model) -> None:
        """Отрисовать состояние модели."""
        raise NotImplementedError


class SyntaxHighlightingAdapter:
    """
    Вспомогательный класс для раскраски текста.
    Это обёртка над CursesAdapter, которая переопределяет только draw_text.
    """

    KEYWORDS = {
        "def", "class", "import", "if", "else", "return", "while",
    }

    def __init__(self, base_adapter):
        self.base = base_adapter

    # Явно пробрасываем методы, без getattr и магии

    def clear(self) -> None:
        self.base.clear()

    def refresh(self) -> None:
        self.base.refresh()

    def get_size(self):
        return self.base.get_size()

    def move_cursor(self, y: int, x: int) -> None:
        self.base.move_cursor(y, x)

    def draw_text(self, y: int, x: int, text: str) -> None:
        """
        Рисуем строку с подсветкой ключевых слов и чисел.
        Если экран не инициализирован или нет цветов — отдаём базовой реализации.
        """
        screen = self.base.screen
        if screen is None or not curses.has_colors():
            self.base.draw_text(y, x, text)
            return

        pos_x = x

        for token in re.finditer(r"\w+|\W+", text):
            lex = token.group(0)
            stripped = lex.strip()

            attr = 0
            if stripped in self.KEYWORDS:
                attr = curses.color_pair(1)
            elif stripped.isdigit():
                attr = curses.color_pair(2)

            try:
                screen.addstr(y, pos_x, lex, attr)
            except curses.error:
                # Вышли за пределы экрана – прекращаем рисовать
                break

            pos_x += len(lex)


class ViewStub(BaseView):
    def __init__(self, adapter, controller=None):
        self.adapter = adapter
        self.controller = controller
        self.top_line = 0

    def set_controller(self, controller) -> None:
        self.controller = controller

    def _render_impl(self, model, adapter) -> None:
        """
        Вся логика отрисовки вынесена сюда.
        Декоратор может вызывать её с разными adapter'ами.
        """

        adapter.clear()

        height, width = adapter.get_size()
        if height <= 0 or width <= 0:
            height, width = 24, 80

        # Оставляем 2 строки под статус и сообщения
        text_rows = max(1, height - 2)

        # ---------- Номера строк ----------
        show_numbers = bool(self.controller and self.controller.show_line_numbers)
        number_width = 0
        if show_numbers:
            from math import log10
            total = max(1, model.line_count())
            number_width = max(2, int(log10(total)) + 2)

        # ---------- ПРОКРУТКА ----------
        if model.cursor_y < self.top_line:
            self.top_line = model.cursor_y
        elif model.cursor_y >= self.top_line + text_rows:
            self.top_line = model.cursor_y - text_rows + 1

        max_top = max(0, model.line_count() - text_rows)
        if self.top_line > max_top:
            self.top_line = max_top

        # ---------- РИСУЕМ ТЕКСТ ----------
        for screen_row in range(text_rows):
            line_index = self.top_line + screen_row
            if line_index >= model.line_count():
                break

            line_str = str(model.lines[line_index])

            if show_numbers:
                prefix = f"{line_index + 1:>{number_width-1}} "
            else:
                prefix = ""

            text = prefix + line_str
            adapter.draw_text(screen_row, 0, text[:width])

        # ---------- СТАТУСНАЯ СТРОКА ----------
        status_y = text_rows
        if self.controller:
            mode = self.controller.mode
            filename = self.controller.filename or "[No Name]"
            modified = " [+]" if self.controller.modified else ""
            status = (
                f"--{mode}-- {filename}{modified}  "
                f"line {model.cursor_y + 1}/{model.line_count()}, "
                f"col {model.cursor_x + 1}"
            )
        else:
            status = (
                f"--NORMAL--  "
                f"line {model.cursor_y + 1}/{model.line_count()}, "
                f"col {model.cursor_x + 1}"
            )

        adapter.draw_text(status_y, 0, status[:width])

        # ---------- КОМАНДНАЯ/ПОИСКОВАЯ/СООБЩЕНИЯ ----------
        message = ""
        if self.controller:
            mode = self.controller.mode
            if mode == self.controller.MODE_COMMAND:
                message = ":" + (self.controller.command_buffer or "")
            elif mode == self.controller.MODE_SEARCH_FWD:
                message = "/" + (self.controller.search_buffer or "")
            elif mode == self.controller.MODE_SEARCH_BWD:
                message = "?" + (self.controller.search_buffer or "")
            elif self.controller.status_message:
                message = self.controller.status_message

        if status_y + 1 < height:
            adapter.draw_text(status_y + 1, 0, message[:width])

        # ---------- КУРСОР ----------
        cursor_y = model.cursor_y - self.top_line
        cursor_x = model.cursor_x + number_width

        if cursor_y < 0:
            cursor_y = 0
        elif cursor_y >= text_rows:
            cursor_y = text_rows - 1

        if cursor_x < 0:
            cursor_x = 0
        elif cursor_x >= width:
            cursor_x = width - 1

        adapter.move_cursor(cursor_y, cursor_x)
        adapter.refresh()

    def render(self, model) -> None:
        # Базовое представление — без подсветки
        self._render_impl(model, self.adapter)


class SyntaxHighlightingView(BaseView):
    """
    Декоратор для View: реализует такой же интерфейс, как ViewStub,
    и добавляет подсветку синтаксиса.

    Важно: мы декорируем ИМЕННО View (ViewStub), а не адаптер.
    """

    def __init__(self, base_view: ViewStub, adapter):
        self._base_view = base_view
        self.adapter = adapter
        self.highlight_adapter = SyntaxHighlightingAdapter(adapter)

    @property
    def controller(self):
        return self._base_view.controller

    def set_controller(self, controller) -> None:
        self._base_view.set_controller(controller)

    def render(self, model) -> None:
        # Если подсветка выключена — просто делегируем во вложенное представление
        if self.controller is None or not self.controller.syntax_on:
            self._base_view.render(model)
            return

        # Если подсветка включена — используем тот же алгоритм отрисовки,
        # но с adapter'ом, который красит текст.
        self._base_view._render_impl(model, self.highlight_adapter)
