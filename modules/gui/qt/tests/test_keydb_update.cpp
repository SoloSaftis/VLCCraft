// SPDX-License-Identifier: GPL-2.0-or-later
#include <QTest>
#include <QTemporaryDir>
#include "util/keydb_update.hpp"

using KeyDbUpdate::Result;

struct Member
{
    QByteArray name;
    QByteArray data;
    bool deflated = true;
    quint16 flags = 0;
    quint32 mode = 0100644;
};

static QByteArray database(int day = 1, int rows = 1000)
{
    QByteArray text = QStringLiteral("; # AACS keydb.cfg file created on Sunday, %1-Dec-26 20:00:00 UTC\n")
        .arg(day, 2, 10, QLatin1Char('0')).toLatin1();
    for (int i = 0; i < rows; ++i)
        text += "0x" + QByteArray::number(i, 16).rightJustified(40, '0') + " = synthetic\n";
    return text;
}

static void put(QByteArray& out, quint32 value, int size)
{
    for (int i = 0; i < size; ++i) out.append(char(value >> (8 * i)));
}

// A minimal ZIP writer, independent of the reader under test.
static QByteArray zip(const QList<Member>& members)
{
    QByteArray out, directory;
    for (const auto& member : members) {
        QByteArray packed = member.data;
        if (member.deflated) {
            uLongf size = compressBound(uLong(member.data.size()));
            QByteArray buffer(qsizetype(size), Qt::Uninitialized);
            compress2(reinterpret_cast<Bytef*>(buffer.data()), &size,
                      reinterpret_cast<const Bytef*>(member.data.constData()), uLong(member.data.size()), 6);
            packed = buffer.mid(2, qsizetype(size) - 6); // drop the zlib header and checksum
        }
        const quint32 crc = quint32(crc32(0L, reinterpret_cast<const Bytef*>(member.data.constData()),
                                          uInt(member.data.size())));
        const quint32 offset = quint32(out.size());
        QByteArray shared;
        put(shared, 20, 2); put(shared, member.flags, 2); put(shared, member.deflated ? 8 : 0, 2);
        put(shared, 0, 4); put(shared, crc, 4); put(shared, quint32(packed.size()), 4);
        put(shared, quint32(member.data.size()), 4); put(shared, quint32(member.name.size()), 2);
        put(out, 0x04034b50, 4); out += shared; put(out, 0, 2); out += member.name + packed;
        put(directory, 0x02014b50, 4); put(directory, 0x031e, 2); directory += shared;
        put(directory, 0, 2); put(directory, 0, 2); put(directory, 0, 2); put(directory, 0, 2);
        put(directory, member.mode << 16, 4); put(directory, offset, 4); directory += member.name;
    }
    const quint32 start = quint32(out.size());
    out += directory;
    put(out, 0x06054b50, 4); put(out, 0, 2); put(out, 0, 2);
    put(out, quint32(members.size()), 2); put(out, quint32(members.size()), 2);
    put(out, quint32(directory.size()), 4); put(out, start, 4); put(out, 0, 2);
    return out;
}

static QByteArray archive(int day = 1, int rows = 1000, const QByteArray& name = "keydb.cfg")
{
    return zip({{name, database(day, rows)}});
}

class TestKeyDbUpdate : public QObject
{
    Q_OBJECT
    QTemporaryDir m_folder;
    QString m_target;

