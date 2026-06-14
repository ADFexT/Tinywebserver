#include "../include/StaticFileService.h"
#include "../include/MimeType.h"
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>
#include <sstream>

StaticFileService::StaticFileService(std::string docRoot)
    : docRoot_(std::move(docRoot)) {
    if (!docRoot_.empty() && docRoot_.back() == '/') {
        docRoot_.pop_back();
    }
}

std::string StaticFileService::normalizeUrlPath(std::string urlPath) {
    if (urlPath.empty()) urlPath = "/";
    auto qpos = urlPath.find('?');
    if (qpos != std::string::npos) {
        urlPath = urlPath.substr(0, qpos);
    }
    if (urlPath == "/") {
        return "/index.html";
    }
    if (urlPath.back() == '/') {
        urlPath += "index.html";
    }
    return urlPath;
}

std::string StaticFileService::resolvePath(const std::string& urlPath) const {
    std::string normalized = normalizeUrlPath(urlPath);
    if (!normalized.empty() && normalized.front() == '/') {
        normalized.erase(normalized.begin());
    }
    return docRoot_ + "/" + normalized;
}

bool StaticFileService::isPathSafe(const std::string& resolved) const {
    if (resolved.find("..") != std::string::npos) {
        return false;
    }
    if (resolved.size() < docRoot_.size()) {
        return false;
    }
    if (resolved.compare(0, docRoot_.size(), docRoot_) != 0) {
        return false;
    }
    if (resolved.size() > docRoot_.size() &&
        resolved[docRoot_.size()] != '/') {
        return false;
    }
    return true;
}

static bool isRegularFile(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

static bool isDirectory(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static std::string directoryIndexPath(const std::string& dirPath) {
    std::string indexPath = dirPath;
    if (!indexPath.empty() && indexPath.back() != '/') {
        indexPath += '/';
    }
    indexPath += "index.html";
    return indexPath;
}

std::string StaticFileService::resolveExistingFile(const std::string& urlPath) const {
    const std::string directPath = resolvePath(urlPath);
    if (!isPathSafe(directPath)) {
        return {};
    }
    if (isRegularFile(directPath)) {
        return directPath;
    }
    if (isDirectory(directPath)) {
        const std::string indexPath = directoryIndexPath(directPath);
        if (isPathSafe(indexPath) && isRegularFile(indexPath)) {
            return indexPath;
        }
    }

    // /website-1 -> sites/website-1/index.html
    const std::string indexPath = directoryIndexPath(directPath);
    if (isPathSafe(indexPath) && isRegularFile(indexPath)) {
        return indexPath;
    }
    return {};
}

FileServeResult StaticFileService::serve(const std::string& urlPath) const {
    FileServeResult result;
    const std::string resolved = resolveExistingFile(urlPath);

    if (resolved.empty()) {
        const std::string attempted = resolvePath(urlPath);
        if (!isPathSafe(attempted)) {
            result.statusCode = 403;
            result.errorCode = "PATH_TRAVERSAL";
            result.body = "Forbidden";
            return result;
        }
        result.statusCode = 404;
        result.errorCode = "FILE_NOT_FOUND";
        result.body = "Not Found";
        return result;
    }

    if (access(resolved.c_str(), R_OK) != 0) {
        result.statusCode = 500;
        result.errorCode = "FILE_READ_FAIL";
        result.body = "Internal Server Error";
        return result;
    }

    std::ifstream ifs(resolved, std::ios::binary);
    if (!ifs) {
        result.statusCode = 500;
        result.errorCode = "FILE_READ_FAIL";
        result.body = "Internal Server Error";
        return result;
    }

    std::ostringstream oss;
    oss << ifs.rdbuf();
    result.body = oss.str();
    result.statusCode = 200;
    result.fileSize = result.body.size();
    result.contentType = MimeType::get(resolved);
    return result;
}
