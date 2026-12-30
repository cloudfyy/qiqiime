# Third-party notices / 第三方许可声明

QiQiIME's own code is distributed under
[GNU GPL version 3 or any later version](LICENSE) (`GPL-3.0-or-later`). This does not
replace the licenses or copyright notices of the materials below. The license
texts for bundled third-party materials accompany distributions in
[licenses](licenses/). On-demand data licenses are linked below.

The installed `data\qiqiime-data.dat` groups the bundled lookup tables without
changing their bytes or licenses. The standalone source files linked below
correspond to its individual sections.

## Jidian Wubi dictionaries

- Upstream: [KyleBing/rime-wubi86-jidian](https://github.com/KyleBing/rime-wubi86-jidian).
- Imported files: `wubi86_jidian.dict.yaml` and `wubi86_jidian_extra.dict.yaml`.
- Distributed conversions: `data/wubi86_jidian.txt` and
  `data/wubi86_jidian_extra.txt`.
- Attribution: Kyle Bing and the upstream dictionary contributors.
- Changes: converted from Rime dictionary YAML into QiQiIME's UTF-8
  code-to-phrase text format; upstream weights determine phrase ordering.
  The files identify themselves as conversions, not unchanged upstream originals.
- License of the verified source snapshot: **Apache License 2.0**, consistent
  with the existing import attribution. Its full text is in
  [licenses/Apache-2.0.txt](licenses/Apache-2.0.txt), checked against the
  [pinned upstream license](https://github.com/KyleBing/rime-wubi86-jidian/blob/18a6016c3d08a20f713f8f8e1791a2e79e0be081/LICENSE).

### Verified, reproducible source snapshot

Both converted dictionaries match the following fixed upstream revision
**line for line, including candidate order**, under the rules below:

- Repository revision: [`18a6016c3d08a20f713f8f8e1791a2e79e0be081`](https://github.com/KyleBing/rime-wubi86-jidian/tree/18a6016c3d08a20f713f8f8e1791a2e79e0be081),
  dated 2026-10-10.
- Core YAML version: `4.3`; Git blob `a22bd7717229b8884bf42cb50b113dba88dfef25`.
- Extension YAML version: `2019-09-06`; Git blob `696124619d0f3fa8f906d9974018f366ce898ccf`.
- The revision's root contains an Apache-2.0 `LICENSE`, with no root `NOTICE`
  or `COPYING` entry.

SHA-256 values of the original upstream bytes:

| File | SHA-256 |
| --- | --- |
| `wubi86_jidian.dict.yaml` | `89df3685e4a0c3d319a1c56a3a64e3df4ee3bfa3ba3892a6dadc77b21c989c5b` |
| `wubi86_jidian_extra.dict.yaml` | `3cf5f6110ab0df9157009bb88d3164c5405c970218e6888d08c5e67fc97a6e9c` |
| `LICENSE` | `43070e2d4e532684de521b885f385d0841030efa2b1a20bafb76133a5e1379c1` |

Reconstruction rules, preserving the existing conversions rather than changing
dictionary behavior:

1. Read tab-separated table rows after Rime's `...` delimiter, skipping blank
   and comment lines. Use text/code and optional numeric weight; missing weight is zero.
2. Trim text/code and lowercase the code. Exclude empty or whitespace-containing
   phrases and codes not matching `[a-y]{1,4}`. Thus the original conversions
   exclude multiword phrases, ideographic spaces, invalid codes, and `z` codes;
   this is not a claim that every upstream row is supported.
3. Group by code, deduplicating identical phrases within that code. Keep the
   highest-weight occurrence, retaining its source row for tie ordering.
4. Sort codes ordinally. Within each code, sort by descending weight and then
   source row. Emit `code phrase1 phrase2 ...`.

The core excludes 3 rows and removes 3 duplicate occurrences, yielding
**77,169 codes / 89,254 candidates**. The extension excludes 10 rows and removes
53 duplicate occurrences, yielding **2,098 codes / 2,216 candidates**.

Canonical converted-body hashes (exclude blank/comment lines; UTF-8, LF,
one final LF) are:

| Local file | SHA-256 |
| --- | --- |
| `data/wubi86_jidian.txt` | `6c284695b49fcd49d33b145f17f4b748ffdd198bb8db64f547435ba3ababb22e` |
| `data/wubi86_jidian_extra.txt` | `2aaf564d148ae402c44bab3e55f1538830c04ec79ac724fd9a6bd93433ff6515` |

To reproduce the check from a source checkout, clone into a **new sibling
directory**, check out the pinned revision, then run the offline verifier:

```powershell
git clone --no-checkout https://github.com/KyleBing/rime-wubi86-jidian.git ..\qiqi-jidian-upstream
git -C ..\qiqi-jidian-upstream checkout --detach 18a6016c3d08a20f713f8f8e1791a2e79e0be081
powershell -NoLogo -NoProfile -File scripts\verify_jidian_provenance.ps1 -UpstreamDirectory ..\qiqi-jidian-upstream
```

The verifier checks source/license hashes and every converted data row; it does
not download, rewrite, register, or install anything. Its script is available
from the source repository rather than bundled with the runtime installers.

### Historical identity and later license change

The original local import
[`1e3d079`](https://github.com/cloudfyy/qiqiime/commit/1e3d079de886b5197c21236bde3c89a03f42af3e)
did not record its download revision. The exact content match establishes a
reproducible Apache-2.0 source baseline, **not the unique original download
commit**: multiple revisions may contain identical dictionary blobs.

Upstream's later snapshot has an
[MIT license](https://github.com/KyleBing/rime-wubi86-jidian/blob/4d08110b8080f6577dad733ada7e5ae5c5e878fd/LICENSE);
the license-changing commit is
[`33a1f943`](https://github.com/KyleBing/rime-wubi86-jidian/commit/33a1f9430fa9bcb30b2f32b698e4e497f8864091).
The current MIT text, including `Copyright (c) Kyle Bing`, is reproduced in
[licenses/rime-wubi86-jidian-MIT.txt](licenses/rime-wubi86-jidian-MIT.txt)
for historical comparison, not as a replacement license for these conversions.
The dictionaries retain Apache-2.0 attribution. Future updates must record the
source revision, applicable license/notices, and conversion changes together.

## Haifeng Wubi dictionary

- Upstream: [definite/ibus-table-chinese, tables/wubi-haifeng](https://github.com/definite/ibus-table-chinese/tree/master/tables/wubi-haifeng).
- Attribution: `Copyright (c) 2010, SUN Haifeng (孙海峰)`. The bundled header also
  acknowledges contributors from the Wubi enthusiasts forum and Shenzhen University.
- Distributed conversion: `data/wubi86_haifeng.txt`, converted to QiQiIME's
  code-to-phrase text format while retaining Haifeng ordering/weights.
- License: **BSD 3-Clause**, including the non-endorsement clause and full
  disclaimer, reproduced from
  [pinned upstream COPYING](https://github.com/definite/ibus-table-chinese/blob/bac13d268344311d48ad9bbc09c7df48b304066f/tables/wubi-haifeng/COPYING)
  in [licenses/wubi-haifeng-BSD-3-Clause.txt](licenses/wubi-haifeng-BSD-3-Clause.txt).
  The complete copyright, conditions, and disclaimer are also retained as
  comments in the converted dictionary's header.

### Wubi full-code practice reference

The same [Haifeng source revision](https://github.com/definite/ibus-table-chinese/tree/bac13d268344311d48ad9bbc09c7df48b304066f/tables/wubi-haifeng)
also supplies the shared [full-code reference](data/full.idx), distributed
under **BSD-3-Clause** with the copyright of SUN Haifeng (2010).
It contains 70,297 character/code pairs from the primary full-code column of
`GBK.tab`, `CJKa.tab`, and `CJKb.tab`, not the abbreviation or tolerance columns.
The map uses one code per Unicode scalar, with ASCII case normalized and rows
with no code omitted. The original dictionary and its aliases are unchanged.
The 2010 BSD license and attribution above accompany the generated data.

To regenerate, place those three pinned tables, `COPYING`, and `GBSimplified.tab`
in a local directory and run:

```powershell
.\scripts\generate_haifeng_fullcodes.ps1 -UpstreamDirectory <source-directory>
```

The [generator](scripts/generate_haifeng_fullcodes.ps1) verifies all five
source hashes, validates character identities and codes, and cross-checks
the complete-code columns in `GBSimplified.tab`. The `full.idx` output SHA-256 is
`c99b1e4cfa20b5132279508d7c697d9806dbe9b939f61c7fb5efb0adeaa7df07`.

The same pinned `GBK.tab` and `GBSimplified.tab` rows also produce
[data/charset.idx](data/charset.idx), a 16,400-byte derivative containing a
2-bit membership bitmap for 65,536 BMP scalar values. It records 21,004 GBK and
6,763 GB2312 CJK ideographs, with each GB2312 scalar also marked as GBK. The
generator rejects unexpected source cardinality, non-BMP GBK rows, and GB2312
rows absent from GBK; the runtime independently pins the payload FNV-1a hash.
The output SHA-256 is
`894043d61d19bc51ba6464fdf61019ec95eb608c518ca315f463e41f7418434d`.
Both tables ship once as sections of the shared pack and remain under the Haifeng
BSD-3-Clause attribution. Normal builds need neither raw source files nor
network access.

## Hanzi Writer Data stroke outlines

- Source: [Hanzi Writer Data at revision `68d10a4b`](https://github.com/chanind/hanzi-writer-data/tree/68d10a4b21150cae5e1ebbd223eed289cf32d90c).
  It uses data from [Make Me a Hanzi](https://github.com/skishore/makemeahanzi),
  extracted from fonts by Arphic Technology Co., Ltd. (1999).
- License: [Arphic Public License](https://raw.githubusercontent.com/chanind/hanzi-writer-data/68d10a4b21150cae5e1ebbd223eed289cf32d90c/ARPHICPL.TXT),
  separate from the licenses of QiQiIME and the Hanzi Writer source code.
- Use: The Wubi annotation page requests per-character outline JSON as needed.
  The native annotator reads prepared or cached outlines first, then fetches
  missing outlines from the same pinned revision. Neither tool bundles the
  Hanzi Writer JavaScript library.
- Distribution: The MSI and runtime ZIP include the derived
  `data\wubiglyphs.dat` as a separate work under the Arphic Public License,
  with an embedded dated modification notice and the unaltered
  `licenses\ARPHICPL.TXT`. The whole derived pack is freely available under
  that license. The QiQiIME program retains its own license. Raw outlines
  and centerlines are not bundled. The [source-tree draft](data/wubi-stroke-draft.json)
  contains characters, root labels, stroke indices, and fingerprints.

## Unicode Unihan pinyin index

- Source: Unicode 17.0.0 [`Unihan.zip`](https://www.unicode.org/Public/17.0.0/ucd/Unihan.zip),
  `Unihan_Readings.txt` properties `kMandarin`, `kHanyuPinyin` and `kHanyuPinlu`.
- Distributed conversion: [data/pinyin.idx](data/pinyin.idx) version 2,
  containing 52,714 unique syllable/scalar pairs across 425 syllables and
  45,026 NFC tone-marked readings for 44,350 characters. No phrase dictionary
  is included. The forward section remains byte-identical to version 1, so
  newer builds can still read an old forward-only index for `z` lookup.
- Attribution and license: Unicode, Inc., [Unicode License V3](licenses/Unicode-3.0.txt),
  as specified by the [Unicode Data Files terms](https://www.unicode.org/copyright.html).
- The forward index removes tone marks, preserves `ü` as `v`, and deduplicates
  each syllable/character pair. Within a syllable it orders by `kHanyuPinlu`
  count, then preferred `kMandarin` reading, then Unicode scalar.
- The reverse index preserves Pinyin tone letters as NFC UTF-8. It orders
  `kHanyuPinlu` readings by frequency, includes `kMandarin`, and falls back to
  `kHanyuPinyin` only for characters absent from both modern sources.
- Archive SHA-256: `f7a48b2b545acfaa77b2d607ae28747404ce02baefee16396c5d2d7a8ef34b5e`.
  Index SHA-256: `27f4c93ecd1496395dc274faf8df294e61ed69adab5ec3e7dcf24f84563d25fe`.

Regenerate from the pinned archive without a runtime Python or network dependency:

```powershell
.\scripts\generate_pinyin_index.ps1 -UnihanZip <path-to-Unihan.zip>
```

## Unicode Emoji catalog

- Sources: [Unicode Emoji 18.0 `emoji-test.txt`](https://www.unicode.org/Public/18.0.0/emoji/emoji-test.txt)
  and four [CLDR 49.1](https://cldr.unicode.org/downloads/cldr-49#491-changes)
  annotation files from the `release-49-1` tag.
- Attribution: Copyright © 1991–2026 Unicode, Inc. The data is provided under
  [Unicode License V3](licenses/Unicode-3.0.txt); see the
  [Unicode Data Files terms](https://www.unicode.org/copyright.html)
  and the [CLDR release license](https://github.com/unicode-org/cldr/blob/release-49-1/LICENSE).
- Derived data: [data/emoji.tsv](data/emoji.tsv), 3,963 fully-qualified sequences
  in Unicode's group and entry order, with English and Simplified Chinese
  short names and keywords. U+FE0F is removed only from the annotation lookup
  key, not the output sequence. No fonts, artwork, or standalone components are included.

To regenerate, download the upstream files as raw data into one directory,
using the local names below:

| File | Source |
| --- | --- |
| `emoji-test.txt` | [Unicode Emoji 18.0](https://www.unicode.org/Public/18.0.0/emoji/emoji-test.txt) |
| `annotations-en.xml` | [CLDR `common/annotations/en.xml`](https://raw.githubusercontent.com/unicode-org/cldr/release-49-1/common/annotations/en.xml) |
| `annotations-zh.xml` | [CLDR `common/annotations/zh.xml`](https://raw.githubusercontent.com/unicode-org/cldr/release-49-1/common/annotations/zh.xml) |
| `annotationsDerived-en.xml` | [CLDR `common/annotationsDerived/en.xml`](https://raw.githubusercontent.com/unicode-org/cldr/release-49-1/common/annotationsDerived/en.xml) |
| `annotationsDerived-zh.xml` | [CLDR `common/annotationsDerived/zh.xml`](https://raw.githubusercontent.com/unicode-org/cldr/release-49-1/common/annotationsDerived/zh.xml) |

```powershell
.\scripts\generate_emoji_catalog.ps1 -SourceDirectory <path-to-source-directory>
```

The [generator](scripts/generate_emoji_catalog.ps1) pins the input SHA-256 hashes.
It writes UTF-8 without a BOM, uses LF line endings, and fails on missing
annotations or duplicate keys. The reader verifies the final record count so a
file truncated at a record boundary is rejected. Catalog SHA-256:
`7d512c0e5b39ba3009d36cca6af466bd187b097b40d9c4a1252b5aa6041d8e23`.
Update the pinned versions, input hashes, catalog, and attribution together
after reviewing new sequences and annotation coverage. The catalog is a shared
runtime resource read only when Emoji input is enabled. Simplified Chinese pinyin keys
use the preferred readings from the existing Unihan index above; the original
CLDR names and keywords are unchanged.

## OpenCC simplified/traditional conversion data

- Source: Open Chinese Convert (`BYVoid/OpenCC`), [ver.1.4.2, commit `025f371d`](https://github.com/BYVoid/OpenCC/tree/025f371dc76b598d77384fbdab90c937471844d8/data/dictionary).
  Inputs are `STCharacters.txt`, `STPhrases.txt`, `TSCharacters.txt`, and `TSPhrases.txt`.
- Attribution: BYVoid and OpenCC contributors. The four source tables are
  [Apache License 2.0](licenses/Apache-2.0.txt); see the pinned
  [upstream license](https://github.com/BYVoid/OpenCC/blob/025f371dc76b598d77384fbdab90c937471844d8/LICENSE).
  No OpenCC library, plugin, or other data file is linked or distributed.
- Distributed derivative: [data/conv.idx](data/conv.idx). QiQi filters comments,
  keeps the first listed conversion for each key, gives phrase rows precedence,
  and sorts each direction by ordinal UTF-16. At runtime the longest matching
  key wins; unmatched characters are unchanged. This is not a reproduction of
  OpenCC's complete `s2t`/`t2s` profiles: it omits regional and generated tables
  and the compatibility-ideograph normalization pass.
- The QCNV v1 index contains 53,250 simplified-to-traditional and 4,625
  traditional-to-simplified mappings (1,110,020 bytes). SHA-256:
  `26b1da4d40929a5e98543eb3a2f5a64dae9fef30c8fbe46c97285a14ae3d3e72`.

Regenerate from the four source files in the pinned directory:

```powershell
.\scripts\generate_conversion_index.ps1 -OpenCCDictionaryDirectory <path-to-OpenCC-data-dictionary>
```

The generator pins the input hashes. Normal builds ship this index as a
read-only section shared by both architectures; neither build nor runtime downloads conversion data.

## Microsoft Guidelines Support Library (GSL)

- Upstream: [microsoft/GSL](https://github.com/microsoft/GSL).
- Dependency: `ms-gsl` in the vcpkg manifest, used by the C++ application code.
- Attribution: `Copyright (c) 2015 Microsoft Corporation. All rights reserved.`
- License: **MIT**, reproduced in
  [licenses/microsoft-gsl-MIT.txt](licenses/microsoft-gsl-MIT.txt).
  The text was checked against the locally installed vcpkg package's copyright file.

## JSON for Modern C++

- Upstream: [nlohmann/json](https://github.com/nlohmann/json).
- Dependency: `nlohmann-json` in the vcpkg manifest, used for configuration JSON.
- Attribution: `Copyright (c) 2013-2025 Niels Lohmann`.
- License: **MIT**, reproduced in
  [licenses/nlohmann-json-MIT.txt](licenses/nlohmann-json-MIT.txt).
  The text is preserved from the installed vcpkg package's copyright file.

## miniz

- Upstream: [richgel999/miniz](https://github.com/richgel999/miniz).
- Dependency: `miniz` in the vcpkg manifest, statically linked for ZIP backup
  compression, extraction, and CRC validation.
- Attribution: `Copyright 2013-2014 RAD Game Tools and Valve Software`;
  `Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC`.
- License: **MIT**, reproduced in [licenses/miniz-MIT.txt](licenses/miniz-MIT.txt).
  The complete text is preserved from the installed vcpkg package's copyright
  file, matching [upstream 3.1.2](https://github.com/richgel999/miniz/blob/3.1.2/LICENSE).

## FTXUI

- Upstream: [ArthurSonzogni/FTXUI](https://github.com/ArthurSonzogni/FTXUI).
- Dependency: `ftxui` in the vcpkg manifest, statically linked into
  `QiQiIMEDiag.exe` for the staged consent interface.
- Attribution: `Copyright (c) 2019 Arthur Sonzogni.`
- License: **MIT**, reproduced in [licenses/ftxui-MIT.txt](licenses/ftxui-MIT.txt)
  from the installed vcpkg package's copyright file.

## Build tools and platform components

Windows components, MSVC, CMake, vcpkg, WiX, GitHub Actions, and signing services
have their own terms. Listing these tools does not imply they are bundled as
third-party application binaries or covered by QiQiIME's GPL. Keep required
notices for any additional material actually redistributed in a future release.

## 中文说明

本项目 GPL 不替代第三方许可。两份极点词库已按固定上游 `18a6016c` 的 Apache-2.0
快照精确重建，词条及顺序完全一致；上文给出源文件/正文哈希、过滤规则和离线复核方法。
这确立可复现来源，不捏造当年未记录的原下载提交，也不改用上游后来的 MIT 许可。
海峰词库文件头和随包文件均保留完整 BSD 三条款及免责声明，GSL、JSON、miniz 和
FTXUI 附 MIT 全文。
网页与原生五笔标注工具使用固定版本的 Hanzi Writer Data，源自 Make Me a Hanzi
和文鼎科技字型，适用 Arphic Public License。MSI 和运行组件 ZIP 以该许可分发
派生图形包 `data\wubiglyphs.dat`，文件内注明修改内容和日期，并附原版
`licenses\ARPHICPL.TXT`。原始笔画 JSON 和标注草稿不随安装包分发。
源码和后续 ZIP/MSI 均应保留这些声明与许可文件；更新时需同步核对。
