/*****************************************************************************
 * Copyright (C) 2024 VLC authors and VideoLAN
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include "renderer_manager.hpp"

#include <QApplication>
#include <QTimer>
#include <QVector>
#include <QHash>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QSet>
#include <QMap>
#include <QRegularExpression>
#include <algorithm>

#include <vlc_common.h>
#include <vlc_renderer_discovery.h>
#include <vlc_player.h>
#include <vlc_cxx_helpers.hpp>

static void player_renderer_changed(vlc_player_t *, vlc_renderer_item_t *new_item, void *data);

using RendererItemPtr = ::vlc::vlc_shared_data_ptr<vlc_renderer_item_t, &vlc_renderer_item_hold, &vlc_renderer_item_release>;
using vlc_player_locker = vlc_locker<vlc_player_t, vlc_player_Lock, vlc_player_Unlock>;

struct ItemEntry
{
    ItemEntry(const RendererItemPtr& renderItem, bool current = true)
        : renderItem(renderItem)
        , currentScan(current)
    {}

    ItemEntry(){}

    RendererItemPtr renderItem;
    /**
     * we scan for 20 seconds, when the scan ends render discoverer are destroyed but
     * items are kept in the model, at this moment the items are marked as "old", if
     * a new scan starts and finish without finding them again, then they will be removed
     * from the model
     */
    bool currentScan = true;
    quint64 pendingRemoval = 0;
};

class RendererManagerPrivate
{
public:
    RendererManagerPrivate(RendererManager* pub, qt_intf_t* const intf, vlc_player_t* const player)
        : p_intf(intf)
        , m_player(player)
        , m_discoveryEnabled(var_InheritBool(intf, "qt-discover-cast-devices"))
        , q_ptr(pub)
    {
        assert(m_player);
        QObject::connect( &m_stop_scan_timer, &QTimer::timeout, q_ptr, [this](){ timerCountdown(); });

        static struct vlc_player_cbs cbs = {};
        cbs.on_renderer_changed = &player_renderer_changed;
        {
            vlc_player_locker lock{ m_player };
            m_playerListener = vlc_player_AddListener(m_player, &cbs, this);
        }
    }

    ~RendererManagerPrivate()
    {
        if (m_playerListener)
        {
            vlc_player_locker lock{ m_player };
            vlc_player_RemoveListener(m_player, m_playerListener);
        }
    }

    void timerCountdown()
    {
        Q_Q(RendererManager);
        if( m_stop_scan_timer.isActive() && m_scan_remain > 0 )
        {
            m_scan_remain--;
            emit q->scanRemainChanged();
        }
        else
        {
            q->StopScan();
        }
    }

    void setStatus(RendererManager::RendererStatus status)
    {
        Q_Q(RendererManager);
        if (status == m_status)
            return;
        m_status = status;
        emit q->statusChanged();
    }


    void onRendererAdded(const RendererItemPtr& renderItem) {
        Q_Q(RendererManager);
        if (!m_discoveryEnabled)
            return;
        QString key = getItemKey(renderItem);
        if( !m_items.contains( key ) )
        {
            emit q->beginInsertRows({}, m_itemsIndex.size(), m_itemsIndex.size());
            m_items.emplace( key, renderItem );
            m_itemsIndex.push_back(key);
            emit q->endInsertRows();
        }
        else
        {
            /* mark the item as seen during this scan */
            ItemEntry& entry = m_items[key];
            entry.currentScan = true;
            entry.pendingRemoval = 0;
        }
    }

    void onRendererRemoved(const RendererItemPtr& renderItem) {
        Q_Q(RendererManager);

        const QString key = getItemKey(renderItem);
        if (m_status != RendererManager::RUNNING || !m_items.contains(key) || isSelected(key))
            return;

        // A DNS refresh can withdraw and re-announce a service with a new
        // renderer object. Keep the menu stable during that brief interval.
        const auto serial = ++removalSerial;
        m_items[key].pendingRemoval = serial;
        QTimer::singleShot(1200, q, [this, q, key, serial]() {
            if (m_status != RendererManager::RUNNING || isSelected(key)
                || m_items.value(key).pendingRemoval != serial)
                return;
            const int row = m_itemsIndex.indexOf(key);
            q->beginRemoveRows({}, row, row);
            m_items.remove(key);
            m_itemsIndex.remove(row);
            q->endRemoveRows();
        });
    }

