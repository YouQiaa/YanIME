#pragma once
// 砚 Yan 自研拼音引擎（原创，MIT）。
// 不依赖任何第三方输入法引擎：词典是 TSV 文本，匹配/排序/学习都在这里。
#include <string>
#include <unordered_map>
#include <vector>

namespace yan {

struct Candidate {
  std::wstring word;  // 候选词
  int consumed = 0;   // 本次上屏消耗的拼音字母数（小于输入长度时剩余继续组合）
};

class Engine {
 public:
  // 词典格式（UTF-8 TSV）：拼音<TAB>词<TAB>权重，# 开头为注释行。
  // 同时加载同目录的 <词典>.user 用户学习记录（词<TAB>次数）。
  bool LoadDictionary(const std::wstring& path);

  // 按拼音查候选：全拼精确 > 全拼前缀 > 简拼（首字母）> 部分消耗。
  std::vector<Candidate> Query(const std::wstring& pinyin, int maxCount = 45);

  // 用户选词后学习：提升该词权重并持久化到 .user 文件。
  void Learn(const std::wstring& word);

  size_t DictionarySize() const { return entries_.size(); }

 private:
  struct Entry {
    std::string pinyin;    // 全拼（小写 ASCII）
    std::string initials;  // 简拼首字母，如 shurufa -> srf
    std::wstring word;
    int weight = 0;
  };
  std::vector<Entry> entries_;
  // 按拼音/简拼首字母分桶，查询只扫一个桶（16 万词时约快一个数量级）。
  std::unordered_map<char, std::vector<int>> buckets_;
  std::unordered_map<std::wstring, int> userFreq_;
  std::wstring userPath_;

  static std::string InitialsOf(const std::string& pinyin);
  static std::wstring Utf8ToWide(const std::string& s);
  static std::string WideToUtf8(const std::wstring& s);
};

}  // namespace yan
