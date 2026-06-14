#include "../include/HttpParser.h"
#include <sstream>
#include <algorithm>

bool HttpParser::hasCompleteHeader(const std::string& buffer) {
    return buffer.find("\r\n\r\n") != std::string::npos;
}

static std::string trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t");
    if (start == std::string::npos) return {};
    size_t end = s.find_last_not_of(" \t");
    return s.substr(start, end - start + 1);
}

static bool parseRequestLine(const std::string& line, HttpRequest& out) {
    std::istringstream iss(line);
    std::string target;
    if (!(iss >> out.method >> target >> out.version)) {
        return false;
    }

    auto qpos = target.find('?');
    if (qpos == std::string::npos) {
        out.path = target;
        out.queryString.clear();
    } else {
        out.path = target.substr(0, qpos);
        out.queryString = target.substr(qpos + 1);
    }
    return true;
}

static void parseHeaderField(const std::string& line, HttpRequest& out) {
    auto colon = line.find(':');
    if (colon == std::string::npos) return;

    std::string name = trim(line.substr(0, colon));
    std::string value = trim(line.substr(colon + 1));
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (name == "host") out.host = value;
    else if (name == "user-agent") out.userAgent = value;
    else if (name == "referer") out.referer = value;
}

bool HttpParser::parse(const std::string& buffer, HttpRequest& out) {
    out = HttpRequest{};

    const auto headerEnd = buffer.find("\r\n\r\n");
    if (headerEnd == std::string::npos) {
        return false;
    }

    std::string headerSection = buffer.substr(0, headerEnd);
    std::istringstream stream(headerSection);
    std::string line;

    if (!std::getline(stream, line)) return false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!parseRequestLine(line, out)) return false;

    if (out.method != "GET") {
        return false;
    }

    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) break;
        parseHeaderField(line, out);
    }

    return !out.path.empty();
}