    bool isSelected(const QString& key) const
    {
        return m_selectedItem && getItemKey(m_selectedItem) == key;
    }

    void onPlayerRendererChanged(const RendererItemPtr& renderItem)
    {
        Q_Q(RendererManager);

        if ((!m_selectedItem && !renderItem) || (renderItem && isSelected(getItemKey(renderItem))))
            return;

        if (m_selectedItem)
        {
            int oldIndexRow = getItemRow(m_selectedItem);
            m_selectedItem.reset();
            if (oldIndexRow >= 0)
            {
                if (!m_discoveryEnabled)
                {
                    emit q->beginRemoveRows({}, oldIndexRow, oldIndexRow);
                    m_items.remove(m_itemsIndex.takeAt(oldIndexRow));
                    emit q->endRemoveRows();
                }
                else
                {
                    auto oldIndex = q->index(oldIndexRow);
                    emit q->dataChanged(oldIndex, oldIndex, { Qt::CheckStateRole, RendererManager::SELECTED });
                }
            }
        }

        if (renderItem)
        {
            m_selectedItem = renderItem;

            int newIndexRow= getItemRow(m_selectedItem);
            if (newIndexRow >= 0)
            {
                auto newIndex = q->index(newIndexRow);
                emit q->dataChanged(newIndex, newIndex, { Qt::CheckStateRole, RendererManager::SELECTED });
            }
            else
            {
                QString key = getItemKey(m_selectedItem);
                emit q->beginInsertRows({}, m_itemsIndex.size(), m_itemsIndex.size());
                //renderer is not part of the current scan, mark it like it
                m_items.emplace( key, renderItem, false );
                m_itemsIndex.push_back(key);
                emit q->endInsertRows();
            }
        }
        emit q->useRendererChanged();
    }

    QString getItemKey(const RendererItemPtr& item) const
    {
        const char* type = vlc_renderer_item_type(item.get());
        const char* sout = vlc_renderer_item_sout(item.get());
        return QString("%1-%2").arg(type).arg(sout);
    }

    int getItemRow(const RendererItemPtr& item) const
    {
        QString newKey = getItemKey(item);
        return m_itemsIndex.indexOf(newKey);
    }

    qt_intf_t* const p_intf;
    vlc_player_t* const m_player;
    bool m_discoveryEnabled;

    vlc_player_listener_id* m_playerListener = nullptr;

    RendererManager::RendererStatus m_status = RendererManager::IDLE;

    std::vector<vlc_renderer_discovery_t*> m_rds;


    //the elements of the model (in model order), the string is the key of m_items
    QVector<QString> m_itemsIndex;

    QHash<QString, ItemEntry> m_items;

    //renderer currently used by the player
    RendererItemPtr m_selectedItem;

    //model automatically stops scanning after a while
    QTimer m_stop_scan_timer;
    QElapsedTimer scanStart;
    QTimer settleTimer;
    //remaining time in seconds
    unsigned m_scan_remain = 0;
    quint64 removalSerial = 0;

    RendererManager* q_ptr;
    Q_DECLARE_PUBLIC(RendererManager);
};

void RendererManager::disableRenderer()
{
    Q_D(RendererManager);
    if (!d->m_selectedItem)
        return;

    {
        vlc_player_locker lock{ d->m_player };
        //vlc_player synchronously report the renderer change
        vlc_player_SetRenderer( d->m_player, nullptr );
    }
}

