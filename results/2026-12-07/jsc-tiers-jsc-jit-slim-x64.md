| config | cold preprocess | cold peak WS MB | WS after destroy MB | cached load | 100×n | cached peak WS MB | cached loaded WS MB | BotGuard peak WS MB | cached private MB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| all tiers (default) | 0.88 s | 314 | 314 | 201 ms | 42 ms | 93 | 93 | 39 | 196 |
| no FTL | 0.84 s | 315 | 315 | 200 ms | 42 ms | 94 | 94 | 38 | 203 |
| Baseline only (no DFG/FTL) | 1.61 s | 296 | 296 | 202 ms | 38 ms | 88 | 88 | 29 | 192 |
| Baseline only, no concurrent JIT/GC | 1.65 s | 286 | 92 | 231 ms | 39 ms | 83 | 83 | 28 | 156 |
| interpreter (useJIT=false) | 4.56 s | 235 | 235 | 204 ms | 60 ms | 66 | 66 | 26 | 106 |
| no FTL, small-heap GC tuning | 1.43 s | 277 | 277 | 199 ms | 38 ms | 94 | 94 | 35 | 213 |
| no FTL, GC tuning, lazy JIT (thresholds x20) | 1.67 s | 246 | 246 | 198 ms | 45 ms | 69 | 69 | 28 | 128 |
| no FTL, GC tuning, lazy JIT, 8 MB JIT pool | 1.68 s | 246 | 246 | 200 ms | 48 ms | 70 | 70 | 28 | 128 |
| interpreter, small-heap GC tuning | 5.61 s | 206 | 72 | 198 ms | 77 ms | 65 | 65 | 20 | 98 |
