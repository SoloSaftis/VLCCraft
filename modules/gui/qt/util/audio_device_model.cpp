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

#include "audio_device_model.hpp"
#ifdef Q_OS_LINUX
#include "audio_output_profile.hpp"
#include "onkyo_status.hpp"
#include "cec_status.hpp"
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#endif
#ifdef Q_OS_WIN
#include "audio_output_profile.hpp"
#include <QScopeGuard>
#include <iterator>
#include <memory>
#include <windows.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <propidl.h>
#endif
#include "player/player_controller.hpp"
#include <vlc_player.h>
#include <vlc_aout.h>

#ifdef Q_OS_WIN
namespace {

// Local copies of the system identifiers, so that no other file has to define them.
const GUID kDeviceEnumeratorClass = {0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}};
const GUID kDeviceEnumeratorInterface = {0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}};
const PROPERTYKEY kFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
const PROPERTYKEY kDeviceFormat = {{0xf19f064d, 0x082c, 0x4e27, {0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c}}, 0};
const PROPERTYKEY kFormFactor = {{0x1da5d803, 0xd492, 0x4edd, {0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e}}, 0};

template <class T> struct ComRelease { void operator()(T* object) const { object->Release(); } };
template <class T> using ComOwner = std::unique_ptr<T, ComRelease<T>>;

// Speaker positions of a Windows channel mask, lowest bit first, in the
// names AudioOutputProfile::pcmLayout understands. "?" has no counterpart.
QString speakerMap(quint32 mask)
{
    static const char* const names[] = {"FL", "FR", "FC", "LFE", "RL", "RR", "?", "?", "?", "SL", "SR",
                                        "TC", "TFL", "?", "TFR", "TRL", "?", "TRR"};
    QStringList positions;
    for (int bit = 0; bit < 32; ++bit)
        if (mask & (quint32(1) << bit))
            positions << (bit < int(std::size(names)) ? QString::fromLatin1(names[bit]) : QStringLiteral("?"));
    return positions.join(QLatin1Char(' '));
}

