
from board import Board
from draw import Renderer
from input import InputHandler
from aitool import AIPlayer
from game_logic import GameLogic
from adapters import PygameGraphicsAdapter, PygameControlAdapter

class Game:
    def __init__(self) -> None:
        gfx = PygameGraphicsAdapter()
        ctl = PygameControlAdapter()
        self.renderer = Renderer(gfx, ctl)
        self.input_handler = InputHandler(self.renderer, ctl)
        self.ai = AIPlayer()
        self.logic = GameLogic()

        self.turn = 3  # 3 — чёрные, 2 — белые
        self.board = Board.create_board()
        self.screen = self.renderer.create_window()

    def run(self) -> None:
        game, bot = self.renderer.draw_menu(self.screen)

        while game:
            self.renderer.draw_board(self.board, self.screen)

            # --- Ход ИИ (если PvE и ход белых) ---
            if self.turn == 2 and bot == 1:
                move = self.ai.get_next_move(self.board, self.turn)
                if isinstance(move, list):
                    self.logic.apply_capture(self.board, move)
                elif isinstance(move, tuple):
                    self.logic.apply_move(self.board, move)

                # звук + печать поля сразу после хода
                self.renderer.play_sound()
                Board.print_board(self.board)

                self.renderer.draw_board(self.board, self.screen)
                winner = Board.is_finish(self.board)
                self.renderer.draw_finish(self.screen, winner)
                if winner:
                    break

                print(f"\t{self.turn} played {move}.")
                self.turn = 3
                # small pacing
                # wait moved into Renderer.gfx.wait if needed
                continue

            # --- Ход человека ---
            slcrow, slccol, isKing, esc = self.input_handler.get_piece(self.board, self.turn)
            if esc:
                break

            self.renderer.draw_board(self.board, self.screen)
            self.renderer.highlite_square(self.screen, slcrow, slccol)

            dstrow, dstcol, deslc, esc = self.input_handler.get_square(
                self.board, self.turn, slcrow, slccol, isKing
            )
            if esc:
                break
            if deslc:
                continue

            frm = self.logic.deindexify(slcrow, slccol)
            to = self.logic.deindexify(dstrow, dstcol)
            from_to = (frm, to)

            piece_moves = self.logic.get_moves_from(self.board, slcrow, slccol)
            piece_caps  = self.logic.get_captures_from(self.board, slcrow, slccol)

            if from_to in piece_moves:
                self.logic.apply_move(self.board, from_to)
                self.renderer.play_sound()
                Board.print_board(self.board)
            elif any(cap[0] == frm and cap[1] == to for cap in piece_caps):
                cap = next(c for c in piece_caps if c[0] == frm and c[1] == to)
                self.logic.apply_capture(self.board, cap)
                self.renderer.play_sound()
                Board.print_board(self.board)
            else:
                continue

            self.renderer.draw_board(self.board, self.screen)
            winner = Board.is_finish(self.board)
            self.renderer.draw_finish(self.screen, winner)
            if winner:
                break

            self.turn = 2 if self.turn == 3 else 3

        self.renderer.quit()


if __name__ == "__main__":
    Game().run()
