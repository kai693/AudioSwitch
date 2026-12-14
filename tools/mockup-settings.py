"""Renders the settings-window mockups into docs/.

Drawn at 3x and downsampled, so the rounded corners and the chips come out smooth. Segoe UI for Latin,
Microsoft YaHei UI for Chinese: Windows' own pairing for a zh-CN desktop.

    python tools/mockup-settings.py
"""
import os

from PIL import Image, ImageDraw, ImageFont

OUT_DIR = "docs"
SCALE = 3          # supersampling
FINAL = 2          # the images are saved at this multiple of the layout size
W, H = 900, 660    # layout size in logical pixels

# Palette: the OSD card's dark grey, plus the shell's accent.
BG = (32, 32, 32)
CARD = (43, 43, 43)
ROW_HOVER = (52, 52, 52)
LINE = (58, 58, 58)
TEXT = (242, 242, 242)
DIM = (168, 168, 168)
FAINT = (128, 128, 128)
ACCENT = (76, 194, 255)
DANGER = (255, 107, 107)
CHIP = (58, 58, 58)
CHIP_EDGE = (74, 74, 74)

FONTS = {}


def font(size, bold=False):
    key = (size, bold)
    if key not in FONTS:
        path = "C:/Windows/Fonts/msyhbd.ttc" if bold else "C:/Windows/Fonts/msyh.ttc"
        FONTS[key] = ImageFont.truetype(path, int(size * SCALE))
    return FONTS[key]


class Canvas:
    def __init__(self):
        self.img = Image.new("RGB", (W * SCALE, H * SCALE), BG)
        self.draw = ImageDraw.Draw(self.img)

    def s(self, value):
        return value * SCALE

    def round_rect(self, box, radius, fill=None, outline=None, width=1):
        self.draw.rounded_rectangle(
            [self.s(box[0]), self.s(box[1]), self.s(box[2]), self.s(box[3])],
            radius=self.s(radius), fill=fill, outline=outline, width=int(width * SCALE),
        )

    def text(self, xy, value, size, color=TEXT, bold=False, anchor="la"):
        self.draw.text((self.s(xy[0]), self.s(xy[1])), value, font=font(size, bold), fill=color, anchor=anchor)

    def measure(self, value, size, bold=False):
        return self.draw.textlength(value, font=font(size, bold)) / SCALE

    def chip(self, x, y, value, color=TEXT, border=CHIP_EDGE, h=24, pad=9, size=11.5, bold=False):
        """A key-cap style pill; returns its width."""
        w = self.measure(value, size, bold) + pad * 2
        self.round_rect((x, y, x + w, y + h), 6, fill=CHIP, outline=border)
        self.text((x + pad, y + h / 2), value, size, color, bold, anchor="lm")
        return w


def speaker(draw, x, y, size, color=(232, 232, 232)):
    """Small speaker glyph inside a `size` box at (x, y), unscaled coordinates are already multiplied."""
    s = size
    draw.rectangle([x + s * 0.06, y + s * 0.36, x + s * 0.30, y + s * 0.64], fill=color)
    draw.polygon(
        [
            (x + s * 0.28, y + s * 0.40),
            (x + s * 0.58, y + s * 0.20),
            (x + s * 0.58, y + s * 0.80),
            (x + s * 0.28, y + s * 0.60),
        ],
        fill=color,
    )
    for radius in (0.16, 0.30):
        box = [x + s * (0.58 - radius), y + s * (0.5 - radius), x + s * (0.58 + radius), y + s * (0.5 + radius)]
        draw.arc(box, start=-52, end=52, fill=color, width=int(s * 0.07))


def microphone(draw, x, y, size, color=(232, 232, 232)):
    s = size
    draw.rounded_rectangle(
        [x + s * 0.34, y + s * 0.12, x + s * 0.58, y + s * 0.52], radius=int(s * 0.12), fill=color
    )
    draw.arc(
        [x + s * 0.20, y + s * 0.30, x + s * 0.72, y + s * 0.68], start=0, end=180, fill=color,
        width=int(s * 0.07)
    )
    draw.line([x + s * 0.46, y + s * 0.66, x + s * 0.46, y + s * 0.82], fill=color, width=int(s * 0.07))
    draw.line([x + s * 0.32, y + s * 0.82, x + s * 0.60, y + s * 0.82], fill=color, width=int(s * 0.07))


