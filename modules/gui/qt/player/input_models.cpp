/*****************************************************************************
 * Copyright (C) 2019 VLC authors and VideoLAN
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * ( at your option ) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/
#include "input_models.hpp"
#include <QUrl>
#include <vlc_iso_lang.h>
#include <vlc_aout.h>
#include <vlc_fourcc.h>

#include "player/player_controller.hpp"

//***************************

namespace {
// DTS profiles, as modules/packetizer/dts_header.h numbers them.
enum { TrackDtsHd = 1, TrackDtsExpress = 2 };

// "Dolby TrueHD", "DTS-HD", "Dolby Digital": the name people know a codec by.
QString audioCodecName(const es_format_t& format)
{
    switch (format.i_codec) {
    case VLC_CODEC_A52: return format.i_profile > 0 ? QStringLiteral("Dolby Digital Plus") : QStringLiteral("Dolby Digital");
    case VLC_CODEC_EAC3: return QStringLiteral("Dolby Digital Plus");
    case VLC_CODEC_TRUEHD: return QStringLiteral("Dolby TrueHD");
    case VLC_CODEC_MLP: return QStringLiteral("MLP");
    case VLC_CODEC_DTS: {
        // The DTS-HD profile covers both variants. Only the playlist or an
        // explicit source description can distinguish them here.
        const auto description = qfu(format.psz_description).trimmed();
        for (const auto& variant : {QStringLiteral("DTS-HD Master Audio"), QStringLiteral("DTS-HD High Resolution")})
            if (description.startsWith(variant, Qt::CaseInsensitive))
                return variant;
        const auto ma = QStringLiteral("DTS-HD MA");
        if (description.startsWith(ma, Qt::CaseInsensitive)
            && (description.size() == ma.size() || !description.at(ma.size()).isLetterOrNumber()))
            return QStringLiteral("DTS-HD Master Audio");
        return format.i_profile == TrackDtsHd ? QStringLiteral("DTS-HD")
             : format.i_profile == TrackDtsExpress ? QStringLiteral("DTS Express") : QStringLiteral("DTS");
    }
    case VLC_CODEC_BD_LPCM: case VLC_CODEC_DVD_LPCM: return QStringLiteral("PCM");
    case VLC_CODEC_MP4A: return QStringLiteral("AAC");
    case VLC_CODEC_ALAC: return QStringLiteral("ALAC");
    case VLC_CODEC_MP3: return QStringLiteral("MP3");
    case VLC_CODEC_MPGA: return QStringLiteral("MPEG Audio");
    case VLC_CODEC_FLAC: return QStringLiteral("FLAC");
    case VLC_CODEC_OPUS: return QStringLiteral("Opus");
    case VLC_CODEC_VORBIS: return QStringLiteral("Vorbis");
    default: break;
    }
    const char* description = vlc_fourcc_GetDescription(format.i_cat, format.i_codec);
    return description && *description ? qfu(description) : QString();
}

QString audioChannelsName(const es_format_t& format)
{
    const auto& audio = format.audio;
    const unsigned mapped = aout_FormatNbChannels(&audio);
    const unsigned channels = audio.i_channels ? audio.i_channels : mapped;
    if (!channels) {
        const auto description = qfu(format.psz_description).trimmed();
        if (description.endsWith(QStringLiteral(", surround"), Qt::CaseInsensitive)
            || description.compare(QStringLiteral("surround"), Qt::CaseInsensitive) == 0)
            return qtr("Surround");
        return {};
    }
    const bool lfe = mapped == channels && (audio.i_physical_channels & AOUT_CHAN_LFE);
    if (!lfe && channels == 1) return qtr("Mono");
    if (!lfe && channels == 2) return qtr("Stereo");
    // Six channels do not distinguish 5.1 from 6.0 without a speaker map.
    if (mapped != channels) return qtr("%1 channels").arg(channels);
    return QStringLiteral("%1.%2").arg(channels - unsigned(lfe)).arg(int(lfe));
}

QString discSubtitleCodec(const es_format_t& format)
{
    switch (format.i_codec) {
    case VLC_CODEC_BD_PG: return QStringLiteral("Blu-ray PGS");
    case VLC_CODEC_SPU: return QStringLiteral("DVD / VobSub");
    default: return {};
    }
}

QStringList subtitleDetails(const es_format_t& format)
{
    QStringList fields;
    bool bitmap = false;
    switch (format.i_codec) {
    case VLC_CODEC_BD_PG:
    case VLC_CODEC_SPU: fields << discSubtitleCodec(format); bitmap = true; break;
    case VLC_CODEC_BD_TEXT: fields << QStringLiteral("Blu-ray TextST"); break;
    case VLC_CODEC_DVBS: fields << QStringLiteral("DVB"); bitmap = true; break;
    case VLC_CODEC_XSUB: fields << QStringLiteral("XSUB"); bitmap = true; break;
    case VLC_CODEC_SSA: fields << QStringLiteral("ASS / SSA"); break;
    case VLC_CODEC_WEBVTT: fields << QStringLiteral("WebVTT"); break;
    case VLC_CODEC_TX3G: fields << QStringLiteral("Timed Text"); break;
    case VLC_CODEC_TTML:
    case VLC_CODEC_TTML_TS: fields << QStringLiteral("TTML"); break;
    case VLC_CODEC_CEA608: fields << qtr("Closed captions") << QStringLiteral("CEA-608"); break;
    case VLC_CODEC_CEA708: fields << qtr("Closed captions") << QStringLiteral("CEA-708"); break;
    case VLC_CODEC_SUBT:
    case VLC_CODEC_TEXT: fields << qtr("Text"); break;
    default: {
        const char *desc = vlc_fourcc_GetDescription(SPU_ES, format.i_codec);
        if (desc && *desc) fields << qfu(desc);
        break;
    }
    }
    if (bitmap) fields << qtr("Bitmap");
    else if (format.subs.psz_encoding && *format.subs.psz_encoding)
        fields << qfu(format.subs.psz_encoding);
    if (format.subs.b_forced) fields << qtr("Forced");
    return fields;
}

QString videoCodecName(const es_format_t& format)
{
    switch (format.i_codec) {
    case VLC_CODEC_HEVC: return QStringLiteral("HEVC");
    case VLC_CODEC_H264: return QStringLiteral("H.264");
    case VLC_CODEC_AV1: return QStringLiteral("AV1");
    case VLC_CODEC_VP9: return QStringLiteral("VP9");
    case VLC_CODEC_VC1: return QStringLiteral("VC-1");
    case VLC_CODEC_MPGV: return QStringLiteral("MPEG-2");
    default: break;
    }
    const char* description = vlc_fourcc_GetDescription(format.i_cat, format.i_codec);
    return description && *description ? qfu(description) : QString();
}

QString conciseTrackLabel(const vlc_player_track* track)
{
    const auto& format = track->fmt;
    const auto title = qfu(track->name);
    const auto description = qfu(format.psz_description).trimmed();
    if (format.i_cat == VIDEO_ES) {
        // What the source says about the track, else the codec and the size.
        if (!description.isEmpty()) return description;
        QString label = videoCodecName(format);
        if (label.isEmpty()) return title;
        if (format.video.i_visible_width && format.video.i_visible_height)
            label += QStringLiteral(" %1×%2").arg(format.video.i_visible_width).arg(format.video.i_visible_height);
        return label;
    }
    if (format.i_cat != AUDIO_ES && format.i_cat != SPU_ES) return title;
    const auto* language = format.psz_language ? vlc_find_iso639(format.psz_language, true) : nullptr;
    const auto name = language && strcmp(language->psz_iso639_2T, "und")
        ? qtr(language->psz_eng_name) : QString();
    if (format.i_cat == AUDIO_ES) {
        // The language, then the format: "English — Dolby TrueHD 7.1". The
        // channels are known once the track plays; until then the source's
        // own words are used ("Dolby TrueHD, surround" on a Blu-ray).
        const auto codec = audioCodecName(format);
        const auto channels = audioChannelsName(format);
        const bool languageOnly = !name.isEmpty()
            && (description.compare(name, Qt::CaseInsensitive) == 0
                || description.compare(qfu(language->psz_eng_name), Qt::CaseInsensitive) == 0);
        QString detail;
        if (!channels.isEmpty() && !codec.isEmpty()) detail = codec + QLatin1Char(' ') + channels;
        else if (!description.isEmpty() && !languageOnly) detail = description;
        else detail = codec;
        // A name the file's author gave the track ("Commentary") stays.
        if (!description.isEmpty() && !languageOnly && detail != description
            && !description.startsWith(codec, Qt::CaseInsensitive)
            && description.compare(channels, Qt::CaseInsensitive) != 0
            && !(codec == QStringLiteral("DTS-HD Master Audio")
                 && description.startsWith(QStringLiteral("DTS-HD MA"), Qt::CaseInsensitive)))
            detail = description + QStringLiteral(", ") + detail;
        if (name.isEmpty()) return detail.isEmpty() ? title : detail;
        if (detail.isEmpty()) return name;
        if (detail.startsWith(name + QLatin1Char(' '), Qt::CaseInsensitive)) return detail;
        return name + QStringLiteral(" — ") + detail;
    }
    QString label;
    if (name.isEmpty()) label = description.isEmpty() ? title : description;
    else if (description.isEmpty() || description.compare(name, Qt::CaseInsensitive) == 0
        || description.compare(qfu(language->psz_eng_name), Qt::CaseInsensitive) == 0) label = name;
    else if (description.startsWith(name + ' ', Qt::CaseInsensitive)
        || description.startsWith(qfu(language->psz_eng_name) + ' ', Qt::CaseInsensitive)) label = description;
    else label = name + QStringLiteral(" — ") + description;
    const auto codec = discSubtitleCodec(format);
    if (!codec.isEmpty()) {
        const auto alias = format.i_codec == VLC_CODEC_BD_PG ? QStringLiteral("PGS") : QStringLiteral("VobSub");
        if (label.contains(codec, Qt::CaseInsensitive))
            label.replace(codec, codec, Qt::CaseInsensitive);
        else if (label.contains(alias, Qt::CaseInsensitive))
            label.replace(alias, codec, Qt::CaseInsensitive);
        else
            label += QStringLiteral(" — ") + codec;
    }
    if (format.subs.b_forced
        && !label.contains(qtr("Forced"), Qt::CaseInsensitive)
        && !label.contains(QStringLiteral("forced"), Qt::CaseInsensitive))
        label += QStringLiteral(" (%1)").arg(qtr("Forced"));
    return label;
}
}
//  track list model
//***************************

TrackListModel::TrackListModel(vlc_player_t *player, QObject *parent)
    : QAbstractListModel(parent)
    , m_player(player)
{
}

Qt::ItemFlags TrackListModel::flags(const QModelIndex &index) const
{
    return index.isValid() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable : Qt::NoItemFlags;
}

int TrackListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_data.size();
}

QVariant TrackListModel::data(const QModelIndex &index, int role) const
{
    int row = index.row();
    if (!index.isValid() || row < 0 || row >= m_data.size())
        return QVariant{};
    if (role == QualityRole) {
        auto fields = m_data[row].m_quality;
        if (!m_data[row].m_languageCode.isEmpty())
            fields.prepend(m_data[row].m_languageCode);
        return fields;
    }
    if (role == LabelRole)
        return trackLabel(row);
    if (role == Qt::DisplayRole) {
        const auto& track = m_data[row];
        if (track.m_quality.isEmpty() && track.m_languageCode.isEmpty()) return track.m_title;
        QStringList parts{trackLabel(row)};
        if (!track.m_languageCode.isEmpty()) parts << track.m_languageCode;
        for (const auto& field : track.m_quality)
            if (!parts.first().contains(field, Qt::CaseInsensitive)) parts << field;
        return parts.join(QStringLiteral("  ·  "));
    }
    else if (role == Qt::CheckStateRole)
        return QVariant::fromValue<bool>(m_data[row].m_selected);
    const char* source = vlc_es_id_GetSourceUri(m_data[row].m_id.get());
    if (role == ExternalRole) return source != nullptr;
    if (source && role == SourceUriRole)
        return QUrl(qfu(source)).adjusted(QUrl::RemoveUserInfo);
    if (source && role == SourceNameRole) {
        const QUrl url(qfu(source));
        auto name = url.fileName();
        if (name.isEmpty()) name = url.toDisplayString(QUrl::RemoveUserInfo);
        const auto count = std::count_if(m_data.cbegin(), m_data.cend(), [source](const Data& track) {
            const auto uri = vlc_es_id_GetSourceUri(track.m_id.get());
            return uri && !strcmp(uri, source);
        });
        if (count > 1) name += QStringLiteral(" (%1)").arg(trackLabel(row));
        return name;
    }
    return QVariant{};
}

// Menu highlights on DVDs are decoded as subpictures. They must remain
// selected even when subtitles have been turned off for the feature.
static bool discMenu(vlc_player_t *player)
{
    const auto *title = vlc_player_GetSelectedTitle(player);
    return title && (title->flags & VLC_PLAYER_TITLE_MENU);
}

void TrackListModel::disableAll()
{
    if (m_data.isEmpty())
        return;

    emit manualSelectionRequested();
    vlc_player_locker lock{ m_player };
    const auto cat = vlc_es_id_GetCat(m_data.front().m_id.get());
    if (cat == SPU_ES)
    {
        if (discMenu(m_player))
            return;
        // One operation also handles simultaneous and external subtitles.
        vlc_es_id_t *none[] = { nullptr };
        vlc_player_SelectEsIdList(m_player, SPU_ES, none);
    }
    else
        vlc_player_UnselectTrackCategory(m_player, cat);
}

bool TrackListModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    int row = index.row();
    if (!index.isValid() || row < 0 || row >= m_data.size())
        return false;
    if ( role != Qt::CheckStateRole )
        return false;
    if (!value.canConvert<bool>())
        return false;
    bool select = value.toBool();
    vlc_es_id_t *es_id = m_data[row].m_id.get();
    const auto cat = vlc_es_id_GetCat(es_id);
    emit manualSelectionRequested();
    vlc_player_locker lock{ m_player };

    const auto *track = vlc_player_GetTrack(m_player, es_id);
    if (!track || (cat == SPU_ES && discMenu(m_player)))
        return false;

    if (select)
    {
        // Picking an alternate video quality should replace the active stream
        // in this window. Simultaneous selection is for multiple subtitles.
        const auto policy = m_multiSelect ? VLC_PLAYER_SELECT_SIMULTANEOUS
                                          : VLC_PLAYER_SELECT_EXCLUSIVE;
        // A new decoder needs the preceding keyframe. On long GOP files the
        // next one may be minutes away, or absent entirely.
        // DVD subpictures are multiplexed with video. Packets for the next
        // disc-cache interval were discarded while this stream was off.
        // Refill from the current position instead of waiting for the cache.
        bool network;
        auto *media = vlc_player_GetCurrentMedia(m_player);
        // A local DVD can seek to refill subtitle packets. Seeking a
        // remote stream here resets its receiver and interrupts the movie.
        const bool discSubtitle = cat == SPU_ES && !vlc_player_GetRenderer(m_player)
            && track->fmt.i_codec == VLC_CODEC_SPU
            && !vlc_es_id_GetSourceUri(es_id) && media
            && input_item_GetType(media, &network) == ITEM_TYPE_DISC;
        const bool resync = !track->selected && (cat == VIDEO_ES || discSubtitle)
            && vlc_player_CanSeek(m_player);
        const auto time = resync ? vlc_player_GetTime(m_player) : VLC_TICK_INVALID;
        if (vlc_player_SelectEsId(m_player, es_id, policy) && time != VLC_TICK_INVALID)
            vlc_player_SetTime(m_player, time);
    }
    else if (cat == SPU_ES && track->selected)
    {
        vlc_es_id_t *remaining[] = { nullptr, nullptr };
        for (size_t i = 0; i < vlc_player_GetTrackCount(m_player, cat); ++i)
        {
            const auto *other = vlc_player_GetTrackAt(m_player, cat, i);
            if (other->selected && other->es_id != es_id)
            {
                remaining[0] = other->es_id;
                break;
            }
        }
        vlc_player_SelectEsIdList(m_player, cat, remaining);
    }
    else
        vlc_player_UnselectEsId(m_player, es_id);
    return true;
}

void TrackListModel::updateTracks(vlc_player_list_action action, const vlc_player_track *track_info)
{
    switch (action) {
    case VLC_PLAYER_LIST_ADDED:
    {
        Data track{track_info};
        if (track_info->fmt.i_cat == AUDIO_ES) track.rankForOutput(m_outputChannels, m_encoded);
        int pos = 0;
        while (pos < m_data.size() && m_data[pos].m_rank >= track.m_rank) ++pos;
        beginInsertRows({}, pos, pos);
        m_data.insert(pos, track);
        endInsertRows();
        sourceNamesChanged();
        emit countChanged();
        break;
    }
    case VLC_PLAYER_LIST_REMOVED:
    {
        auto it = std::find_if(m_data.begin(), m_data.end(), [&](const Data& t) {
            return t.m_id.get() == track_info->es_id;
        });
        if (it == m_data.end())
            return;

        int pos = std::distance(m_data.begin(), it);
        beginRemoveRows({}, pos, pos);
        m_data.erase(it);
        endRemoveRows();
        sourceNamesChanged();
        emit countChanged();
        break;
    }
    case VLC_PLAYER_LIST_UPDATED:
    {
        int pos = 0;
        bool found = false;
        for (Data& d : m_data)
        {
            if (d.m_id.get() == track_info->es_id)
            {
                d.update(track_info);
                if (track_info->fmt.i_cat == AUDIO_ES) d.rankForOutput(m_outputChannels, m_encoded);
                found = true;
                break;
            }
            pos++;
        }
        if (!found)
            return;
        // Decoder metadata can arrive after insertion. Move the existing
        // row so persistent indexes and the selection follow its ES id.
        int dest = pos;
        const auto rank = m_data[pos].m_rank;
        while (dest > 0 && m_data[dest - 1].m_rank < rank) --dest;
        while (dest + 1 < m_data.size() && m_data[dest + 1].m_rank > rank) ++dest;
        if (dest != pos) {
            beginMoveRows({}, pos, pos, {}, dest > pos ? dest + 1 : dest);
            m_data.move(pos, dest);
            endMoveRows();
            pos = dest;
        }
        QModelIndex dataIndex = index(pos);
        emit dataChanged(dataIndex, dataIndex, { Qt::DisplayRole, LabelRole, QualityRole, Qt::CheckStateRole, ExternalRole, SourceUriRole });
        sourceNamesChanged();
        break;
    }
    }
    emit selectedQualityChanged();
}

QStringList TrackListModel::selectedQuality() const
{
    for (const auto& track : m_data)
        if (track.m_selected) return track.m_quality;
    return {};
}

vlc_es_id_t* TrackListModel::bestOpeningAudio(vlc_es_id_t* current, bool keepLanguage) const
{
    const auto active = std::find_if(m_data.cbegin(), m_data.cend(),
        [current](const Data& track) { return track.m_id.get() == current; });
    if (active == m_data.cend() || !active->m_autoSelectable)
        return nullptr;

    // Walk the same descending order the picker uses. Keep the container's
    // default on ties and never replace an explicitly attached audio stream.
    for (const auto& track : m_data) {
        if (track.m_rank <= active->m_rank) break;
        if (track.m_autoSelectable && (!keepLanguage || track.m_language == active->m_language))
            return track.m_id.get();
    }
    return nullptr;
}

void TrackListModel::Data::rankForOutput(unsigned channels, const QStringList& encoded)
{
    // The sink's current PCM layout matters even if HDMI offers a larger profile.
    const auto source = m_rank[1];
    const bool compatible = !channels || source <= channels ||
        (!m_encoded.isEmpty() && encoded.contains(m_encoded));
    m_rank[0] = !source ? 0 : compatible ? 2 : 1;
}

void TrackListModel::setOutput(unsigned channels, const QStringList& encoded)
{
    if (channels == m_outputChannels && m_encoded == encoded) return;
    m_outputChannels = channels;
    m_encoded = encoded;
    // Stable insertion sort keeps equal tracks and persistent indexes intact.
    for (int i = 0; i < m_data.size(); ++i) {
        m_data[i].rankForOutput(channels, encoded);
        int dest = i;
        while (dest && m_data[dest - 1].m_rank < m_data[i].m_rank) --dest;
        if (dest != i) {
            beginMoveRows({}, i, i, {}, dest);
            m_data.move(i, dest);
            endMoveRows();
        }
    }
    sourceNamesChanged();
}

void TrackListModel::updateTrackSelection(vlc_es_id_t *trackid, bool selected)
{
    if (trackid == NULL)
        return;
    QList<Data>::iterator it = std::find_if(m_data.begin(), m_data.end(), [&](const Data& track) {
        return trackid == track.m_id.get();
    });
    if (it == m_data.end())
        return;
    size_t pos = std::distance(m_data.begin(), it);
    it->m_selected = selected;
    QModelIndex dataIndex = index(pos);
    emit dataChanged(dataIndex, dataIndex, {  Qt::CheckStateRole });
    emit selectedQualityChanged();
}

void TrackListModel::clear()
{
    if (m_data.isEmpty()) return;
    beginRemoveRows({}, 0, m_data.size() - 1);
    m_data.clear();
    endRemoveRows();
    emit selectedQualityChanged();
    emit countChanged();
}

QHash<int, QByteArray> TrackListModel::roleNames() const
{
    QHash<int, QByteArray> roleNames = this->QAbstractListModel::roleNames();
    roleNames[Qt::CheckStateRole] = QByteArrayLiteral("checked");
    roleNames[ExternalRole] = QByteArrayLiteral("external");
    roleNames[SourceNameRole] = QByteArrayLiteral("sourceName");
    roleNames[SourceUriRole] = QByteArrayLiteral("sourceUri");
    roleNames[QualityRole] = QByteArrayLiteral("trackQuality");
    roleNames[LabelRole] = QByteArrayLiteral("displayLabel");
    return roleNames;
}

void TrackListModel::sourceNamesChanged()
{
    if (!m_data.isEmpty()) emit dataChanged(index(0), index(m_data.size() - 1), {SourceNameRole, LabelRole, Qt::DisplayRole});
}

QString TrackListModel::trackLabel(int row) const
{
    const auto& label = m_data[row].m_label;
    const char* source = vlc_es_id_GetSourceUri(m_data[row].m_id.get());
    int count = 0, number = 0;
    for (int i = 0; i < m_data.size(); ++i) {
        const char* other = vlc_es_id_GetSourceUri(m_data[i].m_id.get());
        const bool sameSource = source ? other && !strcmp(source, other) : !other;
        if (sameSource && m_data[i].m_label.compare(label, Qt::CaseInsensitive) == 0) {
            ++count;
            if (i == row) number = count;
        }
    }
    return count > 1 ? QStringLiteral("%1 (%2)").arg(label).arg(number) : label;
}

void TrackListModel::setMultiSelect(bool multiSelect)
{
    if (m_multiSelect == multiSelect)
        return;

    m_multiSelect = multiSelect;
    if ( !m_multiSelect && getCount() > 1 )
    {
        int firstSelectedIndex = -1;
        for ( int i = 0; i < getCount(); i++ )
        {
            if ( data( index( i ), Qt::CheckStateRole ).toBool() )
            {
                if (firstSelectedIndex != -1)
                    setData( index(i), false, Qt::CheckStateRole );
                else
                    firstSelectedIndex = i;
            }
        }

        if ( firstSelectedIndex != -1 )
            setData( index(firstSelectedIndex), true, Qt::CheckStateRole );
    }
    emit multiSelectChanged(m_multiSelect);
}

TrackListModel::Data::Data(const vlc_player_track *track_info)
    : m_sourceBits(track_info->fmt.i_cat == AUDIO_ES ? track_info->fmt.audio.i_bitspersample : 0)
    , m_sourceBitrate(track_info->fmt.i_bitrate)
{
    update(track_info);
}

void TrackListModel::Data::update(const vlc_player_track *track_info)
{
    m_id.reset(track_info->es_id, true);
    m_title = qfu(track_info->name);
    m_label = conciseTrackLabel(track_info);
    m_selected = track_info->selected;
    const auto& fmt = track_info->fmt;
    m_quality.clear();
    m_languageCode.clear();
    if ((fmt.i_cat == AUDIO_ES || fmt.i_cat == SPU_ES) && fmt.psz_language) {
        const auto *lang = vlc_find_iso639(fmt.psz_language, true);
        if (lang && *lang->psz_iso639_2T && strcmp(lang->psz_iso639_2T, "und"))
            m_languageCode = QString::fromLatin1(lang->psz_iso639_2T).toUpper();
    }
    if (fmt.i_cat == VIDEO_ES) {
        const auto& v = fmt.video;
        const unsigned w = v.i_visible_width ? v.i_visible_width : v.i_width;
        const unsigned h = v.i_visible_height ? v.i_visible_height : v.i_height;
        QString range;
        if (v.dovi.rpu_present) range = QStringLiteral("Dolby Vision");
        else if (v.transfer == TRANSFER_FUNC_HLG) range = QStringLiteral("HLG");
        else if (v.transfer == TRANSFER_FUNC_SMPTE_ST2084) range = QStringLiteral("HDR PQ");
        const double fps = v.i_frame_rate_base ? double(v.i_frame_rate) / v.i_frame_rate_base : 0;
        m_rank = {quint64(w) * h, quint64(!range.isEmpty()), m_sourceBitrate, quint64(fps * 1000)};
        if (w && h) m_quality << QStringLiteral("%1×%2").arg(w).arg(h);
        m_quality << videoCodecName(fmt) << range;
        if (fps) m_quality << QStringLiteral("%1 fps").arg(fps, 0, 'g', 5);
    } else if (fmt.i_cat == AUDIO_ES) {
        const auto& a = fmt.audio;
        const auto* language = fmt.psz_language ? vlc_find_iso639(fmt.psz_language, true) : nullptr;
        m_language = qfu(language ? language->psz_iso639_2T : fmt.psz_language).toLower();
        m_autoSelectable = fmt.i_priority > ES_PRIORITY_NOT_SELECTABLE
            && !vlc_es_id_GetSourceUri(track_info->es_id);
        const bool lossless = fmt.i_codec == VLC_CODEC_TRUEHD || fmt.i_codec == VLC_CODEC_MLP
            || fmt.i_codec == VLC_CODEC_ALAC || fmt.i_codec == VLC_CODEC_FLAC
            || fmt.i_codec == VLC_CODEC_APE || fmt.i_codec == VLC_CODEC_BD_LPCM
            || fmt.i_codec == VLC_CODEC_DVD_LPCM || (aout_BitsPerSample(fmt.i_codec) > 0
                && fmt.i_codec != VLC_CODEC_ALAW && fmt.i_codec != VLC_CODEC_MULAW);
        m_rank = {0, a.i_channels, quint64(lossless), m_sourceBitrate, a.i_rate};
        if (fmt.i_codec == VLC_CODEC_A52) m_encoded = fmt.i_profile > 0 ? QStringLiteral("eac3") : QStringLiteral("ac3");
        else if (fmt.i_codec == VLC_CODEC_EAC3) m_encoded = QStringLiteral("eac3");
        else if (fmt.i_codec == VLC_CODEC_TRUEHD) m_encoded = QStringLiteral("truehd");
        else if (fmt.i_codec == VLC_CODEC_DTS && fmt.i_profile == TrackDtsHd) m_encoded = QStringLiteral("dtshd");
        else if (fmt.i_codec == VLC_CODEC_DTS && fmt.i_profile <= 0) m_encoded = QStringLiteral("dts");
        else m_encoded.clear();
        m_quality << audioCodecName(fmt) << audioChannelsName(fmt);
        if (lossless) {
            m_quality << qtr("Lossless");
            if (m_sourceBits) m_quality << QStringLiteral("%1-bit").arg(m_sourceBits);
        }
        if (a.i_rate) m_quality << QStringLiteral("%1 kHz").arg(a.i_rate / 1000., 0, 'g', 6);
    } else if (fmt.i_cat == SPU_ES) {
        m_quality = subtitleDetails(fmt);
    } else return;
    m_quality.removeAll(QString());
    const unsigned bitrate = m_sourceBitrate ? m_sourceBitrate : fmt.i_bitrate;
    if (bitrate >= 1000 && fmt.i_cat != SPU_ES)
        m_quality << QStringLiteral("%1 kb/s").arg(qRound(bitrate / 1000.));
}


//***************************
//  TitleListModel
//***************************


TitleListModel::TitleListModel(vlc_player_t *player, QObject *parent)
    : QAbstractListModel(parent)
    , m_player(player)
{
}

Qt::ItemFlags TitleListModel::flags(const QModelIndex &) const
{
    return Qt::ItemIsUserCheckable;
}

int TitleListModel::rowCount(const QModelIndex &) const
{
    return m_count;
}

QVariant TitleListModel::data(const QModelIndex &index, int role) const
{
    int row = index.row();
    if (row >= m_count)
        return QVariant{};
    const vlc_player_title* title = getTitleAt(row);

    if (role == Qt::DisplayRole)
        return qfu(title->name);
    else if (role == Qt::CheckStateRole)
        return QVariant::fromValue<bool>(row == m_current);
    return QVariant{};
}

bool TitleListModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    int row = index.row();
    if (row < 0 || row >= m_count)
        return false;
    if ( role != Qt::CheckStateRole )
        return false;
    if (!value.canConvert<bool>())
        return false;
    bool select = value.toBool();
    if (select)
    {
        vlc_player_locker lock{ m_player };
        const vlc_player_title* title = getTitleAt(row);
        if (!title)
            return false;
        vlc_player_SelectTitle(m_player, title);
    }
    return true;
}

void TitleListModel::setCurrent(int current)
{
    if (m_count == 0 || m_current == current)
        return;
    int oldCurrent = m_current;
    m_current = current;

    QModelIndex oldIndex = index(oldCurrent);
    QModelIndex currentIndex = index(current);

    if (oldCurrent >= 0)
        emit dataChanged(oldIndex, oldIndex, { Qt::CheckStateRole });
    if ( current >= 0 )
        emit dataChanged(currentIndex, currentIndex, { Qt::CheckStateRole });
}

const vlc_player_title *TitleListModel::getTitleAt(size_t index) const
{
    return vlc_player_title_list_GetAt(m_titleList.get(), index);
}

void TitleListModel::resetTitles(vlc_player_title_list *newTitleList)
{
    beginResetModel();
    m_titleList.reset(newTitleList, true);
    m_current = -1;
    if (m_titleList)
        m_count = vlc_player_title_list_GetCount(m_titleList.get());
    else
        m_count = 0;
    endResetModel();
    emit countChanged();
}

QHash<int, QByteArray> TitleListModel::roleNames() const
{
    QHash<int, QByteArray> roleNames = this->QAbstractListModel::roleNames();
    roleNames[Qt::CheckStateRole] = QByteArrayLiteral("checked");
    return roleNames;
}

//***************************
//  ChapterListModel
//***************************

ChapterListModel::ChapterListModel(vlc_player_t *player, QObject *parent)
    : QAbstractListModel(parent)
    , m_player(player)
{
}

Qt::ItemFlags ChapterListModel::flags(const QModelIndex &) const
{
    return Qt::ItemIsUserCheckable;
}

int ChapterListModel::rowCount(const QModelIndex &) const
{
    return m_title ? m_title->chapter_count : 0;
}

QVariant ChapterListModel::data(const QModelIndex &index, int role) const
{
    int row = index.row();
    if (m_title == nullptr || row < 0 || (size_t)row >= m_title->chapter_count)
        return QVariant{};
    const vlc_player_chapter& chapter = m_title->chapters[row];

    if (role == Qt::DisplayRole)
        return qfu(chapter.name);
    else if (role == Qt::CheckStateRole)
        return QVariant::fromValue<bool>(row == m_current);
    else if (role == ChapterListRoles::TimeRole )
        // Chapter offsets start at zero; VLCTime includes the VLC_TICK_0 origin.
        return QVariant::fromValue(VLCTime(VLCDuration(chapter.time)));
    else if (role == ChapterListRoles::StartPositionRole && (m_title->length != 0))
        return QVariant::fromValue<float>(chapter.time / (float) m_title->length);
    else if (role == ChapterListRoles::EndPositionRole && (m_title->length != 0))
        return (size_t)row + 1 == m_title->chapter_count
                ? QVariant::fromValue<float> (1)
                : QVariant::fromValue<float> (m_title->chapters[row+1].time / (float) m_title->length);

    return QVariant{};
}

bool ChapterListModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    int row = index.row();
    if (m_title == nullptr || (size_t)row >= m_title->chapter_count)
        return false;
    if ( role != Qt::CheckStateRole )
        return false;
    if (!value.canConvert<bool>())
        return false;
    bool select = value.toBool();
    if (select)
    {
        vlc_player_locker lock{ m_player };
        vlc_player_SelectChapter(m_player, m_title, row);
    }
    return true;
}

QHash<int, QByteArray> ChapterListModel::roleNames() const
{
    return QHash<int, QByteArray>{
        {Qt::DisplayRole, QByteArrayLiteral("display")},
        {Qt::CheckStateRole, QByteArrayLiteral("checked")},
        {ChapterListRoles::TimeRole, QByteArrayLiteral("time")},
        {ChapterListRoles::StartPositionRole, QByteArrayLiteral("startPosition")},
        {ChapterListRoles::EndPositionRole, QByteArrayLiteral("endPosition")}
    };
}

void ChapterListModel::setCurrent(int current)
{
    if (m_title == nullptr || m_title->chapter_count == 0 || m_current == current)
        return;
    int oldCurrent = m_current;
    m_current = current;

    QModelIndex oldIndex = index(oldCurrent);
    QModelIndex currentIndex = index(current);

    if (oldCurrent >= 0)
        emit dataChanged(oldIndex, oldIndex, { Qt::CheckStateRole });
    if ( current >= 0 )
        emit dataChanged(currentIndex, currentIndex, { Qt::CheckStateRole });
}

void ChapterListModel::resetTitle(const vlc_player_title *newTitle)
{
    beginResetModel();
    m_title =newTitle;
    m_current = -1;
    endResetModel();
    emit countChanged();
}

void ChapterListModel::selectChapter(int index)
{
    if (!m_title || index < 0 || static_cast<size_t>(index) >= m_title->chapter_count)
        return;
    {
        vlc_player_locker lock{ m_player };
        vlc_player_SelectChapter(m_player, m_title, index);
    }
}

QString ChapterListModel::getNameAtPosition(float pos) const
{
    if(m_title != nullptr){

        vlc_tick_t posTime = pos * m_title->length;
        int prevChapterIndex = 0;

        for(unsigned int i=0;i<m_title->chapter_count;i++){

            vlc_tick_t currentChapterTime = m_title->chapters[i].time;

            if(currentChapterTime > posTime)
                return qfu(m_title->chapters[prevChapterIndex].name);

            else if(i == (m_title->chapter_count - 1))
                return qfu(m_title->chapters[i].name);

            prevChapterIndex = i;
        }
    }
    return QString();
}

int ChapterListModel::getClosestChapterFromPos(float pos, float threshold) const
{
    if(m_title == nullptr)
        return -1;

    vlc_tick_t posTime = pos * m_title->length;
    vlc_tick_t closestTime = VLC_TICK_INVALID;
    int chapterIndex = -1;

    for(size_t i=0; i<m_title->chapter_count; i++){

        vlc_tick_t currentChapterTime = m_title->chapters[i].time;
        if (currentChapterTime == VLC_TICK_INVALID)
            continue;
        if (closestTime == VLC_TICK_INVALID
            || qAbs(currentChapterTime - posTime) < qAbs(closestTime - posTime))
        {
            closestTime = currentChapterTime;
            chapterIndex = i;
        }
        else
            break;
    }

    if (closestTime == VLC_TICK_INVALID)
        return -1;
    else
    {
        float chapterPos = closestTime / (float)m_title->length;

        if (qAbs(chapterPos - pos) < threshold)
            return chapterIndex;
        return -1;
    }

}


//***************************
//  ProgramListModel
//***************************


ProgramListModel::ProgramListModel(vlc_player_t *player, QObject *parent)
    : QAbstractListModel(parent)
    , m_player(player)
{
}

Qt::ItemFlags ProgramListModel::flags(const QModelIndex &) const
{
    return Qt::ItemIsUserCheckable;
}

int ProgramListModel::rowCount(const QModelIndex &) const
{
    return m_data.size();
}

QVariant ProgramListModel::data(const QModelIndex &index, int role) const
{
    int row = index.row();
    if (row >= m_data.size())
        return QVariant{};
    if (role == Qt::DisplayRole)
        return m_data[row].m_title;
    else if (role == Qt::CheckStateRole)
        return QVariant::fromValue<bool>(m_data[row].m_selected);
    return QVariant{};
}

bool ProgramListModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    int row = index.row();
    if (row >= m_data.size())
        return false;
    if ( role != Qt::CheckStateRole )
        return false;
    if (!value.canConvert<bool>())
        return false;
    bool select = value.toBool();
    vlc_player_locker lock{ m_player };

    if (select)
        vlc_player_SelectProgram(m_player, m_data[row].m_id);
    return true;
}

void ProgramListModel::updatePrograms(vlc_player_list_action action, const vlc_player_program *program)
{
    assert(program);
    switch (action) {
    case VLC_PLAYER_LIST_ADDED:
        beginInsertRows({}, m_data.size(), m_data.size());
        m_data.append(Data{ program });
        endInsertRows();
        emit countChanged();
        break;

    case VLC_PLAYER_LIST_REMOVED:
    {
        auto it = std::find_if(m_data.begin(), m_data.end(), [&](const Data& t) {
            return t.m_id == program->group_id;
        });
        if (it == m_data.end())
            return;
        int pos = std::distance(m_data.begin(), it);
        beginRemoveRows({}, pos, pos);
        m_data.erase(it);
        endRemoveRows();
        emit countChanged();
        break;
    }
    case VLC_PLAYER_LIST_UPDATED:
    {
        int pos = 0;
        bool found = false;
        for (Data& d : m_data)
        {
            if (d.m_id == program->group_id)
            {
                d.update(program);
                found = true;
                break;
            }
            pos++;
        }
        if (!found)
            return;
        QModelIndex dataIndex = index(pos);
        emit dataChanged(dataIndex, dataIndex, { Qt::DisplayRole, Qt::CheckStateRole });
        break;
    }
    }
}

void ProgramListModel::updateProgramSelection(int programid, bool selected)
{
    QList<Data>::iterator it = std::find_if(m_data.begin(), m_data.end(), [&](const Data& program) {
        return programid == program.m_id;
    });
    if (it == m_data.end())
        return;
    size_t pos = std::distance(m_data.begin(), it);
    it->m_selected = selected;
    QModelIndex dataIndex = index(pos);
    emit dataChanged(dataIndex, dataIndex, {  Qt::CheckStateRole });
}

void ProgramListModel::clear()
{
    beginRemoveRows({}, 0, m_data.size() - 1);
    m_data.clear();
    endRemoveRows();
}

QHash<int, QByteArray> ProgramListModel::roleNames() const
{
    QHash<int, QByteArray> roleNames = this->QAbstractListModel::roleNames();
    roleNames[Qt::CheckStateRole] = QByteArrayLiteral("checked");
    return roleNames;
}

ProgramListModel::Data::Data(const vlc_player_program *program)
    : m_title(qfu(program->name))
    , m_id( program->group_id )
    , m_selected( program->selected )
    , m_scrambled( program->scrambled )
{
    assert(program);
}

void ProgramListModel::Data::update(const vlc_player_program *program)
{
    assert(program);
    m_title = qfu(program->name);
    m_id = program->group_id;
    m_selected = program->selected;
    m_scrambled = program->scrambled;
}

