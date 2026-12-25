"""在子进程的标准输入输出上加入延迟，模拟网络。用法：delay_relay.py <毫秒> <命令...>"""
import os, queue, subprocess, sys, threading, time

delay = float(sys.argv[1]) / 1000
child = subprocess.Popen(sys.argv[2:], stdin=subprocess.PIPE, stdout=subprocess.PIPE)


def pump(src, dst, last):
    q = queue.Queue()

    def reader():
        while data := os.read(src, 65536):
            q.put((time.monotonic() + delay, data))
        q.put((time.monotonic() + delay, b""))

    threading.Thread(target=reader, daemon=True).start()
    while True:
        due, data = q.get()
        time.sleep(max(0, due - time.monotonic()))
        if not data:
            break
        view = memoryview(data)
        while view:
            view = view[os.write(dst, view):]
    last()


threading.Thread(target=pump, args=(0, child.stdin.fileno(), child.stdin.close), daemon=True).start()
pump(child.stdout.fileno(), 1, lambda: None)
child.terminate()
