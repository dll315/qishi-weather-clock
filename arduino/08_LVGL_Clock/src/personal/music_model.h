#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace local_music {

struct Word { int at{}; size_t byte{}; };
struct Cue { int at{}, end{}; std::string text; std::vector<Word> words; };

inline std::string_view trim(std::string_view text) {
    constexpr std::string_view blank = " \t\r";
    const auto first = text.find_first_not_of(blank);
    if (first == text.npos) return {};
    return text.substr(first,text.find_last_not_of(blank)-first+1);
}

inline int digits(std::string_view text, int min, int max) {
    if (text.size() < static_cast<size_t>(min) || text.size() > static_cast<size_t>(max) ||
        text.find_first_not_of("0123456789") != text.npos) return -1;
    int number = 0;
    std::from_chars(text.data(),text.data()+text.size(),number);
    return number;
}

inline int timeTag(std::string_view& text, char opening, char closing) {
    if (text.empty() || text.front() != opening) return -1;
    const auto end = text.find(closing);
    if (end == text.npos || end > 11) return -1;
    const auto stamp = text.substr(1,end-1);
    const auto colon = stamp.find(':');
    if (colon == stamp.npos) return -1;
    const auto fraction = stamp.find_first_of(".:",colon+1);
    const auto min = digits(stamp.substr(0,colon),1,3);
    const auto sec = digits(stamp.substr(colon+1,fraction == stamp.npos ? stamp.npos : fraction-colon-1),2,2);
    if (min < 0 || sec < 0 || sec >= 60) return -1;
    int ms = 0;
    if (fraction != stamp.npos) {
        const auto part = stamp.substr(fraction+1);
        ms = digits(part,1,3);
        if (ms < 0) return -1;
        if (part.size() < 3) ms *= part.size() == 1 ? 100 : 10;
    }
    text.remove_prefix(end+1);
    return min*60000+sec*1000+ms;
}

inline int lyricOffset(std::string_view line) {
    if (line.size() < 10 || line.substr(0,8) != "[offset:" || line.back() != ']') return 0;
    auto value = trim(line.substr(8,line.size()-9));
    const bool negative = !value.empty() && value.front() == '-';
    if (!value.empty() && (negative || value.front() == '+')) value.remove_prefix(1);
    const auto ms = digits(value,1,7);
    return ms < 0 ? 0 : negative ? -ms : ms;
}

inline Cue cueText(std::string_view line) {
    Cue cue;
    line = trim(line);
    const bool hasWordTags = !line.empty() && line.front() == '<';
    while (!line.empty()) {
        int at = timeTag(line,'<','>');
        if (at >= 0) {
            if (hasWordTags && cue.words.size() < 96) {
                if (line.empty()) cue.end = at;
                else cue.words.push_back({at,cue.text.size()});
            }
        } else {
            cue.text.push_back(line.front());
            line.remove_prefix(1);
        }
    }
    return cue;
}

inline std::vector<Cue> parseLyrics(std::string_view raw) {
    if (raw.substr(0,3) == "\xef\xbb\xbf") raw.remove_prefix(3);
    int offset = 0;
    std::vector<Cue> cues;
    while (!raw.empty() && cues.size() < 600) {
        const auto end = raw.find('\n');
        auto line = trim(raw.substr(0,end));
        raw = end == raw.npos ? std::string_view{} : raw.substr(end+1);
        if (line.substr(0,8) == "[offset:") offset = lyricOffset(line);
        std::vector<int> starts;
        for (int time; (time = timeTag(line,'[',']')) >= 0;) starts.push_back(time);
        if (starts.empty() || line.empty() || line.size() > 1024 || trim(line).empty()) continue;
        const auto text = cueText(line);
        if (text.text.empty()) continue;
        for (int time : starts) {
            auto cue = text;
            cue.at = time;
            const int delta = time - starts.front();
            if (cue.end) cue.end += delta;
            for (auto& word : cue.words) word.at += delta;
            cues.push_back(std::move(cue));
            if (cues.size() == 600) break;
        }
    }
    for (auto& cue : cues) {
        cue.at = std::max(0,cue.at+offset);
        if (cue.end) cue.end = std::max(0,cue.end+offset);
        for (auto& word : cue.words) word.at = std::max(0,word.at+offset);
    }
    std::stable_sort(cues.begin(),cues.end(),[](const Cue& a,const Cue& b) { return a.at < b.at; });
    return cues;
}

inline int activeAt(const std::vector<Cue>& cues,int at) {
    return static_cast<int>(std::upper_bound(cues.begin(),cues.end(),at,
        [](int time,const Cue& cue) { return time < cue.at; }) - cues.begin()) - 1;
}

struct WavInfo {
    uint32_t start{}, bytes{}, rate{};
    uint16_t channels{};
    uint32_t frames() const { return channels ? bytes/(channels*2) : 0; }
    int duration() const { return rate ? static_cast<int>(uint64_t(frames())*1000/rate) : 0; }
};

inline uint16_t le16(const uint8_t* p) { return p[0] | uint16_t(p[1])<<8; }
inline uint32_t le32(const uint8_t* p) { return le16(p) | uint32_t(le16(p+2))<<16; }

template<class Read>
bool readWav(Read read,uint32_t size,WavInfo& out) {
    uint8_t h[16];
    if (size < 44 || !read(0,h,12) || std::memcmp(h,"RIFF",4) || std::memcmp(h+8,"WAVE",4)) return false;
    const uint32_t length = le32(h+4);
    if (length > size-8 || length < 36) return false;
    const uint32_t end = length+8;
    WavInfo format;
    for (uint32_t offset = 12; offset <= end-8;) {
        if (!read(offset,h,8)) return false;
        const uint32_t count = le32(h+4);
        const uint32_t data = offset+8;
        if (count > end-data || count+(count&1) > end-data) return false;
        if (!std::memcmp(h,"fmt ",4)) {
            if (count < 16 || !read(data,h,16)) return false;
            format.channels = le16(h+2);
            format.rate = le32(h+4);
            if (le16(h) != 1 || (format.channels != 1 && format.channels != 2) || le16(h+14) != 16 ||
                format.rate < 16000 || format.rate > 48000 || le16(h+12) != format.channels*2) return false;
        } else if (!std::memcmp(h,"data",4)) {
            format.start = data;
            format.bytes = count;
        }
        if (format.rate && format.start) {
            if (!format.frames() || format.bytes % (format.channels*2)) return false;
            out = format;
            return true;
        }
        offset = data+count+(count&1);
    }
    return false;
}

} // namespace local_music
