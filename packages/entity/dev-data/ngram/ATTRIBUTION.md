# Google Books Ngram: English 1-gram frequencies (derived)

`eng-1grams-top100k.tsv` is derived from the **Google Books Ngram Viewer** datasets
(http://books.google.com/ngrams). Source: Google Books Ngram Viewer, English ("eng") 1-grams, dataset version
**20200217** (v3), as listed at https://storage.googleapis.com/books/ngrams/books/datasetsv3.html and
http://storage.googleapis.com/books/ngrams/books/20200217/eng/eng-1-ngrams_exports.html.

Licence: the source compilation is licensed under a Creative Commons Attribution 3.0 Unported License,
https://creativecommons.org/licenses/by/3.0/ (linked, not copied). This file is a modified derivative: counts were
aggregated as described below; no endorsement by Google is implied.

Streamed on 2026-12-06 (UTC; 2026-12-05 local); the compressed files were never stored. Each was piped through
`curl | tee >(sha256) | gzip -dc | aggregate`.

## Derivation

1. For each line `token<TAB>year,match_count,volume_count<TAB>...`, match_count was summed over all years.
2. Only tokens made entirely of ASCII letters (`^[A-Za-z]+$`) were kept. That drops POS-tagged forms (anything with
   `_`), digits, punctuation, apostrophes and hyphens.
3. Case was folded (lowercased); counts of case variants were summed across all 24 files.
4. The list keeps the top 100,000 by count, sorted by count descending, ties by word. Format: `word<TAB>count`.

Totals over all kept tokens: 14,808,229 distinct folded words, 1,587,205,703,973 tokens (used as the
denominator for "Ngram-implied coverage"). The set is sorted by token, so the first files hold number and punctuation
tokens; 1-00000 to 1-00003 and 1-00005 contributed no letter-only tokens.

`eng-1grams-top100k.tsv`: 100,000 lines, 1,606,592 bytes,
sha256 `ab764ae1b38717fe839c8d2242cd2815930ecbbebe3e617b021d4bab10001b22`.

## Files streamed

Every URL is `http://storage.googleapis.com/books/ngrams/books/20200217/eng/<file>`. Byte counts and MD5s match the
server's `Content-Length` and `x-goog-hash: md5` for all 24 files. The sha256 is of the compressed stream as served.

| file | bytes | md5 (base64, = x-goog-hash) | sha256 |
| --- | ---: | --- | --- |
| `1-00000-of-00024.gz` | 265116429 | `0Cm4o0xjQouv6Nw7T2j2pg==` | `d2568b44db1bf33e02b76373aa2861517332c84137ba3a8cee657441496c4b45` |
| `1-00001-of-00024.gz` | 516407175 | `FQmsGrZn+IgjVrynHuNlNQ==` | `ea4828275463479b5acdb055e5f5bea9f9cd518f9613dc3a2ebd84c5d3061e3c` |
| `1-00002-of-00024.gz` | 469613220 | `OpbmEg5/pICwe1yTRFwFFw==` | `1ab1dba104d181b0aa883b0d7831cde48060c1e432204be19bb995c8efa34c1b` |
| `1-00003-of-00024.gz` | 433796325 | `zmcAN8ZC508iHxJIgu/9LA==` | `c4a1d91fb7f29089e247450c768ac7f76b91b5225713ca36ab48fcd1da3e4e06` |
| `1-00004-of-00024.gz` | 470860746 | `2Gg5ceqE69VsUChPr74qeA==` | `799f6e9514c988b7655c9601a8f3abb912bf10741d4ab238a198231b664bd154` |
| `1-00005-of-00024.gz` | 430527082 | `0XE00ylmVLa95EZ3dW1iAg==` | `e59cb5e596ba2a929dbf95fc1a44cb6d8559fc4c857a30e46ed8112ad6205b03` |
| `1-00006-of-00024.gz` | 479124157 | `M48uj3bEwu3JN6V3QJIggA==` | `e0d13c8664bf917a4cf40805a5191125f31275dc2a3d7f106dc132493b94753a` |
| `1-00007-of-00024.gz` | 621693906 | `3XsdnXxyQIGrFaCfNzRfFA==` | `1b9371bccc875ca5cb2ef48cd32e9b86bfe5270f4d3f83257a5d0b98a64c3bb8` |
| `1-00008-of-00024.gz` | 627251491 | `xKHwGwhH0CAN9P/VX0bCGw==` | `684d05885d5e00e60bc85cf03fe857fa4938d1f8e967b037677c5f28384214be` |
| `1-00009-of-00024.gz` | 568490258 | `8bABX/83M0rR+4r86xxMXg==` | `b473a861daa57500f40b4b222b9fc58f9d2f1f64cba34525c28266b0265b22b2` |
| `1-00010-of-00024.gz` | 601722860 | `KTWRWv5xui77zunSGNvpPg==` | `1815a46f1fa2d01c6cffc02a4590ab7601171e7762e668af17140df3c16eca58` |
| `1-00011-of-00024.gz` | 614673843 | `QgiNMWdRKS1k+Fe0+NV07Q==` | `6438a13d25af6208ad628db5b0fe89a6705fb09960673f90fd8111fd174f1c6d` |
| `1-00012-of-00024.gz` | 544641231 | `rYtKGzWSGmVK1uatlDwlLQ==` | `39c80b9d2e2dc51d8dfc4f7870141d0b3a0082fdead87ae55f495a3bc79f2e1d` |
| `1-00013-of-00024.gz` | 611684090 | `kc/BmD/4XDAucMqtwnPq0g==` | `7d4b084f854870d3776f5c9ba253c5690b0ad5f74b992a6e323c4676680d7c44` |
| `1-00014-of-00024.gz` | 620141271 | `9rR9v3ePu60PkHglgMupOA==` | `6267febda571239df3aa1ecd20bfa0bb6126e6dbf78cb35e94a55e1a4a21df82` |
| `1-00015-of-00024.gz` | 549554806 | `hc7+OM+yMJNyRczZh7s8ww==` | `48781c66f2211f3ad36c8785195c4b4c7926a1813c60b93e79807ce79ab0a7a7` |
| `1-00016-of-00024.gz` | 627221886 | `wEs/KxNXGm2/flDSWirkxA==` | `6c6af5ae894951e040b9c5f3417fc4765a92d0f28925d635eab25421a45b1410` |
| `1-00017-of-00024.gz` | 637782333 | `trUXkT/QRmGNsNpUEFx1fA==` | `e3febf59da2f720cea6c633d7bbd5b96120b36ad205b5f58ace487e8920c6875` |
| `1-00018-of-00024.gz` | 593921274 | `1Ctc7ILsttC18Z0Bj80XQw==` | `7f2715ec65466efdba2ce2e399dff741268b58dfec4f1ab4b4820367cac65ae9` |
| `1-00019-of-00024.gz` | 603614113 | `BQQiZDOXQKXGzC3Qz/z+Sg==` | `98b48b4ca15846a5908d51f199fa6a80d5b937ed3d0edd7b4d09eda8b3bb7cdf` |
| `1-00020-of-00024.gz` | 612141103 | `9ge0KdaY5XpRr1blbDEAUA==` | `e6ef1b0f26f1519cc3b9cc9d6aa3ea018b82e868785029aa581e3ff32f3a2092` |
| `1-00021-of-00024.gz` | 567682980 | `9SMy5NOi+oDdI8vItV/1cQ==` | `ebe0439514fc965ededccdeaf71c8ce8486855418a3e635c82aa5e31f9998804` |
| `1-00022-of-00024.gz` | 650608487 | `uwjH5ORS/6VP3WVBwKEI1w==` | `db63aa244891dc2fd00cb996341c7b3268a22fe7bc44d22e2e1805c3e162f85b` |
| `1-00023-of-00024.gz` | 706657351 | `TvKcVpNcMiqQywlZ5m2CBw==` | `76fb6a9a9301d8dc3ef4083602e0dea6f5a5f0457100f224fb6c3867ad98865d` |
