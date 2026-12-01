import json, subprocess, threading, time
p = subprocess.Popen(["./build/sigil-cpp", "--serve", ".tmp/bot.sig"],
                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
print("started", flush=True)
p.stdin.write(json.dumps({"event": "slow", "token": "g1", "args": ["A"]}) + "\n")
p.stdin.flush()
print("sent", flush=True)
deadline = time.time() + 8
while time.time() < deadline:
    line = p.stdout.readline()
    print("got:", repr(line)[:100], flush=True)
    if not line:
        break
    try:
        msg = json.loads(line)
    except ValueError:
        continue
    if "rpc" in msg:
        p.stdin.write(json.dumps({"result": msg["id"], "value": None}) + "\n")
        p.stdin.flush()
        print("replied", flush=True)
        line2 = p.stdout.readline()
        print("after-reply:", repr(line2)[:120], flush=True)
        break
p.kill()
