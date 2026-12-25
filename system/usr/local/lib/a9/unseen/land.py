"""The landscape: hills in, a picture of its contour lines out. No window in here, so it can be timed and looked at anywhere."""
import ctypes, os, pathlib
os.environ.setdefault("OMP_WAIT_POLICY", "passive")          # helpers sleep between pictures instead of spinning
import numpy as np
C = ctypes.CDLL(str(pathlib.Path(__file__).with_name("libland.so"))); C.land.restype = None


class Land:
    def __init__(self, w=432, h=640): self.size(w, h)
    def size(self, w, h):
        self.w, self.h = w, h; self.x = np.linspace(0, 1, w, dtype="f4"); self.y = np.linspace(0, h / w, h, dtype="f4"); self.tall = h / w
    def picture(self, hills, t, tilt=(0, 0), shake=0.):
        """hills: (x, y, height, width, colour) with x from 0 to 1 and y in the same measure."""
        x, y = self.x + tilt[0], self.y + tilt[1]; n = len(hills); a = np.empty((n + 3, self.w), "f4"); b = np.empty((n + 3, self.h), "f4"); c = np.empty((n + 3, 3), "f4")
        for i, (hx, hy, high, wide, colour) in enumerate(hills): a[i] = np.exp(-((x - hx) / wide) ** 2) * high; b[i] = np.exp(-((y - hy) / wide) ** 2); c[i] = colour
        for i, (p, q, s, u) in enumerate(((5.1, 3.7, .11, .2), (8.3, 6.1, -.13, .06), (2.7, 9.2, .09, .035))): a[n + i] = (1 + np.sin(x * p + t * s + i)) * u; b[n + i] = 1 + np.sin(y * q - t * s * .8 + 2 * i); c[n + i] = (120, 120, 116)            # the ground itself, never quite still
        out = np.empty((self.h, self.w, 3), "u1"); at = lambda v: v.ctypes.data_as(ctypes.c_void_p); C.land(self.w, self.h, n + 3, at(a), at(b), at(c), ctypes.c_float(t % 6283.185), ctypes.c_float(shake), at(out)); return out
