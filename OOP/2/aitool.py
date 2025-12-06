# aitool.py
from __future__ import annotations
import copy
from typing import Any, List, Tuple
from game_logic import GameLogic


class AIPlayer:

    def __init__(self):
        self.logic = GameLogic()

    # --- эвристика позиции ---
    def heuristics(self, state):
        board, turn, _ = state
        length = 8
        bp = wp = bk = wk = bc = wc = 0
        bkd = wkd = 0
        bsd = wsd = 0.0

        for row in range(length):
            for col in range(length):
                piece = board[row][col]
                if piece in (0, 1):
                    continue
                r = row if row > (length - (row + 1)) else (length - (row + 1))
                c = col if col > (length - (col + 1)) else (length - (col + 1))
                d = int(((r ** 2.0 + c ** 2.0) ** 0.5) / 2.0)

                if piece in (3, 5):  # black
                    bc += len(self.logic.get_captures_from(board, row, col))
                    if piece == 5:
                        bk += 1
                    else:
                        bp += 1
                        bkd += row + 1
                        bsd += d
                else:  # white
                    wc += len(self.logic.get_captures_from(board, row, col))
                    if piece == 4:
                        wk += 1
                    else:
                        wp += 1
                        wkd += length - (row + 1)
                        wsd += d

        if turn in (3, 5):  # black turn
            return (
                3.125 * (((bp + bk * 2.0) - (wp + wk * 2.0)) / 1.0 + ((bp + bk * 2.0) + (wp + wk * 2.0)))
                + 1.0417 * ((bc - wc) / (1.0 + bc + wc))
                + 1.429 * ((bkd - wkd) / (1.0 + bkd + wkd))
                + 5.263 * ((bsd - wsd) / (1.0 + bsd + wsd))
            )
        else:
            return (
                3.125 * (((wp + wk * 2.0) - (bp + bk * 2.0)) / 1.0 + ((bp + bk * 2.0) + (wp + wk * 2.0)))
                + 1.0416 * ((wc - bc) / (1.0 + bc + wc))
                + 1.428 * ((wkd - bkd) / (1.0 + bkd + wkd))
                + 5.263 * ((wsd - bsd) / (1.0 + bsd + wsd))
            )

    # --- проверка конца игры или глубины ---
    def is_terminal(self, state, maxdepth=None):
        board, turn, depth = state
        moves, captures = self.logic.get_hints(board, turn)
        return (not moves and not captures) or (maxdepth is not None and depth >= maxdepth)

    # --- переход между состояниями ---
    def transition(self, state, action, ttype):
        board = copy.deepcopy(state[0])
        turn = state[1]
        depth = state[2]
        if ttype == "move":
            self.logic.apply_move(board, action)
        elif ttype == "jump":
            self.logic.apply_capture(board, action)
        turn = 4 if turn in (3, 5) else 3  # смена хода
        depth += 1
        return (board, turn, depth)

    # --- рекурсивные minimax-функции ---
    def maxvalue(self, state, maxdepth, alpha=None, beta=None):
        if self.is_terminal(state, maxdepth):
            return self.heuristics(state)
        v = float('-inf')
        board, turn, _ = state
        moves, captures = self.logic.get_hints(board, turn)
        if captures:
            for a in captures:
                v = max(v, self.minvalue(self.transition(state, a, "jump"), maxdepth, alpha, beta))
                if alpha is not None and beta is not None:
                    if v >= beta:
                        return v
                    alpha = max(alpha, v)
            return v
        for a in moves:
            v = max(v, self.minvalue(self.transition(state, a, "move"), maxdepth, alpha, beta))
            if alpha is not None and beta is not None:
                if v >= beta:
                    return v
                alpha = max(alpha, v)
        return v

    def minvalue(self, state, maxdepth, alpha=None, beta=None):
        if self.is_terminal(state, maxdepth):
            return self.heuristics(state)
        v = float('inf')
        board, turn, _ = state
        moves, captures = self.logic.get_hints(board, turn)
        if captures:
            for a in captures:
                v = min(v, self.maxvalue(self.transition(state, a, "jump"), maxdepth, alpha, beta))
                if alpha is not None and beta is not None:
                    if v <= alpha:
                        return v
                    beta = min(beta, v)
            return v
        for a in moves:
            v = min(v, self.maxvalue(self.transition(state, a, "move"), maxdepth, alpha, beta))
            if alpha is not None and beta is not None:
                if v <= alpha:
                    return v
                beta = min(beta, v)
        return v

    # --- поиск лучшего хода ---
    def minimax_search(self, state, maxdepth=None):
        board, turn, _ = state
        moves, captures = self.logic.get_hints(board, turn)
        if captures:
            return max(
                ((a, self.minvalue(self.transition(state, a, "jump"), maxdepth)) for a in captures),
                key=lambda v: v[1]
            )
        if moves:
            return max(
                ((a, self.minvalue(self.transition(state, a, "move"), maxdepth)) for a in moves),
                key=lambda v: v[1]
            )
        return ("pass", -1)

    # --- основной публичный метод ---
    def get_next_move(self, board, turn):
        state = (board, turn, 0)
        move = self.minimax_search(state, 1)
        return move[0]
