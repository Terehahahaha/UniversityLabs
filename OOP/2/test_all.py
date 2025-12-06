
import os
import unittest
import copy
import pygame

# --- run headless ---
os.environ.setdefault("SDL_VIDEODRIVER", "dummy")

from board import Board
from draw import Renderer
from input import InputHandler
from aitool import AIPlayer
from game_logic import GameLogic
from adapters import PygameGraphicsAdapter, PygameControlAdapter


class TestBoard(unittest.TestCase):
    def setUp(self):
        self.board = Board.create_board()
        self.logic = GameLogic()

    def test_create_board_shape_and_counts(self):
        self.assertEqual(len(self.board), 8)
        self.assertTrue(all(len(row) == 8 for row in self.board))
        whites = sum(cell in (2, 4) for row in self.board for cell in row)
        blacks = sum(cell in (3, 5) for row in self.board for cell in row)
        self.assertEqual(whites, blacks)
        self.assertGreater(whites, 0)
        self.assertGreater(blacks, 0)

    def test_is_finish_by_elimination(self):
        b = [[1]*8 for _ in range(8)]
        # на доске только белые — должны победить белые
        b[3][2] = 2
        self.assertEqual(Board.is_finish(b), "White")
        # на доске только чёрные — побеждают чёрные
        b = [[1]*8 for _ in range(8)]
        b[4][3] = 3
        self.assertEqual(Board.is_finish(b), "Black")

    def test_is_finish_by_no_moves(self):
        # это не строгая проверка "нет ходов", но кейс валиден:
        b = [[1]*8 for _ in range(8)]
        b[2][1] = 5  # черная дамка
        b[1][0] = 3  # черная пешка в углу
        b[2][3] = 4  # белая дамка контролирует диагонали
        winner = Board.is_finish(b)
        self.assertIn(winner, (None, "White"))


class TestGameLogic(unittest.TestCase):
    def setUp(self):
        self.logic = GameLogic()
        # Пустая чёрно-клеточная доска
        self.empty = [[1 for _ in range(8)] for _ in range(8)]

    def test_indexify_roundtrip(self):
        for r in range(8):
            for c in range(8):
                s = self.logic.deindexify(r, c)
                rr, cc = self.logic.indexify(s)
                self.assertEqual((r, c), (rr, cc))

    def test_simple_white_moves(self):
        b = copy.deepcopy(self.empty)
        b[2][1] = 2  # b3
        moves = self.logic.get_moves_from(b, 2, 1)
        self.assertIn(("b3", "a4"), moves)
        self.assertIn(("b3", "c4"), moves)

    def test_simple_black_moves(self):
        b = copy.deepcopy(self.empty)
        b[5][4] = 3  # e6
        moves = self.logic.get_moves_from(b, 5, 4)
        self.assertIn(("e6", "d5"), moves)
        self.assertIn(("e6", "f5"), moves)

    def test_capture_white(self):
        b = copy.deepcopy(self.empty)
        b[2][1] = 2  # b3
        b[3][2] = 3  # c4
        b[4][3] = 1  # d5 пусто
        caps = self.logic.get_captures_from(b, 2, 1)
        self.assertTrue(any(step[1] == "d5" for step in caps))

    def test_capture_black(self):
        b = copy.deepcopy(self.empty)
        b[5][4] = 3  # e6
        b[4][3] = 2  # d5
        b[3][2] = 1  # c4 пусто
        caps = self.logic.get_captures_from(b, 5, 4)
        self.assertTrue(any(step[1] == "c4" for step in caps))

    def test_apply_move_and_promotion(self):
        # белая пешка превращается в дамку
        b = copy.deepcopy(self.empty)
        b[6][1] = 2  # b7
        self.logic.apply_move(b, ("b7", "c8"))
        self.assertEqual(b[7][2], 4)  # белая дамка
        # чёрная пешка превращается в дамку
        b = copy.deepcopy(self.empty)
        b[1][2] = 3  # c2
        self.logic.apply_move(b, ("c2", "b1"))
        self.assertEqual(b[0][1], 5)  # чёрная дамка

    def test_apply_capture_and_multiple(self):
        # одиночное взятие
        b = copy.deepcopy(self.empty)
        b[2][1] = 2  # b3
        b[3][2] = 3  # c4
        b[4][3] = 1  # d5
        self.logic.apply_capture(b, ["b3", "d5"])
        self.assertEqual(b[4][3], 2)
        self.assertEqual(b[3][2], 1)
        self.assertEqual(b[2][1], 1)
        # множественное
        b = copy.deepcopy(self.empty)
        b[2][1] = 2     # b3
        b[3][2] = 3     # c4
        b[5][4] = 3     # e6
        b[4][3] = 1     # d5 пусто
        b[6][5] = 1     # f7 пусто
        self.logic.apply_capture(b, ["b3", "d5", "f7"])
        self.assertEqual(b[6][5], 2)
        self.assertEqual(b[3][2], 1)
        self.assertEqual(b[5][4], 1)

    def test_get_hints_collects(self):
        b = copy.deepcopy(self.empty)
        b[2][1] = 2
        b[3][2] = 3
        b[4][3] = 1
        moves, caps = self.logic.get_hints(b, 2)  # white
        self.assertTrue(("b3", "a4") in moves or ("b3", "c4") in moves)
        self.assertTrue(any(path[0] == "b3" and path[1] == "d5" for path in caps))


