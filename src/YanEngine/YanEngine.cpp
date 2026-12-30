#include "YanEngine.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <unordered_set>

#ifdef _WIN32
#include <windows.h>
#endif

namespace yan {

std::wstring Engine::Utf8ToWide(const std::string& s) {
#ifdef _WIN32
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
#else
  // 非 Windows 仅用于本机测试：按 UTF-8 解码到 wchar_t（4 字节）。
  std::wstring w;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i];
    wchar_t cp = 0;
    int len = 1;
    if (c < 0x80) { cp = c; len = 1; }
    else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; len = 2; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 3; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; len = 4; }
    for (int k = 1; k < len && i + k < s.size(); ++k)
      cp = (cp << 6) | (s[i + k] & 0x3F);
    w.push_back(cp);
    i += len;
  }
  return w;
#endif
}

std::string Engine::WideToUtf8(const std::wstring& s) {
#ifdef _WIN32
  if (s.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0,
                              nullptr, nullptr);
  std::string out(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n,
                      nullptr, nullptr);
  return out;
#else
  std::string out;
  for (wchar_t wc : s) {
    unsigned int cp = (unsigned int)wc;
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) {
      out += (char)(0xC0 | (cp >> 6));
      out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += (char)(0xE0 | (cp >> 12));
      out += (char)(0x80 | ((cp >> 6) & 0x3F));
      out += (char)(0x80 | (cp & 0x3F));
    } else {
      out += (char)(0xF0 | (cp >> 18));
      out += (char)(0x80 | ((cp >> 12) & 0x3F));
      out += (char)(0x80 | ((cp >> 6) & 0x3F));
      out += (char)(0x80 | (cp & 0x3F));
    }
  }
  return out;
#endif
}

// 拼音音节表（用于切分全拼、生成简拼首字母）。贪心最长匹配。
static const char* kSyllables[] = {
    "zhuang", "chuang", "shuang", "zheng", "cheng", "sheng", "zhong",
    "chong", "shang", "chang", "zhang", "xiang", "jiang", "qiang",
    "liang", "niang", "guang", "huang", "kuang", "shuan", "chuan",
    "zhuan", "xiong", "qiong", "jiong", "shui", "chui", "zhui",
    "shuai", "chuai", "zhuai", "shao", "chao", "zhao", "xiao",
    "jiao", "qiao", "liao", "niao", "biao", "piao", "miao", "diao",
    "tiao", "guai", "huai", "kuai", "wai", "zhei", "shei", "xian",
    "jian", "qian", "lian", "nian", "bian", "pian", "mian", "dian",
    "tian", "guan", "huan", "kuan", "duan", "tuan", "nuan", "luan",
    "suan", "zuan", "cuan", "ruan", "yuan", "xuan", "juan", "quan",
    "zhan", "chan", "shan", "ran", "gan", "kan", "han", "ban", "pan",
    "man", "fan", "dan", "tan", "nan", "lan", "san", "zan", "can",
    "yan", "wan", "zhen", "chen", "shen", "ren", "gen", "ken", "hen",
    "ben", "pen", "men", "fen", "den", "nen", "sen", "zen", "cen",
    "wen", "zhin", "chin", "shin", "zhu", "chu", "shu", "ru", "gu",
    "ku", "hu", "bu", "pu", "mu", "fu", "du", "tu", "nu", "lu", "su",
    "zu", "cu", "wu", "yu", "xu", "ju", "qu", "nv", "lv", "zha",
    "cha", "sha", "ga", "ka", "ha", "ba", "pa", "ma", "fa", "da",
    "ta", "na", "la", "sa", "za", "ca", "ya", "wa", "zhe", "che",
    "she", "re", "ge", "ke", "he", "be", "de", "te", "ne", "le",
    "se", "ze", "ce", "ye", "zhi", "chi", "shi", "ri", "zi", "ci",
    "si", "yi", "bi", "pi", "mi", "di", "ti", "ni", "li", "ji",
    "qi", "xi", "zou", "cou", "sou", "gou", "kou", "hou", "bou",
    "pou", "mou", "fou", "dou", "tou", "nou", "lou", "you", "zhou",
    "chou", "shou", "rou", "zai", "cai", "sai", "gai", "kai", "hai",
    "bai", "pai", "mai", "dai", "tai", "nai", "lai", "zhei", "gei",
    "kei", "hei", "bei", "pei", "mei", "fei", "dei", "nei", "lei",
    "zei", "zei", "zao", "cao", "sao", "gao", "kao", "hao", "bao",
    "pao", "mao", "dao", "tao", "nao", "lao", "yao", "zong", "cong",
    "song", "gong", "kong", "hong", "dong", "tong", "nong", "long",
    "yong", "zeng", "ceng", "seng", "geng", "keng", "heng", "beng",
    "peng", "meng", "feng", "deng", "teng", "neng", "leng", "zang",
    "cang", "sang", "gang", "kang", "hang", "bang", "pang", "mang",
    "fang", "dang", "tang", "nang", "lang", "yang", "wang", "ying",
    "bing", "ping", "ming", "ding", "ting", "ning", "ling", "jing",
    "qing", "xing", "zun", "cun", "sun", "gun", "kun", "hun", "dun",
    "tun", "nun", "lun", "yun", "xun", "jun", "qun", "gui", "kui",
    "hui", "dui", "tui", "sui", "zui", "cui", "rui", "guo", "kuo",
    "huo", "duo", "tuo", "nuo", "luo", "suo", "zuo", "cuo", "ruo",
    "wo", "yo", "yue", "xue", "jue", "que", "nue", "lue", "gong",
    "a", "o", "e", "ai", "ei", "ao", "ou", "an", "en", "ang", "eng",
    "er", "ba", "ya", "wa", "ma",
};

