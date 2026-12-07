| engine | integrity token bytes (attempts) | SABR status with token | SABR status without | init ms | mint ms | peak private MiB |
|---|---|---|---|---|---|---|
| 23:08 quickjs-ng-x86 | 66 () | ATTESTATION_PENDING/ATTESTATION_REQUIRED | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 350 | 2.0 | 6.0 |
| 23:21 quickjs-ng-x86 | 68 () | ATTESTATION_PENDING/ATTESTATION_REQUIRED | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 352 | 2.0 | 6.3 |
| 23:22 quickjs-ng-x86 | 68 (68, 68, 68, 68) | ATTESTATION_PENDING/ATTESTATION_REQUIRED | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 348 | 2.0 | 6.2 |
| 23:23 quickjs-ng-x86 | 64 (64) | OK | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 348 | 2.0 | 6.0 |
| 23:24 quickjs-ng-x64 | 64 (64) | OK | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 297 | 1.9 | 7.5 |
| 23:24 escargot-x86 | 66 (66, 66 (visitor changed), 66 (visitor changed), 68 (visitor changed)) | ATTESTATION_PENDING/ATTESTATION_REQUIRED | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 325 | 1.8 | 11.6 |
| 23:24 escargot-x64 | 66 (66, 66 (visitor changed), 68 (visitor changed), 66 (visitor changed)) | ATTESTATION_PENDING/ATTESTATION_REQUIRED | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 333 | 1.9 | 22.7 |
| 23:25 hermes-x64 | 0 (0, 0 (visitor changed), 0 (visitor changed), 0 (visitor changed)) | not run | not run | n/a | n/a | n/a |
| 23:25 node-ref | 64 (64) | OK | ATTESTATION_PENDING/ATTESTATION_REQUIRED | n/a | n/a | n/a |
| 23:26 escargot-x86 | 64 (68, 68 (visitor changed), 64 (visitor changed)) | OK | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 322 | 1.8 | 11.6 |
| 23:27 escargot-x64 | 64 (64) | OK | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 347 | 1.9 | 22.6 |
| 23:29 quickjs-ng-x86 | 64 (68, 68 (visitor changed), 64 (visitor changed)) | OK | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 350 | 2.0 | 6.0 |
| 23:29 jsc-cloop-x86 | 64 (64) | OK | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 392 | 8.1 | 37.7 |
| 23:29 jsc-jit-slim-x64 | 64 (64) | OK | ATTESTATION_PENDING/ATTESTATION_REQUIRED | 195 | 8.0 | 120.2 |
