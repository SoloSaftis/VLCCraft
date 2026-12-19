// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QHostAddress>
#include <QProcess>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QtEndian>
#include <functional>

// Query only a unique local Onkyo announcement. An IFA response describes
// the active listening mode, not the installed speakers or PCM capacity.
namespace OnkyoStatus {
inline QHostAddress discover(const QByteArray& listing)
{
    QHostAddress candidate;
    for (const auto& line : listing.split('\n')) {
        const auto fields = line.split(';');
        if (fields.size() < 9 || fields[0] != "=" || fields[2] != "IPv4"
            || fields[5] != "local" || !fields[6].toLower().startsWith("onkyo-")
            || !fields[6].toLower().endsWith(".local")) continue;
        const QHostAddress address(QString::fromLatin1(fields[7]));
        if (address.protocol() != QAbstractSocket::IPv4Protocol
            || !address.isPrivateUse()) continue;
        if (!candidate.isNull() && address != candidate) return {};
        candidate = address;
    }
    return candidate;
}

inline QString describe(const QByteArray& payload)
{
    if (!payload.startsWith("!1IFA")) return {};
    const auto fields = QString::fromLatin1(payload.mid(5)).split(',');
    if (fields.size() < 6 || !QRegularExpression("^HDMI [0-9]+$").match(fields[0]).hasMatch()
        || fields[1].isEmpty() || fields[1] == "N/A") return {};
    QStringList input, output;
    for (int i = 0; i < 6; ++i) {
        const auto value = fields[i].section(QChar(0x1a), 0, 0).simplified();
        if (value.size() > 64 || value.contains(QRegularExpression("[^ -~]"))) return {};
        if (!value.isEmpty()) (i < 4 ? input : output) << value;
    }
    if (output.isEmpty()) return {};
    return QStringLiteral("Onkyo · ") + input.join(" · ") + " → " + output.join(" · ");
}

class Probe final : public QObject
{
    QTcpSocket socket;
    QProcess browse;
    QByteArray buffer;
    std::function<void(QString)> done;
    void finish(QString result = {})
    {
        if (!done) return;
        auto callback = std::move(done);
        done = {};
        deleteLater();
        socket.abort();
        if (browse.state() != QProcess::NotRunning) browse.kill();
        callback(result);
    }
    void read()
    {
        buffer += socket.readAll();
        while (buffer.size() >= 16) {
            const auto size = qFromBigEndian<quint32>(buffer.constData() + 8);
            if (!buffer.startsWith(QByteArray::fromHex("4953435000000010"))
                || buffer[12] != 1 || size > 8192) return finish();
            if (buffer.size() < 16 + size) return;
            const auto message = buffer.mid(16, size);
            buffer.remove(0, 16 + size);
            if (message.startsWith("!1IFA")) return finish(describe(message));
        }
    }
public:
    Probe(QObject* parent, std::function<void(QString)> callback)
        : QObject(parent), done(std::move(callback))
    {
        connect(&browse, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            if (!done) return;
            const auto address = discover(browse.readAllStandardOutput());
            if (code || status != QProcess::NormalExit || address.isNull()) return finish();
            socket.connectToHost(address, 60128);
        });
        connect(&browse, &QProcess::errorOccurred, this, [this](auto){ finish(); });
        connect(&socket, &QTcpSocket::connected, this, [this] {
            // eISCP v1, 16-byte header, ten-byte read-only audio info query.
            socket.write(QByteArray::fromHex("49534350000000100000000a01000000") + "!1IFAQSTN\r");
        });
        connect(&socket, &QTcpSocket::readyRead, this, &Probe::read);
        connect(&socket, &QTcpSocket::errorOccurred, this, [this](auto){ finish(); });
        QTimer::singleShot(3500, this, [this]{ finish(); });
        browse.start(QStringLiteral("avahi-browse"), {"-rtp", "_airplay._tcp"});
    }
};
}
