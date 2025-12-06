# board.py
from __future__ import annotations
from typing import List, Optional, Tuple

"""
Кодировка клеток:
    0 - белая клетка (неигровая),   1 - чёрная клетка (пусто)
    2 - белая пешка,                4 - белая дамка
    3 - чёрная пешка,               5 - чёрная дамка
"""

class Board:


    @staticmethod
    def create_board(color: str = "Black") -> List[List[int]]:
        if color == "Black":
            return [
                [0, 2, 0, 2, 0, 2, 0, 2],
                [2, 0, 2, 0, 2, 0, 2, 0],
                [0, 2, 0, 2, 0, 2, 0, 2],
                [1, 0, 1, 0, 1, 0, 1, 0],
                [0, 1, 0, 1, 0, 1, 0, 1],
                [3, 0, 3, 0, 3, 0, 3, 0],
                [0, 3, 0, 3, 0, 3, 0, 3],
                [3, 0, 3, 0, 3, 0, 3, 0],
            ]
        raise ValueError("Unsupported color scheme")

    @staticmethod
    def is_valid(board: List[List[int]], row: int, col: int, turn: int) -> bool:
        if not (0 <= row < 8 and 0 <= col < 8):
            return False
        piece = board[row][col]
        return piece in (turn, turn + 2)

    @staticmethod
    def is_finish(board: List[List[int]]) -> Optional[str]:
        """Вернёт 'Black' / 'White' или None, если игра не закончена."""
        whites = blacks = 0
        for i in range(8):
            for j in range(8):
                if board[i][j] in (2, 4):
                    whites += 1
                elif board[i][j] in (3, 5):
                    blacks += 1
        if whites == 0:
            print("BLACK WON!")
            return "Black"
        if blacks == 0:
            print("WHITE WON!")
            return "White"
        return None

    @staticmethod
    def is_continue(board: List[List[int]], turn: int, row: int, col: int) -> bool:
        piece = board[row][col]
        if piece == 2:   # white pawn
            dirs = [(+1, -1), (+1, +1)]
            enemies = (3, 5)
        elif piece == 3: # black pawn
            dirs = [(-1, -1), (-1, +1)]
            enemies = (2, 4)
        elif piece == 4: # white king
            dirs = [(+1,-1),(+1,+1),(-1,-1),(-1,+1)]
            enemies = (3, 5)
        elif piece == 5: # black king
            dirs = [(+1,-1),(+1,+1),(-1,-1),(-1,+1)]
            enemies = (2, 4)
        else:
            return False

        for dr, dc in dirs:
            r1, c1 = row + dr, col + dc
            r2, c2 = row + 2*dr, col + 2*dc
            if 0 <= r2 < 8 and 0 <= c2 < 8 and 0 <= r1 < 8 and 0 <= c1 < 8:
                if board[r1][c1] in enemies and board[r2][c2] == 1:
                    return True
        return False

    @staticmethod
    def print_board(board: List[List[int]]) -> None:
        for row in board:
            print(row)