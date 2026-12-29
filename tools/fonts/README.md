The letters and icons that DS Medic draws, cut down to those it needs with [`cut.py`](cut.py):

* [Nunito](https://github.com/googlefonts/nunito) by The Nunito Project Authors, SIL Open Font License 1.1
  ([Nunito-OFL.txt](Nunito-OFL.txt)), from the npm package `@fontsource/nunito` 6.0.1
* [Phosphor Icons](https://phosphoricons.com), MIT licence ([Phosphor-MIT.txt](Phosphor-MIT.txt)), from the npm
  package `@phosphor-icons/web` 2.1.2. `icons.txt` lists the ones in use, `codes.txt` where they are in the font
* The letters of the logo: [DejaVu Sans](https://dejavu-fonts.github.io), free licence
  ([DejaVu-LICENSE.txt](DejaVu-LICENSE.txt)), from the npm package `dejavu-fonts-ttf` 2.37.3

[`tools/gen_assets.py`](../gen_assets.py) turns them into the pixels in `src/app/gen/assets.c`.

The website uses the first two:

* Nunito as one file with all weights, `docs/fonts/nunito.woff2`: `files/nunito-latin-wght-normal.woff2` of the npm
  package `@fontsource-variable/nunito` 6.0.1, unchanged
* Phosphor Icons as lines in `server/src/site/icons.js`, which [`site_icons.py`](site_icons.py) takes out of the npm
  package `@phosphor-icons/core` 2.1.1

| File | SHA-256 |
| --- | --- |
| DejaVuSans-Bold.ttf | bab5c86a1c90d90516df5f90b2a8e1acfe33f83bc928c0f51de0c2bf4cab786c |
| DejaVuSans.ttf | e5a3b950ce964a01f87ac1bba766d151b8fc87db8ed388e15d1a59adfcf39f24 |
| Nunito-600.ttf | 480899e43048e320b6b9ce34ba334694ccae50bd0f449650523e2ca79d671984 |
| Nunito-700.ttf | ee930fc7a057c1d3cc6053acde4b024e77f06b4c3c1d8136035addc45af6a800 |
| Nunito-800.ttf | f5c0a3f8b163f39b1ee6e07abaf9f40d28d788145be94f94d64fc8a4fd566947 |
| Nunito-900.ttf | bc6085554e03c298ac42d87cffd66a4d841aa16899db9eab79a54ac63fc2cc2a |
| Phosphor-Bold.ttf | 2adf47528f51b44683e186e615e94c40b983593ef0d90468c1132791e0b95f11 |
| Phosphor-Fill.ttf | 3dc6711b43948d385c1896574a8a0b0004da577b79cb900b3ca96591b0eaa5e8 |
| ../../docs/fonts/nunito.woff2 | 392ceb65b76c2fb3b67c410d5944b2c95d2feec1bebc18ca5d6c8600b66b1789 |
