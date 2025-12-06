# game_logic.py
from __future__ import annotations
from typing import List, Tuple, Optional, Iterable

class GameLogic:

    # --- конвертации координат ---
    @staticmethod
    def indexify(pos: str) -> Tuple[int, int]:
        """'b3' -> (2, 1)"""
        col = ord(pos[0].lower()) - 97
        row = int(pos[1]) - 1
        return (row, col)

    @staticmethod
    def deindexify(row: int, col: int) -> str:
        """(2, 1) -> 'b3'"""
        return f"{chr(col + 97)}{row + 1}"

    # --- генерация ходов/взятия для конкретной фигуры ---
    @staticmethod
    def get_moves_from(board: List[List[int]], r: int, c: int) -> List[Tuple[str, str]]:
        piece = board[r][c]
        moves: List[Tuple[str, str]] = []

        if piece == 2:  # белая пешка — вниз
            for dc in (-1, 1):
                nr, nc = r + 1, c + dc
                if 0 <= nr < 8 and 0 <= nc < 8 and board[nr][nc] == 1:
                    moves.append((GameLogic.deindexify(r, c), GameLogic.deindexify(nr, nc)))

        elif piece == 3:  # чёрная пешка — вверх
            for dc in (-1, 1):
                nr, nc = r - 1, c + dc
                if 0 <= nr < 8 and 0 <= nc < 8 and board[nr][nc] == 1:
                    moves.append((GameLogic.deindexify(r, c), GameLogic.deindexify(nr, nc)))

        elif piece in (4, 5):  # дамки
            for dr, dc in [(-1,-1), (-1,1), (1,-1), (1,1)]:
                nr, nc = r + dr, c + dc
                if 0 <= nr < 8 and 0 <= nc < 8 and board[nr][nc] == 1:
                    moves.append((GameLogic.deindexify(r, c), GameLogic.deindexify(nr, nc)))

        return moves

    @staticmethod
    def get_captures_from(board: List[List[int]], r: int, c: int) -> List[List[str]]:
        piece = board[r][c]
        caps: List[List[str]] = []
        dirs = [(-1,-1), (-1,1), (1,-1), (1,1)]

        for dr, dc in dirs:
            nr, nc = r + dr, c + dc
            tr, tc = r + 2*dr, c + 2*dc
            if not (0 <= tr < 8 and 0 <= tc < 8 and 0 <= nr < 8 and 0 <= nc < 8):
                continue

            enemy = board[nr][nc]
            target = board[tr][tc]

            if piece in (2, 4):  # белые бьют чёрных
                if enemy in (3, 5) and target == 1:
                    caps.append([GameLogic.deindexify(r, c), GameLogic.deindexify(tr, tc)])

            elif piece in (3, 5):  # чёрные бьют белых
                if enemy in (2, 4) and target == 1:
                    caps.append([GameLogic.deindexify(r, c), GameLogic.deindexify(tr, tc)])

        return caps

    # --- применение хода/рубки ---
    @staticmethod
    def apply_move(board: List[List[int]], move: Tuple[str, str] | List[str]) -> None:
        """Обычный ход (без взятия)."""
        if isinstance(move, tuple):
            frm, to = move
        else:
            frm, to = move[0], move[1]
        r1, c1 = GameLogic.indexify(frm)
        r2, c2 = GameLogic.indexify(to)

        piece = board[r1][c1]
        board[r1][c1] = 1
        board[r2][c2] = piece

        # превращение в дамку
        if piece == 2 and r2 == 7:
            board[r2][c2] = 4
        elif piece == 3 and r2 == 0:
            board[r2][c2] = 5

    @staticmethod
    def apply_capture(board: List[List[int]], path: List[str]) -> None:
        """Серия взятий (например: ['b3','d5','f7'])."""
        for i in range(len(path) - 1):
            frm, to = path[i], path[i + 1]
            r1, c1 = GameLogic.indexify(frm)
            r2, c2 = GameLogic.indexify(to)

            piece = board[r1][c1]
            mr, mc = (r1 + r2) // 2, (c1 + c2) // 2

            board[r1][c1] = 1
            board[mr][mc] = 1
            board[r2][c2] = piece

        # превращение в дамку
        r2, c2 = GameLogic.indexify(path[-1])
        if board[r2][c2] == 2 and r2 == 7:
            board[r2][c2] = 4
        elif board[r2][c2] == 3 and r2 == 0:
            board[r2][c2] = 5

    # --- агрегаторы по цвету ---
    @staticmethod
    def get_hints(board: List[List[int]], turn: int) -> Tuple[List[Tuple[str,str]], List[List[str]]]:
        """Вернёт (обычные ходы, взятия) для всех фигур цвета turn (2—белые, 3—чёрные)."""
        moves: List[Tuple[str,str]] = []
        caps:  List[List[str]] = []
        for r in range(8):
            for c in range(8):
                p = board[r][c]
                if p == 1:
                    continue
                if turn == 2 and p in (2, 4):
                    moves.extend(GameLogic.get_moves_from(board, r, c))
                    caps.extend(GameLogic.get_captures_from(board, r, c))
                elif turn == 3 and p in (3, 5):
                    moves.extend(GameLogic.get_moves_from(board, r, c))
                    caps.extend(GameLogic.get_captures_from(board, r, c))
        return moves, caps