static QString routeLabel(const vlc_renderer_item_t *item)
{
    const auto type = QByteArray(vlc_renderer_item_type(item));
    QString protocol;
    int flags = vlc_renderer_item_flags(item);
    if (type == "chromecast")
        protocol = QStringLiteral("Google Cast");
    else if (type == "airplay2") {
        protocol = QStringLiteral("AirPlay 2");
        // The native sender only streams audio, even to a TV.
        flags &= VLC_RENDERER_CAN_AUDIO;
    } else if (type == "airplay-video") {
        protocol = QStringLiteral("AirPlay 2");
    } else if (type == "stream_out_dlna")
        protocol = QStringLiteral("DLNA");

    QString capability;
    if (flags & VLC_RENDERER_CAN_VIDEO)
        capability = flags & VLC_RENDERER_CAN_AUDIO ? RendererManager::tr("Video + Audio")
                                                     : RendererManager::tr("Video Only");
    else if (flags & VLC_RENDERER_CAN_AUDIO)
        capability = RendererManager::tr("Audio Only");
    else
        capability = RendererManager::tr("Capabilities unknown");
    return protocol.isEmpty() ? capability : protocol + QLatin1Char(' ') + capability;
}

static QString receiverName(const vlc_renderer_item_t *item)
{
    QString name = QString::fromUtf8(vlc_renderer_item_name(item)).simplified();
    const QByteArray type(vlc_renderer_item_type(item));
    if (type != "chromecast" && type != "airplay2" && type != "airplay-video"
        && type != "stream_out_dlna")
        return name;
    if (type.startsWith("airplay"))
        name.remove(QRegularExpression(QStringLiteral("^AirPlay (?:2|Video) • ")));
    // DLNA TVs often put their kind in front: "[TV] Samsung ...", "[AV] ...".
    if (type == "stream_out_dlna")
        name.remove(QRegularExpression(QStringLiteral("^\\[[A-Za-z]{1,8}\\]\\s*")));

    // Prefer a manufacturer and model over a receiver's serial suffix, but
    // keep a user-assigned room name instead of a generic model in brackets.
    const int suffix = name.lastIndexOf(QStringLiteral(" ("));
    if (suffix > 0 && name.endsWith(')')) {
        QString model = name.mid(suffix + 2, name.size() - suffix - 3);
        name.truncate(suffix);
        model.remove(QRegularExpression(QStringLiteral(" AV Receiver$"), QRegularExpression::CaseInsensitiveOption));
        if (model.startsWith(name.section(' ', 0, 0) + ' ', Qt::CaseInsensitive)
            && model.contains(QRegularExpression(QStringLiteral("[0-9]"))))
            name = model;
    }
    // Discovery replaces the inch symbol with an underscore on some TVs.
    name.remove(QRegularExpression(QStringLiteral(" [0-9]{2,3}[_″](?= )")));
    name.remove(QRegularExpression(QStringLiteral(" (?:OLED|QLED|LCD|LED)$")));
    return name;
}

static QString rendererLabel(const vlc_renderer_item_t *item)
{
    return receiverName(item) + QStringLiteral(" — ") + routeLabel(item);
}

