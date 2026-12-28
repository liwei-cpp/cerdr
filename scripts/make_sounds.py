#!/usr/bin/env python3
"""生成自带的提示音 sounds/*.wav。文件已经在仓库中，只在想改变声音时运行。"""
import array, math, os, wave

RATE = 44100


def tone(freq, seconds, strength):
    """一个音：很快响起，慢慢消失，带一点泛音，听起来像小铃"""
    out = []
    for i in range(int(RATE * seconds)):
        t = i / RATE
        rise = min(1, t / 0.006)
        fall = min(1, (seconds - t) / 0.03)
        parts = ((1, 1, 5), (2, 0.28, 9), (3, 0.10, 14))
        out.append(strength * rise * fall * sum(a * math.exp(-d * t) * math.sin(2 * math.pi * freq * n * t) for n, a, d in parts))
    return out


def save(name, notes):
    """notes 中每一项是 (开始的时间, 频率, 长度, 音量)"""
    samples = [0.0] * int(RATE * max(at + seconds for at, _, seconds, _ in notes))
    for at, freq, seconds, strength in notes:
        for i, v in enumerate(tone(freq, seconds, strength), int(RATE * at)):
            if i < len(samples):
                samples[i] += v
    top = max(abs(v) for v in samples)
    data = array.array("h", (int(v / top * 0.5 * 32767) for v in samples))
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "sounds", name)
    with wave.open(path, "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(data.tobytes())


save("done.wav", [(0, 659.26, 0.45, 0.8), (0.12, 987.77, 0.6, 1)])  # 向上的两个音：做完了
save("blocked.wav", [(0, 783.99, 0.16, 1), (0.17, 783.99, 0.16, 1), (0.34, 1046.5, 0.45, 1)])  # 连敲两下再抬高：需要你
