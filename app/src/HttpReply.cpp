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

// One request's inputs (Qt 4's QtConcurrent::run takes at most 5 arguments).
struct TlsJob {
    std::string method, host, tlsName, path, body;
    std::vector<std::string> headers;
};

static TlsHttpResult runRequest(const TlsJob &job)
{
    std::string extraCa, cert, key;
    if (HttpReply::hasServerCa())
        extraCa = (HttpReply::clientCertDir() + "/ca.pem").toUtf8().constData();
    if (HttpReply::hasClientCert()) {
        cert = (HttpReply::clientCertDir() + "/client.pem").toUtf8().constData();
        key = (HttpReply::clientCertDir() + "/client.key").toUtf8().constData();
    }
    return tlsHttpRequest(job.method, job.host, job.tlsName, job.path, job.headers, job.body, kCaFile, extraCa, cert, key, 30000);
}

HttpReply::HttpReply(const QByteArray &method, const QString &url, const QString &tlsName,
                     const QList<QByteArray> &headers, const QByteArray &body, QObject *parent)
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
    TlsJob job;
    job.method = std::string(method.constData(), method.size());
    job.host = std::string(host.constData(), host.size());
    job.tlsName = std::string(tlsName.trimmed().toUtf8().constData());
    job.path = std::string(path.constData(), path.size());
    job.body = std::string(body.constData(), body.size());
    for (int i = 0; i < headers.size(); ++i)
        job.headers.push_back(std::string(headers.at(i).constData(), headers.at(i).size()));
    m_watcher.setFuture(QtConcurrent::run(runRequest, job));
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

bool HttpReply::maybeArrived() const
{
    return !ok() && m_result.sent;
}

bool HttpReply::retried() const
{
    return m_result.retried;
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
    QString e = QString::fromUtf8(m_result.error.c_str());
    if (e.startsWith("certificate:") && !hasServerCa())
        e += QString::fromLatin1(" No own server CA is in use: see Settings for Documents/FitBerry/ca.pem.");
    return e;
}

QString HttpReply::tlsInfo() const
{
    return QString::fromUtf8(m_result.tlsInfo.c_str());
}