def checkbox(c, x, y, checked, size=14):
    box = (x, y, x + size, y + size)
    c.round_rect(box, 4, fill=ACCENT if checked else None, outline=None if checked else (100, 100, 100), width=1.2)
    if checked:
        c.draw.line(
            [c.s(x + size * 0.26), c.s(y + size * 0.52), c.s(x + size * 0.44), c.s(y + size * 0.70),
             c.s(x + size * 0.76), c.s(y + size * 0.30)],
            fill=(20, 30, 40), width=int(1.6 * SCALE), joint="curve",
        )


def device_row(c, top, name, key, is_default, in_cycle, hover=False, conflict=False, note=None):
    """One device line; returns the y after the row (or after the note line)."""
    x0, x1 = 24, W - 24
    height = 46
    if hover:
        c.round_rect((x0, top, x1, top + height), 8, fill=ROW_HOVER)
    elif note:
        c.round_rect((x0, top, x1, top + height), 8, fill=(46, 40, 40))

    # Kind icon.
    icon = ImageDraw.Draw(c.img)
    if name.startswith("麦克风"):
        microphone(icon, c.s(38), c.s(top + 13), c.s(20))
    else:
        speaker(icon, c.s(38), c.s(top + 15), c.s(18))

    c.text((68, top + height / 2), name, 13.5, TEXT, anchor="lm")

    right = x1 - 14
    if in_cycle:
        box = 14
        bx = right - box
        checkbox(c, bx, top + (height - box) / 2, True)
        right = bx - 10

    chip_w = c.measure(key, 11.5) + 18
    c.chip(right - chip_w, top + (height - 24) / 2, key, DANGER if conflict else TEXT,
           DANGER if conflict else CHIP_EDGE)
    right -= chip_w + 10

    if is_default:
        dot_r = 4
        label = "默认"
        lw = c.measure(label, 11)
        dx = right - lw - 12
        c.draw.ellipse(
            [c.s(dx), c.s(top + height / 2 - dot_r), c.s(dx + dot_r * 2), c.s(top + height / 2 + dot_r)],
            fill=ACCENT,
        )
        c.text((dx + 10, top + height / 2), label, 11, ACCENT, anchor="lm")

    y = top + height
    if note:
        c.text((68, y + 10), note, 11.5, DANGER, anchor="la")
        y += 30
    return y


def section(c, y, title, right_text=None):
    c.text((24, y), title, 13, DIM, bold=True)
    if right_text:
        c.text((W - 24, y), right_text, 11.5, FAINT, anchor="ra")
    return y + 24


def footer(c, path_text, primary="保存并生效"):
    y = H - 62
    c.draw.line([c.s(24), c.s(y), c.s(W - 24), c.s(y)], fill=LINE, width=SCALE)

    btn_w, btn_h = 108, 34
    bx = W - 24 - btn_w
    c.round_rect((bx, y + 14, bx + btn_w, y + 14 + btn_h), 6, fill=ACCENT)
    c.text((bx + btn_w / 2, y + 14 + btn_h / 2), primary, 12.5, (18, 28, 38), bold=True, anchor="mm")

    bx2 = bx - 12 - 78
    c.round_rect((bx2, y + 14, bx2 + 78, y + 14 + btn_h), 6, fill=None, outline=(86, 86, 86), width=1)
    c.text((bx2 + 39, y + 14 + btn_h / 2), "关闭", 12.5, TEXT, anchor="mm")

    c.text((24, y + 31), path_text, 11, FAINT, anchor="lm")


