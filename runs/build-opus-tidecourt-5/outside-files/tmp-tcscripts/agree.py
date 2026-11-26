import subprocess, sys
from concurrent.futures import ThreadPoolExecutor
E=sys.argv[1]; MS=sys.argv[2]
P=[l.strip() for l in open('/tmp/tcscripts/positions.txt') if l.strip()]
def f(p):
    m=subprocess.run([E,'move',p,MS],capture_output=True,text=True).stdout.strip()
    a=subprocess.run([E,'analyze',p,MS],capture_output=True,text=True).stdout.split()
    return m==a[0]
with ThreadPoolExecutor(3) as ex: r=list(ex.map(f,P))
print("agree",sum(r),"/",len(r))