// What Windows reports for the selected endpoint: its name, its connection
// and the PCM layout Windows mixes to. An empty ID is the default device.
// This is the Windows counterpart of the pw-dump and pactl readout on Linux.
QString windowsOutputProfile(const QString& id)
{
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto leave = qScopeGuard([apartment] { if (SUCCEEDED(apartment)) CoUninitialize(); });

    IMMDeviceEnumerator* rawEnumerator = nullptr;
    if (FAILED(CoCreateInstance(kDeviceEnumeratorClass, nullptr, CLSCTX_ALL, kDeviceEnumeratorInterface,
                                reinterpret_cast<void**>(&rawEnumerator))) || !rawEnumerator)
        return {};
    const ComOwner<IMMDeviceEnumerator> enumerator(rawEnumerator);

    IMMDevice* rawDevice = nullptr;
    const HRESULT found = id.isEmpty()
        ? enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &rawDevice)
        : enumerator->GetDevice(reinterpret_cast<LPCWSTR>(id.utf16()), &rawDevice);
    if (FAILED(found) || !rawDevice) return {};
    const ComOwner<IMMDevice> device(rawDevice);

    IPropertyStore* rawStore = nullptr;
    if (FAILED(device->OpenPropertyStore(STGM_READ, &rawStore)) || !rawStore) return {};
    const ComOwner<IPropertyStore> store(rawStore);

    QString label;
    unsigned channels = 0;
    quint32 mask = 0;
    PROPVARIANT value;
    PropVariantInit(&value);
    if (SUCCEEDED(store->GetValue(kFriendlyName, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
        label = QString::fromWCharArray(value.pwszVal).simplified();
    PropVariantClear(&value);
    if (label.isEmpty()) return {};

    if (SUCCEEDED(store->GetValue(kFormFactor, &value)) && value.vt == VT_UI4) {
        // EndpointFormFactor: 8 is S/PDIF, 9 is a digital display connection.
        if (value.ulVal == 9) label += QStringLiteral(" · HDMI");
        else if (value.ulVal == 8) label += QStringLiteral(" · S/PDIF");
    }
    PropVariantClear(&value);

    if (SUCCEEDED(store->GetValue(kDeviceFormat, &value)) && value.vt == VT_BLOB
        && value.blob.pBlobData && value.blob.cbSize >= sizeof(WAVEFORMATEX)) {
        WAVEFORMATEXTENSIBLE format = {};
        memcpy(&format, value.blob.pBlobData, qMin<size_t>(value.blob.cbSize, sizeof(format)));
        channels = format.Format.nChannels;
        if (format.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE && value.blob.cbSize >= sizeof(format))
            mask = format.dwChannelMask;
    }
    PropVariantClear(&value);

    if (channels) {
        label += QStringLiteral(" · %1 ch PCM profile").arg(channels);
        const auto layout = AudioOutputProfile::pcmLayout(speakerMap(mask), channels);
        if (!layout.isEmpty()) label += QStringLiteral(" (") + layout + QLatin1Char(')');
    }
    return label;
}

}
#endif

extern "C" {

static void on_player_aout_device_changed(audio_output_t *, const char *, void *data)
{
    AudioDeviceModel* that = static_cast<AudioDeviceModel*>(data);
    QMetaObject::invokeMethod(that, [that](){
        that->refresh();
    }, Qt::QueuedConnection);
}

}

void AudioDeviceModel::watchStream(bool enable)
{
    if (!m_aout || !var_Type(m_aout, "vlccraft-audio-status"))
        return;

    const auto changed = [](vlc_object_t *, const char *, vlc_value_t, vlc_value_t value, void *data) {
        auto* model = static_cast<AudioDeviceModel*>(data);
        const bool started = value.psz_string && *value.psz_string;
        QMetaObject::invokeMethod(model, [model, started] {
            ++model->m_generation;
            model->setReceiverStatus({});
            emit model->outputProfileChanged();
            // A new stream can negotiate different capabilities even when
            // the selected device ID has not changed.
            if (started)
                model->probeOutput();
        }, Qt::QueuedConnection);
        return VLC_SUCCESS;
    };
    if (enable)
        var_AddCallback(m_aout, "vlccraft-audio-status", changed, this);
    else
        var_DelCallback(m_aout, "vlccraft-audio-status", changed, this);
}

static const struct vlc_player_aout_cbs player_aout_cbs = {
    nullptr,
    nullptr,
    on_player_aout_device_changed
};

AudioDeviceModel::AudioDeviceModel(vlc_player_t *player, QObject *parent)
    : QAbstractListModel(parent)
    , m_player(player)
{
    {
        vlc_player_locker locker{m_player};
        m_player_aout_listener = vlc_player_aout_AddListener(m_player, &player_aout_cbs, this);
    }

    m_aout = vlc_player_aout_Hold(m_player);
    watchStream(true);
    if (m_aout)
        m_inputs = aout_DevicesList(m_aout, &m_ids, &m_names);
    syncCurrent();
#ifdef Q_OS_WIN
    // The default device has an empty ID, so no change of device announces it.
    probeOutput();
#endif
}

void AudioDeviceModel::syncCurrent()
{
    if (!m_aout)
        return;
    char *current = aout_DeviceGet(m_aout);
    updateCurrent(current ? qfu(current) : QString());
    free(current);
}

AudioDeviceModel::~AudioDeviceModel()
{
    for (int i=0; i<m_inputs; i++)
    {
        free(m_ids[i]);
        free(m_names[i]);
    }

    free(m_ids);
    free(m_names);

    vlc_player_locker locker{m_player};
    vlc_player_aout_RemoveListener(m_player, m_player_aout_listener);

    watchStream(false);
    if (m_aout)
        aout_Release(m_aout);
}

Qt::ItemFlags AudioDeviceModel::flags(const QModelIndex &index) const
{
    return index.isValid() ? Qt::ItemFlags(Qt::ItemIsUserCheckable) : Qt::NoItemFlags;
}

int AudioDeviceModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;

    return m_inputs > 0 ? m_inputs : 0;
}

QVariant AudioDeviceModel::data(const QModelIndex &index, int role) const
{
    int row = index.row();
    if (!index.isValid())
        return QVariant();
    if (row < 0 || row >= m_inputs)
        return QVariant();

    const char *name = m_names[row];
    if (role == Qt::DisplayRole)
        return qfu(name);
    else if (role == Qt::CheckStateRole)
        return QVariant::fromValue<bool>((!m_current.isEmpty() && (m_ids[row] == m_current)) ||
            (m_current.isEmpty() && m_ids[row] && m_ids[row][0] == '\0' )) ;

    return QVariant();
}

