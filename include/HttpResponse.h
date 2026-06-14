#pragma once

#include <string>

class HttpResponse {
public:
    static std::string statusText(int code);
    static std::string build(int statusCode,
                             const std::string& contentType,
                             const std::string& body);
    static std::string buildErrorPage(int statusCode, const std::string& message);
};
