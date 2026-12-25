// SPDX-License-Identifier: MIT
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include "HttpParse.h"

namespace {

struct Parsed {
    bool ok;
    int status;
    std::string body, error;
};

Parsed parse(const std::string &raw)
{
    Parsed p;
    p.status = 0;
    p.ok = httpParseResponse(raw, &p.status, &p.body, &p.error);
    return p;
}

const std::string kChunkedHead = "HTTP/1.1 200 OK\r\ntransfer-encoding: chunked\r\n\r\n";

} // namespace

TEST_CASE("an answer with a length is complete when the body has arrived")
{
    const std::string head = "HTTP/1.1 201 Created\r\nCONTENT-LENGTH: 5\r\n\r\n";
    CHECK_FALSE(httpResponseComplete("HTTP/1.1 201 Created\r\nContent-Le"));
    CHECK_FALSE(httpResponseComplete(head + "[1,2"));
    CHECK(httpResponseComplete(head + "[1,2]"));
    const Parsed p = parse(head + "[1,2]");
    CHECK(p.ok);
    CHECK(p.status == 201);
    CHECK(p.body == "[1,2]");
}

TEST_CASE("a cut-off body is an error, but the status is kept")
{
    const Parsed p = parse("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n[1,2");
    CHECK_FALSE(p.ok);
    CHECK(p.status == 200);
    CHECK(p.body == "");
    CHECK(p.error != "");
}

TEST_CASE("chunks are joined")
{
    const std::string raw = kChunkedHead + "4\r\n[1,2\r\nA;x=y\r\n,3,4,5,6,7\r\n1\r\n]\r\n0\r\n\r\n";
    CHECK(httpResponseComplete(raw));
    const Parsed p = parse(raw);
    CHECK(p.ok);
    CHECK(p.body == "[1,2,3,4,5,6,7]");
    CHECK(httpResponseComplete(kChunkedHead + "0\r\n\r\n"));
    CHECK(parse(kChunkedHead + "0\r\n\r\n").ok);
}

TEST_CASE("chunked answers that stop early are errors")
{
    CHECK_FALSE(httpResponseComplete(kChunkedHead + "4\r\n[1,2\r\n"));
    CHECK_FALSE(parse(kChunkedHead + "4\r\n[1,2\r\n").ok);
    CHECK_FALSE(parse(kChunkedHead + "FF\r\n[1,2\r\n").ok);
    CHECK_FALSE(parse(kChunkedHead + "FFFFFFFFFFFFFFFF\r\n[1,2\r\n0\r\n\r\n").ok);
    CHECK_FALSE(parse(kChunkedHead).ok);
}

TEST_CASE("answers without a body")
{
    CHECK(httpResponseComplete("HTTP/1.1 204 No Content\r\nServer: x\r\n\r\n"));
    const Parsed p = parse("HTTP/1.1 204 No Content\r\nServer: x\r\n\r\n");
    CHECK(p.ok);
    CHECK(p.status == 204);
}

TEST_CASE("without a length the end of the connection ends the body")
{
    CHECK_FALSE(httpResponseComplete("HTTP/1.0 200 OK\r\n\r\nabc"));
    CHECK(parse("HTTP/1.0 200 OK\r\n\r\nabc").body == "abc");
}

TEST_CASE("other data is not taken for an answer")
{
    CHECK_FALSE(parse("").ok);
    CHECK_FALSE(parse("SSH-2.0-OpenSSH_9.6\r\n\r\n").ok);
    CHECK_FALSE(parse("HTTP/1.1 200 OK\r\nServer: x").ok);
}
