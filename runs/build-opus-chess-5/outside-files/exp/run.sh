cd /private/tmp/castle-batch/998e3238-5190-49bf-b8b9-9f19b5ee68a0/build-opus-chess-5
for x in A B C D; do echo "$x: $(python3 tools/match.py work/castle exp/$x backup/v18 60 150 6 2>&1 | cut -c1-20)"; done
