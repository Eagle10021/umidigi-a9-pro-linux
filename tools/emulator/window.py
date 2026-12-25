"""Shows the emulated phone: its screen, read straight from the emulator's memory, and what it says. window.py RAM-FILE LOG"""
import mmap, os, re, sys
from PyQt6.QtCore import QTimer, Qt
from PyQt6.QtGui import QFont, QImage, QPainter, QTextCursor
from PyQt6.QtWidgets import QApplication, QHBoxLayout, QPlainTextEdit, QWidget
W, H, AT = 1080, 2340, 0x10000000
ram, log = sys.argv[1:3]


class Phone(QWidget):
    def __init__(self):
        super().__init__(); self.map = None; self.old = None; self.picture = None; self.setFixedSize(414, 897)
    def look(self):
        if self.map is None and os.path.exists(ram) and os.path.getsize(ram) > AT + W * H * 4: self.map = mmap.mmap(os.open(ram, os.O_RDONLY), 0, prot=mmap.PROT_READ)
        if self.map is None: return
        b = self.map[AT:AT + W * H * 4]
        if b != self.old: self.old = b; self.picture = QImage(b, W, H, W * 4, QImage.Format.Format_RGB32).scaled(self.size() * self.devicePixelRatio(), Qt.AspectRatioMode.IgnoreAspectRatio, Qt.TransformationMode.SmoothTransformation); self.update()
    def paintEvent(self, e):
        p = QPainter(self); p.fillRect(self.rect(), Qt.GlobalColor.black); self.picture and p.drawImage(self.rect(), self.picture)


app = QApplication(sys.argv); app.setApplicationName("The phone in the emulator"); box = QWidget(); box.setWindowTitle("The phone in the emulator"); row = QHBoxLayout(box); row.setContentsMargins(0, 0, 0, 0); row.setSpacing(0); phone = Phone(); words = QPlainTextEdit(readOnly=True); words.setFont(QFont("JetBrains Mono", 9)); words.setMinimumWidth(760); words.setMaximumBlockCount(4000)
words.setStyleSheet("background:#111113;color:#ecebe6;border:0;padding:12px"); box.setStyleSheet("background:#111113"); row.addWidget(phone); row.addWidget(words); place = 0


def tick():
    global place
    phone.look()
    try:
        with open(log, "rb") as f: f.seek(place); b = f.read(); place += len(b)
    except OSError: return
    if b: words.moveCursor(QTextCursor.MoveOperation.End); words.insertPlainText(re.sub(r"\x1b(\[[0-9;?]*[ -/]*[@-~]|\][^\x07\x1b]*(\x07|\x1b\\)|.)", "", b.decode(errors="replace")).replace("\r", "")); words.moveCursor(QTextCursor.MoveOperation.End); words.moveCursor(QTextCursor.MoveOperation.StartOfLine)


t = QTimer(); t.timeout.connect(tick); t.start(33); box.show(); sys.exit(app.exec())
