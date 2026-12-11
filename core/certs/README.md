# cacert.pem

Mozilla's trusted root certificates as curl publishes them: https://curl.se/ca/cacert.pem
(version "Certificate data from Mozilla as of: Thu Dec  3 04:12:02 2026 GMT", sha256
e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12, checked against curl.se/ca/cacert.pem.sha256).
Licence: MPL 2.0 (Mozilla's certdata). On Windows the core trusts these together with the Windows root store,
which only holds the roots Windows has needed so far. To update: download both files again and compare the sum.
