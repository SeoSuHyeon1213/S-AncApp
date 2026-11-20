"""Mirror of anc::FxLms (AdaptiveFilter.cpp) to check sign/indexing conventions."""
import numpy as np

class History:
    def __init__(self, n):
        self.n = n; self.buf = np.zeros(2 * n); self.pos = 0
    def push(self, x):
        self.pos = self.n - 1 if self.pos == 0 else self.pos - 1
        self.buf[self.pos] = x; self.buf[self.pos + self.n] = x
    def data(self):
        return self.buf[self.pos:self.pos + self.n]
    def oldest(self):
        return self.buf[self.pos + self.n - 1]

class FxLms:
    def __init__(self, L, M):
        self.w = np.zeros(L); self.s = np.zeros(M)
        self.x = History(L); self.xs = History(M); self.xf = History(L); self.u = History(M)
        self.xfE = 0.0; self.uE = 0.0; self.warm = 0; self.rng = np.random.default_rng(1); self.has = False
    def push_u(self, v):
        o = self.u.oldest(); self.uE = max(0.0, self.uE + v*v - o*o); self.u.push(v)
    def identify(self, e, mu):
        u = self.u.data(); r = e - self.s @ u
        self.s += mu * r / (self.uE + 1e-6) * u; self.has = True; return r
    def next_noise(self, level):
        v = self.rng.uniform(-1, 1) * level; self.push_u(v); return v
    def est(self):
        return self.s @ self.u.data()
    def control(self, x):
        xf = self.s @ self.xs.data(); o = self.xf.oldest()
        self.xfE = max(0.0, self.xfE + xf*xf - o*o)
        self.xf.push(xf); self.xs.push(x); self.x.push(x)
        return self.w @ self.x.data()
    def adapt(self, e, mu, leak):
        if self.warm < self.w.size:
            self.warm += 1; return
        g = mu * e / (self.xfE + 1e-4)
        self.w = (1 - leak) * self.w - g * self.xf.data()
    def commit(self, y):
        self.push_u(y)

fs = 12000
L, M = 256, 1024
# true secondary path: 20 ms latency + small lowpass + gain 0.05 (master gain)
lat = int(0.020 * fs)
true_s = np.zeros(M); true_s[lat:lat+5] = 0.05 * np.array([0.2, 0.5, 0.8, 0.4, 0.1])

class Plant:
    def __init__(self): self.u = History(M)
    def err(self, d): return d + true_s @ self.u.data()  # e(n) = d(n) + sum s_k u(n-1-k)
    def out(self, y): self.u.push(y)

rng = np.random.default_rng(7)
def noise_d(n):  # disturbance at error mic: 100 Hz + 160 Hz tones + broadband
    t = n / fs
    return 0.05*np.sin(2*np.pi*100*t) + 0.03*np.sin(2*np.pi*160*t+1) + 0.002*rng.standard_normal()

fx = FxLms(L, M); plant = Plant()

# 1) secondary path ID, 6 s, quiet room (small background noise)
for n in range(6 * fs):
    e = plant.err(0.001 * rng.standard_normal())
    fx.identify(e, 0.05)
    plant.out(fx.next_noise(1.0))
mis = np.sum((fx.s - true_s) ** 2) / np.sum(true_s ** 2)
print(f"S-path misalignment: {10*np.log10(mis):.1f} dB  (peak tap {np.argmax(np.abs(fx.s))}, true {lat+2})")

# 2) feedback FxLMS (single error mic), 10 s
fx.w[:] = 0; fx.x = History(L); fx.xs = History(M); fx.xf = History(L); fx.u = History(M); fx.xfE = 0; fx.warm = 0
plant = Plant()
N = 10 * fs; e_log = np.zeros(N); d_log = np.zeros(N)
for n in range(N):
    d = noise_d(n); e = plant.err(d)
    dhat = e - fx.est()
    y = fx.control(dhat)
    fx.adapt(e, 0.005, 1e-5)
    if not np.isfinite(y) or abs(y) > 8: print("diverged at", n); break
    fx.commit(y); plant.out(y)
    e_log[n] = e; d_log[n] = d
seg = slice(N - 2 * fs, N)
red = 10*np.log10(np.mean(e_log[seg]**2) / np.mean(d_log[seg]**2))
print(f"Feedback FxLMS attenuation (last 2 s): {red:.1f} dB, |W|={np.linalg.norm(fx.w):.3f}")

# 3) feedforward FxLMS: reference = disturbance source picked up earlier (lead) at ref mic
fx.w[:] = 0; fx.x = History(L); fx.xs = History(M); fx.xf = History(L); fx.u = History(M); fx.xfE = 0; fx.warm = 0
plant = Plant(); src = [noise_d(n) for n in range(N + 50)]
for n in range(N):
    ref = src[n + 50]  # ref mic hears noise ~4 ms before it reaches the ear (primary path = delay)
    d = src[n]; e = plant.err(d)
    y = fx.control(ref); fx.adapt(e, 0.005, 1e-5); fx.commit(y); plant.out(y)
    e_log[n] = e; d_log[n] = d
red = 10*np.log10(np.mean(e_log[seg]**2) / np.mean(d_log[seg]**2))
print(f"Feedforward FxLMS attenuation (last 2 s): {red:.1f} dB")
