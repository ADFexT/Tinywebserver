#pragma once

#include <string>

struct FileServeResult {
    int statusCode = 404;
    std::string body;
    std::string contentType;
    size_t fileSize = 0;
    std::string errorCode;
};

class StaticFileService {
public:
    explicit StaticFileService(std::string docRoot);

    FileServeResult serve(const std::string& urlPath) const;

private:
    std::string docRoot_;
    std::string resolvePath(const std::string& urlPath) const;
    std::string resolveExistingFile(const std::string& urlPath) const;
    bool isPathSafe(const std::string& resolved) const;
    static std::string normalizeUrlPath(std::string urlPath);
};
