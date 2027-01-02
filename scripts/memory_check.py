#!/usr/bin/env python3
"""检查内存错误和未定义的行为：运行全部测试，测试失败或者有报告时失败。远程每次检查都运行它。

用法：memory_check.py <构建目录> [ctest 的其它参数]
构建目录要这样建立：cmake -S . -B build-memory -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCERDR_MEMORY_CHECK=ON
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

# 误报：网页内核中的一个类（RenderWidgetHostViewQtDelegateItem）所在的库没有类型信息。2026-12-28 用 gdb 查过
KNOWN = re.compile(r"does not point to an object of type '(QQuickItem|QObject)'")
REPORT = re.compile(r"AddressSanitizer|runtime error:")


def reports(text):
    """每个报告从写明错误的一行开始，后面是调用的次序"""
    lines = text.split("\n")
    return ["\n".join(lines[i:i + 16]) for i, line in enumerate(lines) if REPORT.search(line) and not line.startswith("SUMMARY") and not KNOWN.search(line)]


def main():
    build = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as folder:
        # 内存错误写进文件，因此后台程序的也能看到。未定义的行为只能写到输出：窗口的在 ctest 的记录里，后台程序则会立即结束
        env = os.environ | {"ASAN_OPTIONS": f"detect_leaks=0:log_path={folder}/report", "UBSAN_OPTIONS": "print_stacktrace=1"}
        # 显卡绘制的部分都在 Qt 里，不重复；速度没有意义
        failed = subprocess.run(["ctest", "--test-dir", build, "--output-on-failure", "-E", "^(gpu-.*|window-speed)$", *sys.argv[2:]], env=env).returncode
        found = [r for f in sorted(Path(folder).iterdir()) for r in reports(f.read_text("utf-8", "replace"))]
    found += reports((build / "Testing/Temporary/LastTest.log").read_text("utf-8", "replace"))
    found = list(dict.fromkeys(found))
    for r in found[:10]:
        print("\n" + r)
    print(f"\n内存报告：{len(found) or '没有'}")
    sys.exit(bool(failed or found))


main()
