// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Checks and installs a downloaded KEYDB.cfg archive for the Disc keys dialog.
// No disc input. The dialog downloads the archive; this file never uses the network.
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QString>
#include <QStringList>
#include <QTimeZone>
#include <QUrl>
#include <QtEndian>
#include <functional>
#include <optional>
#include <zlib.h>

namespace KeyDbUpdate
{

enum class Result
{
    Installed,  // a new database replaced the managed copy
    Current,    // the managed copy is as new as the download
    Invalid,    // the download or the existing file failed a check
    FileSystem, // the folder or the file could not be written
};

constexpr qint64 MaxArchive = qint64(64) << 20;
constexpr qint64 MaxData = qint64(256) << 20;
constexpr qint64 MaxLine = 256 * 1024;
constexpr qint64 MinRows = 1000;

inline QString host() { return QStringLiteral("fvonline-db.bplaced.net"); }

inline QStringList languages()
{
    return QStringLiteral("eng nor cat dan nld fin fra deu ita jpn kor por spa swe ces rus").split(QLatin1Char(' '));
}

// HTTPS only, one fixed host, one of the listed language editions.
inline QUrl archiveUrl(const QString& language)
{
    if (!languages().contains(language)) return {};
    return QUrl(QStringLiteral("https://%1/export/keydb_%2.zip").arg(host(), language));
}

inline QString targetPath(const QString& root, const QString& language)
{
    return root + QLatin1Char('/') + language + QStringLiteral("/KEYDB.cfg");
}

struct Info
{
    QDateTime created;
    qint64 rows = 0;
};

// The creation date from the database header, in UTC.
inline std::optional<QDateTime> stamp(const QByteArray& header)
{
    static const QRegularExpression pattern(
        QStringLiteral("^;[^\\r\\n]*keydb\\.cfg file created on [^,\\r\\n]+, "
                       "(\\d\\d)-(\\w{3})-(\\d\\d) (\\d\\d):(\\d\\d):(\\d\\d) UTC\\s*$"),
        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    const auto match = pattern.match(QString::fromLatin1(header));
    if (!match.hasMatch()) return std::nullopt;
    static const QStringList months = QStringLiteral("jan feb mar apr may jun jul aug sep oct nov dec").split(QLatin1Char(' '));
    const int month = months.indexOf(match.captured(2).toLower()) + 1;
    const QDateTime created(QDate(2000 + match.captured(3).toInt(), month, match.captured(1).toInt()),
                            QTime(match.captured(4).toInt(), match.captured(5).toInt(), match.captured(6).toInt()),
                            QTimeZone::UTC);
    if (month < 1 || !created.isValid()) return std::nullopt;
    return created;
}

// Checks database text as it arrives, without holding all of it in memory.
class Scanner
{
public:
    bool feed(const char* data, qint64 size)
    {
        if (m_failed) return false;
        if (m_header.size() < 2048) m_header.append(data, qMin<qint64>(size, 2048 - m_header.size()));
        m_size += size;
        if (m_size > MaxData) return fail();
        for (qint64 i = 0; i < size; ++i) {
            const char c = data[i];
            if (c == '\0' || ++m_line > MaxLine) return fail();
            step(c);
            if (c == '\n') {
                m_line = 0;
                m_state = Leading;
                m_digits = 0;
            }
        }
        return true;
    }

    // Call after the last byte.
    std::optional<Info> finish() const
    {
        const auto created = stamp(m_header);
        if (m_failed || !created || m_rows < MinRows) return std::nullopt;
        return Info{*created, m_rows};
    }

    qint64 size() const { return m_size; }

private:
    enum State { Leading, Zero, Digits, Equals, Done };

    bool fail() { m_failed = true; return false; }

    static bool space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

    // A key row is "0x", forty hexadecimal digits, optional white space and "=".
    void step(char c)
    {
        switch (m_state) {
        case Leading:
            if (!space(c)) m_state = c == '0' ? Zero : Done;
            break;
        case Zero:
            m_state = (c == 'x' || c == 'X') ? Digits : Done;
            break;
        case Digits:
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) m_state = Done;
            else if (++m_digits == 40) m_state = Equals;
            break;
        case Equals:
            if (c == '=') ++m_rows;
            if (!space(c) || c == '\n') m_state = Done;
            break;
        case Done:
            break;
        }
    }

    QByteArray m_header;
    qint64 m_size = 0, m_line = 0, m_rows = 0;
    int m_digits = 0;
    State m_state = Leading;
    bool m_failed = false;
};

inline std::optional<Info> inspectFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    Scanner scanner;
    QByteArray block(256 * 1024, Qt::Uninitialized);
    for (;;) {
        const qint64 count = file.read(block.data(), block.size());
        if (count < 0) return std::nullopt;
        if (count == 0) break;
        if (!scanner.feed(block.constData(), count)) return std::nullopt;
    }
    return scanner.finish();
}

// The single member of the downloaded archive.
struct ArchiveEntry
{
    int method = -1; // 0 stored, 8 deflated
    quint32 crc = 0;
    qint64 packed = 0, size = 0, offset = 0;
};

