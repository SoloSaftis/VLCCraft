// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VLC_SECOND_READ_HPP
#define VLC_SECOND_READ_HPP

#include <QStorageInfo>
#include <QString>
#include <QUrl>

// Seek previews, the audio waveform and the subtitle timeline are made from a
// second read of the playing media. Only a file on an ordinary file system can
// be read twice without disturbing playback. An optical drive reads one place
// at a time: every extra read moves its head away from the film, which stalls
// playback and wears the drive. A disc is read in sequence, by the player only.
inline bool mediaAllowsSecondRead(const QUrl& url)
{
    if (!url.isLocalFile()) return false;
    const QString path = url.toLocalFile();
    if (path.startsWith(QLatin1String("/dev/"))) return false;
    const QByteArray type = QStorageInfo(path).fileSystemType();
    return type != "udf" && type != "iso9660";
}
#endif
