#include "../include/MimeType.h"
#include <algorithm>
#include <unordered_map>

static std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

static std::string extensionOf(const std::string& filename) {
    auto pos = filename.rfind('.');
    if (pos == std::string::npos || pos + 1 >= filename.size()) {
        return {};
    }
    return toLower(filename.substr(pos + 1));
}

std::string MimeType::get(const std::string& filename) {
    static const std::unordered_map<std::string, std::string> kMap = {
        {"html", "text/html; charset=utf-8"},
        {"htm",  "text/html; charset=utf-8"},
        {"css",  "text/css"},
        {"js",   "application/javascript"},
        {"json", "application/json"},
        {"png",  "image/png"},
        {"jpg",  "image/jpeg"},
        {"jpeg", "image/jpeg"},
        {"gif",  "image/gif"},
        {"ico",  "image/x-icon"},
        {"svg",  "image/svg+xml"},
        {"txt",  "text/plain; charset=utf-8"},
    };

    const std::string ext = extensionOf(filename);
    auto it = kMap.find(ext);
    if (it != kMap.end()) {
        return it->second;
    }
    return "application/octet-stream";
}
