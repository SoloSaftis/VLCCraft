// SPDX-License-Identifier: GPL-2.0-or-later
#include <QTest>
#include <QSignalSpy>
#include <QAbstractItemModelTester>
#include <QUrl>
#include "player/input_models.hpp"
#include "util/audio_output_profile.hpp"
#include "../../../audio_output/alsa_eld.h"
#include <QTemporaryDir>
#include <vlc_fourcc.h>
#include "util/vlctick.hpp"

struct TestTrackId { QByteArray uri; int references = 0; };
static int references;
static vlc_es_id_t* selected;
static TestTrackId& trackId(vlc_es_id_t* id) { return *reinterpret_cast<TestTrackId*>(id); }
extern "C" {
vlc_es_id_t* vlc_es_id_Hold(vlc_es_id_t* id) { ++trackId(id).references; ++references; return id; }
void vlc_es_id_Release(vlc_es_id_t* id) { --trackId(id).references; --references; }
const char* vlc_es_id_GetSourceUri(vlc_es_id_t* id) { return trackId(id).uri.isEmpty() ? nullptr : trackId(id).uri.constData(); }
enum es_format_category_e vlc_es_id_GetCat(vlc_es_id_t*) { return SPU_ES; }
void vlc_player_Lock(vlc_player_t*) {}
void vlc_player_Unlock(vlc_player_t*) {}
const vlc_player_track* vlc_player_GetTrack(vlc_player_t*, vlc_es_id_t* id) {
    static vlc_player_track value{};
    value.es_id = id;
    return &value;
}
vlc_player_title_list* vlc_player_GetTitleList(vlc_player_t*) { return nullptr; }
input_item_t* vlc_player_GetCurrentMedia(vlc_player_t*) { return nullptr; }
vlc_renderer_item_t* vlc_player_GetRenderer(vlc_player_t*) { return nullptr; }
unsigned vlc_player_SelectEsId(vlc_player_t*, vlc_es_id_t* id, enum vlc_player_select_policy) { selected = id; return 1; }
void vlc_player_UnselectEsId(vlc_player_t*, vlc_es_id_t* id) { if (selected == id) selected = nullptr; }
}

