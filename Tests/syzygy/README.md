# Syzygy test tables

The WDL (`.rtbw`) and DTZ (`.rtbz`) files for KQ, KR, KB, KN and KP v K and for KBN v K, 495,296 bytes. `SyzygyTests.cpp` reads them.

- **Origin:** <https://tablebase.lichess.ovh/tables/standard/>, directories `3-4-5-wdl` and
  `3-4-5-dtz`, unchanged.
- **Terms:** their generator's README (`syzygy1/tb`) says: "All tablebase files generated using this
  generator may be freely redistributed."

SHA-256, checked with `sha256sum -c` on the lines below:

```text
76958da65bc243f2f0a16ceb83f1c00cbc4fb6d6e2f43d052c2f9d65bf16fee8  KBNvK.rtbw
cad874516a2327e63754b3faababc7dece1b949305f2944b2b5a3b137f92ecd3  KBNvK.rtbz
bc0d8ab3560de9038460f0e8f61e3b7efd3e3d0327d19ae0387c0da7ddeb244d  KBvK.rtbw
6246c8a5c643eec9d4758d55ed843e31cc28a9b82a6f630c1c950d8b7755975b  KBvK.rtbz
9d3518b12df3d2006441df758bce31e961346e70a11920aaad75c647003bb6e7  KNvK.rtbw
0e49a0f2810a131c32fc14872e83044aa9810ce2c86df071851512077291fc25  KNvK.rtbz
02fd2bdcd92821c869458f019f63524def1c9e7a2862ca8d2b16dc7712b16183  KPvK.rtbw
ad01af2076183c90ccee662ca6c5d74da3222ff1fee47c01b5d4e56ed01938de  KPvK.rtbz
517667dff787162dbb1ed9d5d6484d30ee854e686ee0675c08d99ecf045d2d50  KQvK.rtbw
71ea9444fa5bd42897d781a0c356975ea6f23e0f65a4254e470897031c161c8c  KQvK.rtbz
386fbde73308e49a4207836922c68b30b664e83c5a37f7fa37305a15cd16f2f1  KRvK.rtbw
cab59f42e75c2a25da3939231850a79fa838593fff5c28d7772da92062ed965a  KRvK.rtbz
```
