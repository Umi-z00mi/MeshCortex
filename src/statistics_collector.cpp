#include "meshcortex/statistics_collector.hpp"

#include <chrono>
#include <utility>

#include "meshcortex/log.hpp"
#include "meshtastic/portnums.pb.h"
#include "meshtastic/telemetry.pb.h"

namespace meshcortex
{
namespace
{

std::int64_t nowUnix()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

}

StatisticsCollector::StatisticsCollector(NetworkStore &store,
                                         std::size_t queueCapacity)
    : store_(store),
      events_(queueCapacity)
{
}

StatisticsCollector::~StatisticsCollector()
{
    stop();
}

void StatisticsCollector::start()
{
    if (!writerThread_.joinable())
    {
        writerThread_ = std::thread(&StatisticsCollector::writerLoop, this);
    }
}

void StatisticsCollector::stop()
{
    events_.close();
    if (writerThread_.joinable())
    {
        writerThread_.join();
    }
}

void StatisticsCollector::recordNode(const meshtastic::NodeInfo &nodeInfo)
{
    StatisticsEvent event;
    event.kind = StatisticsEvent::Kind::Node;
    event.nodeId = nodeInfo.num();
    event.observedAt = nowUnix();
    if (nodeInfo.has_user())
    {
        event.name = nodeInfo.user().long_name();
        event.shortName = nodeInfo.user().short_name();
    }
    if (!events_.push(std::move(event)))
    {
        logWarning("Network statistics event queue is full or closed");
    }
}

void StatisticsCollector::recordPacket(const meshtastic::MeshPacket &packet)
{
    const auto observedAt = nowUnix();
    StatisticsEvent packetEvent;
    packetEvent.kind = StatisticsEvent::Kind::Packet;
    packetEvent.packetId = packet.id();
    packetEvent.nodeId = packet.from();
    packetEvent.otherNodeId = packet.to();
    packetEvent.channel = packet.channel();
    packetEvent.rssi = packet.rx_rssi();
    packetEvent.snr = packet.rx_snr();
    packetEvent.hopLimit = packet.hop_limit();
    packetEvent.observedAt = observedAt;
    if (!events_.push(packetEvent))
    {
        logWarning("Network statistics event queue is full or closed");
    }

    if (!packet.has_decoded())
    {
        return;
    }

    const auto &data = packet.decoded();
    if (data.portnum() == meshtastic::TEXT_MESSAGE_APP)
    {
        StatisticsEvent textEvent;
        textEvent.kind = StatisticsEvent::Kind::TextMessage;
        textEvent.nodeId = packet.from();
        textEvent.channel = packet.channel();
        textEvent.byteLength = data.payload().size();
        textEvent.portnum = static_cast<std::uint32_t>(data.portnum());
        textEvent.observedAt = observedAt;
        if (!events_.push(std::move(textEvent)))
        {
            logWarning("Network statistics event queue is full or closed");
        }
    }
    else if (data.portnum() == meshtastic::POSITION_APP)
    {
        meshtastic::Position position;
        if (position.ParseFromArray(data.payload().data(),
                                    static_cast<int>(data.payload().size())))
        {
            StatisticsEvent positionEvent;
            positionEvent.kind = StatisticsEvent::Kind::Position;
            positionEvent.nodeId = packet.from();
            positionEvent.latitude =
                static_cast<double>(position.latitude_i()) / 10000000.0;
            positionEvent.longitude =
                static_cast<double>(position.longitude_i()) / 10000000.0;
            positionEvent.altitude = position.altitude();
            positionEvent.observedAt = observedAt;
            if (!events_.push(std::move(positionEvent)))
            {
                logWarning("Network statistics event queue is full or closed");
            }
        }
    }
    else if (data.portnum() == meshtastic::TELEMETRY_APP)
    {
        meshtastic::Telemetry telemetry;
        if (telemetry.ParseFromArray(data.payload().data(),
                                     static_cast<int>(data.payload().size())))
        {
            if (telemetry.has_environment_metrics())
            {
                const auto &metrics = telemetry.environment_metrics();
                if (metrics.has_temperature())
                {
                    StatisticsEvent event;
                    event.kind = StatisticsEvent::Kind::Telemetry;
                    event.nodeId = packet.from();
                    event.telemetryType = "temperature";
                    event.value = metrics.temperature();
                    event.unit = "degC";
                    event.observedAt = observedAt;
                    if (!events_.push(std::move(event)))
                    {
                        logWarning("Network statistics event queue is full or closed");
                    }
                }
                if (metrics.has_relative_humidity())
                {
                    StatisticsEvent event;
                    event.kind = StatisticsEvent::Kind::Telemetry;
                    event.nodeId = packet.from();
                    event.telemetryType = "humidity";
                    event.value = metrics.relative_humidity();
                    event.unit = "percent";
                    event.observedAt = observedAt;
                    if (!events_.push(std::move(event)))
                    {
                        logWarning("Network statistics event queue is full or closed");
                    }
                }
                if (metrics.has_barometric_pressure())
                {
                    StatisticsEvent event;
                    event.kind = StatisticsEvent::Kind::Telemetry;
                    event.nodeId = packet.from();
                    event.telemetryType = "pressure";
                    event.value = metrics.barometric_pressure();
                    event.unit = "hPa";
                    event.observedAt = observedAt;
                    if (!events_.push(std::move(event)))
                    {
                        logWarning("Network statistics event queue is full or closed");
                    }
                }
            }

            if (telemetry.has_air_quality_metrics())
            {
                const auto &metrics = telemetry.air_quality_metrics();
                if (metrics.has_pm25_standard())
                {
                    StatisticsEvent event;
                    event.kind = StatisticsEvent::Kind::Telemetry;
                    event.nodeId = packet.from();
                    event.telemetryType = "pm25";
                    event.value = metrics.pm25_standard();
                    event.unit = "ug/m3";
                    event.observedAt = observedAt;
                    if (!events_.push(std::move(event)))
                    {
                        logWarning("Network statistics event queue is full or closed");
                    }
                }
                if (metrics.has_pm100_standard())
                {
                    StatisticsEvent event;
                    event.kind = StatisticsEvent::Kind::Telemetry;
                    event.nodeId = packet.from();
                    event.telemetryType = "pm10";
                    event.value = metrics.pm100_standard();
                    event.unit = "ug/m3";
                    event.observedAt = observedAt;
                    if (!events_.push(std::move(event)))
                    {
                        logWarning("Network statistics event queue is full or closed");
                    }
                }
                if (metrics.has_co2())
                {
                    StatisticsEvent event;
                    event.kind = StatisticsEvent::Kind::Telemetry;
                    event.nodeId = packet.from();
                    event.telemetryType = "co2";
                    event.value = metrics.co2();
                    event.unit = "ppm";
                    event.observedAt = observedAt;
                    if (!events_.push(std::move(event)))
                    {
                        logWarning("Network statistics event queue is full or closed");
                    }
                }
            }
        }
    }
}

void StatisticsCollector::writerLoop()
{
    StatisticsEvent event;
    while (events_.pop(event))
    {
        try
        {
            switch (event.kind)
            {
            case StatisticsEvent::Kind::Node:
                store_.upsertNode(event.nodeId, event.name, event.shortName,
                                  event.observedAt);
                break;
            case StatisticsEvent::Kind::Packet:
                store_.recordPacket(event.packetId, event.nodeId,
                                    event.otherNodeId, event.channel,
                                    event.rssi, event.snr, event.hopLimit,
                                    event.observedAt);
                break;
            case StatisticsEvent::Kind::TextMessage:
                store_.recordTextMessage(event.nodeId, event.channel,
                                         event.byteLength, event.portnum,
                                         event.observedAt);
                break;
            case StatisticsEvent::Kind::Position:
                store_.recordPosition(PositionObservation{
                    event.nodeId,
                    event.latitude,
                    event.longitude,
                    event.altitude,
                    event.observedAt});
                break;
            case StatisticsEvent::Kind::Telemetry:
                store_.recordTelemetry(event.nodeId, event.telemetryType,
                                       event.value, event.unit,
                                       event.observedAt);
                break;
            }
        }
        catch (const std::exception &error)
        {
            logError(std::string("Network statistics write failed: ") +
                     error.what());
        }
    }
}

}
