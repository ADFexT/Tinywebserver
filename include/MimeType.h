#pragma once

#include <string>

class MimeType {
public:
    static std::string get(const std::string& filename);
};
