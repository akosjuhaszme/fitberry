// SPDX-License-Identifier: MIT
#include "HttpReply.h"

#include <QFile>
#include <QUrl>
#include <QtCore/QtConcurrentRun>

static const char *kCaFile = "app/native/assets/cacert.pem";

QString HttpReply::clientCertDir()
{
    return QString::fromLatin1("/accounts/1000/shared/documents/FitBerry");
}

bool HttpReply::hasServerCa()
{
    return QFile::exists(clientCertDir() + "/ca.pem");
}

bool HttpReply::hasClientCert()
{
    return QFile::exists(clientCertDir() + "/client.pem") && QFile::exists(clientCertDir() + "/client.key");
}

static TlsHttpResult runRequest(const std::string &method, const std::string &host,
                                const std::string &path, const std::vector<std::string> &headers,
                                const std::string &body)
{
    std::string extraCa, cert, key;
    if (HttpReply::hasServerCa())
        extraCa = (HttpReply::clientCertDir() + "/ca.pem").toUtf8().constData();
    if (HttpReply::hasClientCert()) {
        cert = (HttpReply::clientCertDir() + "/client.pem").toUtf8().constData();
        key = (HttpReply::clientCertDir() + "/client.key").toUtf8().constData();
    }
    return tlsHttpRequest(method, host, path, headers, body, kCaFile, extraCa, cert, key, 30000);
}

HttpReply::HttpReply(const QByteArray &method, const QString &url, const QList<QByteArray> &headers,
                     const QByteArray &body, QObject *parent)
    : QObject(parent)
{
    connect(&m_watcher, SIGNAL(finished()), this, SLOT(onDone()));
    const QUrl u(url);
    if (u.scheme() != "https" || u.host().isEmpty()) {
        m_result.error = "the server address must start with https://";
        QMetaObject::invokeMethod(this, "onDone", Qt::QueuedConnection);
        return;
    }
    QByteArray host = u.host().toUtf8();
    if (u.port() > 0)
        host += ':' + QByteArray::number(u.port());
    QByteArray path = u.encodedPath();
    if (path.isEmpty())
        path = "/";
    if (u.hasQuery())
        path += '?' + u.encodedQuery();
    std::vector<std::string> h;
    for (int i = 0; i < headers.size(); ++i)
        h.push_back(std::string(headers.at(i).constData(), headers.at(i).size()));
    m_watcher.setFuture(QtConcurrent::run(runRequest,
                                          std::string(method.constData(), method.size()),
                                          std::string(host.constData(), host.size()),
                                          std::string(path.constData(), path.size()), h,
                                          std::string(body.constData(), body.size())));
}

void HttpReply::onDone()
{
    if (m_watcher.future().isFinished() && m_watcher.future().resultCount() > 0)
        m_result = m_watcher.result();
    emit finished();
}

bool HttpReply::ok() const
{
    return m_result.error.empty();
}

int HttpReply::status() const
{
    return m_result.status;
}

QByteArray HttpReply::body() const
{
    return QByteArray(m_result.body.data(), int(m_result.body.size()));
}

QString HttpReply::errorString() const
{
    return QString::fromUtf8(m_result.error.c_str());
}

QString HttpReply::tlsInfo() const
{
    return QString::fromUtf8(m_result.tlsInfo.c_str());
}
