#!/usr/bin/env python3
"""生成砚词典：公开词表（jieba, MIT）+ 拼音标注（pypinyin, MIT）+ 砚精选词。

用法：pip install pypinyin 后，把 jieba 的 dict.txt 放到同目录或传路径：
  python build_dict.py [jieba_dict.txt 路径] [输出 yan_dict.tsv 路径]
"""
import math
import re
import sys
from pathlib import Path

from pypinyin import lazy_pinyin

TOP_N = 160_000
CJK = re.compile(r"^[\u4e00-\u9fff]{1,8}$")


def main() -> None:
    jieba_path = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("dict.txt")
    out_path = Path(sys.argv[2]) if len(sys.argv) > 2 else Path("yan_dict.tsv")
    curated_path = Path(__file__).parent.parent / "data" / "yan_curated.tsv"

    words = []
    for line in jieba_path.read_text(encoding="utf-8").splitlines():
        parts = line.split()
        if len(parts) < 2:
            continue
        word, freq = parts[0], int(parts[1])
        if CJK.match(word):
            words.append((word, freq))
    words.sort(key=lambda x: -x[1])
    words = words[:TOP_N]

    entries: dict[tuple[str, str], int] = {}
    for word, freq in words:
        syllables = lazy_pinyin(word)
        pinyin = "".join(s.replace("ü", "v") for s in syllables)
        if not re.fullmatch(r"[a-z]+", pinyin):
            continue
        weight = max(1, min(100, round(math.log10(freq + 1) * 22)))
        key = (pinyin, word)
        entries[key] = max(entries.get(key, 0), weight)

    # 砚精选词优先：权重抬升，保证常用词排前面。
    if curated_path.exists():
        for line in curated_path.read_text(encoding="utf-8").splitlines():
            if not line or line.startswith("#"):
                continue
            pinyin, word, weight = line.split("\t")
            key = (pinyin, word)
            entries[key] = max(entries.get(key, 0), int(weight) + 30)

    rows = sorted(entries.items(), key=lambda kv: (kv[0][0], -kv[1]))
    lines = [
        "# 砚 Yan 词典：公开词表 jieba（MIT）+ pypinyin 标注（MIT）+ 砚精选词",
        "# 格式：拼音<TAB>词<TAB>权重",
    ]
    lines += [f"{p}\t{w}\t{wt}" for (p, w), wt in rows]
    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(rows)} entries -> {out_path}")


if __name__ == "__main__":
    main()
