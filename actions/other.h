#ifndef ACTIONS_OTHER_H
#define ACTIONS_OTHER_H

#include "action.h"
#include "zcl.h"

namespace ActionsSonoff
{
    class Alarm : public ActionObject
    {

    public:

        Alarm(void) : ActionObject("alarm", CLUSTER_SONOFF) {}
        QVariant request(const QString &name, const QVariant &data) override;

    };

    class Thermostat : public ActionObject
    {

    public:

        Thermostat(void) : ActionObject("sonoffThermostat", CLUSTER_SONOFF, 0x0000, {0x601E, 0x601F}, {"sensorType", "externalTemperature", "hysteresisLow", "hysteresisHigh"}) {}
        QVariant request(const QString &name, const QVariant &data) override;

    };

    class ThermostatProgram : public ActionObject
    {

    public:

        ThermostatProgram(void) : ActionObject("thermostatProgram", CLUSTER_SONOFF) {}
        QVariant request(const QString &name, const QVariant &data) override;

    private:

        QMap <QString, QVariant> m_data;

    };

    class Threshold : public ActionObject
    {

    public:

        Threshold(void) : ActionObject("sonoffThreshold", CLUSTER_SONOFF, 0x0000, 0x7003, {"currentLow", "currentProtectionLow", "currentHigh", "voltageLow", "voltageHigh", "voltageProtectionLow", "voltageProtectionHigh", "powerLow", "powerProtectionLow", "powerHigh"}) {}
        QVariant request(const QString &name, const QVariant &data) override;

    };
}

namespace ActionsYandex
{
    class CommonSettings : public ActionObject
    {

    public:

        CommonSettings(void) : ActionObject("commonSettings", CLUSTER_YANDEX, 0x140A, {0x0003, 0x0005, 0x0007}, {"powerMode", "interlock", "indicator"}) {}
        QVariant request(const QString &name, const QVariant &data) override;

    };

    class SwitchSettings : public ActionObject
    {

    public:

        SwitchSettings(void) : ActionObject("switchSettings", CLUSTER_YANDEX, 0x140A, {0x0001, 0x0002}, {"switchMode", "switchType"}) {}
        QVariant request(const QString &name, const QVariant &data) override;

    };
}

namespace ActionsCustom
{
    class Command : public ActionObject
    {

    public:

        Command(const QString &name, quint16 clusterId, quint16 manufacturerCode) : ActionObject(name, clusterId, manufacturerCode) {}
        QVariant request(const QString &name, const QVariant &data) override;

    };

    class Attribute : public ActionObject
    {

    public:

        Attribute(const QString &name, const QString &type, quint16 clusterId, quint16 manufacturerCode, quint16 attributeId, quint8 dataType, double divider, double offset) :
            ActionObject(name, clusterId, manufacturerCode, attributeId), m_type(type), m_dataType(dataType), m_divider(divider > 0 ? divider : 1), m_offset(offset) {}

        QVariant request(const QString &name, const QVariant &data) override;

    private:

        QString m_type;
        quint8 m_dataType;
        double m_divider, m_offset;

    };
}

#endif
