#include <unistd.h>
#include <QRandomGenerator>
#include "controller.h"
#include "logger.h"
#include "parser.h"

Controller::Controller(const QString &configFile) : HOMEd(SERVICE_VERSION, configFile, true), m_deviceDataTimer(new QTimer(this)), m_propertiesTimer(new QTimer(this)), m_zigbee(nullptr), m_commands(QMetaEnum::fromType <Command> ()), m_networkStarted(false)
{
    bool panId = getConfig()->value("zigbee/panid").toString().isEmpty(), key = getConfig()->value("security/key").toString().isEmpty();
    QJsonObject backup;

    if (panId || key)
    {
        QFile file(getConfig()->fileName());
        bool check = false;

        if (file.open(QFile::ReadWrite | QFile::Unbuffered))
        {
            QByteArray data = file.readAll();

            if (panId)
            {
                QByteArray value;

                for (int i = 0; i < 2; i++)
                    value.append(static_cast <char> (QRandomGenerator::global()->generate()));

                data.replace("panid=", QString("panid=0x%1").arg(QString(value.toHex())).toUtf8());
            }

            if (key)
            {
                QByteArray value;

                for (int i = 0; i < 16; i++)
                    value.append(static_cast <char> (QRandomGenerator::global()->generate()));

                data.replace("key=", QString("key=0x%1").arg(QString(value.toHex())).toUtf8());
            }

            file.seek(0);

            if (file.write(data) == data.length())
                check = true;

            fsync(file.handle());
            file.close();
        }

        if (!check)
            logWarning << "Settings not stored, config file write error";

        return;
    }

    m_zigbee = new ZigBee(getConfig(), this);

    m_backup.setFileName(getConfig()->value("backup/file", "/opt/homed-zigbee/backup.json").toString());
    m_haPrefix = getConfig()->value("homeassistant/prefix", "homeassistant").toString();
    m_haStatus = getConfig()->value("homeassistant/status", "homeassistant/status").toString();
    m_haEnabled = getConfig()->value("homeassistant/enabled", false).toBool();
    m_haUpdate = getConfig()->value("homeassistant/update", false).toBool();

    if (m_backup.open(QFile::ReadOnly))
    {
        backup = QJsonDocument::fromJson(m_backup.readAll()).object();
        m_backup.close();
    }

    connect(m_deviceDataTimer, &QTimer::timeout, this, &Controller::updateDeviceData);
    connect(m_propertiesTimer, &QTimer::timeout, this, &Controller::updateProperties);

    connect(m_zigbee, &ZigBee::networkStarted, this, &Controller::networkStarted);
    connect(m_zigbee, &ZigBee::backupUpdated, this, &Controller::backupUpdated);
    connect(m_zigbee, &ZigBee::deviceEvent, this, &Controller::deviceEvent);
    connect(m_zigbee, &ZigBee::endpointUpdated, this, &Controller::endpointUpdated);

    m_deviceDataTimer->start(UPDATE_DEVICE_DATA_INTERVAL);
    m_propertiesTimer->setSingleShot(true);
    m_zigbee->init(backup);
}

void Controller::publishExposes(DeviceObject *device, bool remove)
{
    device->publishExposes(this, device->ieeeAddress().toHex(':'), device->ieeeAddress().toHex(), m_haPrefix, m_haEnabled, m_haUpdate, m_zigbee->devices()->names(), remove);

    if (remove)
        return;

    m_propertiesTimer->start(UPDATE_PROPERTIES_DELAY);
}

void Controller::serviceOnline(void)
{
    for (auto it = m_zigbee->devices()->begin(); it != m_zigbee->devices()->end(); it++)
    {
        if (it.value()->removed() || it.value()->logicalType() == LogicalType::Coordinator)
            continue;

        publishExposes(it.value().data());
    }

    if (m_haEnabled)
    {
        mqttPublishDiscovery("ZigBee", SERVICE_VERSION, m_haPrefix, true);
        mqttSubscribe(m_haStatus);
    }

    m_lastSeen.clear();
    updateDeviceData();

    m_zigbee->devices()->storeDatabase();
    mqttPublishService();
}

void Controller::quit(void)
{
    if (m_zigbee)
        delete m_zigbee;

    HOMEd::quit();
}

void Controller::mqttConnected(void)
{
    mqttSubscribe(mqttTopic("command/%1").arg(serviceTopic()));
    mqttSubscribe(mqttTopic("td/%1/#").arg(serviceTopic()));

    if (!m_networkStarted)
        return;

    serviceOnline();
}