class TestTrackListModel : public QObject {
    Q_OBJECT
    static vlc_player_track track(TestTrackId& id, const char* title, bool checked = false) {
        vlc_player_track value{};
        value.es_id = reinterpret_cast<vlc_es_id_t*>(&id); value.name = title; value.selected = checked;
        value.fmt.i_cat = SPU_ES;
        return value;
    }
private slots:
    void outputAwareTracks() {
        TestTrackId a{}, b{}, c{};
        TrackListModel model(nullptr);
        auto stereo = track(a, "Stereo", true);
        stereo.fmt.i_cat = AUDIO_ES;
        stereo.fmt.i_codec = VLC_CODEC_MP4A;
        stereo.fmt.audio.i_channels = 2;
        stereo.fmt.audio.i_rate = 48000;
        stereo.fmt.i_bitrate = 128000;
        auto high = stereo;
        high.selected = false;
        high.es_id = reinterpret_cast<vlc_es_id_t*>(&b);
        high.fmt.i_bitrate = 320000;
        auto surround = high;
        surround.es_id = reinterpret_cast<vlc_es_id_t*>(&c);
        surround.fmt.i_codec = VLC_CODEC_A52;
        surround.fmt.audio.i_channels = 6;
        surround.fmt.audio.i_physical_channels = AOUT_CHANS_5_1;
        surround.fmt.i_bitrate = 640000;
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &stereo);
        QPersistentModelIndex original(model.index(0));
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &high);
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &surround);
        const auto first = [&] { return model.data(model.index(0), TrackListModel::QualityRole).toStringList(); };
        QVERIFY(first().contains("5.1"));
        model.setOutput(2, {});
        QVERIFY(first().contains("320 kb/s"));
        QCOMPARE(original.row(), 1);
        QVERIFY(model.selectedQuality().contains("128 kb/s"));
        model.setData(model.index(0), true, Qt::CheckStateRole);
        QCOMPARE(selected, high.es_id);
        model.setOutput(2, {"ac3"});
        QVERIFY(first().contains("5.1"));
        model.setOutput(8, {});
        QVERIFY(first().contains("5.1"));
        QVERIFY(original.data(Qt::CheckStateRole).toBool());
        model.clear();
        QVERIFY(model.selectedQuality().isEmpty());
    }
    void openingAudio() {
        TestTrackId a{}, b{}, c{"file:///alternate.mka"};
        TrackListModel model(nullptr);
        auto first = track(a, "English", true);
        first.fmt.i_cat = AUDIO_ES;
        first.fmt.i_codec = VLC_CODEC_MP4A;
        first.fmt.audio.i_channels = 2;
        first.fmt.psz_language = const_cast<char*>("eng");
        first.fmt.i_bitrate = 128000;
        auto high = first;
        high.selected = false;
        high.es_id = reinterpret_cast<vlc_es_id_t*>(&b);
        high.fmt.psz_language = const_cast<char*>("nor");
        high.fmt.i_bitrate = 320000;
        auto external = high;
        external.es_id = reinterpret_cast<vlc_es_id_t*>(&c);
        external.fmt.i_bitrate = 640000;
        for (auto* t : { &first, &high, &external })
            model.updateTracks(VLC_PLAYER_LIST_ADDED, t);
        QVERIFY(!model.bestOpeningAudio(nullptr, false));
        QVERIFY(!model.bestOpeningAudio(external.es_id, false));
        QCOMPARE(model.bestOpeningAudio(first.es_id, false), high.es_id);
        QVERIFY(!model.bestOpeningAudio(first.es_id, true));
        high.fmt.psz_language = const_cast<char*>("en");
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &high);
        QCOMPARE(model.bestOpeningAudio(first.es_id, true), high.es_id);
        high.fmt.audio.i_channels = 6;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &high);
        model.setOutput(2, {});
        QCOMPARE(model.bestOpeningAudio(high.es_id, true), first.es_id);
        model.setOutput(6, {});
        QCOMPARE(model.bestOpeningAudio(first.es_id, false), high.es_id);
        high.fmt.i_priority = ES_PRIORITY_NOT_DEFAULTABLE; // Alternate MP4 audio
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &high);
        QCOMPARE(model.bestOpeningAudio(first.es_id, false), high.es_id);
        high.fmt.i_priority = ES_PRIORITY_NOT_SELECTABLE;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &high);
        QVERIFY(!model.bestOpeningAudio(first.es_id, false));
        model.updateTracks(VLC_PLAYER_LIST_REMOVED, &high);
        high.fmt = first.fmt;
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &high);
        QVERIFY(!model.bestOpeningAudio(first.es_id, false));
        QSignalSpy manual(&model, &TrackListModel::manualSelectionRequested);
        model.setData(model.index(0), true, Qt::CheckStateRole);
        QCOMPARE(manual.size(), 1);
    }
    void videoQualityUpdates() {
        TestTrackId a{}, b{};
        TrackListModel model(nullptr);
        auto first = track(a, "HDR10+ filename", true);
        first.fmt.i_cat = VIDEO_ES;
        first.fmt.i_codec = VLC_CODEC_HEVC;
        first.fmt.video.i_width = 1920;
        first.fmt.video.i_height = 1080;
        auto other = first;
        other.selected = false;
        other.es_id = reinterpret_cast<vlc_es_id_t*>(&b);
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &first);
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &other);
        QPersistentModelIndex original(model.index(0));
        other.fmt.video.i_width = 3840;
        other.fmt.video.i_height = 2160;
        other.fmt.video.transfer = TRANSFER_FUNC_SMPTE_ST2084;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &other);
        QCOMPARE(original.row(), 1);
        QCOMPARE(model.selectedQuality(), QStringList({"1920×1080", "HEVC"}));
        model.updateTrackSelection(first.es_id, false);
        model.updateTrackSelection(other.es_id, true);
        QCOMPARE(model.selectedQuality(), QStringList({"3840×2160", "HEVC", "HDR PQ"}));
    }
    void alsaHdmiEld() {
        uint8_t eld[32] = {};
        eld[0] = 2 << 3;
        eld[2] = 7;
        eld[4] = 3; // monitor name length
        eld[5] = 3 << 4;
        eld[23] = (1 << 3) | 1; eld[24] = 7; // PCM
        eld[26] = (10 << 3) | 5; eld[27] = 4; // E-AC-3, 48 kHz
        eld[29] = (12 << 3) | 7; eld[30] = 84; // MAT, 48/96/192 kHz
        QVERIFY(alsa_eld_supports(eld, sizeof(eld), 10, 48000));
        QVERIFY(alsa_eld_supports(eld, sizeof(eld), 12, 192000));
        QVERIFY(!alsa_eld_supports(eld, sizeof(eld), 10, 44100));
        QVERIFY(!alsa_eld_supports(eld, sizeof(eld), 11, 48000));
        for (size_t len = 0; len < sizeof(eld); ++len)
            QVERIFY(!alsa_eld_supports(eld, len, 12, 48000));
        eld[5] = 15 << 4;
        QVERIFY(!alsa_eld_supports(eld, sizeof(eld), 10, 48000));
    }
    void negotiatedAudio() {
        QCOMPARE(AudioOutputProfile::streamLabel("PipeWire|F32|8|48000"),
                 QStringLiteral("PipeWire stream · PCM F32 · 8 ch · 48 kHz"));
        QCOMPARE(AudioOutputProfile::streamLabel("ALSA|S16|2|44100"),
                 QStringLiteral("ALSA stream · PCM S16 · 2 ch · 44.1 kHz"));
        QCOMPARE(AudioOutputProfile::streamLabel("PipeWire|TRUEHD|0|192000"),
                 QStringLiteral("PipeWire stream · IEC 61937 TrueHD · 192 kHz carrier"));
        QVERIFY(AudioOutputProfile::streamLabel("ALSA|DTSHD|8|192000").isEmpty());
        QVERIFY(AudioOutputProfile::streamLabel("PipeWire|ATMOS|0|192000").isEmpty());
        QVERIFY(AudioOutputProfile::streamLabel("PipeWire|F32|0|48000").isEmpty());
        QVERIFY(AudioOutputProfile::streamLabel("").isEmpty());
    }
    void nativeSink() {
        const QByteArray json = R"([{"info":{"props":{"media.class":"Audio/Source","object.serial":16}}},
          {"info":{"props":{"media.class":"Audio/Sink","object.serial":17,
           "node.description":"Test AVR","audio.channels":2},
           "params":{"Props":[{},{"iec958Codecs":["PCM","TRUEHD","DTSHD","EAC3","other"]}]}}}])";
        const auto output = AudioOutputProfile::find(json, "17");
        QCOMPARE(output.channels, 2u);
        QCOMPARE(output.encoded, QStringList({"truehd", "dtshd", "eac3"}));
        QVERIFY(AudioOutputProfile::find(json, "16").label.isEmpty());
        TestTrackId a{}, b{};
        TrackListModel model(nullptr);
        auto stereo = track(a, "Stereo", true);
        stereo.fmt.i_cat = AUDIO_ES;
        stereo.fmt.i_codec = VLC_CODEC_MP4A;
        stereo.fmt.audio.i_channels = 2;
        auto hd = stereo;
        hd.selected = false;
        hd.es_id = reinterpret_cast<vlc_es_id_t*>(&b);
        hd.fmt.audio.i_channels = 8;
        hd.fmt.i_codec = VLC_CODEC_DTS;
        hd.fmt.i_profile = 1;
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &stereo);
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &hd);
        model.setOutput(2, {"dts"});
        QVERIFY(!model.bestOpeningAudio(stereo.es_id, false));
        model.setOutput(output.channels, output.encoded);
        QCOMPARE(model.bestOpeningAudio(stereo.es_id, false), hd.es_id);
        hd.fmt.i_codec = VLC_CODEC_TRUEHD;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &hd);
        QCOMPARE(model.bestOpeningAudio(stereo.es_id, false), hd.es_id);
        model.setOutput(2, {});
        QVERIFY(!model.bestOpeningAudio(stereo.es_id, false));
    }
    void pcmSpeakerMaps() {
        QCOMPARE(AudioOutputProfile::pcmLayout("[ FL, FR ]", 2), QString("2.0"));
        QCOMPARE(AudioOutputProfile::pcmLayout("front-left,front-right,front-center,lfe,side-left,side-right", 6), QString("5.1"));
        QCOMPARE(AudioOutputProfile::pcmLayout("[ FL FR RL RR FC LFE SL SR ]", 8), QString("7.1"));
        QCOMPARE(AudioOutputProfile::pcmLayout("FL FR FC LFE RL RR TFL TFR", 8), QString("5.1.2"));
        QCOMPARE(AudioOutputProfile::pcmLayout("FL FR FC LFE SL SR TFL TFR TRL TRR", 10), QString("5.1.4"));
        QVERIFY(AudioOutputProfile::pcmLayout("FL FR RL RL", 4).isEmpty());
        QVERIFY(AudioOutputProfile::pcmLayout("FL FR TFL", 3).isEmpty());
        QVERIFY(AudioOutputProfile::pcmLayout("FL FR", 6).isEmpty());
        QVERIFY(AudioOutputProfile::pcmLayout("AUX0 AUX1", 2).isEmpty());
    }
    void hdmiProfile() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkdir("card1"));
        QFile eld(dir.filePath("card1/eld#0.0"));
        QVERIFY(eld.open(QIODevice::WriteOnly));
        eld.write("monitor_present 1\neld_valid 1\nmonitor_name Test AVR\nconnection_type HDMI\nsad_count 2\n"
                  "sad0_coding_type [0x1] LPCM\nsad0_channels 6\nsad1_coding_type [0x2] AC-3\nsad1_channels 6\n");
        eld.close();
        const QByteArray json = R"([{"name":"usb","channel_map":"a,b","description":"Phones"},
            {"active_port":"hdmi-output-0","channel_map":"a,b,c,d,e,f,g,h","formats":["pcm"],
             "properties":{"object.serial":"17","alsa.name":"Test AVR","api.alsa.pcm.card":"1"}}])";
        const auto output = AudioOutputProfile::find(json, "17", dir.path());
        QCOMPARE(output.channels, 6u);
        QVERIFY(output.label.contains("Test AVR · HDMI"));
        QVERIFY(output.label.contains("AC-3"));
        QVERIFY(output.encoded.isEmpty());
        QCOMPARE(AudioOutputProfile::find(json, "usb", dir.path()).channels, 2u);
        QVERIFY(AudioOutputProfile::find(json, "unrelated", dir.path()).label.isEmpty());
    }
    void init() { references = 0; selected = nullptr; }
    void cleanup() { QCOMPARE(references, 0); }
    void chapterOffsets_data() {
        QTest::addColumn<qint64>("offset");
        QTest::newRow("beginning") << qint64(0);
        QTest::newRow("subsecond") << qint64(999999);
        QTest::newRow("one-second") << qint64(1000000);
        QTest::newRow("six-seconds") << qint64(6000000);
        QTest::newRow("over-one-hour") << qint64(3601250000);
    }
    void chapterOffsets() {
        QFETCH(qint64, offset);
        vlc_player_chapter chapter{};
        chapter.name = "Chapter";
        chapter.time = offset;
        vlc_player_title title{};
        title.length = VLC_TICK_FROM_SEC(7200);
        title.chapter_count = 1;
        title.chapters = &chapter;
        ChapterListModel model(nullptr);
        model.resetTitle(&title);
        const auto index = model.index(0);
        const auto value = model.data(index, ChapterListModel::TimeRole);
        QVERIFY(value.canConvert<VLCTime>());
        const auto time = value.value<VLCTime>();
        QVERIFY(time.valid());
        QCOMPARE(time.toSeconds(), int(offset / 1000000));
        QCOMPARE(time.toMilliseconds(), int(offset / 1000));
        QCOMPARE(time.toVLCTick(), VLC_TICK_0 + offset);
        QCOMPARE(model.data(index, ChapterListModel::StartPositionRole).toFloat(),
                 float(offset) / float(title.length));
    }
    void sourcesAndSelection() {
        TestTrackId embedded{}, external{"file:///C:/Movies/caps%20%26%20captions.srt"};
        TrackListModel model(nullptr);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto first = track(embedded, "English", true), second = track(external, "Track 2");
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &first);
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &second);
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(!model.data(model.index(0), TrackListModel::ExternalRole).toBool());
        QVERIFY(model.data(model.index(1), TrackListModel::ExternalRole).toBool());
        QCOMPARE(model.data(model.index(1), TrackListModel::SourceNameRole).toString(), "caps & captions.srt");
        QCOMPARE(model.data(model.index(1), TrackListModel::SourceUriRole).toUrl(), QUrl(QString::fromUtf8(external.uri)));
        QVERIFY(model.setData(model.index(1), true, Qt::CheckStateRole));
        QCOMPARE(selected, second.es_id);
        model.updateTrackSelection(first.es_id, false); model.updateTrackSelection(second.es_id, true);
        QVERIFY(!model.data(model.index(0), Qt::CheckStateRole).toBool());
        QVERIFY(model.data(model.index(1), Qt::CheckStateRole).toBool());
        model.clear(); model.clear(); QCOMPARE(model.rowCount(), 0);
        QVERIFY(!model.data(QModelIndex()).isValid());
        QVERIFY(!model.setData(QModelIndex(), true, Qt::CheckStateRole));
    }
    void sharedSourcesKeepDistinctLabels() {
        TestTrackId one{"file:///audio/alternate.mka"}, two{"file:///audio/alternate.mka"};
        TrackListModel model(nullptr);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto first = track(one, "English"), second = track(two, "Japanese");
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &first);
        QCOMPARE(model.data(model.index(0), TrackListModel::SourceNameRole).toString(), "alternate.mka");
        QSignalSpy updates(&model, &QAbstractItemModel::dataChanged);
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &second);
        QVERIFY(!updates.isEmpty());
        QCOMPARE(model.data(model.index(0), TrackListModel::SourceNameRole).toString(), "alternate.mka (English)");
        QCOMPARE(model.data(model.index(1), TrackListModel::SourceNameRole).toString(), "alternate.mka (Japanese)");
        second.name = "French"; model.updateTracks(VLC_PLAYER_LIST_UPDATED, &second);
        QCOMPARE(model.data(model.index(1), TrackListModel::SourceNameRole).toString(), "alternate.mka (French)");
        model.updateTracks(VLC_PLAYER_LIST_REMOVED, &second);
        QCOMPARE(model.data(model.index(0), TrackListModel::SourceNameRole).toString(), "alternate.mka");
    }
    void remoteSourcesHideCredentials() {
        TestTrackId id{"https://account:secret@example.test/subtitles/captions%20en.srt"};
        TrackListModel model(nullptr); auto value = track(id, "English");
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &value);
        QCOMPARE(model.data(model.index(0), TrackListModel::SourceNameRole).toString(), "captions en.srt");
        const auto uri = model.data(model.index(0), TrackListModel::SourceUriRole).toUrl();
        QVERIFY(uri.userInfo().isEmpty()); QCOMPARE(uri.host(), "example.test");
    }
    void conciseLabels_data() {
        QTest::addColumn<QByteArray>("language");QTest::addColumn<QByteArray>("description");
        QTest::addColumn<bool>("forced");QTest::addColumn<QString>("expected");
        QTest::newRow("same-language") << QByteArray("eng") << QByteArray("English") << false << QString("English");
        QTest::newRow("japanese") << QByteArray("jpn") << QByteArray("Japanese") << false << QString("Japanese");
        QTest::newRow("language-only") << QByteArray("deu") << QByteArray() << false << QString("German");
        QTest::newRow("commentary") << QByteArray("en") << QByteArray("Director commentary") << false << QString::fromUtf8("English — Director commentary");
        QTest::newRow("descriptive-language") << QByteArray("en") << QByteArray("English commentary") << false << QString("English commentary");
        QTest::newRow("sdh") << QByteArray("en") << QByteArray("English (SDH)") << false << QString("English (SDH)");
        QTest::newRow("forced") << QByteArray("en") << QByteArray("English") << true << QString("English (Forced)");
        QTest::newRow("named-forced") << QByteArray("en") << QByteArray("English (Forced)") << true << QString("English (Forced)");
        QTest::newRow("no-language") << QByteArray() << QByteArray("Custom track") << false << QString("Custom track");
        QTest::newRow("unknown-language") << QByteArray("xx") << QByteArray("Custom track") << false << QString("Custom track");
        QTest::newRow("unnamed") << QByteArray() << QByteArray() << false << QString("Track 1 - [English]");
    }
    void conciseLabels() {
        QFETCH(QByteArray,language);QFETCH(QByteArray,description);QFETCH(bool,forced);QFETCH(QString,expected);
        TestTrackId id{};TrackListModel model(nullptr);auto value=track(id,"Track 1 - [English]");
        value.fmt.psz_language=language.isEmpty()?nullptr:language.data();
        value.fmt.psz_description=description.isEmpty()?nullptr:description.data();value.fmt.subs.b_forced=forced;
        model.updateTracks(VLC_PLAYER_LIST_ADDED,&value);
        QCOMPARE(model.data(model.index(0),TrackListModel::LabelRole).toString(),expected);
        const auto code = language == "eng" || language == "en" ? QStringLiteral("ENG")
                        : language == "jpn" ? QStringLiteral("JPN")
                        : language == "deu" ? QStringLiteral("DEU") : QString();
        const auto display = code.isEmpty() ? QStringLiteral("Track 1 - [English]")
                                            : expected + QStringLiteral("  ·  ") + code;
        QCOMPARE(model.data(model.index(0),Qt::DisplayRole).toString(),display);
    }
    void discSubtitleFormats() {
        TestTrackId id{};
        TrackListModel model(nullptr);
        auto value = track(id, "Track 3");
        value.fmt.i_codec = VLC_CODEC_BD_PG;
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &value);
        const auto index = model.index(0);
        QCOMPARE(index.data(TrackListModel::LabelRole).toString(), QStringLiteral("Track 3 — Blu-ray PGS"));
        QVERIFY(index.data().toString().contains("Bitmap"));
        value.fmt.psz_language = const_cast<char*>("eng");
        value.fmt.psz_description = const_cast<char*>("PGS");
        value.fmt.subs.b_forced = true;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &value);
        QCOMPARE(index.data().toString(), QStringLiteral("English — Blu-ray PGS (Forced)  ·  ENG  ·  Bitmap"));
        value.fmt.i_codec = VLC_CODEC_SPU;
        value.fmt.psz_description = nullptr;
        value.fmt.subs.b_forced = false;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &value);
        QCOMPARE(index.data().toString(), QStringLiteral("English — DVD / VobSub  ·  ENG  ·  Bitmap"));
    }
    void discAudioLayout() {
        TestTrackId id{};
        TrackListModel model(nullptr);
        auto value = track(id, "Track 1");
        value.fmt.i_cat = AUDIO_ES;
        value.fmt.i_codec = VLC_CODEC_DTS;
        value.fmt.psz_language = const_cast<char*>("eng");
        value.fmt.psz_description = const_cast<char*>("DTS-HD Master Audio, surround");
        model.updateTracks(VLC_PLAYER_LIST_ADDED, &value);
        const auto index = model.index(0);
        QCOMPARE(index.data().toString(), QStringLiteral("English — DTS-HD Master Audio Surround  ·  ENG"));
        value.fmt.audio.i_channels = 6;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &value);
        QCOMPARE(index.data(TrackListModel::LabelRole).toString(), QStringLiteral("English — DTS-HD Master Audio 6 channels"));
        value.fmt.audio.i_physical_channels = AOUT_CHANS_5_1;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &value);
        QCOMPARE(index.data().toString(), QStringLiteral("English — DTS-HD Master Audio 5.1  ·  ENG"));
        value.fmt.psz_description = nullptr;
        value.fmt.i_profile = 1;
        model.updateTracks(VLC_PLAYER_LIST_UPDATED, &value);
        QCOMPARE(index.data(TrackListModel::LabelRole).toString(), QStringLiteral("English — DTS-HD 5.1"));
    }
    void duplicateLabelsStayDistinctAfterUpdates() {
        TestTrackId one{},two{};TrackListModel model(nullptr);
        auto first=track(one,"Track 1 - [English]"),second=track(two,"Track 2 - [English]");
        first.fmt.psz_language=second.fmt.psz_language=const_cast<char*>("eng");
        model.updateTracks(VLC_PLAYER_LIST_ADDED,&first);model.updateTracks(VLC_PLAYER_LIST_ADDED,&second);
        QCOMPARE(model.data(model.index(0),TrackListModel::LabelRole).toString(),"English (1)");
        QCOMPARE(model.data(model.index(1),TrackListModel::LabelRole).toString(),"English (2)");
        QSignalSpy changed(&model,&QAbstractItemModel::dataChanged);
        second.fmt.psz_description=const_cast<char*>("Commentary");model.updateTracks(VLC_PLAYER_LIST_UPDATED,&second);
        QCOMPARE(model.data(model.index(0),TrackListModel::LabelRole).toString(),"English");
        QCOMPARE(model.data(model.index(1),TrackListModel::LabelRole).toString(),QString::fromUtf8("English — Commentary"));
        QVERIFY(std::any_of(changed.begin(),changed.end(),[](const auto& args){return args[2].template value<QList<int>>().contains(TrackListModel::LabelRole);}));
    }
    void externalFileDoesNotNumberTheEmbeddedLanguage() {
        TestTrackId one{},two{"file:///subtitles/english.srt"};TrackListModel model(nullptr);
        auto embedded=track(one,"English - [English]"),external=track(two,"Track 2 - [English]");
        embedded.fmt.psz_language=external.fmt.psz_language=const_cast<char*>("eng");
        model.updateTracks(VLC_PLAYER_LIST_ADDED,&embedded);model.updateTracks(VLC_PLAYER_LIST_ADDED,&external);
        QCOMPARE(model.data(model.index(0),TrackListModel::LabelRole).toString(),"English");
        QCOMPARE(model.data(model.index(1),TrackListModel::SourceNameRole).toString(),"english.srt");
    }
};
QTEST_GUILESS_MAIN(TestTrackListModel)
#include "test_track_list_model.moc"
