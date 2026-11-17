import csv, re, sys, itertools
root = sys.argv[1]
hdr = open(f"{root}/vmoji/led-matrix.h").read()
names = {int(g): n for n, g in re.findall(r"#define ([LR]\d) (\d+)", hdr)}
rows = list(csv.DictReader(open(f"{root}/tools/dashboard/pixel-walk.csv")))
S = {(int(r["row"]), int(r["col"])): int(r["score"]) for r in rows}
rg = {int(r["row"]): int(r["row_gpio"]) for r in rows}
cg = {int(r["col"]): int(r["col_gpio"]) for r in rows}
print("    " + " ".join(f"{names[cg[c]]:>2}" for c in range(8)))
for r in range(8):
    print(f"{names[rg[r]]:>3} " + " ".join(f"{S[r,c]:>2}" for c in range(8)))
# does (#R lines in path) fully determine the score?
by = {}
for (r, c), s in S.items():
    k = (names[rg[r]][0] == "R") + (names[cg[c]][0] == "R")
    by.setdefault(k, set()).add(s)
print("score by number of R lines in the path:", by)
# chance that a random split lands exactly on L/R
print("splits of 16 lines into 8/8 groups:", len(list(itertools.combinations(range(16), 8))) // 2)
# series-resistance model, if score were proportional to current
a = (1/5)/2; print(f"L line={a:.3f}; R from mixed={1/3-a:.3f}; R from RR={(1/2)/2:.3f}; R/L ratio {(1/3-a)/a:.2f}..{.25/a:.2f}")
# Compare with the commonly published 1088AS/788BS pinout
drow = [9,14,8,12,1,7,2,5]; dcol = [13,3,4,10,6,11,15,16]
pin = lambda n: 9 - int(n[1]) if n[0] == "L" else 8 + int(n[1])
print("fw cols -> pkg pins", [pin(names[cg[c]]) for c in range(8)], "published rows", drow)
print("fw rows -> pkg pins", [pin(names[rg[r]]) for r in range(8)], "published cols reversed", dcol[::-1])