std::string Engine::InitialsOf(const std::string& pinyin) {
  std::string out;
  size_t pos = 0;
  while (pos < pinyin.size()) {
    bool matched = false;
    for (const char* syl : kSyllables) {
      size_t len = std::char_traits<char>::length(syl);
      if (pinyin.compare(pos, len, syl) == 0) {
        out += pinyin[pos];
        pos += len;
        matched = true;
        break;
      }
    }
    if (!matched) {  // 切不出来就整段取首字母，避免死循环
      out += pinyin[pos];
      break;
    }
  }
  return out;
}

bool Engine::LoadDictionary(const std::wstring& path) {
  entries_.clear();
  std::ifstream in(WideToUtf8(path), std::ios::binary);
  if (!in) return false;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    std::stringstream ss(line);
    std::string pinyin, word, weightStr;
    if (!std::getline(ss, pinyin, '\t')) continue;
    if (!std::getline(ss, word, '\t')) continue;
    std::getline(ss, weightStr, '\t');
    Entry e;
    e.pinyin = pinyin;
    e.initials = InitialsOf(pinyin);
    e.word = Utf8ToWide(word);
    e.weight = weightStr.empty() ? 50 : std::stoi(weightStr);
    entries_.push_back(std::move(e));
  }
  buckets_.clear();
  for (int i = 0; i < (int)entries_.size(); ++i) {
    if (!entries_[i].pinyin.empty()) buckets_[entries_[i].pinyin[0]].push_back(i);
    if (!entries_[i].initials.empty() &&
        entries_[i].initials[0] != entries_[i].pinyin[0])
      buckets_[entries_[i].initials[0]].push_back(i);
  }
  // 用户学习记录
  userPath_ = path + L".user";
  std::ifstream uin(WideToUtf8(userPath_), std::ios::binary);
  if (uin) {
    while (std::getline(uin, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      auto tab = line.find('\t');
      if (tab == std::string::npos) continue;
      userFreq_[Utf8ToWide(line.substr(0, tab))] =
          std::stoi(line.substr(tab + 1));
    }
  }
  return !entries_.empty();
}

std::vector<Candidate> Engine::Query(const std::wstring& pinyinW, int maxCount) {
  std::vector<Candidate> out;
  if (pinyinW.empty() || entries_.empty()) return out;
  std::string input;
  for (wchar_t c : pinyinW)
    input += (char)std::tolower((int)c);

  struct Scored {
    Candidate cand;
    int score;
  };
  std::vector<Scored> scored;
  std::unordered_set<std::wstring> seen;
  auto bucketIt = buckets_.find(input[0]);
  if (bucketIt == buckets_.end()) return out;
  for (int idx : bucketIt->second) {
    const auto& e = entries_[idx];
    int score = -1;
    int consumed = (int)input.size();
    if (e.pinyin == input) {
      score = 1000 + e.weight;
    } else if (e.pinyin.rfind(input, 0) == 0) {
      score = 600 + e.weight - (int)(e.pinyin.size() - input.size()) * 4;
    } else if (e.initials == input && input.size() >= 2) {
      score = 500 + e.weight;  // 简拼精确
    } else if (input.size() >= 2 && e.initials.rfind(input, 0) == 0) {
      score = 420 + e.weight;
    } else if (e.pinyin.size() >= 2 && input.rfind(e.pinyin, 0) == 0) {
      score = 400 + e.weight + (int)e.pinyin.size() * 6;  // 部分消耗
      consumed = (int)e.pinyin.size();
    }
    if (score < 0) continue;
    if (!seen.insert(e.word).second) continue;
    auto it = userFreq_.find(e.word);
    if (it != userFreq_.end()) score += std::min(it->second, 50) * 8;
    scored.push_back({{e.word, consumed}, score});
  }
  std::sort(scored.begin(), scored.end(),
            [](const Scored& a, const Scored& b) { return a.score > b.score; });
  for (auto& s : scored) {
    out.push_back(s.cand);
    if ((int)out.size() >= maxCount) break;
  }
  return out;
}

void Engine::Learn(const std::wstring& word) {
  int n = ++userFreq_[word];
  if (userPath_.empty()) return;
  std::ofstream out(WideToUtf8(userPath_), std::ios::binary | std::ios::trunc);
  if (!out) return;
  for (auto& [w, count] : userFreq_)
    out << WideToUtf8(w) << '\t' << count << '\n';
  (void)n;
}

}  // namespace yan
