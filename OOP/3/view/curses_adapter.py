import curses

class CursesAdapter:
    def __init__(self):
        self.screen = None

    def init(self):
        self.screen = curses.initscr()
        curses.noecho()
        curses.cbreak()
        self.screen.keypad(True)
        curses.curs_set(1)

        if curses.has_colors():
            curses.start_color()
            curses.use_default_colors()
            curses.init_pair(1, curses.COLOR_YELLOW, -1)
            curses.init_pair(2, curses.COLOR_CYAN, -1)

        return self.screen

    def close(self):
        if self.screen is not None:
            try:
                self.screen.keypad(False)
            except curses.error:
                pass
            curses.echo()
            curses.nocbreak()
            curses.endwin()
            self.screen = None

    # --- Методы вывода ---

    def clear(self):
        if self.screen is not None:
            self.screen.clear()

    def refresh(self):
        if self.screen is not None:
            self.screen.refresh()

    def draw_text(self, y, x, text):
        if self.screen is None:
            return
        try:
            self.screen.addstr(y, x, text)
        except curses.error:
            pass

    def get_size(self):
        """Возвращает (height, width) окна."""
        if self.screen is None:
            return 0, 0
        try:
            h, w = self.screen.getmaxyx()
        except curses.error:
            h, w = 24, 80
        return h, w

    # --- Методы ввода ---

    def get_key(self):
        if self.screen is None:
            return -1
        return self.screen.getch()

    def move_cursor(self, y, x):
        if self.screen is None:
            return
        try:
            self.screen.move(y, x)
        except curses.error:
            pass
