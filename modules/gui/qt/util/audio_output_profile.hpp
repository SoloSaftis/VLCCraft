// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDir>
#include <QSet>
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
    bool hdmiMatched = false;
    bool onkyo = false;

    // Only label complete channel maps. Six or eight channels alone do
    // not distinguish 5.1, 7.1, 5.1.2 and other speaker assignments.
    static QString pcmLayout(QString map, unsigned channels)
    {
        map.remove('[').remove(']');
        const auto positions = map.simplified().split(QRegularExpression("[, ]+"), Qt::SkipEmptyParts);
        if (positions.size() != channels) return {};
        QSet<QString> speakers;
        const QStringList names = {"front-left", "front-right", "front-center", "lfe",
            "rear-left", "rear-right", "side-left", "side-right", "top-front-left", "top-front-right",
            "top-rear-left", "top-rear-right", "top-center", "top-side-left", "top-side-right"};
        const QStringList codes = {"FL","FR","FC","LFE","RL","RR","SL","SR","TFL","TFR","TRL","TRR","TC","TSL","TSR"};
        for (const auto& pos : positions) {
            const auto index = names.indexOf(pos);
            speakers.insert(index < 0 ? pos : codes[index]);
        }
        if (speakers.size() != channels || !speakers.contains("FL") || !speakers.contains("FR")) return {};
        speakers.remove("FL");
        speakers.remove("FR");
        int base = 2 + speakers.remove("FC");
        const int sub = speakers.remove("LFE");
        int heights = 0;
        for (const auto& pair : {"S", "R", "TF", "TR", "TS"}) {
            const auto prefix = QString::fromLatin1(pair);
            if (speakers.contains(prefix + "L") && speakers.contains(prefix + "R")) {
                speakers.remove(prefix + "L");
                speakers.remove(prefix + "R");
                (prefix.startsWith('T') ? heights : base) += 2;
            }
        }
        if (!speakers.isEmpty()) return {};
        return QStringLiteral("%1.%2").arg(base).arg(sub)
            + (heights ? QStringLiteral(".%1").arg(heights) : QString());
    }

    static QString streamLabel(const QString& status)
    {
        const auto fields = status.split('|');
        if (fields.size() != 4 || (fields[0] != "PipeWire" && fields[0] != "ALSA"))
            return {};
        const auto channels = fields[2].toUInt();
        const auto rate = fields[3].toUInt();
        if (!rate) return {};
        QString format;
        if (channels) {
            if (!QStringList{"F64", "F32", "S32", "S16", "U8"}.contains(fields[1])) return {};
            format = QStringLiteral("PCM %1 · %2 ch").arg(fields[1]).arg(channels);
        } else {
            static const QHash<QString, QString> codecs = {
                {"AC3", "AC-3"}, {"EAC3", "E-AC-3"}, {"DTS", "DTS"},
                {"TRUEHD", "TrueHD"}, {"DTSHD", "DTS-HD"}
            };
            if (fields[2] != "0" || !codecs.contains(fields[1])) return {};
            format = QStringLiteral("IEC 61937 %1").arg(codecs.value(fields[1]));
        }
        return QStringLiteral("%1 stream · %2 · %3 kHz%4").arg(fields[0], format)
            .arg(rate / 1000., 0, 'g', 6).arg(channels ? "" : " carrier");
    }

    // Match VLC's selected PipeWire serial (or PulseAudio sink name), never
    // assume that the desktop default or the first connected display is in use.
    static AudioOutputProfile find(const QByteArray& json, const QString& id,
                                   const QString& alsa = QStringLiteral("/proc/asound"))
    {
        if (id.isEmpty()) return {};
        const auto sinks = QJsonDocument::fromJson(json).array();
        for (const auto& value : sinks) {
            const auto sink = value.toObject();
            const auto info = sink["info"].toObject();
            const bool native = !info.isEmpty();
            const auto props = native ? info["props"].toObject() : sink["properties"].toObject();
            if (native && props["media.class"] != "Audio/Sink") continue;
            if (id != props["object.serial"].toVariant().toString() && id != sink["name"].toString())
                continue;

            AudioOutputProfile profile;
            profile.label = native ? props["node.description"].toString() : sink["description"].toString();
            profile.channels = native ? props["audio.channels"].toVariant().toUInt()
                : sink["channel_map"].toString().split(',', Qt::SkipEmptyParts).size();
            const bool hdmi = native ? props["device.profile.name"].toString().startsWith("hdmi-")
                : sink["active_port"].toString().startsWith("hdmi-output-");
            const auto card = props["api.alsa.pcm.card"].toVariant().toString();
            const auto monitor = props["alsa.name"].toString();
            if (hdmi && !monitor.isEmpty()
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
                    // ELD stores the PNP manufacturer in little-endian byte order (ONK).
                    profile.hdmiMatched = true;
                    profile.onkyo = match.value("manufacture_id").toUInt(nullptr, 0) == 0xcb3d;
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
            if (native) {
                const auto params = info["params"].toObject();
                for (const auto& entry : params["Props"].toArray()) {
                    for (const auto& value : entry.toObject()["iec958Codecs"].toArray()) {
                        const auto codec = value.toString().toLower();
                        if (codec == "ac3" || codec == "eac3" || codec == "dts"
                            || codec == "truehd" || codec == "dtshd")
                            profile.encoded << codec;
                    }
                }
            } else {
                for (const auto& format : sink["formats"].toArray()) {
                    const auto codec = format.toString().section('-', 0, 0);
                    if (codec == "ac3" || codec == "eac3" || codec == "dts") profile.encoded << codec;
                }
            }
            if (profile.channels)
                profile.label += QStringLiteral(" · %1 ch PCM profile").arg(profile.channels);
            const auto layout = pcmLayout(native ? props["audio.position"].toString()
                                                 : sink["channel_map"].toString(), profile.channels);
            if (!layout.isEmpty()) profile.label += " (" + layout + ")";
            return profile;
        }
        return {};
    }
};