void Controller::mqttReceived(const QByteArray &message, const QMqttTopicName &topic)
{
    QString subTopic = topic.name().replace(0, mqttTopic().length(), QString());
    QJsonObject json = QJsonDocument::fromJson(message).object();

    if (subTopic == QString("command/%1").arg(serviceTopic()))
    {
        Command command = static_cast <Command> (m_commands.keyToValue(json.value("action").toString().toUtf8().constData()));

        switch (command)
        {
            case Command::restartService:
                logWarning << "Restart request received...";
                mqttPublish(topic.name(), QJsonObject(), true);
                QCoreApplication::exit(EXIT_RESTART);
                break;

            case Command::setPermitJoin:
                m_zigbee->setPermitJoin(json.value("device").toString(), json.value("enabled").toBool());
                break;

            case Command::togglePermitJoin:
                m_zigbee->togglePermitJoin();
                break;

            case Command::interviewDevice:
                m_zigbee->interviewDevice(json.value("device").toString(), json.value("force").toBool());
                break;

            case Command::updateDevice:
                m_zigbee->updateDevice(json.value("device").toString(), mqttSafe(json.value("name").toString()), json.value("note").toString(), json.value("active").toBool(true), json.value("discovery").toBool(), json.value("cloud").toBool());
                break;

            case Command::removeDevice:
                m_zigbee->removeDevice(json.value("device").toString(), json.value("blacklist").toBool(), json.value("force").toBool());
                break;

            case Command::unblockDevice:
                m_zigbee->unblockDevice(json.value("device").toString());
                break;

            case Command::setupDevice:
                m_zigbee->setupDevice(json.value("device").toString(), json.value("reportings").toBool());
                break;

            case Command::setupReporting:
                m_zigbee->setupReporting(json.value("device").toString(), static_cast <quint8> (json.value("endpointId").toInt()), json.value("reporting").toString(), static_cast <quint16> (json.value("minInterval").toInt()), static_cast <quint16> (json.value("maxInterval").toInt()), static_cast <quint16> (json.value("valueChange").toInt()));
                break;

            case Command::bindDevice:
            case Command::unbindDevice:
                m_zigbee->bindingControl(json.value("device").toString(), static_cast <quint8> (json.value("endpointId").toInt()), static_cast <quint16> (json.value("clusterId").toInt()), json.value(json.contains("groupId") ? "groupId" : "dstDevice").toVariant(), static_cast <quint8> (json.value("dstEndpointId").toInt()), command == Command::unbindDevice);
                break;

            case Command::addGroup:
            case Command::removeGroup:
                m_zigbee->groupControl(json.value("device").toString(), static_cast <quint8> (json.value("endpointId").toInt()), static_cast <quint16> (json.value("groupId").toInt()), command == Command::removeGroup);
                break;

            case Command::removeAllGroups:
                m_zigbee->removeAllGroups(json.value("device").toString(), static_cast <quint8> (json.value("endpointId").toInt()));
                break;

            case Command::otaRefresh:
                m_zigbee->otaControl(json.value("device").toString(), true, false);
                break;

            case Command::otaUpgrade:
                m_zigbee->otaControl(json.value("device").toString(), false, true);
                break;

            case Command::getProperties:
                m_zigbee->getProperties(json.value("device").toString());
                break;

            case Command::clusterRequest:
            case Command::globalRequest:
                m_zigbee->clusterRequest(json.value("device").toString(), static_cast <quint8> (json.value("endpointId").toInt()), static_cast <quint16> (json.value("clusterId").toInt()), static_cast <quint16> (json.value("manufacturerCode").toInt()), static_cast <quint8> (json.value("commandId").toInt()), QByteArray::fromHex(json.value("payload").toString().toUtf8()), command == Command::globalRequest);
                break;

            case Command::touchLinkScan:
                m_zigbee->touchLinkRequest();
                break;

            case Command::touchLinkReset:
                m_zigbee->touchLinkRequest(QByteArray::fromHex(json.value("ieeeAddress").toString().toUtf8()), static_cast <quint8> (json.value("channel").toInt()), true);
                break;
        }
    }
    else if (subTopic.startsWith(QString("td/%1/").arg(serviceTopic())))
    {
        QList <QString> list = subTopic.remove(QString("td/%1/").arg(serviceTopic())).split('/');

        if (list.value(0) != "group")
        {
            for (auto it = json.begin(); it != json.end(); it++)
            {
                if (!it.value().toVariant().isValid())
                    continue;

                m_zigbee->deviceAction(list.value(0), static_cast <quint8> (list.value(1).toInt()), it.key(), it.value().toVariant());
            }
        }
        else
        {
            for (auto it = json.begin(); it != json.end(); it++)
            {
                if (!it.value().toVariant().isValid())
                    continue;

                m_zigbee->groupAction(static_cast <quint16> (list.value(1).toInt()), it.key(), it.value().toVariant());
            }
        }
    }
    else if (topic.name() == m_haStatus)
    {
        if (message != "online")
            return;

        m_propertiesTimer->start(UPDATE_PROPERTIES_DELAY);
    }
}