def window_chrome(c, title="AudioSwitch 设置"):
    """Title bar strip with the three caption buttons, to place the mockup in a real frame."""
    c.draw.rectangle([0, 0, c.s(W), c.s(32)], fill=(28, 28, 28))
    c.text((16, 16), title, 12, DIM, anchor="lm")
    for i in range(3):
        x = W - 24 - i * 46
        if i == 0:      # close
            c.draw.line([c.s(x - 5), c.s(11), c.s(x + 5), c.s(21)], fill=DIM, width=SCALE)
            c.draw.line([c.s(x - 5), c.s(21), c.s(x + 5), c.s(11)], fill=DIM, width=SCALE)
        elif i == 1:    # maximize
            c.draw.rectangle([c.s(x - 5), c.s(11), c.s(x + 5), c.s(21)], outline=DIM, width=SCALE)
        else:           # minimize
            c.draw.line([c.s(x - 5), c.s(20), c.s(x + 5), c.s(20)], fill=DIM, width=SCALE)
    return 32


def header(c, top):
    c.round_rect((24, top + 14, 58, top + 48), 9, fill=ACCENT)
    icon = ImageDraw.Draw(c.img)
    speaker(icon, c.s(33), c.s(top + 21), c.s(16), color=(255, 255, 255))
    c.text((70, top + 20), "AudioSwitch", 19, TEXT, bold=True, anchor="la")
    c.text((70, top + 48), "按一下快捷键，换掉 Windows 的默认播放 / 录音设备", 12, DIM, anchor="la")

    pill_w, pill_h = 78, 24
    px, py = W - 24 - pill_w, top + 24
    c.round_rect((px, py, px + pill_w, py + pill_h), 12, fill=(38, 58, 44))
    c.draw.ellipse([c.s(px + 12), c.s(py + 9), c.s(px + 20), c.s(py + 17)], fill=(90, 200, 120))
    c.text((px + 26, py + pill_h / 2), "运行中", 11.5, (140, 220, 165), anchor="lm")
    return top + 84


def options(c, y):
    # Screen hints.
    c.text((24, y + 4), "屏幕提示", 12.5, TEXT, bold=True)
    cx = 110
    for label, checked in (("切换设备时", True), ("出问题时", True), ("游戏全屏时", False)):
        checkbox(c, cx, y + 4, checked)
        c.text((cx + 20, y + 11), label, 12, DIM if not checked else TEXT, anchor="lm")
        cx += 20 + c.measure(label, 12) + 28
    return y + 40


