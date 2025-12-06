
from __future__ import annotations
"""
Adapter layer over pygame.

- GraphicsAdapter: drawing, images, fonts, display.
- ControlAdapter: events, mouse/keyboard, timing, quit, and simple sound.
Only this module touches pygame. Upper layers (Renderer, InputHandler) are pygame-agnostic.
"""
from typing import Any, Iterable, List, Tuple, Optional, TypedDict

# ---- Event "protocol" used by higher level ----

class Event(TypedDict, total=False):
    type: str                    # "QUIT" | "KEYDOWN" | "MOUSEBUTTONUP"
    key: str                     # "ESCAPE" (when type == KEYDOWN)
    pos: Tuple[int, int]         # mouse position (for mouse events)

# ---- Protocol-ish base classes (not enforced to avoid extra deps) ----

class GraphicsAdapter:
    def init(self) -> None: ...
    def set_caption(self, title: str) -> None: ...
    def create_window(self, size: Tuple[int, int]) -> Any: ...
    def fill(self, surface: Any, color: Tuple[int,int,int]) -> None: ...
    def flip(self) -> None: ...
    def draw_rect(self, surface: Any, color: Tuple[int,int,int], rect: Tuple[int,int,int,int], width: int = 0) -> None: ...
    def blit(self, surface: Any, img: Any, dest: Tuple[int,int]) -> None: ...
    def load_image(self, path: str) -> Any: ...
    def scale(self, img: Any, size: Tuple[int,int]) -> Any: ...
    def smoothscale(self, img: Any, size: Tuple[int,int]) -> Any: ...
    def rotate(self, img: Any, angle: float) -> Any: ...
    def make_surface(self, size: Tuple[int,int], color: Optional[Tuple[int,int,int]] = None) -> Any: ...
    def font(self, name: Optional[str], size: int) -> Any: ...
    def render_text(self, font: Any, text: str, antialias: bool, color: Tuple[int,int,int]) -> Any: ...
    def wait(self, ms: int) -> None: ...
    def quit(self) -> None: ...

class ControlAdapter:
    def poll(self) -> List[Event]: ...
    def mouse_pos(self) -> Tuple[int,int]: ...
    def right_mouse_pressed(self) -> bool: ...
    def is_quit(self, ev: Event) -> bool: ...
    def is_keydown_escape(self, ev: Event) -> bool: ...
    def is_mouse_button_up(self, ev: Event) -> bool: ...
    # simple sound
    def sound_available(self) -> bool: ...
    def ensure_sound(self) -> bool: ...
    def load_sound(self, path: str) -> Any: ...
    def play_sound(self, snd: Any) -> None: ...

# ---- Concrete pygame-backed adapters ----

class PygameGraphicsAdapter(GraphicsAdapter):
    def __init__(self) -> None:
        import pygame  # local import to keep upper layers clean
        self.pg = pygame
        try:
            self.pg.init()
        except Exception:
            pass

    def init(self) -> None:
        try:
            self.pg.init()
        except Exception:
            pass

    def set_caption(self, title: str) -> None:
        self.pg.display.set_caption(title)

    def create_window(self, size: Tuple[int,int]) -> Any:
        return self.pg.display.set_mode(size)

    def fill(self, surface: Any, color: Tuple[int,int,int]) -> None:
        surface.fill(color)

    def flip(self) -> None:
        self.pg.display.flip()

    def draw_rect(self, surface: Any, color: Tuple[int,int,int], rect: Tuple[int,int,int,int], width: int = 0) -> None:
        self.pg.draw.rect(surface, color, self.pg.Rect(*rect), width)

    def blit(self, surface: Any, img: Any, dest: Tuple[int,int]) -> None:
        surface.blit(img, dest)

    def load_image(self, path: str) -> Any:
        return self.pg.image.load(path)

    def scale(self, img: Any, size: Tuple[int,int]) -> Any:
        return self.pg.transform.scale(img, size)

    def smoothscale(self, img: Any, size: Tuple[int,int]) -> Any:
        return self.pg.transform.smoothscale(img, size)

    def rotate(self, img: Any, angle: float) -> Any:
        return self.pg.transform.rotate(img, angle)

    def make_surface(self, size: Tuple[int,int], color: Optional[Tuple[int,int,int]] = None) -> Any:
        surf = self.pg.Surface(size)
        if color is not None:
            surf.fill(color)
        return surf

    def font(self, name: Optional[str], size: int) -> Any:
        return self.pg.font.Font(name, size)

    def render_text(self, font: Any, text: str, antialias: bool, color: Tuple[int,int,int]) -> Any:
        return font.render(text, antialias, color)

    def wait(self, ms: int) -> None:
        self.pg.time.wait(ms)

    def quit(self) -> None:
        self.pg.quit()

class PygameControlAdapter(ControlAdapter):
    def __init__(self) -> None:
        import pygame
        self.pg = pygame
        try:
            # sound can fail in headless; we'll lazy-init in ensure_sound()
            self.pg.init()
        except Exception:
            pass

    # ---- events ----
    def poll(self) -> List[Event]:
        evs: List[Event] = []
        for e in self.pg.event.get():
            if e.type == self.pg.QUIT:
                evs.append({"type": "QUIT"})
            elif e.type == self.pg.KEYDOWN:
                keyname = "ESCAPE" if e.key == self.pg.K_ESCAPE else str(e.key)
                evs.append({"type": "KEYDOWN", "key": keyname})
            elif e.type == self.pg.MOUSEBUTTONUP:
                evs.append({"type": "MOUSEBUTTONUP", "pos": self.pg.mouse.get_pos()})
        return evs

    def mouse_pos(self) -> Tuple[int,int]:
        return self.pg.mouse.get_pos()

    def right_mouse_pressed(self) -> bool:
        btns = self.pg.mouse.get_pressed(3)
        # pygame returns (left, middle, right)
        return bool(btns[2]) if btns else False

    def is_quit(self, ev: Event) -> bool:
        return ev.get("type") == "QUIT"

    def is_keydown_escape(self, ev: Event) -> bool:
        return ev.get("type") == "KEYDOWN" and ev.get("key") == "ESCAPE"

    def is_mouse_button_up(self, ev: Event) -> bool:
        return ev.get("type") == "MOUSEBUTTONUP"

    # ---- sound ----
    def sound_available(self) -> bool:
        try:
            return self.pg.mixer.get_init() is not None
        except Exception:
            return False

    def ensure_sound(self) -> bool:
        if self.sound_available():
            return True
        try:
            self.pg.mixer.init(44100, -16, 2, 512)
            return True
        except Exception:
            return False

    def load_sound(self, path: str) -> Any:
        return self.pg.mixer.Sound(path)

    def play_sound(self, snd: Any) -> None:
        try:
            snd.play()
        except Exception:
            pass
