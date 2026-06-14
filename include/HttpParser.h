#pragma once

#include <string>

struct HttpRequest {
    std::string method;
    std::string path;
    std::string queryString;
    std::string version;
    std::string host;
    std::string userAgent;
    std::string referer;
};

class HttpParser {
public:
    static bool hasCompleteHeader(const std::string& buffer);
    static bool parse(const std::string& buffer, HttpRequest& out);
};