QVariantList RendererManager::castDevices() const
{
    Q_D(const RendererManager);
    if (d->settleTimer.isActive() && !useRenderer())
        return {};

    struct Device {
        QString name;
        int priority = 99;
        QMap<QString, QVariantMap> routes;
    };
    QMap<QString, Device> devices;
    QHash<QString, QString> hosts, names;
    QHash<QString, QSet<QString>> ipv4ByName;
    QSet<QString> ipv6;
    for (const auto& key : d->m_itemsIndex) {
        const auto *item = d->m_items.constFind(key)->renderItem.get();
        // Only read the core-generated prefix, never fields in the friendly name.
        const QString sout = QString::fromUtf8(vlc_renderer_item_sout(item));
        const int begin = sout.indexOf(QStringLiteral("{ip="));
        const int end = sout.indexOf(QStringLiteral(",port="));
        auto host = begin > 0 && end > begin + 4 ? sout.mid(begin + 4, end - begin - 4) : key;
        if (host.startsWith('[') && host.endsWith(']'))
            host = host.mid(1, host.size() - 2);
        const auto name = receiverName(item);
        const QHostAddress address(host);
        bool isV4 = false;
        const auto v4 = address.toIPv4Address(&isV4);
        if (isV4) {
            host = QHostAddress(v4).toString();
            ipv4ByName[name.toCaseFolded()].insert(host);
        } else if (address.protocol() == QAbstractSocket::IPv6Protocol) {
            host = address.toString();
            ipv6.insert(host);
        }
        names.insert(key, name);
        hosts.insert(key, host);
    }
    // mDNS backends may expose opposite address families for one receiver.
    // Never coalesce two IPv4 receivers simply because their names match.
    QHash<QString, QSet<QString>> aliases;
    for (const auto& key : d->m_itemsIndex)
        if (ipv6.contains(hosts.value(key)))
            aliases[hosts.value(key)].unite(ipv4ByName.value(names.value(key).toCaseFolded()));

    for (const auto& key : d->m_itemsIndex) {
        const auto *item = d->m_items.constFind(key)->renderItem.get();
        const QByteArray type(vlc_renderer_item_type(item));
        const auto host = hosts.value(key);
        const auto matches = aliases.value(host);
        auto& device = devices[matches.size() == 1 ? *matches.cbegin() : host];
        const int priority = type == "chromecast" ? 0 : type == "airplay-video" ? 1
                           : type == "airplay2" ? 2 : 3;
        const auto name = names.value(key);
        if (priority < device.priority || (priority == device.priority && name < device.name)) {
            device.name = name;
            device.priority = priority;
        }
        const auto route = QString::number(priority) + QString::fromUtf8(type);
        const auto previous = device.routes.value(route);
        const int flags = vlc_renderer_item_flags(item);
        // Multiple discovery modules may see one endpoint. Preserve the
        // selected route, otherwise prefer the richer advertised capability.
        const auto score = flags * 2 + !ipv6.contains(host);
        if (!previous.isEmpty() && !d->isSelected(key)
            && (previous.value("selected").toBool() || previous.value("score").toInt() >= score))
            continue;
        device.routes[route] = {{"label", routeLabel(item)}, {"key", key},
                                {"selected", d->isSelected(key)}, {"score", score}};
    }
    QVariantList result;
    for (auto it = devices.cbegin(); it != devices.cend(); ++it) {
        QVariantList routes;
        for (const auto& route : it->routes)
            routes.append(route);
        result.append(QVariantMap{{"id", it.key()}, {"name", it->name}, {"routes", routes}});
    }
    std::stable_sort(result.begin(), result.end(), [](const QVariant& a, const QVariant& b) {
        return QString::localeAwareCompare(a.toMap().value("name").toString(),
                                           b.toMap().value("name").toString()) < 0;
    });
    return result;
}

void RendererManager::selectCastRoute(const QString& key)
{
    Q_D(RendererManager);
    const int row = d->m_itemsIndex.indexOf(key);
    if (row >= 0 && !d->isSelected(key))
        setData(index(row), true, Qt::CheckStateRole);
}

QVariant RendererManager::data(const QModelIndex &index, int role) const
{
    Q_D(const RendererManager);
    if (!index.isValid() || index.row() >= d->m_itemsIndex.size())
        return {};

    const ItemEntry& entry = d->m_items.value(d->m_itemsIndex[index.row()]);
    vlc_renderer_item_t* item = entry.renderItem.get();
    switch (role)
    {
    case Qt::DisplayRole:
        // QAction interprets ampersands in network-provided names as accelerators.
        return rendererLabel(item).replace(QLatin1Char('&'), QStringLiteral("&&"));
    case Qt::AccessibleTextRole:
        return rendererLabel(item);
    case NAME:
        return QString(vlc_renderer_item_name(item));
    case TYPE:
        return QString(vlc_renderer_item_type(item));
    case DEMUX_FILTER:
        return QString(vlc_renderer_item_demux_filter(item));
    case SOUT:
        return QString(vlc_renderer_item_sout(item));
    case ICON_URI:
    case Qt::DecorationRole:
    {
        const char* iconUri = vlc_renderer_item_icon_uri(item);
        if (!iconUri)
        {
            if (vlc_renderer_item_flags( item ) & VLC_RENDERER_CAN_VIDEO)
                return QString("qrc://menu/movie.svg");
            else
                return QString("qrc://menu/music.svg");
        }
        return QString(iconUri);
    }
    case FLAGS:
        return vlc_renderer_item_flags(entry.renderItem.get());
    case SELECTED:
        return d->isSelected(d->m_itemsIndex[index.row()]);
    case Qt::CheckStateRole:
        return d->isSelected(d->m_itemsIndex[index.row()]) ? Qt::Checked : Qt::Unchecked;
    }
    return {};
}

