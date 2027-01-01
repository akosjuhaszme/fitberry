// SPDX-License-Identifier: MIT
#include "TlsHttp.h"
#include "HttpParse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

namespace {

std::string mbedErr(const char *what, int code)
{
    char buf[160];
    mbedtls_strerror(code, buf, sizeof buf);
    char out[320];
    if (code == MBEDTLS_ERR_SSL_TIMEOUT)
        snprintf(out, sizeof out, "the server did not answer in time (%s: -0x%04X)", what, (unsigned)(-code));
    else
        snprintf(out, sizeof out, "%s: -0x%04X %s", what, (unsigned)(-code), buf);
    return out;
}

// The connection went dead or was cut, as opposed to an answer FitBerry does not accept.
bool connectionLost(int code)
{
    return code == MBEDTLS_ERR_SSL_TIMEOUT || code == MBEDTLS_ERR_SSL_CONN_EOF
           || code == MBEDTLS_ERR_NET_CONN_RESET || code == MBEDTLS_ERR_NET_RECV_FAILED
           || code == MBEDTLS_ERR_NET_SEND_FAILED;
}

std::string verifyErr(unsigned flags)
{
    char buf[512];
    mbedtls_x509_crt_verify_info(buf, sizeof buf, "", flags);
    std::string s(buf);
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] == '\n')
            s[i] = ';';
    return "certificate: " + s;
}

// A fatal alert from the server during/just after the handshake usually means it
// wants a (valid) client certificate. TLS 1.3 servers send it after our Finished,
// so it can also show up on the first read.
std::string alertErr(const char *what, int code, bool haveCert)
{
    if (code != MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE)
        return mbedErr(what, code);
    return haveCert ? "the server refused the client certificate (" + mbedErr(what, code) + ")"
                    : "the server asks for a client certificate: put client.pem and client.key "
                      "into the FitBerry folder in Documents (" + mbedErr(what, code) + ")";
}

// Mbed TLS is built without MBEDTLS_THREADING_C, so only one thread may be inside it.
// The lock is let go while a request waits for the network (see the callbacks below):
// one dead connection must not hold up the other requests or the certificate check
// in the settings, which runs on the UI thread.
pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
// Requests that change something still run one after the other: two drinks of water
// sent at once could overwrite each other on the server.
pthread_mutex_t g_writeLock = PTHREAD_MUTEX_INITIALIZER;
// The resolver's thread safety on BB10 is not documented well enough to rely on.
pthread_mutex_t g_dnsLock = PTHREAD_MUTEX_INITIALIZER;

const int kConnectTimeoutMs = 15000;
// The handshake needs no work from the server, so silence there means a dead connection.
const int kHandshakeTimeoutMs = 10000;
// First try of a GET: longer than SparkyFitness gives a barcode lookup (12 s).
const int kFirstReadTimeoutMs = 20000;

int sendUnlocked(void *ctx, const unsigned char *buf, size_t len)
{
    pthread_mutex_unlock(&g_lock);
    const int ret = mbedtls_net_send(ctx, buf, len);
    pthread_mutex_lock(&g_lock);
    return ret;
}

int recvUnlocked(void *ctx, unsigned char *buf, size_t len, uint32_t timeoutMs)
{
    pthread_mutex_unlock(&g_lock);
    const int ret = mbedtls_net_recv_timeout(ctx, buf, len, timeoutMs);
    pthread_mutex_lock(&g_lock);
    return ret;
}