void Controller::updateDeviceData(void)
{
    qint64 now = QDateTime::currentSecsSinceEpoch();
    QJsonObject json;

    for (auto it = m_zigbee->devices()->begin(); it != m_zigbee->devices()->end(); it++)
    {
        const Device &device = it.value();
        Availability check = device->availability();
        qint64 timeout = device->options().value("availability").toInt();

        if (device->removed() || device->logicalType() == LogicalType::Coordinator)
            continue;

        if (!timeout)
            timeout = device->batteryPowered() ? 86400 : 600;

        device->setAvailability(device->active() && now - device->lastSeen() <= timeout ? Availability::Online : Availability::Offline);

        if (device->availability() == check && m_lastSeen.value(device->ieeeAddress()) == device->lastSeen())
            continue;

        json = {{"lastSeen", device->lastSeen()}, {"status", device->availability() == Availability::Online ? "online" : "offline"}};

        if (device->ota().running())
            json.insert("otaProgress", round(device->ota().progress()));

        mqttPublish(mqttTopic("device/%1/%2").arg(serviceTopic(), m_zigbee->devices()->names() ? device->name() : device->ieeeAddress().toHex(':')), json, true);
        m_lastSeen.insert(device->ieeeAddress(), device->lastSeen());
    }
}

void Controller::updateProperties(void)
{
    for (auto it = m_zigbee->devices()->begin(); it != m_zigbee->devices()->end(); it++)
    {
        const Device &device = it.value();

        if (!device->active())
            continue;

        for (auto it = device->endpoints().begin(); it != device->endpoints().end(); it++)
        {
            if (it.value()->properties().isEmpty())
                continue;

            endpointUpdated(device.data(), it.key());
        }
    }
}

void Controller::networkStarted(void)
{
    m_networkStarted = true;
    serviceOnline();
}

void Controller::backupUpdated(const QJsonObject &backup)
{
    if (writeFile(m_backup, QJsonDocument(backup).toJson(QJsonDocument::Compact)))
        return;

    logWarning << "Backup not stored";
}

void Controller::deviceEvent(DeviceObject *device, ZigBee::Event event, const QJsonObject &json)
{
    QMap <QString, QVariant> map = {{"device", device->name()}, {"event", m_zigbee->eventName(event)}};
    bool check = true, remove = false;

    map.insert(json.toVariantMap());

    switch (event)
    {
        case ZigBee::Event::deviceLeft:
        case ZigBee::Event::deviceRemoved:
        case ZigBee::Event::deviceAboutToRename:
            mqttPublish(mqttTopic("device/%1/%2").arg(serviceTopic(), m_zigbee->devices()->names() ? device->name() : device->ieeeAddress().toHex(':')), QJsonObject(), true);
            remove = true;
            break;

        case ZigBee::Event::deviceUpdated:
            mqttPublish(mqttTopic("device/%1/%2").arg(serviceTopic(), m_zigbee->devices()->names() ? device->name() : device->ieeeAddress().toHex(':')), {{"lastSeen", device->lastSeen()}, {"status", device->availability() == Availability::Online ? "online" : "offline"}}, true);
            break;

        case ZigBee::Event::interviewFinished:
        case ZigBee::Event::interviewError:
            break;

        default:
            check = false;
            break;
    }

    if (check)
        publishExposes(device, remove);

    mqttPublish(mqttTopic("event/%1").arg(serviceTopic()), QJsonObject::fromVariantMap(map));
}

void Controller::endpointUpdated(DeviceObject *device, quint8 endpointId, bool common)
{
    QMap <QString, QVariant> endpointMap, deviceMap = {{"linkQuality", device->linkQuality()}};
    QList <QString> list = {"action", "event", "scene"};
    bool retain = device->options().value("retain").toBool();

    if (!m_zigbee->devices()->debounce())
        deviceMap.insert("messageCount", device->messageCount());

    for (auto it = device->endpoints().begin(); it != device->endpoints().end(); it++)
    {
        for (int i = 0; i < it.value()->properties().count(); i++)
        {
            const Property &property = it.value()->properties().at(i);
            QMap <QString, QVariant> &map = property->multiple() ? endpointMap : deviceMap;

            if (!property->value().isValid() || (property->multiple() && it.value()->id() != endpointId))
                continue;

            if (property->value().type() != QVariant::Map)
            {
                map.insert(property->name(), Parser::fixPrecision(property->value()));

                if (!list.contains(property->name().split('_').value(0)))
                    continue;

                property->clearValue();
            }
            else
            {
                QMap <QString, QVariant> data = property->value().toMap();

                for (auto it = data.begin(); it != data.end(); NULL)
                {
                    map.insert(it.key(), Parser::fixPrecision(it.value()));

                    if (list.contains(it.key().split('_').value(0)))
                    {
                        it = data.erase(it);
                        continue;
                    }

                    it++;
                }

                property->setValue(data);
            }
        }

        it.value()->setUpdated(false);
    }

    if (!endpointMap.isEmpty())
        mqttPublish(mqttTopic("fd/%1/%2/%3").arg(serviceTopic(), m_zigbee->devices()->names() ? device->name() : device->ieeeAddress().toHex(':')).arg(endpointId), QJsonObject::fromVariantMap(endpointMap), retain);

    if (!common)
        return;

    mqttPublish(mqttTopic("fd/%1/%2").arg(serviceTopic(), m_zigbee->devices()->names() ? device->name() : device->ieeeAddress().toHex(':')), QJsonObject::fromVariantMap(deviceMap), retain);
}