class TestAIPlayer(unittest.TestCase):
    def setUp(self):
        self.ai = AIPlayer()
        self.logic = GameLogic()
        self.board = Board.create_board()

    def test_ai_returns_valid_move(self):
        mv = self.ai.get_next_move(self.board, 2)  # ход белых
        self.assertIsInstance(mv, (tuple, list))
        old = copy.deepcopy(self.board)
        if isinstance(mv, tuple):
            self.logic.apply_move(self.board, mv)
        else:
            self.logic.apply_capture(self.board, mv)
        self.assertNotEqual(old, self.board)

    def test_ai_multiple_steps_no_crash(self):
        b = Board.create_board()
        turn = 2
        for _ in range(6):
            mv = self.ai.get_next_move(b, turn)
            if isinstance(mv, tuple):
                self.logic.apply_move(b, mv)
            elif isinstance(mv, list):
                self.logic.apply_capture(b, mv)
            turn = 3 if turn == 2 else 2
        # осталась хотя бы одна фигура
        self.assertTrue(any(cell in (2, 3, 4, 5) for row in b for cell in row))


class TestRenderer(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        pygame.display.init()

    @classmethod
    def tearDownClass(cls):
        pygame.display.quit()

    def setUp(self):
        self.gfx = PygameGraphicsAdapter()
        self.ctl = PygameControlAdapter()
        self.r = Renderer(self.gfx, self.ctl)

    def tearDown(self):
        self.r.quit()

    def test_renderer_window_and_draw(self):
        sc = self.r.create_window()
        # pygame-backed surface type
        self.assertTrue(hasattr(sc, 'blit'))
        b = Board.create_board()
        self.r.draw_board(b, sc)
        self.r.highlite_square(sc, 3, 3)
        self.r.draw_finish(sc, None)  # no winner -> no pause

    def test_convert_input_idle(self):
        # без событий должен вернуться "пустой" ввод
        row, col, deslc, esc = self.r.convert_input()
        self.assertEqual((row, col, deslc, esc), (0, 0, 0, 0))

    def test_play_sound_no_crash(self):
        # в headless звук может быть недоступен — важно, что не падает
        self.r.play_sound()


class TestInputHandlerConstruction(unittest.TestCase):
    def test_can_construct_with_renderer_and_adapter(self):
        r = Renderer(PygameGraphicsAdapter(), PygameControlAdapter())
        ih = InputHandler(r, PygameControlAdapter())
        self.assertIsNotNone(ih)


if __name__ == "__main__":
    unittest.main()