// connect() to one address, waiting kConnectTimeoutMs at most (the system's own limit
// is over a minute). Returns the socket, or -1 with *timedOut set.
int connectOne(const struct addrinfo *a, bool *timedOut)
{
    const int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (fd < 0)
        return -1;
    const int flags = fcntl(fd, F_GETFL, 0);
    bool ok = fd < FD_SETSIZE && flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
    if (ok && connect(fd, a->ai_addr, a->ai_addrlen) != 0) {
        ok = errno == EINPROGRESS;
        if (ok) {
            fd_set w;
            FD_ZERO(&w);
            FD_SET(fd, &w);
            struct timeval tv;
            tv.tv_sec = kConnectTimeoutMs / 1000;
            tv.tv_usec = 0;
            const int n = select(fd + 1, 0, &w, 0, &tv);
            int err = 0;
            socklen_t len = sizeof err;
            *timedOut = n == 0;
            ok = n > 0 && getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&err, &len) == 0 && err == 0;
        }
    }
    if (!ok || fcntl(fd, F_SETFL, flags) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

// Replaces mbedtls_net_connect(). Returns an error text, empty when connected.
std::string connectTo(mbedtls_net_context *net, const std::string &name, const std::string &port,
                      int sendTimeoutMs)
{
    signal(SIGPIPE, SIG_IGN); // as mbedtls_net_connect() does: a closed socket is an error, not a crash
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    struct addrinfo *list = 0;
    pthread_mutex_lock(&g_dnsLock);
    const int found = getaddrinfo(name.c_str(), port.c_str(), &hints, &list);
    pthread_mutex_unlock(&g_dnsLock);
    if (found != 0)
        return "the server name was not found (is the phone online?)";
    bool timedOut = false;
    int fd = -1;
    for (const struct addrinfo *a = list; a && fd < 0 && !timedOut; a = a->ai_next)
        fd = connectOne(a, &timedOut);
    freeaddrinfo(list);
    if (fd < 0)
        return timedOut ? "the server did not answer in time" : "could not connect to the server";
    struct timeval tv;
    tv.tv_sec = sendTimeoutMs / 1000;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof tv);
    net->fd = fd;
    return std::string();
}

} // namespace

static TlsHttpResult requestOnce(const std::string &method, const std::string &host,
                                 const std::string &tlsName,
                                 const std::string &path, const std::vector<std::string> &headers,
                                 const std::string &body, const std::string &caFile,
                                 const std::string &extraCaFile,
                                 const std::string &certFile, const std::string &keyFile, int timeoutMs);

std::string tlsHttpCheckPem(const std::string &file, bool isKey, std::string *info)
{
    pthread_mutex_lock(&g_lock);
    std::string err;
    if (isKey) {
        mbedtls_pk_context pk;
        mbedtls_entropy_context entropy;
        mbedtls_ctr_drbg_context drbg;
        mbedtls_pk_init(&pk);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        int ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                                        (const unsigned char *)"fitberry", 8);
        if (ret == 0)
            ret = mbedtls_pk_parse_keyfile(&pk, file.c_str(), 0, mbedtls_ctr_drbg_random, &drbg);
        if (ret != 0)
            err = mbedErr("cannot read the key (must be unencrypted PEM)", ret);
        else if (info)
            *info = mbedtls_pk_get_name(&pk);
        mbedtls_pk_free(&pk);
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    } else {
        mbedtls_x509_crt crt;
        mbedtls_x509_crt_init(&crt);
        const int ret = mbedtls_x509_crt_parse_file(&crt, file.c_str());
        if (ret < 0) {
            err = mbedErr("cannot read the certificate (must be PEM)", ret);
        } else if (ret > 0 && crt.raw.len == 0) {
            err = "no usable certificate in the file";
        } else if (info) {
            int n = 0;
            for (const mbedtls_x509_crt *c = &crt; c && c->raw.len; c = c->next)
                ++n;
            char subj[256];
            if (mbedtls_x509_dn_gets(subj, sizeof subj, &crt.subject) < 0)
                subj[0] = 0;
            char num[16];
            snprintf(num, sizeof num, "%d", n);
            *info = std::string(num) + (n == 1 ? " certificate, " : " certificates, ") + subj;
            if (ret > 0)
                *info += " (some entries skipped)";
        }
        mbedtls_x509_crt_free(&crt);
    }
    pthread_mutex_unlock(&g_lock);
    return err;
}

