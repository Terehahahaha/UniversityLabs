
from __future__ import annotations
from typing import Any

from adapters import ControlAdapter
from draw import Renderer

class InputHandler:
    def __init__(self, renderer: Renderer, ctl: ControlAdapter):
        self.renderer = renderer
        self.ctl = ctl

    def get_piece(self, board, turn):
        """Выбор фигуры игроком. Возвращает (row, col, isKing, esc)."""
        while True:
            slcrow, slccol, deslc, esc = self.renderer.convert_input()

            # «пустой» ввод — просто ждём (без спама в консоль)
            if (slcrow, slccol, deslc, esc) == (0, 0, 0, 0):
                continue

            if esc:
                return 0, 0, 0, 1
            if not (0 <= slcrow < 8 and 0 <= slccol < 8):
                print("Select integers between 0 & 7!")
                continue

            piece = board[slcrow][slccol]
            if piece == turn + 2:
                return slcrow, slccol, True, False
            elif piece != turn:
                print("Select correct piece!")
                continue
            return slcrow, slccol, False, False

    def get_square(self, board, turn, slcrow, slccol, isKing):
        """Выбор клетки назначения. Возвращает (dstrow, dstcol, deslc, esc)."""
        while True:
            dstrow, dstcol, deslc, esc = self.renderer.convert_input()

            if (dstrow, dstcol, deslc, esc) == (0, 0, 0, 0):
                continue

            if deslc:
                return 0, 0, 1, 0
            if esc:
                return 0, 0, 0, 1

            if not (0 <= dstrow < 8 and 0 <= dstcol < 8):
                print("Select integers between 0 & 7!")
                continue
            if abs(dstrow - slcrow) != abs(dstcol - slccol):
                print("Select diagonal square!")
                continue
            if board[dstrow][dstcol] != 1:
                print("Select empty black square!")
                continue
            if abs(dstrow - slcrow) > 2 or abs(dstcol - slccol) > 2:
                print("Select at most two squares away!")
                continue

            mid_r, mid_c = (dstrow + slcrow) // 2, (dstcol + slccol) // 2
            if (board[mid_r][mid_c] in (1, turn)) and abs(dstrow - slcrow) == 2:
                print("Select attackable square!")
                continue

            if not isKing:
                if (slcrow - dstrow < 0) and turn == 3:
                    print("Select forward move!")
                    continue
                elif (dstrow - slcrow < 0) and turn == 2:
                    print("Select forward move!")
                    continue

            return dstrow, dstcol, 0, 0