bool RendererManager::setData(const QModelIndex &index, const QVariant &value, int role)
{
    Q_D(RendererManager);
    if (!index.isValid() || index.row() >= d->m_itemsIndex.size())
        return false;

    QString sout = d->m_itemsIndex[index.row()];
    ItemEntry& entry = d->m_items[sout];
    switch (role)
    {
    case Qt::CheckStateRole:
    case SELECTED:
    {
        bool enableRenderer;

        if ( value.canConvert<bool>() )
            enableRenderer = value.toBool();
        else
            return false;

        {
            vlc_player_locker lock{ d->m_player };
            //vlc_player synchronously report the renderer change
            vlc_player_SetRenderer(
                d->m_player,
                enableRenderer ? entry.renderItem.get() : nullptr
            );
        }
        return true;
    }
    default:
        return false;
    }
}

QHash<int,QByteArray> RendererManager::roleNames() const
{
    return {
        { Qt::AccessibleTextRole, QByteArrayLiteral("displayLabel") },
        { NAME, QByteArrayLiteral("name") },
        { SELECTED, QByteArrayLiteral("selected") },
        { TYPE, QByteArrayLiteral("type") },
        { DEMUX_FILTER, QByteArrayLiteral("demuxFilter") },
        { SOUT, QByteArrayLiteral("sour") },
        { ICON_URI, QByteArrayLiteral("iconUri") },
        { FLAGS, QByteArrayLiteral("flags") },
    };
}

int RendererManager::rowCount(const QModelIndex&) const
{
    Q_D(const RendererManager);
    return d->m_itemsIndex.size();
}


static void renderer_event_item_added( vlc_renderer_discovery_t* p_rd, vlc_renderer_item_t *p_item )
{
    RendererManagerPrivate *self = reinterpret_cast<RendererManagerPrivate*>( p_rd->owner.sys );
    RendererItemPtr renderItem(p_item);
    QMetaObject::invokeMethod(self->q_func(), [self, renderItem = std::move(renderItem)](){
        self->onRendererAdded(renderItem);
    });
}

static void renderer_event_item_removed( vlc_renderer_discovery_t *p_rd,
                                 vlc_renderer_item_t *p_item )
{
    RendererManagerPrivate *self = reinterpret_cast<RendererManagerPrivate*>( p_rd->owner.sys );
    RendererItemPtr renderItem(p_item);
    QMetaObject::invokeMethod(self->q_func(), [self, renderItem = std::move(renderItem)](){
        self->onRendererRemoved(renderItem);
    });
}

static void player_renderer_changed(vlc_player_t *, vlc_renderer_item_t *new_item, void *data)
{
    RendererManagerPrivate *self = reinterpret_cast<RendererManagerPrivate*>( data);
    RendererItemPtr renderItem(new_item);
    QMetaObject::invokeMethod(self->q_func(), [self, renderItem = std::move(renderItem)](){
        self->onPlayerRendererChanged(renderItem);
    });
}

RendererManager::RendererManager( qt_intf_t *p_intf_, vlc_player_t* player )
    : d_ptr(new RendererManagerPrivate(this, p_intf_, player))
{
    Q_D(RendererManager);
    d->settleTimer.setSingleShot(true);
    d->settleTimer.setTimerType(Qt::PreciseTimer);
    connect(&d->settleTimer, &QTimer::timeout, this, &RendererManager::castDevicesChanged);
    const auto refresh = [this, d]() {
        if (!d->settleTimer.isActive() || useRenderer()) {
            emit castDevicesChanged();
            return;
        }
        // Let the first burst of announcements settle for 350 ms, with a
        // 1.6 second minimum and a hard 2.5 second limit from scan start.
        const auto elapsed = d->scanStart.elapsed();
        d->settleTimer.start(int(std::max<qint64>(0, std::min<qint64>(2500 - elapsed,
                                    std::max<qint64>(1600 - elapsed, 350)))));
    };
    connect(this, &RendererManager::rowsInserted, this, refresh);
    connect(this, &RendererManager::rowsRemoved, this, refresh);
    connect(this, &RendererManager::dataChanged, this, &RendererManager::castDevicesChanged);
}

