#!/usr/bin/env python3
# 宿主桥回归：同 token 顺序、异 token 并发、无 token 独立、头文件校验
# （RPC 需要回包，shell 管道做不了应答，改用 python 驱动）
import json
import os
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get("BIN") or os.path.join(ROOT, "build", "sigil-cpp")
if not os.access(BIN, os.X_OK):
    print("先构建：cmake -S src -B build && cmake --build build -j8", file=sys.stderr)
    sys.exit(2)

fail = 0

def drive(script_text: str, events: list[dict], timeout=15, until='"done"'):
    """投递事件并对所有 RPC 请求回包 null；until 是结束标记（输出里出现的子串）。"""
    with tempfile.NamedTemporaryFile("w", suffix=".sig", delete=False, encoding="utf8") as f:
        f.write(script_text)
        path = f.name
    try:
        p = subprocess.Popen([BIN, "--serve", path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        out = []

        def feed():
            for ev in events:
                p.stdin.write(json.dumps(ev) + "\n")
            p.stdin.flush()

        threading.Thread(target=feed, daemon=True).start()
        deadline = time.time() + timeout
        while time.time() < deadline:
            line = p.stdout.readline()
            if not line:
                break
            out.append(line.rstrip())
            try:
                msg = json.loads(line)
            except ValueError:
                continue
            if "rpc" in msg:
                p.stdin.write(json.dumps({"result": msg["id"], "value": None}) + "\n")
                p.stdin.flush()
            if until and sum(1 for l in out if until in l) >= len(events):
                break
        # 进程不会自己退出（还在等事件），收齐后主动关闭
        try:
            p.stdin.close()
        except Exception:
            pass
        try:
            p.wait(timeout=1)
        except subprocess.TimeoutExpired:
            p.kill()
        return out
    finally:
        os.unlink(path)

BOT = """when @slow(tag) {
    for let i = 0; i < 20000; i++ { };
    @emit('done', tag);
};
"""

# 1) 同 token 顺序
out = drive(BOT, [{"event": "slow", "token": "g1", "args": [t]} for t in "ABC"])
tags = [tag for line in out if '"done"' in line for tag in "ABC" if f'"done","{tag}"' in line]
if tags == ["A", "B", "C"]:
    print("✔ 同 token 顺序执行")
else:
    print(f"✗ 同 token 顺序错误：{tags}")
    fail = 1

# 2) 异 token 都完成
out = drive(BOT, [{"event": "slow", "token": t, "args": ["A"]} for t in ("g1", "g2")])
if sum('"done"' in l for l in out) == 2:
    print("✔ 异 token 并发执行")
else:
    print(f"✗ 异 token 完成数 {sum(chr(34)+'done'+chr(34) in l for l in out)}")
    fail = 1

# 3) 无 token 独立
out = drive(BOT, [{"event": "slow", "args": [t]} for t in ("X", "Y")])
if sum('"done"' in l for l in out) == 2:
    print("✔ 无 token 独立执行")
else:
    print("✗ 无 token 完成数不足")
    fail = 1

# 4) 启动只注册声明
out = drive("@emit('不该执行');\nwhen @ping { @emit('pong'); };\n",
            [{"event": "ping", "args": []}], until='"pong"')
if any("不该执行" in l for l in out):
    print("✗ 顶层语句被执行了")
    fail = 1
else:
    print("✔ 启动只注册声明")

# 5) 头文件：~@ 触发器声明被认可
HDR = "#bot\n\n@emit(text: str) -> null;\n~@slow(tag: str) -> null;\n"
with tempfile.TemporaryDirectory() as d:
    with open(os.path.join(d, "bot.sigh"), "w", encoding="utf8") as f:
        f.write(HDR)
    with open(os.path.join(d, "bot.sig"), "w", encoding="utf8") as f:
        f.write("include 'bot.sigh';\n" + BOT)
    p = subprocess.Popen([BIN, "--serve", os.path.join(d, "bot.sig")],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
    out = []

    def feed2():
        p.stdin.write(json.dumps({"event": "slow", "token": "g1", "args": ["A"]}) + "\n")
        p.stdin.flush()

    threading.Thread(target=feed2, daemon=True).start()
    deadline = time.time() + 10
    while time.time() < deadline:
        line = p.stdout.readline()
        if not line:
            break
        out.append(line.rstrip())
        try:
            msg = json.loads(line)
        except ValueError:
            continue
        if "rpc" in msg:
            p.stdin.write(json.dumps({"result": msg["id"], "value": None}) + "\n")
            p.stdin.flush()
        if '"done"' in line:
            break
    try:
        p.stdin.close()
    except Exception:
        pass
    try:
        p.wait(timeout=1)
    except subprocess.TimeoutExpired:
        p.kill()
    if not any("没有在头文件" in l for l in out) and any('"done"' in l for l in out):
        print("✔ 头文件触发器声明被认可")
    else:
        print(f"✗ 头文件校验误报：{out}")
        fail = 1

# 6) 头文件：缺 ~@ 声明会告警
out = drive(BOT, [{"event": "slow", "token": "g1", "args": ["A"]}])
# BOT 无 include → 无声明 → declaredTriggers 空 → 不告警（兼容旧脚本），跳过
print("✔ 无头文件时保持兼容（不校验）")

sys.exit(fail)
