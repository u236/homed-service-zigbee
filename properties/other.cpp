#include <QtEndian>
#include "other.h"

void PropertiesByun::Sensor::parseAttribute(quint16 clusterId, quint16 attributeId, const QByteArray &data)
{
    qint16 value = 0;

    if (clusterId == CLUSTER_IAS_ZONE || attributeId != 0x0000 || static_cast <size_t> (data.length()) > sizeof(value))
        return;

    memcpy(&value, data.constData(), data.length());

    if (qFromLittleEndian(value))
        return;

    m_value = false;
}

void PropertiesByun::Sensor::parseCommand(quint16 clusterId, quint8 commandId, const QByteArray &payload)
{
    quint16 value = 0;

    if (clusterId != CLUSTER_IAS_ZONE || commandId != 0x00)
        return;

    memcpy(&value, payload.constData(), sizeof(value));

    if (qFromLittleEndian(value) != 0x0021)
        return;

    m_value = true;
}

void PropertiesIKEA::Occupancy::parseCommand(quint16, quint8 commandId, const QByteArray &payload)
{
    quint16 value = 0;

    if (commandId != 0x42)
        return;

    memcpy(&value, payload.constData(), sizeof(value));
    m_timeout = qFromLittleEndian(value) / 10;
    m_value = true;
}

void PropertiesIKEA::Occupancy::resetValue(void)
{
    m_value = false;
}

void PropertiesIKEA::StatusAction::parseCommand(quint16, quint8 commandId, const QByteArray &)
{
    if (meta("time").toLongLong() + 1000 > QDateTime::currentMSecsSinceEpoch())
        return;

    switch (commandId)
    {
        case 0x00: m_value = "off"; break;
        case 0x01: m_value = "on"; break;
    }
}

void PropertiesIKEA::ArrowAction::parseCommand(quint16, quint8 commandId, const QByteArray &payload)
{
    switch (commandId)
    {
        case 0x07:

            if (payload.at(0) == 2)
                return;

            m_value = payload.at(0) ? "leftClick" : "rightClick";
            break;

        case 0x08:
            setMeta("arrow", payload.at(0) ? "left" : "right");
            m_value = meta("arrow").toString().append("Hold");
            break;

        case 0x09:

            setMeta("time", QDateTime::currentMSecsSinceEpoch());

            if (meta("arrow").isValid())
                return;

            m_value = meta("arrow").toString().append("Release");
            clearMeta("arrow");
            break;
    }
}

void PropertiesSonoff::Alarm::parseCommand(quint16, quint8 commandId, const QByteArray &payload)
{
    if (commandId != 0x0F || payload.length() < 2 || payload.at(0) != 0x04)
        return;

    m_value = payload.at(1) ? true : false;
}

void PropertiesSonoff::Thermostat::parseAttribute(quint16, quint16 attributeId, const QByteArray &data)
{
    QMap <QString, QVariant> map = m_value.toMap();

    switch (attributeId)
    {
        case 0x601E:

            if (data.length() < 11 || !data.at(3) || data.at(6) != 0x01)
            {
                map.insert("sensorType", "internal");
                break;
            }

            map.insert("sensorType", enumValue("sensorType", static_cast <quint8> (data.at(8))));
            map.insert("externalTemperature", qFromLittleEndian <qint16> (data.constData() + 9) / 100.0);
            break;

        case 0x601F:

            if (data.length() < 8)
                break;

            map.insert("hysteresisLow", qFromLittleEndian <qint16> (data.constData() + 3) / 100.0);
            map.insert("hysteresisHigh", qFromLittleEndian <qint16> (data.constData() + 6) / 100.0);
            break;

        case 0x6031:
        {
            qint16 value = qFromLittleEndian <qint16> (data.constData());

            if (value > -27314)
                map.insert("floorTemperature", value / 100.0);
            else
                map.remove("floorTemperature");

            break;
        }
    }

    m_value = map.isEmpty() ? QVariant() : map;
}

