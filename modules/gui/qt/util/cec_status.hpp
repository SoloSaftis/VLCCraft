// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <functional>

// Read only. Never claim a logical address, request active source, initiate
// ARC, inject keys, change volume or replace the kernel's RC passthrough.
namespace CecStatus {
inline QString adapter(const QString& devices = "/dev", const QString& drm = "/sys/class/drm")
{
    const QDir dev(devices);
    const auto nodes = dev.entryList({"cec[0-9]*"}, QDir::System | QDir::Files | QDir::NoSymLinks);
    if (nodes.size() != 1) return {};
    const QDir displays(drm);
    int connected = 0;
    for (const auto& entry : displays.entryList({"card*-*"}, QDir::Dirs)) {
        QFile status(displays.filePath(entry + "/status"));
        if (status.open(QIODevice::ReadOnly) && status.readLine().trimmed() == "connected")
            ++connected;
    }
    return connected == 1 ? dev.filePath(nodes.front()) : QString();
}

inline QString describe(const QByteArray& reply)
{
    QString tv, receiver, mode;
    enum { None, Television, Amplifier } peer = None;
    for (const auto& raw : reply.split('\n')) {
        const auto line = QString::fromLatin1(raw).trimmed();
        if (line.startsWith("Transmit from ")) peer = None;
        if (line.startsWith("Received from ")) {
            if (line.endsWith("(0):")) peer = Television;
            else if (line.endsWith("(5):")) peer = Amplifier;
            else peer = None;
        }
        if (line.startsWith("name: ")) {
            const auto name = line.mid(6).simplified();
            if (name.size() > 14 || name.contains(QRegularExpression("[^ -~]"))) continue;
            if (peer == Television) tv = name;
            if (peer == Amplifier) receiver = name;
        }
        if (peer == Amplifier && line.startsWith("sys-aud-status: ")) {
            if (line.contains("(0x01)")) mode = QObject::tr("System audio on");
            if (line.contains("(0x00)")) mode = QObject::tr("System audio off");
        }
    }
    QStringList parts;
    if (!tv.isEmpty()) parts << QObject::tr("TV %1").arg(tv);
    if (!receiver.isEmpty()) parts << receiver;
    if (!mode.isEmpty()) parts << mode;
    return parts.isEmpty() ? QString() : QStringLiteral("CEC · ") + parts.join(" · ");
}

inline void query(QObject* parent, const QString& device, std::function<void(QString)> done)
{
    auto* proc = new QProcess(parent);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    proc->setProcessEnvironment(env);
    const auto finish = [proc, done] {
        proc->deleteLater();
        done(describe(proc->readAllStandardOutput()));
    };
    QObject::connect(proc, &QProcess::finished, proc, finish);
    QObject::connect(proc, &QProcess::errorOccurred, proc, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish();
    });
    QTimer::singleShot(5500, proc, &QProcess::kill);
    proc->start(QStringLiteral("cec-ctl"), {"-d", device, "--skip-info",
        "-t0", "--give-osd-name", "-t5", "--give-osd-name", "--give-system-audio-mode-status"});
}
}
