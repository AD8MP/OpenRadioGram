import json, sys
cases = json.load(open(sys.argv[1])); a = json.load(open(sys.argv[2])); b = json.load(open(sys.argv[3]))
bad = 0
for i, (c, x, y) in enumerate(zip(cases, a, b)):
    if isinstance(x, float) and float(x) == y: continue
    if x != y and not (isinstance(x, (int, float)) and isinstance(y, (int, float)) and x == y):
        bad += 1
        if bad <= int(sys.argv[4] if len(sys.argv) > 4 else 15):
            print("#", i, c[0], json.dumps(c[1], ensure_ascii=False)[:150])
            print("  py :", json.dumps(x, ensure_ascii=False)[:600])
            print("  cpp:", json.dumps(y, ensure_ascii=False)[:600])
print("mismatches:", bad, "of", len(cases))
