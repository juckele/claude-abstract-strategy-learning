s=open('engine.c').read()
s=s.replace("    if(stopped) break;\n    if(abs(bs)>MATE-200","    if(getenv(\"DBG\")) fprintf(stderr,\"d%d nodes %llu sc %d t %.0f\\n\",d,(unsigned long long)nodes,bs,now()-tstart);\n    if(stopped) break;\n    if(abs(bs)>MATE-200")
open('engine.c','w').write(s)
