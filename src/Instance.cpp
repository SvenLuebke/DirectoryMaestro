// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Instance.h"
#include "Platform.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>

namespace Instance {
namespace {

constexpr quint32 kVersion = 1;   // of what a start sends: version, its working folder, its arguments

std::function<void(const QStringList&, const QString&)>& receiverFn()
{
    static std::function<void(const QStringList&, const QString&)> f;
    return f;
}

QLocalServer*& server()
{
    static QLocalServer* s = nullptr;
    return s;
}

/// Reads what a later start sent (it may come in parts), hands it to the receiver and answers, so that the
/// start knows it was taken and ends.
void serve(QLocalSocket* socket)
{
    QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket] {
        QDataStream in(socket);
        in.startTransaction();
        quint32 version = 0;
        QString cwd;
        QStringList args;
        in >> version >> cwd >> args;
        if (!in.commitTransaction()) return;   // not all there yet
        if (version != kVersion) { socket->disconnectFromServer(); return; }
        if (receiverFn()) receiverFn()(args, cwd);
        socket->write("1");
        socket->flush();
        socket->disconnectFromServer();
    });
}

}

/// The socket's name: one per user and configuration folder (a hash of it), so other users and a sandbox
/// (`--screenshot`) never meet this one.
QString serverName()
{
    const QByteArray key = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation).toUtf8();
    return QStringLiteral("DirectoryMaestro-") + QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex().left(16));
}

/// At the start (main): when a Directory Maestro of this user runs already and forward is true, hands args
/// (the command line without the program) and the working folder to it and returns true: this start ends.
/// Else this one takes later starts itself (unless one runs already) and returns false. A lock keeps two
/// starts at the same moment from both becoming the first. A running one that does not answer within a few
/// seconds is passed over: this start goes on as a program of its own.
bool handOver(const QStringList& args, bool forward)
{
    QLockFile lock(QDir::tempPath() + u'/' + serverName() + QStringLiteral(".lock"));
    lock.setStaleLockTime(10000);
    lock.tryLock(5000);   // without it (a start that hangs): go on all the same
    QLocalSocket socket;
    socket.connectToServer(serverName());
    if (socket.waitForConnected(1000)) {
        if (!forward) return false;   // that one takes the later starts
        Platform::allowForegroundFromOthers();   // its new window may come to the front
        QByteArray data;
        QDataStream out(&data, QIODevice::WriteOnly);
        out << kVersion << QDir::currentPath() << args;
        socket.write(data);
        return socket.waitForBytesWritten(3000) && socket.waitForReadyRead(5000) && socket.read(1) == "1";
    }
    QLocalServer::removeServer(serverName());   // one left behind by a crash (Linux: its socket file)
    auto* s = new QLocalServer;
    s->setSocketOptions(QLocalServer::UserAccessOption);
    if (!s->listen(serverName())) {
        delete s;
        return false;
    }
    QObject::connect(s, &QLocalServer::newConnection, s, [s] {
        while (QLocalSocket* c = s->nextPendingConnection()) serve(c);
    });
    server() = s;
    return false;
}

/// What a later start asks for: its arguments and its working folder (for relative paths). Set by main.
void setReceiver(std::function<void(const QStringList& args, const QString& cwd)> receiver)
{
    receiverFn() = std::move(receiver);
}

/// This one takes later starts (handOver made it listen).
bool listening() { return server() && server()->isListening(); }

}