// Accept exactly one member named keydb.cfg: stored or deflated, a regular
// file, not encrypted, no ZIP64 and no multi-part archive.
inline std::optional<ArchiveEntry> archiveEntry(const QByteArray& zip)
{
    const auto u16 = [&zip](qint64 at) { return qFromLittleEndian<quint16>(zip.constData() + at); };
    const auto u32 = [&zip](qint64 at) { return qint64(qFromLittleEndian<quint32>(zip.constData() + at)); };
    const qint64 length = zip.size();
    if (length < 22 || length > MaxArchive) return std::nullopt;
    qint64 end = -1;
    for (qint64 at = length - 22; at >= 0 && at >= length - 22 - 65535; --at) {
        if (u32(at) == 0x06054b50 && at + 22 + u16(at + 20) == length) { end = at; break; }
    }
    if (end < 0 || u16(end + 4) != 0 || u16(end + 6) != 0 || u16(end + 8) != 1 || u16(end + 10) != 1)
        return std::nullopt;
    const qint64 directorySize = u32(end + 12), central = u32(end + 16);
    if (directorySize < 46 || central + directorySize > end || u32(central) != 0x02014b50) return std::nullopt;
    const int flags = u16(central + 8), nameLength = u16(central + 28);
    ArchiveEntry entry;
    entry.method = u16(central + 10);
    entry.crc = quint32(u32(central + 16));
    entry.packed = u32(central + 20);
    entry.size = u32(central + 24);
    const qint64 local = u32(central + 42);
    const quint32 mode = quint32(u32(central + 38)) >> 16;
    if (46 + nameLength + u16(central + 30) + u16(central + 32) != directorySize) return std::nullopt;
    if (zip.mid(central + 46, nameLength).toLower() != "keydb.cfg") return std::nullopt;
    if ((flags & 1) || (entry.method != 0 && entry.method != 8) || entry.size > MaxData) return std::nullopt;
    if ((mode & 0170000) != 0 && (mode & 0170000) != 0100000) return std::nullopt;
    if (entry.packed == 0xffffffffLL || entry.size == 0xffffffffLL || local == 0xffffffffLL) return std::nullopt;
    if (local + 30 > central || u32(local) != 0x04034b50) return std::nullopt;
    entry.offset = local + 30 + u16(local + 26) + u16(local + 28);
    if (entry.offset + entry.packed > central) return std::nullopt;
    if (entry.method == 0 && entry.packed != entry.size) return std::nullopt;
    return entry;
}

// Unpack the member into the sink, block by block. False on damaged data.
inline bool unpack(const QByteArray& zip, const ArchiveEntry& entry,
                   const std::function<bool(const char*, qint64)>& sink)
{
    const char* source = zip.constData() + entry.offset;
    quint32 crc = quint32(crc32(0L, Z_NULL, 0));
    qint64 total = 0;
    if (entry.method == 0) {
        for (qint64 at = 0; at < entry.packed; at += 256 * 1024) {
            const qint64 count = qMin<qint64>(256 * 1024, entry.packed - at);
            crc = quint32(crc32(crc, reinterpret_cast<const Bytef*>(source + at), uInt(count)));
            if (!sink(source + at, count)) return false;
        }
        return crc == entry.crc;
    }
    z_stream stream = {};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) return false;
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(source));
    stream.avail_in = uInt(entry.packed);
    QByteArray block(256 * 1024, Qt::Uninitialized);
    int status = Z_OK;
    bool ok = true;
    while (ok && status == Z_OK) {
        const uInt pending = stream.avail_in;
        stream.next_out = reinterpret_cast<Bytef*>(block.data());
        stream.avail_out = uInt(block.size());
        status = inflate(&stream, Z_NO_FLUSH);
        const qint64 count = block.size() - stream.avail_out;
        total += count;
        // Truncated data makes no progress: stop instead of waiting for more.
        ok = (status == Z_OK || status == Z_STREAM_END) && total <= entry.size
            && (count > 0 || stream.avail_in != pending || status == Z_STREAM_END);
        if (ok && count > 0) {
            crc = quint32(crc32(crc, reinterpret_cast<const Bytef*>(block.constData()), uInt(count)));
            ok = sink(block.constData(), count);
        }
    }
    inflateEnd(&stream);
    return ok && status == Z_STREAM_END && total == entry.size && crc == entry.crc;
}

// Replace the managed copy only with a complete, newer database of at least
// the same size. The new file is written beside the target, flushed, then
// renamed over it, so a failure at any point keeps the existing file.
inline Result install(const QByteArray& zip, const QString& target)
{
    const QFileInfo destination(target);
    if (destination.isSymLink() || destination.isJunction() || (destination.exists() && !destination.isFile()))
        return Result::Invalid;
    std::optional<Info> old;
    if (destination.exists()) {
        old = inspectFile(target);
        if (!old) return Result::Invalid;
    }
    const auto entry = archiveEntry(zip);
    if (!entry) return Result::Invalid;

    QSaveFile output(target);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) return Result::FileSystem;
    Scanner scanner;
    bool written = true;
    const bool unpacked = unpack(zip, *entry, [&](const char* data, qint64 size) {
        if (!scanner.feed(data, size)) return false;
        written = output.write(data, size) == size;
        return written;
    });
    const auto fresh = unpacked ? scanner.finish() : std::nullopt;
    if (!fresh || scanner.size() != entry->size || (old && fresh->rows < old->rows)) {
        output.cancelWriting();
        return written ? Result::Invalid : Result::FileSystem;
    }
    if (old && fresh->created <= old->created) {
        output.cancelWriting();
        return Result::Current;
    }
    return output.commit() ? Result::Installed : Result::FileSystem;
}

// Create <root>/<language> for the download. Refuses links in the path.
inline Result prepare(const QString& root, const QString& language)
{
    if (!languages().contains(language) || !QDir::isAbsolutePath(root)) return Result::Invalid;
    const QString folder = root + QLatin1Char('/') + language;
    const QFileInfo base(root), edition(folder);
    if (base.isSymLink() || base.isJunction() || edition.isSymLink() || edition.isJunction())
        return Result::Invalid;
    if (edition.isDir()) return Result::Installed;
    // Only this user needs the managed copy.
    const auto own = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
    return QDir().mkpath(root) && QDir().mkdir(folder, own) ? Result::Installed : Result::FileSystem;
}

} // namespace KeyDbUpdate