    QByteArray stored() const
    {
        QFile file(m_target);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

private slots:
    void init()
    {
        QVERIFY(m_folder.isValid());
        m_target = m_folder.filePath(QStringLiteral("KEYDB.cfg"));
        QFile::remove(m_target);
    }

    void initialNewerEqualOlder()
    {
        QCOMPARE(KeyDbUpdate::install(archive(1), m_target), Result::Installed);
        QCOMPARE(KeyDbUpdate::install(archive(2), m_target), Result::Installed);
        QCOMPARE(KeyDbUpdate::install(archive(2), m_target), Result::Current);
        QCOMPARE(KeyDbUpdate::install(archive(1), m_target), Result::Current);
        QVERIFY(stored().contains("02-Dec"));
        QCOMPARE(stored(), database(2));
    }

    void storedMember()
    {
        QCOMPARE(KeyDbUpdate::install(zip({{"KeyDB.cfg", database(3), false}}), m_target), Result::Installed);
        QCOMPARE(stored(), database(3));
    }

    void invalidKeepsPrevious()
    {
        QCOMPARE(KeyDbUpdate::install(archive(1, 1001), m_target), Result::Installed);
        const QByteArray first = stored();
        QByteArray damaged = archive(2, 1001), truncated = archive(2, 1001), nul = database(2, 1001);
        damaged[damaged.size() / 2] = char(damaged[damaged.size() / 2] ^ 0x55);
        truncated.truncate(truncated.size() - 30);
        nul[100] = '\0';
        const QList<QByteArray> bad = {
            archive(2),                                              // fewer rows than the installed file
            archive(3, 2),                                           // incomplete
            archive(2, 1001, "../keydb.cfg"),                        // unexpected name
            zip({{"keydb.cfg", database(2, 1001)}, {"extra", ""}}),  // more than one member
            archive(45, 1001),                                       // impossible date
            zip({{"keydb.cfg", database(2, 1001), true, 1}}),        // encrypted flag
            zip({{"keydb.cfg", database(2, 1001), true, 0, 0120777}}), // a link, not a regular file
            zip({{"keydb.cfg", nul}}),                               // NUL byte
            zip({{"keydb.cfg", database(2, 1001) + QByteArray(KeyDbUpdate::MaxLine + 1, 'x')}}), // long line
            damaged, truncated, QByteArray("broken"), QByteArray(),
        };
        for (qsizetype i = 0; i < bad.size(); ++i) {
            QVERIFY2(KeyDbUpdate::install(bad[i], m_target) == Result::Invalid, qPrintable(QString::number(i)));
            QCOMPARE(stored(), first);
            QCOMPARE(QDir(m_folder.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                     QStringList{QStringLiteral("KEYDB.cfg")});
        }
    }

    void damagedExistingFileIsNotReplaced()
    {
        QFile file(m_target);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a database\n");
        file.close();
        QCOMPARE(KeyDbUpdate::install(archive(2), m_target), Result::Invalid);
        QCOMPARE(stored(), QByteArray("not a database\n"));
    }

    void unsafeDestination()
    {
        QVERIFY(QDir().mkdir(m_target));
        QCOMPARE(KeyDbUpdate::install(archive(), m_target), Result::Invalid);
        QVERIFY(QDir().rmdir(m_target));
        const QString elsewhere = m_folder.filePath(QStringLiteral("elsewhere"));
        if (!QFile::link(elsewhere, m_target) || !QFileInfo(m_target).isSymLink())
            QSKIP("Symbolic links are not available here.");
        QCOMPARE(KeyDbUpdate::install(archive(), m_target), Result::Invalid);
        QVERIFY(!QFileInfo::exists(elsewhere));
        QFile::remove(m_target);
    }

    void failedCommitKeepsPrevious()
    {
#ifdef Q_OS_WIN
        // Windows refuses to replace a file that another handle keeps open.
        QCOMPARE(KeyDbUpdate::install(archive(1), m_target), Result::Installed);
        QFile reader(m_target);
        QVERIFY(reader.open(QIODevice::ReadOnly));
        const Result result = KeyDbUpdate::install(archive(2), m_target);
        reader.close();
        if (result == Result::Installed) {
            QVERIFY(stored().contains("02-Dec"));
        } else {
            QCOMPARE(result, Result::FileSystem);
            QVERIFY(stored().contains("01-Dec"));
        }
        QCOMPARE(QDir(m_folder.path()).entryList(QDir::Files | QDir::Hidden), QStringList{QStringLiteral("KEYDB.cfg")});
#else
        QSKIP("Replacing an open file succeeds on this system.");
#endif
    }

    void scannerCountsWholeRows()
    {
        KeyDbUpdate::Scanner scanner;
        const QByteArray text = "; keydb.cfg file created on Sunday, 01-Dec-26 20:00:00 UTC\r\n"
            "  0X" + QByteArray(40, 'A') + "\t =1\n"       // row
            "0x" + QByteArray(39, 'a') + " = short\n"      // 39 digits
            "0x" + QByteArray(41, 'a') + " = long\n"       // 41 digits
            "x 0x" + QByteArray(40, 'a') + " = late\n"     // not at the start
            "0x" + QByteArray(40, 'a') + " : no equals\n"
            "0x" + QByteArray(40, 'b') + "=";              // row without a line end
        for (const char c : text) QVERIFY(scanner.feed(&c, 1));
        QVERIFY(!scanner.finish());                         // two rows are far below the minimum
        QVERIFY(KeyDbUpdate::stamp(text.left(2048)));
        QCOMPARE(*KeyDbUpdate::stamp(text.left(2048)),
                 QDateTime(QDate(2026, 12, 1), QTime(20, 0, 0), QTimeZone::UTC));
        QVERIFY(!KeyDbUpdate::stamp("; keydb.cfg file created on Sunday, 01-Foo-26 20:00:00 UTC\n"));
        QVERIFY(!KeyDbUpdate::stamp("keydb.cfg file created on Sunday, 01-Dec-26 20:00:00 UTC\n"));
    }

    void addressAndFolders()
    {
        QCOMPARE(KeyDbUpdate::archiveUrl(QStringLiteral("nor")),
                 QUrl(QStringLiteral("https://fvonline-db.bplaced.net/export/keydb_nor.zip")));
        QVERIFY(KeyDbUpdate::archiveUrl(QStringLiteral("../")).isEmpty());
        QVERIFY(KeyDbUpdate::archiveUrl(QStringLiteral("xyz")).isEmpty());
        QCOMPARE(KeyDbUpdate::languages().size(), 16);
        const QString root = m_folder.filePath(QStringLiteral("Disc Keys \u00e6\u00f8\u00e5"));
        QCOMPARE(KeyDbUpdate::prepare(root, QStringLiteral("../")), Result::Invalid);
        QCOMPARE(KeyDbUpdate::prepare(QStringLiteral("relative"), QStringLiteral("nor")), Result::Invalid);
        QCOMPARE(KeyDbUpdate::prepare(root, QStringLiteral("nor")), Result::Installed);
        QCOMPARE(KeyDbUpdate::prepare(root, QStringLiteral("nor")), Result::Installed);
        const QString target = KeyDbUpdate::targetPath(root, QStringLiteral("nor"));
        QCOMPARE(KeyDbUpdate::install(archive(), target), Result::Installed);
        QVERIFY(KeyDbUpdate::inspectFile(target));
        QCOMPARE(KeyDbUpdate::inspectFile(target)->rows, 1000);
    }
};
QTEST_APPLESS_MAIN(TestKeyDbUpdate)
#include "test_keydb_update.moc"