bool AudioDeviceModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    int row = index.row();
    if (!index.isValid())
        return false;
    if (row < 0 || row >= m_inputs)
        return false;
    if (role != Qt::CheckStateRole)
        return false;
    if (!value.canConvert<bool>())
        return false;
    bool select = value.toBool();
    if (select)
    {
        aout_DeviceSet(m_aout, m_ids[row]);
    }
    return true;
}

void AudioDeviceModel::updateCurrent(QString current)
{
    if (current == m_current)
        return;
    std::swap(current, m_current);
    ++m_generation;
    m_onkyo = false;
    m_hdmiMatched = false;
    m_cecStatus.clear();
    m_cecTimer.invalidate();
    emit receiverStatusChanged();
    setReceiverStatus({});
    setProfile({}, 0, {});
    probeOutput();

    int oldIndex = -1;
    int currentIndex = -1;

    for(int i=0; i<m_inputs; i++)
    {
        if(m_ids[i] == m_current){
            currentIndex = i;
        }
        if(m_ids[i] == current){
            oldIndex = i;
        }
    }

    if(oldIndex >= 0)
        emit dataChanged(index(oldIndex), index(oldIndex), { Qt::DisplayRole, Qt::CheckStateRole });
    if(currentIndex >= 0)
        emit dataChanged(index(currentIndex), index(currentIndex), { Qt::DisplayRole, Qt::CheckStateRole });
}

void AudioDeviceModel::refresh()
{
    audio_output_t *aout = vlc_player_aout_Hold(m_player);
    char **ids = nullptr, **names = nullptr;
    int inputs = aout ? aout_DevicesList(aout, &ids, &names) : 0;

    bool same = aout == m_aout && inputs == m_inputs;
    for (int i = 0; same && i < inputs; i++)
        same = !strcmp(ids[i], m_ids[i]) && !strcmp(names[i], m_names[i]);
    if (same)
    {
        for (int i = 0; i < inputs; i++)
        {
            free(ids[i]);
            free(names[i]);
        }
        free(ids);
        free(names);
        if (aout)
            aout_Release(aout);
        syncCurrent();
#ifdef Q_OS_WIN
        // The default device can change while its empty ID stays the same.
        probeOutput();
#endif
        return;
    }

    beginResetModel();
    for (int i=0; i<m_inputs; i++)
    {
        free(m_ids[i]);
        free(m_names[i]);
    }
    free(m_ids);
    free(m_names);
    m_ids = nullptr;
    m_names = nullptr;
    m_inputs = 0;

    watchStream(false);
    if (m_aout)
        aout_Release(m_aout);
    m_aout = aout;
    watchStream(true);
    m_ids = ids;
    m_names = names;
    m_inputs = inputs;
    endResetModel();
    syncCurrent();
#ifdef Q_OS_WIN
    probeOutput();
#endif
    emit outputProfileChanged();
}

QHash<int, QByteArray> AudioDeviceModel::roleNames() const
{
    return QHash<int, QByteArray>{
        {Qt::DisplayRole, QByteArrayLiteral("display")},
        {Qt::CheckStateRole, QByteArrayLiteral("checked")}
    };
}

QString AudioDeviceModel::outputProfile() const
{
#ifdef Q_OS_LINUX
    if (m_aout && var_Type(m_aout, "vlccraft-audio-status")) {
        char* status = var_GetString(m_aout, "vlccraft-audio-status");
        const auto stream = AudioOutputProfile::streamLabel(qfu(status ? status : ""));
        free(status);
        if (!stream.isEmpty())
            return m_profile.isEmpty() ? stream : m_profile + QLatin1Char('\n') + stream;
    }
#endif
    return m_profile;
}

QStringList AudioDeviceModel::encodedFormats() const
{
#ifdef Q_OS_LINUX
    if (m_aout && var_Type(m_aout, "vlccraft-audio-status")
        && !var_InheritBool(m_aout, "pipewire-passthrough"))
        return {};
#endif
    return m_encoded;
}

