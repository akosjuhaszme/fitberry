// SPDX-License-Identifier: MIT
#ifndef HTTPPARSE_H
#define HTTPPARSE_H

#include <string>

// The HTTP/1.1 part of TlsHttp, without network code (host tests: tests/).

// True once raw holds a whole HTTP answer (Content-Length reached or the last
// chunk seen). Needed because some servers (MEGA's API) keep the connection
// open despite "Connection: close", so waiting for EOF would time out.
bool httpResponseComplete(const std::string &raw);

// Splits a raw answer into status and body and decodes chunked transfer encoding.
// False with *error set when it is not HTTP or was cut off; *status is still set
// when the first line arrived.
bool httpParseResponse(const std::string &raw, int *status, std::string *body, std::string *error);

#endif
