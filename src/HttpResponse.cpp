#include "../include/HttpResponse.h"
#include <sstream>

std::string HttpResponse::statusText(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 500: return "Internal Server Error";
        default:  return "Unknown";
    }
}

std::string HttpResponse::build(int statusCode,
                                const std::string& contentType,
                                const std::string& body) {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << statusCode << ' ' << statusText(statusCode) << "\r\n"
        << "Content-Type: " << contentType << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Connection: close\r\n"
        << "\r\n"
        << body;
    return oss.str();
}

std::string HttpResponse::buildErrorPage(int statusCode, const std::string& message) {
    std::ostringstream body;
    body << "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>"
         << statusCode << ' ' << statusText(statusCode)
         << "</title></head><body><h1>" << statusCode << ' '
         << statusText(statusCode) << "</h1><p>" << message
         << "</p></body></html>";
    return build(statusCode, "text/html; charset=utf-8", body.str());
}
