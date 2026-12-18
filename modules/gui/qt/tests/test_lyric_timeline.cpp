// SPDX-License-Identifier: GPL-2.0-or-later
#include <QTest>
#include "player/lyric_timeline.hpp"

struct Line
{
    QString text;
    qint64 tick;
    Line(QString text, qint64 tick) : text(std::move(text)), tick(tick) {}
    const Line &time() const { return *this; }
    qint64 toVLCTick() const { return tick; }
};

class TestLyricTimeline : public QObject
{
    Q_OBJECT
private slots:
    void invalid_data()
    {
        QTest::addColumn<QByteArray>("raw");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("missing") << QByteArray("no delimiter");
        QTest::newRow("blank") << QByteArray("\037text");
        QTest::newRow("negative") << QByteArray("-1\037text");
        QTest::newRow("malformed") << QByteArray("zero\037text");
        QTest::newRow("tick overflow") << QByteArray("9223372036854776\037text");
        QTest::newRow("parse overflow") << QByteArray("99999999999999999999\037text");
    }
    void invalid()
    {
        QFETCH(QByteArray, raw);
        const auto lines = LyricTimeline::parse<Line>(raw);
        QVERIFY(lines.isEmpty());
        QCOMPARE(LyricTimeline::indexAt(lines, 0), -1);
    }
    void simultaneousAndBackwards()
    {
        const auto lines = LyricTimeline::parse<Line>(
            "20\037A\03610\037B\036bad\03620\037C\03630\037");
        QCOMPARE(lines.size(), 4);
        QCOMPARE(lines[0].text, QStringLiteral("B"));
        QCOMPARE(lines[1].text, QStringLiteral("A"));
        QCOMPARE(lines[2].text, QStringLiteral("C"));
        QCOMPARE(LyricTimeline::indexAt(lines, 9998), -1);
        QCOMPARE(LyricTimeline::indexAt(lines, 9999), 0);
        QCOMPARE(LyricTimeline::indexAt(lines, 20000), 2);
        QCOMPARE(LyricTimeline::indexAt(lines, 40000), 3);
        QCOMPARE(LyricTimeline::indexAt(lines, 15000), 0);
    }
    void untimed()
    {
        const auto lines = LyricTimeline::parse<Line>("0\037Låt\n歌\036");
        QCOMPARE(lines.size(), 1);
        QCOMPARE(lines.first().text, QStringLiteral("Låt\n歌"));
        QCOMPARE(LyricTimeline::indexAt(lines, 0), 0);
    }
    void largeTimeline()
    {
        QList<Line> lines;
        for (int i = 0; i < 50000; ++i)
            lines.append(Line({}, i * 1000));
        for (int i = 49999; i >= 0; --i)
            QCOMPARE(LyricTimeline::indexAt(lines, i * 1000), i);
    }
};
QTEST_APPLESS_MAIN(TestLyricTimeline)
#include "test_lyric_timeline.moc"
