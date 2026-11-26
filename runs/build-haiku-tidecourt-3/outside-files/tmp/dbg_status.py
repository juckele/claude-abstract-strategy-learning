import urllib.request, urllib.parse
for p in ["....l.../......../......../......../......../......../......../....L... P - - 99"]:
    print(urllib.request.urlopen(urllib.request.Request("http://127.0.0.1:29959/status", data=urllib.parse.urlencode({"position": p}).encode())).read().decode())
