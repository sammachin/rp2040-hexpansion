"""Minimal Tildagon hexpansion app — hello world example."""

import app
from app_components import clear_background
from system.eventbus import eventbus
from events.input import Buttons, BUTTON_TYPES, ButtonDownEvent
from system.scheduler.events import RequestForegroundPushEvent


class ExampleApp(app.App):
    def __init__(self, config=None):
        super().__init__()
        self.config = config
        self.buttons = Buttons(self)
        self._fg = False
        self._active = False
        self.counter = 0
        self.port = config.port if config else "?"

    def _on_btn(self, event):
        b = event.button
        if BUTTON_TYPES["CANCEL"] in b:
            eventbus.remove(ButtonDownEvent, self._on_btn, self)
            self._active = False
            self.minimise()
        elif BUTTON_TYPES["UP"] in b:
            self.counter += 1
        elif BUTTON_TYPES["DOWN"] in b:
            self.counter -= 1
        elif BUTTON_TYPES["CONFIRM"] in b:
            self.counter = 0

    def update(self, delta):
        if not self._fg:
            eventbus.emit(RequestForegroundPushEvent(self))
            self._fg = True

    def draw(self, ctx):
        if not self._active:
            eventbus.on(ButtonDownEvent, self._on_btn, self)
            self._active = True

        ctx.save()
        clear_background(ctx)
        ctx.text_align = ctx.CENTER
        ctx.font_size = 20
        ctx.rgb(0.2, 0.7, 1.0).move_to(0, -40).text("RP2040 Hexpansion")
        ctx.font_size = 20
        ctx.rgb(0.3, 0.5, 1.0).move_to(0, -20).text("Port: " + str(self.port))
        ctx.font_size = 32
        ctx.rgb(1, 1, 0).move_to(0, 10).text(str(self.counter))
        ctx.font_size = 12
        ctx.rgb(0.5, 0.5, 0.5).move_to(0, 50).text("UP +1  DN -1  OK reset")
        ctx.restore()


__app_export__ = ExampleApp
