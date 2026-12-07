| config | cold preprocess | cold peak WS MB | WS after destroy MB | cached load | 100×n | cached peak WS MB | cached loaded WS MB | BotGuard peak WS MB | cached private MB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| all tiers (default) | 1.54 s | 321 | 278 | 1013 ms | 35 ms | 111 | 111 | 42 | 319 |
| no FTL | 0.74 s | 286 | 263 | 190 ms | 35 ms | 108 | 108 | 40 | 319 |
| Baseline only (no DFG/FTL) | 1.40 s | 269 | 245 | 195 ms | 35 ms | 99 | 99 | 30 | 341 |
| Baseline only, no concurrent JIT/GC | 1.50 s | 262 | 238 | 221 ms | 37 ms | 97 | 97 | 28 | 333 |
| interpreter (useJIT=false) | 4.05 s | 189 | 170 | 204 ms | 58 ms | 52 | 52 | 24 | 278 |
| interpreter, small-heap GC tuning | 5.35 s | 170 | 41 | 203 ms | 69 ms | 50 | 40 | 19 | 267 |
