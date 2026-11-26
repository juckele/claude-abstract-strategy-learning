import sys
val = {'M': 100, 'C': 300, 'E': 300, 'B': 500, 'S': 900}
rows = sys.argv[1].split(' ')[0].split('/')
s = 0
for row in rows:
    for ch in row:
        u = ch.upper()
        if u in val:
            s += val[u] if ch.isupper() else -val[u]
print(s)
