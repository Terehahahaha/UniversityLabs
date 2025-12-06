from view.curses_adapter import CursesAdapter
from view.view_stub import ViewStub, SyntaxHighlightingView
from controller.controller_stub import ControllerStub
from model.text_model import TextModel


class RunMyVim:
    """
    Главный класс приложения MyVim.

    Отвечает за:
    - создание MVC-компонентов;
    - инициализацию curses;
    - главный цикл обработки;
    - корректное завершение работы редактора.
    """

    def __init__(self):
        self.adapter = CursesAdapter()
        self.model = TextModel()
        self.controller = ControllerStub()

        # Базовое представление + декоратор с подсветкой синтаксиса
        base_view = ViewStub(self.adapter, self.controller)
        self.view = SyntaxHighlightingView(base_view, self.adapter)

    def run(self):
        """Запускает приложение."""
        self.adapter.init()

        running = True
        while running:
            self.view.render(self.model)
            key = self.adapter.get_key()
            running = self.controller.handle_key(key, self.model)

        self.adapter.close()


if __name__ == "__main__":
    app = RunMyVim()
    app.run()
