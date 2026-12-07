| config | cold preprocess | cold peak WS MB | WS after destroy MB | cached load | 100×n | cached peak WS MB | cached loaded WS MB | BotGuard peak WS MB | cached private MB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| no FTL, small-heap GC tuning | 1.35 s | 258 | 250 | 194 ms | 36 ms | 109 | 109 | 39 | 320 |
| no FTL, GC tuning, lazy JIT (thresholds x20) | 1.53 s | 228 | 203 | 193 ms | 43 ms | 82 | 82 | 29 | 304 |
| no FTL, GC tuning, lazy JIT, 8 MB JIT pool | 1.51 s | 227 | 204 | 193 ms | 44 ms | 82 | 82 | 29 | 303 |