void PropertiesSonoff::Thermostat::parseCommand(quint16, quint8 commandId, const QByteArray &payload)
{
    QMap <QString, QVariant> map = m_value.toMap();
    QList <QString> typeList = {"sunday", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday"};
    QString type;

    if (commandId != 0x13 || payload.length() < 6 || payload.at(0) != 0x01 || payload.at(1) || payload.at(5) != 0x01 || payload.length() < payload.at(3) * 4 + 6)
        return;

    for (int i = 0; i < typeList.count(); i++)
    {
        if (payload.at(4) & (1 << i))
        {
            type = typeList.at(i);
            break;
        }
    }

    setMeta(QString("%1Program").arg(type), true);

    for (int i = 0; i < payload.at(3); i++)
    {
        QString key = QString("%1P%2").arg(type).arg(i + 1);
        quint16 time = qFromLittleEndian <quint16> (payload.constData() + i * 4 + 6);
        map.insert(QString("%1Hour").arg(key), static_cast <quint8> (time / 60));
        map.insert(QString("%1Minute").arg(key), static_cast <quint8> (time % 60));
        map.insert(QString("%1Temperature").arg(key), (qFromLittleEndian <quint16> (payload.constData() + i * 4 + 8)) / 100.0);
    }

    m_value = map.isEmpty() ? QVariant() : map;
}

void PropertiesSonoff::Threshold::parseAttribute(quint16, quint16 attributeId, const QByteArray &data)
{
    QMap <QString, QVariant> map = m_value.toMap();
    QList <QString> typeList = {"current", "voltage", "power"};
    int offset = 5;

    if (attributeId != m_attributes.at(0) || data.length() < offset || data.at(0) != 0x04)
        return;

    for (int i = 0; i < 6; i++)
    {
        QString type = typeList.at(i / 2);
        bool check = data.at(i / 2 + 2) & (i % 2 ? 0x02 : 0x01);

        if (i % 4)
            map.insert(QString("%1Protection%2").arg(type, i % 2 ? "Low" : "High"), check);

        if (!check || data.length() < offset + 4)
            continue;

        map.insert(QString("%1%2").arg(type, i % 2 ? "Low" : "High"), qFromLittleEndian <quint32> (data.constData() + offset) / 1000.0);
        offset += 4;
    }

    m_value = map.isEmpty() ? QVariant() : map;
}

void PropertiesYandex::Settings::parseAttribute(quint16, quint16 attributeId, const QByteArray &data)
{
    QMap <QString, QVariant> map = m_value.toMap();

    switch (attributeId)
    {
        case 0x0001: map.insert("switchMode", enumValue("switchMode", static_cast <quint8> (data.at(0)))); break;
        case 0x0002: map.insert("switchType", enumValue("switchType", static_cast <quint8> (data.at(0)))); break;
        case 0x0003: map.insert("powerMode", enumValue("powerMode", static_cast <quint8> (data.at(0)), "full")); break;
        case 0x0005: map.insert("indicator", data.at(0) ? false : true); break;
        case 0x0007: map.insert("interlock", data.at(0) ? true : false); break;
    }

    m_value = map.isEmpty() ? QVariant() : map;
}

void PropertiesCustom::Command::parseCommand(quint16, quint8 commandId, const QByteArray &)
{
    m_value = enumValue(m_name, commandId);
}

void PropertiesCustom::Attribute::parseAttribute(quint16, quint16 attributeId, const QByteArray &data)
{
    QList <QString> types = {"bool", "value", "enum", "time", "string"};
    QByteArray buffer = data;
    QVariant value;

    if (attributeId != m_attributes.at(0))
        return;

    if (buffer.length() < 8)
        buffer.append(8 - buffer.length(), 0x00);

    switch (m_dataType)
    {
        case DATA_TYPE_BOOLEAN:
        case DATA_TYPE_8BIT_BITMAP:
        case DATA_TYPE_8BIT_UNSIGNED:
        case DATA_TYPE_8BIT_ENUM:
            value = static_cast <quint8> (buffer.at(0));
            break;

        case DATA_TYPE_8BIT_SIGNED:
            value = static_cast <qint8> (buffer.at(0));
            break;

        case DATA_TYPE_16BIT_BITMAP:
        case DATA_TYPE_16BIT_UNSIGNED:
        case DATA_TYPE_16BIT_ENUM:
            value = qFromLittleEndian <quint16> (buffer.constData());
            break;

        case DATA_TYPE_16BIT_SIGNED:
            value = qFromLittleEndian <qint16> (buffer.constData());
            break;

        case DATA_TYPE_24BIT_BITMAP:
        case DATA_TYPE_32BIT_BITMAP:
        case DATA_TYPE_24BIT_UNSIGNED:
        case DATA_TYPE_32BIT_UNSIGNED:
        case DATA_TYPE_UTC_TIME:
            value = qFromLittleEndian <quint32> (buffer.constData());
            break;

        case DATA_TYPE_24BIT_SIGNED:
        case DATA_TYPE_32BIT_SIGNED:
            value = qFromLittleEndian <qint32> (buffer.constData());
            break;

        case DATA_TYPE_40BIT_BITMAP:
        case DATA_TYPE_48BIT_BITMAP:
        case DATA_TYPE_56BIT_BITMAP:
        case DATA_TYPE_64BIT_BITMAP:
        case DATA_TYPE_40BIT_UNSIGNED:
        case DATA_TYPE_48BIT_UNSIGNED:
        case DATA_TYPE_56BIT_UNSIGNED:
        case DATA_TYPE_64BIT_UNSIGNED:
            value = qFromLittleEndian <quint64> (buffer.constData());
            break;

        case DATA_TYPE_40BIT_SIGNED:
        case DATA_TYPE_48BIT_SIGNED:
        case DATA_TYPE_56BIT_SIGNED:
        case DATA_TYPE_64BIT_SIGNED:
            value = qFromLittleEndian <qint64> (buffer.constData());
            break;

        case DATA_TYPE_SINGLE_PRECISION:
            value = qFromLittleEndian <float> (buffer.constData());
            break;

        case DATA_TYPE_DOUBLE_PRECISION:
            value = qFromLittleEndian <double> (buffer.constData());
            break;
    }

    switch (types.indexOf(m_type))
    {
        case 0: m_value = value.toInt() ? true : false; break;                                                    // bool
        case 1: m_value = value.toDouble() / m_divider + m_offset; break;                                         // value
        case 2: m_value = enumValue(m_name, value.toInt() + static_cast <int> (m_offset)); break;                 // enum
        case 3: m_value = QString::asprintf("%02d:%02d", value.toInt() / 3600, value.toInt() % 3600 / 60); break; // time
        case 4: m_value = QString(data); break;                                                                   // string
    }

    if (m_dataType != DATA_TYPE_SINGLE_PRECISION)
        return;

    m_value = m_value.toFloat();
}