bool tlsHttpGlobalInit()
{
    return psa_crypto_init() == PSA_SUCCESS;
}

TlsHttpResult tlsHttpRequest(const std::string &method, const std::string &host,
                             const std::string &tlsName,
                             const std::string &path, const std::vector<std::string> &headers,
                             const std::string &body, const std::string &caFile,
                             const std::string &extraCaFile,
                             const std::string &certFile, const std::string &keyFile, int timeoutMs)
{
    const bool isGet = method == "GET";
    TlsHttpResult r = requestOnce(method, host, tlsName, path, headers, body, caFile, extraCaFile, certFile,
                                  keyFile, isGet && timeoutMs > kFirstReadTimeoutMs ? kFirstReadTimeoutMs : timeoutMs);
    // One more try on a new connection. Never repeat a change the server may have carried out.
    if (r.lost && (isGet || !r.sent)) {
        r = requestOnce(method, host, tlsName, path, headers, body, caFile, extraCaFile, certFile, keyFile, timeoutMs);
        r.retried = true;
    }
    return r;
}

static TlsHttpResult requestOnce(const std::string &method, const std::string &host,
                                 const std::string &tlsName,
                                 const std::string &path, const std::vector<std::string> &headers,
                                 const std::string &body, const std::string &caFile,
                                 const std::string &extraCaFile,
                                 const std::string &certFile, const std::string &keyFile, int timeoutMs)
{
    const bool changes = method != "GET";
    if (changes)
        pthread_mutex_lock(&g_writeLock);
    pthread_mutex_lock(&g_lock);
    TlsHttpResult r;
    mbedtls_net_context net;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt ca;
    mbedtls_x509_crt own;
    mbedtls_pk_context ownKey;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_net_init(&net);
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&ca);
    mbedtls_x509_crt_init(&own);
    mbedtls_pk_init(&ownKey);
    const bool haveCert = !certFile.empty() && !keyFile.empty();
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);

    // "host" or "host:port"
    std::string name = host, port = "443";
    const size_t colon = host.find(':');
    if (colon != std::string::npos) {
        name = host.substr(0, colon);
        port = host.substr(colon + 1);
    }
    int ret = 0;
    std::string raw;
    const char *pers = "fitberry";
    do {
        ret = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                                    (const unsigned char *)pers, strlen(pers));
        if (ret != 0) { r.error = mbedErr("rng", ret); break; }
        ret = mbedtls_x509_crt_parse_file(&ca, caFile.c_str());
        if (ret < 0) { r.error = mbedErr("CA file", ret); break; }
        if (!extraCaFile.empty()) {
            // Own CA of a private server: added to the bundled roots; chain and
            // hostname/IP checks stay on (VERIFY_REQUIRED + set_hostname below).
            ret = mbedtls_x509_crt_parse_file(&ca, extraCaFile.c_str());
            if (ret != 0) { r.error = mbedErr("server CA file (Documents/FitBerry/ca.pem)", ret); break; }
        }
        pthread_mutex_unlock(&g_lock);
        r.error = connectTo(&net, name, port, timeoutMs);
        pthread_mutex_lock(&g_lock);
        if (!r.error.empty()) break;
        ret = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                          MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
        if (ret != 0) { r.error = mbedErr("config", ret); break; }
        mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&conf, &ca, 0);
        mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
        mbedtls_ssl_conf_read_timeout(&conf, (uint32_t)kHandshakeTimeoutMs);
        if (haveCert) {
            // Never log or copy the key; only the error code is reported.
            ret = mbedtls_x509_crt_parse_file(&own, certFile.c_str());
            if (ret != 0) { r.error = mbedErr("client certificate", ret); break; }
            ret = mbedtls_pk_parse_keyfile(&ownKey, keyFile.c_str(), 0, mbedtls_ctr_drbg_random, &drbg);
            if (ret != 0) { r.error = mbedErr("client key (must be unencrypted PEM)", ret); break; }
            ret = mbedtls_ssl_conf_own_cert(&conf, &own, &ownKey);
            if (ret != 0) { r.error = mbedErr("client certificate", ret); break; }
        }
        ret = mbedtls_ssl_setup(&ssl, &conf);
        if (ret != 0) { r.error = mbedErr("setup", ret); break; }
        // SNI + certificate name check (DNS name or IP SAN).
        ret = mbedtls_ssl_set_hostname(&ssl, tlsName.empty() ? name.c_str() : tlsName.c_str());
        if (ret != 0) { r.error = mbedErr("hostname", ret); break; }
        mbedtls_ssl_set_bio(&ssl, &net, sendUnlocked, 0, recvUnlocked);

        while ((ret = mbedtls_ssl_handshake(&ssl)) != 0) {
            if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE)
                break;
        }
        if (ret != 0) {
            r.lost = connectionLost(ret);
            const unsigned flags = mbedtls_ssl_get_verify_result(&ssl);
            r.error = (ret == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && flags)
                          ? verifyErr(flags) : alertErr("TLS handshake", ret, haveCert);
            break;
        }
        mbedtls_ssl_conf_read_timeout(&conf, (uint32_t)timeoutMs);
        r.tlsInfo = std::string(mbedtls_ssl_get_version(&ssl)) + " " + mbedtls_ssl_get_ciphersuite(&ssl);

        const std::string hostHeader = tlsName.empty() ? host
            : (colon == std::string::npos ? tlsName : tlsName + host.substr(colon));
        std::string req = method + " " + path + " HTTP/1.1\r\nHost: " + hostHeader + "\r\n";
        for (size_t i = 0; i < headers.size(); ++i)
            req += headers[i] + "\r\n";
        if (!body.empty() || method == "POST" || method == "PUT") {
            char len[32];
            snprintf(len, sizeof len, "%lu", (unsigned long)body.size());
            req += std::string("Content-Length: ") + len + "\r\n";
        }
        req += "Connection: close\r\n\r\n";
        req += body;
        r.sent = true;
        size_t sent = 0;
        while (sent < req.size()) {
            ret = mbedtls_ssl_write(&ssl, (const unsigned char *)req.data() + sent, req.size() - sent);
            if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
                continue;
            if (ret < 0)
                break;
            sent += size_t(ret);
        }
        if (ret < 0) { r.lost = connectionLost(ret); r.error = mbedErr("send", ret); break; }

        unsigned char buf[4096];
        for (;;) {
            ret = mbedtls_ssl_read(&ssl, buf, sizeof buf);
            if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE)
                continue;
#if defined(MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
            if (ret == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
                continue;
#endif
            if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || ret == 0)
                break;
            if (ret < 0) {
                // Some servers just drop the TCP connection after the body.
                r.lost = connectionLost(ret) && (raw.empty() || ret != MBEDTLS_ERR_NET_CONN_RESET);
                if (raw.empty() || ret != MBEDTLS_ERR_NET_CONN_RESET)
                    r.error = raw.empty() ? alertErr("read", ret, haveCert) : mbedErr("read", ret);
                break;
            }
            raw.append((const char *)buf, size_t(ret));
            // Stop at the end of the answer: some servers keep the connection open.
            if (httpResponseComplete(raw))
                break;
            if (raw.size() > 16u * 1024u * 1024u) { r.error = "answer too large"; break; }
        }
        mbedtls_ssl_close_notify(&ssl);
    } while (0);

    if (r.error.empty())
        httpParseResponse(raw, &r.status, &r.body, &r.error);

    mbedtls_net_free(&net);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&ca);
    mbedtls_x509_crt_free(&own);
    mbedtls_pk_free(&ownKey);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
    pthread_mutex_unlock(&g_lock);
    if (changes)
        pthread_mutex_unlock(&g_writeLock);
    return r;
}