void AudioDeviceModel::setProfile(QString profile, unsigned channels, QStringList encoded)
{
    if (m_profile == profile && m_channels == channels && m_encoded == encoded) return;
    m_profile = profile;
    m_channels = channels;
    m_encoded = encoded;
    emit outputProfileChanged();
}

void AudioDeviceModel::probeOutput()
{
#ifdef Q_OS_LINUX
    if (m_probing || m_current.isEmpty()) return;
    if (m_aout) {
        char* module = vlc_object_get_name(VLC_OBJECT(m_aout));
        const bool alsa = module && !strcmp(module, "alsa");
        free(module);
        if (alsa) {
            // Direct ALSA devices are independent of the desktop default.
            const auto channels = qPopulationCount(quint32(var_InheritInteger(m_aout, "alsa-audio-channels")));
            setProfile(qtr("ALSA · %1 ch PCM profile").arg(channels), channels, {});
            return;
        }
    }
    m_probing = true;
    auto* process = new QProcess(this);
    const auto id = m_current;
    const auto finish = [this, process, id] {
        process->deleteLater();
        m_probing = false;
        if (id != m_current) { probeOutput(); return; }
        const auto output = AudioOutputProfile::find(process->readAllStandardOutput(), id);
        if (m_onkyo != output.onkyo || m_hdmiMatched != output.hdmiMatched) {
            m_hdmiMatched = output.hdmiMatched;
            m_cecStatus.clear();
            m_cecTimer.invalidate();
            emit receiverStatusChanged();
            ++m_generation;
            m_onkyo = output.onkyo;
            setReceiverStatus({});
        }
        setProfile(output.label, output.channels, output.encoded);
    };
    connect(process, &QProcess::finished, this, finish);
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish();
    });
    QTimer::singleShot(2500, process, &QProcess::kill);
    // Native PipeWire exposes the enabled HD codecs that Pulse compatibility
    // can omit. Keep pactl for Pulse sinks and systems without pw-dump.
    if (m_aout && var_Type(m_aout, "vlccraft-audio-status")
        && !QStandardPaths::findExecutable(QStringLiteral("pw-dump")).isEmpty())
        process->start(QStringLiteral("pw-dump"), {QStringLiteral("Node")});
    else
        process->start(QStringLiteral("pactl"), {"--format=json", "list", "sinks"});
#elif defined(Q_OS_WIN)
    // Display only. Track ranking keeps using the stream itself on Windows,
    // so no channel count or encoded format is reported here.
    setProfile(m_aout ? windowsOutputProfile(m_current) : QString(), 0, {});
#endif
}

QString AudioDeviceModel::receiverStatus() const
{
    if (m_cecStatus.isEmpty()) return m_receiverStatus;
    if (m_receiverStatus.isEmpty()) return m_cecStatus;
    return m_cecStatus + QLatin1Char('\n') + m_receiverStatus;
}

void AudioDeviceModel::setReceiverStatus(QString status)
{
    if (m_receiverStatus == status) return;
    m_receiverStatus = std::move(status);
    emit receiverStatusChanged();
}

void AudioDeviceModel::refreshReceiver()
{
#ifdef Q_OS_LINUX
    if (!m_hdmiMatched || !m_aout || m_probing) return;
    if (!m_cecTimer.isValid() || m_cecTimer.hasExpired(60000)) {
        m_cecTimer.start();
        const auto device = CecStatus::adapter();
        if (device.isEmpty()) {
            m_cecStatus.clear();
            emit receiverStatusChanged();
        } else {
            CecStatus::query(this, device, [this, generation = m_generation](const QString& value) {
                if (generation != m_generation) { m_cecTimer.invalidate(); return; }
                if (m_cecStatus == value) return;
                m_cecStatus = value;
                emit receiverStatusChanged();
            });
        }
    }
    if (m_querying || !m_onkyo) return;
    if (!var_InheritBool(m_aout, "qt-receiver-status")) {
        setReceiverStatus({});
        return;
    }
    m_querying = true;
    new OnkyoStatus::Probe(this, [this, generation = m_generation](const QString& status) {
        m_querying = false;
        if (generation == m_generation) setReceiverStatus(status);
    });
#endif
}
