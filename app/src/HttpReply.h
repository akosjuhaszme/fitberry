// SPDX-License-Identifier: MIT
#ifndef HTTPREPLY_H
#define HTTPREPLY_H

#include "TlsHttp.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QtCore/QFutureWatcher>

// One HTTPS request run on a worker thread through TlsHttp; emits finished()
// on the main thread. Replaces QNetworkReply in SparkyClient.
class HttpReply : public QObject
{
    Q_OBJECT
public:
    // tlsName: optional server name for SNI/verification when url's host is an IP (else empty).
    HttpReply(const QByteArray &method, const QString &url, const QString &tlsName,
              const QList<QByteArray> &headers, const QByteArray &body, QObject *parent);

    bool ok() const;            // TLS/network fine (any HTTP status)
    // Failed after the request left the phone: the server may have carried it out.
    bool maybeArrived() const;
    bool retried() const;       // needed a second connection
    int status() const;         // HTTP status, 0 if none
    QByteArray body() const;
    QString errorString() const;
    QString tlsInfo() const;

    // Optional mTLS: client.pem + client.key (unencrypted PEM) in this folder.
    static QString clientCertDir();
    static bool hasClientCert();
    // Optional private CA for the server's certificate: ca.pem in the same folder.
    static bool hasServerCa();

Q_SIGNALS:
    void finished();

private Q_SLOTS:
    void onDone();

private:
    QFutureWatcher<TlsHttpResult> m_watcher;
    TlsHttpResult m_result;
};

#endif
