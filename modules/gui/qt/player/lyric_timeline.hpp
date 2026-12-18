// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>
#include <QList>
#include <algorithm>
#include <limits>

namespace LyricTimeline
{
// The demuxer packs SYLT and USLT as millisecond/text records. Parse once,
// retaining input order for lines that share a timestamp.
template<class Line>
QList<Line> parse(const QByteArray &raw)
{
    QList<Line> lines;
    const QString data = QString::fromUtf8(raw);
    qint64 previous = 0;
    bool sorted = true;
    for (const auto entry : QStringView(data).tokenize(QChar(0x1e), Qt::SkipEmptyParts))
    {
        const auto split = entry.indexOf(QChar(0x1f));
        if (split <= 0)
            continue;
        bool ok;
        const auto ms = entry.first(split).toLongLong(&ok);
        if (!ok || ms < 0 || ms > std::numeric_limits<qint64>::max() / 1000)
            continue;
        sorted &= ms >= previous;
        previous = ms;
        lines.append(Line(entry.sliced(split + 1).toString(), ms * 1000));
    }
    if (!sorted)
        std::stable_sort(lines.begin(), lines.end(), [](const Line &a, const Line &b) {
            return a.time().toVLCTick() < b.time().toVLCTick();
        });
    return lines;
}

template<class Line>
int indexAt(const QList<Line> &lines, qint64 now)
{
    // Keep the player's one tick tolerance at a line boundary. upper_bound
    // picks the last simultaneous line, including after a backward seek.
    const auto next = std::upper_bound(lines.cbegin(), lines.cend(), now,
        [](qint64 t, const Line &line) { return t < line.time().toVLCTick() - 1; });
    return static_cast<int>(next - lines.cbegin()) - 1;
}
}
