/*****************************************************************************
 * Copyright (C) 2021 the VideoLAN team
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

#include "color_scheme_model.hpp"

#include "qt.hpp"
#include <QGuiApplication>
#include <QPalette>
#if defined(Q_OS_LINUX) && defined(QT_DBUS_LIB)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusVariant>

static const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
static const QString portalPath = QStringLiteral("/org/freedesktop/portal/desktop");
static const QString portalSettings = QStringLiteral("org.freedesktop.portal.Settings");
#elif defined(Q_OS_WIN)
#include <QStyleHints>
#endif

ColorSchemeModel::ColorSchemeModel(QObject* parent)
    : QAbstractListModel(parent)
    , m_list {{qtr("System"), ColorScheme::System}, {qtr("Day"), ColorScheme::Day}, {qtr("Night"), ColorScheme::Night}}
    , m_currentIndex {0}
{
#if defined(Q_OS_LINUX) && defined(QT_DBUS_LIB)
    QDBusConnection::sessionBus().connect(portal, portalPath, portalSettings,
        QStringLiteral("SettingChanged"), QStringList{QStringLiteral("org.freedesktop.appearance"),
        QStringLiteral("color-scheme")}, QString(), this, SLOT(refreshDesktopScheme()));
    refreshDesktopScheme();
#elif defined(Q_OS_WIN)
    // Qt reports the Windows light or dark app setting and each change of it.
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
            this, &ColorSchemeModel::refreshDesktopScheme);
    refreshDesktopScheme();
#endif
}

void ColorSchemeModel::refreshDesktopScheme()
{
#if defined(Q_OS_LINUX) && defined(QT_DBUS_LIB)
    // An app-specific palette can disagree with the desktop (especially in
    // an empty profile). Leave System selected and only update its appearance.
    auto message = QDBusMessage::createMethodCall(portal, portalPath, portalSettings,
                                                   QStringLiteral("ReadOne"));
    message << QStringLiteral("org.freedesktop.appearance") << QStringLiteral("color-scheme");
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(message, 2500), this);
    const unsigned request = ++m_appearanceRequest;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, request] {
        watcher->deleteLater();
        if (request != m_appearanceRequest)
            return;
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        const unsigned preference = reply.isError() ? 0 : reply.value().variant().toUInt();
        const auto scheme = preference == 1 ? Night : preference == 2 ? Day : System;
        qDebug() << "Desktop appearance preference" << preference;
        if (scheme != m_desktopScheme) {
            m_desktopScheme = scheme;
            emit desktopSchemeChanged();
        }
    });
#elif defined(Q_OS_WIN)
    const auto reported = QGuiApplication::styleHints()->colorScheme();
    const auto scheme = reported == Qt::ColorScheme::Dark ? Night
                      : reported == Qt::ColorScheme::Light ? Day : System;
    if (scheme != m_desktopScheme) {
        m_desktopScheme = scheme;
        emit desktopSchemeChanged();
    }
#endif
}

int ColorSchemeModel::rowCount(const QModelIndex &) const
{
    return m_list.count();
}

Qt::ItemFlags ColorSchemeModel::flags (const QModelIndex &index) const
{
    Qt::ItemFlags defaultFlags = QAbstractListModel::flags(index);
    if (index.isValid())
        return defaultFlags | Qt::ItemIsUserCheckable;
    return defaultFlags;
}

QVariant ColorSchemeModel::data(const QModelIndex &index, const int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return QVariant {};

    if (role == Qt::CheckStateRole)
        return m_currentIndex == index.row() ? Qt::Checked : Qt::Unchecked;

    if (role == Qt::DisplayRole)
        return m_list[index.row()].text;

    return QVariant {};
}

bool ColorSchemeModel::setData(const QModelIndex &index,
                               const QVariant &value, const int role)
{
    if (role == Qt::CheckStateRole
            && checkIndex(index, CheckIndexOption::IndexIsValid)
            && index.row() != m_currentIndex
            && value.typeId() == QMetaType::Bool
            && value.toBool())
    {
        setCurrentIndex(index.row());
        return true;
    }

    return false;
}

int ColorSchemeModel::currentIndex() const
{
    return m_currentIndex;
}

void ColorSchemeModel::setCurrentIndex(const int newIndex)
{
    if (m_currentIndex == newIndex)
        return;

    const auto oldIndex = this->index(m_currentIndex);
    m_currentIndex = newIndex;
    if (m_currentIndex < 0 || m_currentIndex >= m_list.size())
        m_currentIndex = 0;

    emit dataChanged(index(m_currentIndex), index(m_currentIndex), {Qt::CheckStateRole});
    emit dataChanged(oldIndex, oldIndex, {Qt::CheckStateRole});
    emit currentChanged();
}

QString ColorSchemeModel::currentText() const
{
    return m_list[m_currentIndex].text;
}

QVector<ColorSchemeModel::Item> ColorSchemeModel::getSchemes() const
{
    return m_list;
}

ColorSchemeModel::ColorScheme ColorSchemeModel::currentScheme() const
{
    return m_list[m_currentIndex].scheme;
}

bool ColorSchemeModel::usesLightColors() const
{
    const auto scheme = currentScheme() == System ? desktopScheme() : currentScheme();
    if (scheme != System)
        return scheme == Day;
    // Match the Qt theme provider when the desktop has no preference.
    const QPalette palette = QGuiApplication::palette();
    return palette.color(QPalette::Normal, QPalette::Base).lightness() >=
           palette.color(QPalette::Normal, QPalette::Text).lightness();
}

void ColorSchemeModel::indexChanged(const int i)
{
    emit dataChanged(index(i), index(i));
    if (i == m_currentIndex)
        emit currentChanged();
}