def main():
    global H
    os.makedirs(OUT_DIR, exist_ok=True)

    outputs = [
        ("扬声器 (MOONDROP Dawn Pro)", "Ctrl+Alt+1", False, True),
        ("Q27G2S (NVIDIA High Definition Audio)", "Ctrl+Alt+2", False, False),
        ("扬声器 (HECATE G1500 BAR)", "Alt+1", True, True),
        ("X5 Plus (NVIDIA High Definition Audio)", "Ctrl+Alt+4", False, True),
        ("扬声器 (EPOS Audio Device)", "Alt+2", False, False),
    ]
    inputs = [
        ("麦克风 (HECATE G1500 BAR)", "Ctrl+Alt+Shift+1", True, True),
        ("麦克风 (EPOS Audio Device)", "Ctrl+Alt+Shift+2", False, True),
    ]

    # ---- 1. normal ----
    H = 660
    c = Canvas()
    y = window_chrome(c)
    y = header(c, y)
    y = section(c, y, "输出设备", "当前 · 扬声器 (HECATE G1500 BAR)")
    for i, (name, key, default, cycle) in enumerate(outputs):
        y = device_row(c, y, name, key, default, cycle, hover=(i == 2))
    y += 12
    y = section(c, y, "录音设备", "当前 · 麦克风 (HECATE G1500 BAR)")
    for name, key, default, cycle in inputs:
        y = device_row(c, y, name, key, default, cycle)
    y += 16
    y = options(c, y)
    c.text((24, y + 4), "循环切换", 12.5, TEXT, bold=True)
    c.chip(110, y - 4, "Ctrl+Alt+Shift+O", h=24)
    c.text((110 + 150, y + 8), "按顺序走 · 5 个播放设备 / 2 个录音设备", 11.5, FAINT, anchor="lm")
    footer(c, r"%APPDATA%\AudioSwitch\bindings.txt")
    c.img.resize((W * FINAL, H * FINAL), Image.LANCZOS).save(os.path.join(OUT_DIR, "mockup-settings-main.png"))

    # ---- 2. recording a hotkey (the capture strip makes this state a little taller) ----
    H = 716
    c = Canvas()
    y = window_chrome(c)
    y = header(c, y)
    y = section(c, y, "输出设备", "当前 · 扬声器 (HECATE G1500 BAR)")
    for i, (name, key, default, cycle) in enumerate(outputs):
        if i == 2:
            c.round_rect((24, y, W - 24, y + 46), 8, fill=(38, 52, 62), outline=ACCENT, width=1.5)
            speaker(ImageDraw.Draw(c.img), c.s(38), c.s(y + 15), c.s(18))
            c.text((68, y + 23), name, 13.5, TEXT, anchor="lm")
            c.chip(W - 24 - 14 - (c.measure(key, 11.5) + 18), y + 11, key, TEXT, ACCENT)
            y += 46
            # Capture strip under the row.
            c.round_rect((24, y, W - 24, y + 52), 8, fill=(35, 42, 47), outline=(60, 80, 92), width=1)
            c.text((40, y + 26), "按下新的组合键…", 12.5, ACCENT, anchor="lm")
            c.text((W - 190, y + 26), "Esc 取消 · Backspace 清除", 11, FAINT, anchor="lm")
            y += 60
        else:
            y = device_row(c, y, name, key, default, cycle)
    y += 12
    y = section(c, y, "录音设备", "当前 · 麦克风 (HECATE G1500 BAR)")
    for name, key, default, cycle in inputs:
        y = device_row(c, y, name, key, default, cycle)
    y += 16
    y = options(c, y)
    c.text((24, y + 4), "循环切换", 12.5, TEXT, bold=True)
    c.chip(110, y - 4, "Ctrl+Alt+Shift+O", h=24)
    c.text((110 + 150, y + 8), "按顺序走 · 5 个播放设备 / 2 个录音设备", 11.5, FAINT, anchor="lm")
    footer(c, r"%APPDATA%\AudioSwitch\bindings.txt")
    c.img.resize((W * FINAL, H * FINAL), Image.LANCZOS).save(
        os.path.join(OUT_DIR, "mockup-settings-recording.png")
    )

    # ---- 3. conflict ----
    H = 660
    c = Canvas()
    y = window_chrome(c)
    y = header(c, y)
    y = section(c, y, "输出设备", "当前 · 扬声器 (HECATE G1500 BAR)")
    for i, (name, key, default, cycle) in enumerate(outputs):
        if i == 2:
            y = device_row(
                c, y, name, key, default, cycle, conflict=True,
                note="被「NVIDIA overlay」占用（nvcontainer.exe 正在运行）· 建议改用 Ctrl+Alt+Shift+0",
            )
        else:
            y = device_row(c, y, name, key, default, cycle)
    y += 12
    y = section(c, y, "录音设备", "当前 · 麦克风 (HECATE G1500 BAR)")
    for name, key, default, cycle in inputs:
        y = device_row(c, y, name, key, default, cycle)
    y += 16
    y = options(c, y)
    c.text((24, y + 4), "循环切换", 12.5, TEXT, bold=True)
    c.chip(110, y - 4, "Ctrl+Alt+Shift+O", h=24)
    c.text((110 + 150, y + 8), "按顺序走 · 5 个播放设备 / 2 个录音设备", 11.5, FAINT, anchor="lm")
    footer(c, r"%APPDATA%\AudioSwitch\bindings.txt")
    c.img.resize((W * FINAL, H * FINAL), Image.LANCZOS).save(
        os.path.join(OUT_DIR, "mockup-settings-conflict.png")
    )

    print("wrote three mockups into", OUT_DIR)


if __name__ == "__main__":
    main()
