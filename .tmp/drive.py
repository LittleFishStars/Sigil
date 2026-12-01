import json, subprocess, sys, threading, time
events = [json.loads(l) for l in sys.argv[2].strip().splitlines()]
p = subprocess.Popen(["./build/sigil-cpp", "--serve", sys.argv[1]],
                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
out = []
def feed():
    for ev in events:
        p.stdin.write(json.dumps(ev) + "\n")
    p.stdin.flush()
threading.Thread(target=feed, daemon=True).start()
deadline = time.time() + 12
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
p.stdin.close()
try:
    p.wait(timeout=2)
except subprocess.TimeoutExpired:
    p.kill()
print("\n".join(out))