RendererManager::~RendererManager()
{
    StopScan();
}

int RendererManager::getScanRemain() const
{
    Q_D(const RendererManager);
    return d->m_scan_remain;
}

RendererManager::RendererStatus RendererManager::getStatus() const
{
    Q_D(const RendererManager);
    return d->m_status;
}

bool RendererManager::useRenderer() const
{
    Q_D(const RendererManager);
    return d->m_selectedItem.get() != nullptr;
}

bool RendererManager::discoveryEnabled() const
{
    Q_D(const RendererManager);
    return d->m_discoveryEnabled;
}

void RendererManager::setDiscoveryEnabled(bool enabled)
{
    Q_D(RendererManager);
    if (d->m_discoveryEnabled == enabled)
        return;
    d->m_discoveryEnabled = enabled;
    if (!enabled)
        StopScan();
    emit discoveryEnabledChanged();
}

void RendererManager::StartScan()
{
    Q_D(RendererManager);
    if( !d->m_discoveryEnabled || d->m_stop_scan_timer.isActive() )
        return;

    /* SD subnodes */
    char **ppsz_longnames;
    char **ppsz_names;
    if( vlc_rd_get_names( d->p_intf, &ppsz_names, &ppsz_longnames ) != VLC_SUCCESS )
    {
        d->setStatus( RendererManager::RendererStatus::FAILED );
        return;
    }

    struct vlc_renderer_discovery_owner owner =
    {
        d,
        renderer_event_item_added,
        renderer_event_item_removed,
    };

    if (d->m_itemsIndex.isEmpty()) {
        d->scanStart.start();
        d->settleTimer.start(1600);
    }
    char **ppsz_name = ppsz_names, **ppsz_longname = ppsz_longnames;
    for( ; *ppsz_name; ppsz_name++, ppsz_longname++ )
    {
        msg_Dbg( d->p_intf, "starting renderer discovery service %s", *ppsz_longname );
        vlc_renderer_discovery_t* p_rd = vlc_rd_new( VLC_OBJECT(d->p_intf), *ppsz_name, &owner );
        if( p_rd != NULL )
            d->m_rds.push_back( p_rd );
        free( *ppsz_name );
        free( *ppsz_longname );
    }
    free( ppsz_names );
    free( ppsz_longnames );

    d->m_scan_remain = 20;
    d->m_stop_scan_timer.setInterval( 1000 );
    d->m_stop_scan_timer.start();
    d->setStatus( RendererManager::RendererStatus::RUNNING );
    emit scanRemainChanged();
}

void RendererManager::StopScan()
{
    Q_D(RendererManager);
    d->m_stop_scan_timer.stop();
    if (d->m_scan_remain != 0)
    {
        d->m_scan_remain = 0;
        emit scanRemainChanged();
    }

    for ( vlc_renderer_discovery_t* p_rd : d->m_rds )
        vlc_rd_release( p_rd );
    d->m_rds.clear();

    /* Cleanup of outdated items, and notify removal */
    for (int i = d->m_itemsIndex.size() - 1; i >= 0; --i)
    {
        QString key = d->m_itemsIndex[i];
        ItemEntry& entry = d->m_items[key];
        if( (!d->m_discoveryEnabled || !entry.currentScan) && !d->isSelected(key) )
        {
            //remove items from previous scans
            emit beginRemoveRows({}, i, i);
            d->m_items.remove(key);
            d->m_itemsIndex.remove(i);
            emit endRemoveRows();
        }
        else
        {
            /* don't keep if not updated by next detect */
            entry.currentScan = false;
            entry.pendingRemoval = 0;
        }
    }
    if (d->settleTimer.isActive()) {
        d->settleTimer.stop();
        emit castDevicesChanged();
    }
    d->setStatus( RendererManager::RendererStatus::IDLE );
}
