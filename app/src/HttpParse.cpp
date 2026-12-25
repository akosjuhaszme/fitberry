// SPDX-License-Identifier: MIT
#include "HttpParse.h"

#include <stdlib.h>
#include <string.h>

namespace {

const char *const kCut = "the connection broke before the whole answer arrived";

bool iequalsPrefix(const std::string &line, const char *prefix)
{
    const size_t n = strlen(prefix);
    if (line.size() < n)
        return false;
    for (size_t i = 0; i < n; ++i) {
        char a = line[i], b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = char(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = char(b - 'A' + 'a');
        if (a != b)
            return false;
    }
    return true;
}

// bodyLen < 0 means: no Content-Length header.
bool headerInfo(const std::string &raw, size_t *hdrEnd, long long *bodyLen, bool *chunked)
{
    const size_t end = raw.find("\r\n\r\n");
    if (end == std::string::npos)
        return false;
    *hdrEnd = end + 4;
    *bodyLen = -1;
    *chunked = false;
    size_t pos = raw.find("\r\n");
    while (pos != std::string::npos && pos < end) {
        const size_t next = raw.find("\r\n", pos + 2);
        const std::string line = raw.substr(pos + 2, (next == std::string::npos ? end : next) - pos - 2);
        if (iequalsPrefix(line, "content-length:"))
            *bodyLen = atoll(line.c_str() + 15);
        else if (iequalsPrefix(line, "transfer-encoding:") && line.find("chunked") != std::string::npos)
            *chunked = true;
        pos = next;
    }
    return true;
}

} // namespace

bool httpResponseComplete(const std::string &raw)
{
    size_t hdrEnd = 0;
    long long bodyLen = -1;
    bool chunked = false;
    if (!headerInfo(raw, &hdrEnd, &bodyLen, &chunked))
        return false;
    // "204 No Content" has neither a body nor a length header.
    const size_t sp = raw.find(' ');
    if (sp != std::string::npos && raw.compare(sp + 1, 3, "204") == 0)
        return true;
    if (chunked)
        return raw.size() >= hdrEnd + 5 && raw.compare(raw.size() - 5, 5, "0\r\n\r\n") == 0
            && (raw.size() == hdrEnd + 5 || raw.compare(raw.size() - 7, 2, "\r\n") == 0);
    if (bodyLen >= 0)
        return (long long)(raw.size() - hdrEnd) >= bodyLen;
    return false;
}

bool httpParseResponse(const std::string &raw, int *status, std::string *bodyOut, std::string *error)
{
    const size_t hdrEnd = raw.find("\r\n\r\n");
    if (hdrEnd == std::string::npos) {
        *error = "incomplete HTTP answer";
        return false;
    }
    const std::string head = raw.substr(0, hdrEnd);
    std::string body = raw.substr(hdrEnd + 4);
    const size_t sp = head.find(' ');
    if (head.compare(0, 5, "HTTP/") != 0 || sp == std::string::npos) {
        *error = "not an HTTP answer";
        return false;
    }
    *status = atoi(head.c_str() + sp + 1);

    size_t bodyStart = 0;
    long long bodyLen = -1;
    bool chunked = false;
    headerInfo(raw, &bodyStart, &bodyLen, &chunked);
    if (!chunked) {
        if (bodyLen >= 0 && (long long)body.size() < bodyLen && *status != 204 && *status != 304) {
            *error = kCut;
            return false;
        }
        *bodyOut = body;
        return true;
    }
    std::string out;
    size_t p = 0;
    for (;;) {
        const size_t eol = body.find("\r\n", p);
        if (eol == std::string::npos) {
            *error = kCut; // the closing "0" chunk never came
            return false;
        }
        const unsigned long len = strtoul(body.c_str() + p, 0, 16);
        p = eol + 2;
        if (len == 0)
            break;
        if (len > body.size() - p) {
            *error = kCut;
            return false;
        }
        out.append(body, p, len);
        p += len + 2;
    }
    *bodyOut = out;
    return true;
}
