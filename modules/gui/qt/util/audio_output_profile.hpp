// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

struct AudioOutputProfile
{
    QString label;
    unsigned channels = 0;
    QStringList encoded;

    // Match VLC's selected PipeWire serial (or PulseAudio sink name), never
    // assume that the desktop default or the first connected display is in use.
    static AudioOutputProfile find(const QByteArray& json, const QString& id,
                                   const QString& alsa = QStringLiteral("/proc/asound"))
    {
        if (id.isEmpty()) return {};
        const auto sinks = QJsonDocument::fromJson(json).array();
        for (const auto& value : sinks) {
            const auto sink = value.toObject();
            const auto props = sink["properties"].toObject();
            if (id != props["object.serial"].toVariant().toString() && id != sink["name"].toString())
                continue;

            AudioOutputProfile profile;
            profile.label = sink["description"].toString();
            profile.channels = sink["channel_map"].toString().split(',', Qt::SkipEmptyParts).size();
            const auto card = props["api.alsa.pcm.card"].toVariant().toString();
            const auto monitor = props["alsa.name"].toString();
            if (sink["active_port"].toString().startsWith("hdmi-output-") && !monitor.isEmpty()
                && QRegularExpression("^[0-9]+$").match(card).hasMatch()) {
                const QDir dir(alsa + "/card" + card);
                const auto files = dir.entryList({"eld#*"}, QDir::Files);
                QHash<QString, QString> match;
                for (const auto& file : files) {
                    QFile eld(dir.filePath(file));
                    if (!eld.open(QIODevice::ReadOnly)) continue;
                    QHash<QString, QString> fields;
                    for (const auto& line : QString::fromUtf8(eld.readAll()).split('\n')) {
                        const auto text = line.simplified();
                        fields.insert(text.section(' ', 0, 0), text.section(' ', 1));
                    }
                    if (fields.value("eld_valid") != "1" || fields.value("monitor_present") != "1"
                        || fields.value("monitor_name") != monitor) continue;
                    if (!match.isEmpty()) { match.clear(); break; } // ambiguous duplicate displays
                    match = fields;
                }
                if (!match.isEmpty()) {
                    profile.label = monitor + " · " + match.value("connection_type");
                    unsigned pcm = 0;
                    QStringList capabilities;
                    for (int i = 0; i < match.value("sad_count").toInt(); ++i) {
                        const auto key = QStringLiteral("sad%1_").arg(i);
                        const auto code = match.value(key + "coding_type").section(' ', 0, 0);
                        const auto count = match.value(key + "channels").toUInt();
                        if (code == "[0x1]") pcm = qMax(pcm, count);
                        else {
                            const auto name = match.value(key + "coding_type").section(' ', 1);
                            if (!name.isEmpty() && !capabilities.contains(name)) capabilities << name;
                        }
                    }
                    if (pcm && profile.channels) profile.channels = qMin(pcm, profile.channels);
                    if (pcm) capabilities.prepend(QStringLiteral("PCM %1 ch").arg(pcm));
                    if (!capabilities.isEmpty())
                        profile.label += QStringLiteral(" (") + capabilities.join(", ") + ")";
                }
            }
            // Only count encoded routes enabled on the active sink, not every
            // format a receiver lists in ELD. Playback may still decode to PCM.
            for (const auto& format : sink["formats"].toArray()) {
                const auto codec = format.toString().section('-', 0, 0);
                if (codec == "ac3" || codec == "eac3" || codec == "dts") profile.encoded << codec;
            }
            if (profile.channels)
                profile.label += QStringLiteral(" · %1 ch PCM profile").arg(profile.channels);
            return profile;
        }
        return {};
    }
};
