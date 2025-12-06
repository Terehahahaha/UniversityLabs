
from __future__ import annotations
from typing import Tuple, Optional, Any, List
import os, sys

from adapters import GraphicsAdapter, ControlAdapter

class Renderer:
    """Отрисовка окон/меню/доски + звук через адаптеры.
    НИГДЕ не импортируем pygame. Всё — через GraphicsAdapter/ControlAdapter.
    """

    def __init__(self, gfx: GraphicsAdapter, ctl: ControlAdapter) -> None:
        self.gfx = gfx
        self.ctl = ctl

        self.screenWidth = 800
        self.screenHeight = 800

        # цвета
        self.white = (241, 219, 191)
        self.black = (105, 130, 105)
        self.back = (182, 199, 170)
        self.highlight = (255, 176, 0)
        self.button_color = (246, 230, 203)

        self.rect = self.screenHeight // 8
        self.font = self.gfx.font(None, 40)
        self.screen: Any = None

        # ассеты — безопасная загрузка
        def safe_piece(path: str, color) -> Any:
            try:
                img = self.gfx.load_image(path)
                return self.gfx.scale(img, (self.rect, self.rect))
            except Exception:
                surf = self.gfx.make_surface((self.rect, self.rect), color)
                return surf

        self.whitepiece     = safe_piece("assets/whitepiece.png", (240, 240, 240))
        self.blackpiece     = safe_piece("assets/blackpiece.png", (40, 40, 40))
        self.whiteKingpiece = safe_piece("assets/whiteKingpiece.png", (200, 200, 255))
        self.blackKingpiece = safe_piece("assets/blackKingpiece.png", (80, 80, 80))

        # логотипы для фона
        try:
            logo_raw = self.gfx.load_image("assets/limelogo.png")
            self.limelogo   = self.gfx.smoothscale(logo_raw, (self.rect * 2, self.rect * 2))
            self.lime_small = self.gfx.smoothscale(logo_raw, (self.rect * 1, self.rect * 1))
        except Exception:
            self.limelogo   = self.gfx.make_surface((self.rect*2, self.rect*2), (180,200,180))
            self.lime_small = self.gfx.make_surface((self.rect*1, self.rect*1), (180,200,180))

        # звук: lazy init через ctl.ensure_sound()
        self.sound_ok = self.ctl.ensure_sound()
        self.move_snd: Any = None

    # ---------- window ----------
    def create_window(self) -> Any:
        self.gfx.set_caption("Lime Checkers (OOP)")
        self.screen = self.gfx.create_window((self.screenWidth, self.screenHeight))
        self.gfx.fill(self.screen, self.back)
        self.gfx.flip()
        return self.screen

    # ---------- menu ----------
    def draw_menu(self, screen: Any) -> Tuple[int, int]:
        button_w, button_h = 220, 64
        cx, cy = self.screenWidth // 2, self.screenHeight // 2
        btn_pvp = (cx - button_w // 2, cy - 110, button_w, button_h)
        btn_pve = (cx - button_w // 2, cy - 30,  button_w, button_h)
        btn_exit= (cx - button_w // 2, cy + 50,  button_w, button_h)

        while True:
            for event in self.ctl.poll():
                if self.ctl.is_quit(event):
                    self.quit()
                    sys.exit()
                elif self.ctl.is_mouse_button_up(event):
                    pos = event.get("pos", (0,0))
                    if _collide(btn_pvp, pos): return 1, 0
                    if _collide(btn_pve, pos): return 1, 1
                    if _collide(btn_exit, pos): self.quit(); sys.exit()

            # фон
            self.gfx.fill(screen, self.back)
            # лаймы
            self.gfx.blit(screen, self.limelogo, (self.screenWidth // 24, self.screenHeight // 6))
            self.gfx.blit(screen, self.limelogo, (self.screenWidth // 2,  self.screenHeight // 9))
            self.gfx.blit(screen, self.gfx.rotate(self.limelogo, 7), (self.screenWidth // 3, int(self.screenHeight * 0.62)))
            for x in (60, 140, 700, 720):
                for y in (80, 220, 640):
                    self.gfx.blit(screen, self.lime_small, (x, y))

            title = self.gfx.render_text(self.font, "LIME CHECKERS", True, (50, 70, 50))
            self.gfx.blit(screen, title, (cx - title.get_width() // 2, cy - 180))

            for rect, label in [(btn_pvp, "PvP"), (btn_pve, "PvE"), (btn_exit, "Exit")]:
                self.gfx.draw_rect(screen, self.button_color, rect, width=0)
                # rounded corners are pygame-specific; keep simple rectangle here
                txt = self.gfx.render_text(self.font, label, True, (22, 48, 32))
                self.gfx.blit(screen, txt, (rect[0] + rect[2]//2 - txt.get_width() // 2,
                                            rect[1] + rect[3]//2 - txt.get_height() // 2))

            self.gfx.flip()

    # ---------- board ----------
    def draw_board(self, board, screen: Any):
        for i in range(8):
            for j in range(8):
                rect = (j * self.rect, i * self.rect, self.rect, self.rect)
                color = self.white if (i + j) % 2 == 0 else self.black
                self.gfx.draw_rect(screen, color, rect, width=0)
                val = board[i][j]
                if val == 2: self.gfx.blit(screen, self.whitepiece, (rect[0], rect[1]))
                elif val == 3: self.gfx.blit(screen, self.blackpiece, (rect[0], rect[1]))
                elif val == 4: self.gfx.blit(screen, self.whiteKingpiece, (rect[0], rect[1]))
                elif val == 5: self.gfx.blit(screen, self.blackKingpiece, (rect[0], rect[1]))
        self.gfx.flip()

    def highlite_square(self, screen: Any, row: int, col: int):
        self.gfx.draw_rect(screen, self.highlight,
                           (col * self.rect, row * self.rect, self.rect, self.rect), width=5)
        self.gfx.flip()

    def draw_finish(self, screen: Any, winner: Optional[str]):
        if winner:
            msg = f"{winner} WON!"
            txt = self.gfx.render_text(self.font, msg, True, (0, 0, 0))
            self.gfx.blit(screen, txt, (self.screenWidth // 3, self.screenHeight // 2))
            self.gfx.flip()
            self.gfx.wait(3000)

    # ---------- input bridge for InputHandler ----------
    def convert_input(self):
        """Старый контракт: (row, col, deslc_right_click, esc). Использует ControlAdapter."""
        for ev in self.ctl.poll():
            if self.ctl.is_keydown_escape(ev):
                return 0, 0, 0, 1
            if self.ctl.is_mouse_button_up(ev):
                pos = ev.get("pos", (0,0))
                row, col = pos[1] // self.rect, pos[0] // self.rect
                return int(row), int(col), 0, 0
            if self.ctl.is_quit(ev):
                self.quit()
                sys.exit()
        if self.ctl.right_mouse_pressed():
            return 0, 0, 1, 0
        return 0, 0, 0, 0

    # ---------- sound ----------
    def play_sound(self):
        """Проигрывает звук хода через ControlAdapter."""
        if not self.sound_ok:
            return
        if self.move_snd is None:
            candidates = [
                os.path.join("assets", "soundeffect.mp3"),
                os.path.normpath("/assets/soundeffect.mp3"),
            ]
            for p in candidates:
                try:
                    if os.path.exists(p):
                        self.move_snd = self.ctl.load_sound(p)
                        break
                except Exception:
                    continue
        try:
            if self.move_snd is not None:
                self.ctl.play_sound(self.move_snd)
        except Exception:
            pass

    def quit(self):
        self.gfx.quit()


def _collide(rect: Tuple[int,int,int,int], pos: Tuple[int,int]) -> bool:
    x, y, w, h = rect
    return (x <= pos[0] <= x + w) and (y <= pos[1] <= y + h)
