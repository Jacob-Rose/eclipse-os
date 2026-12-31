// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#pragma once

#include <memory>
#include <functional>
#include <string>

#include <ecore/backoff.h>
#include <ecore/tickable.h>
#include <ecore/logging.h>
#include "mqtt_config.h"
#include "mqtt_transport.h"

using namespace ecore;

namespace emqtt
{
    using MqttCallback = std::function<void(const char* topic, uint8_t* payload, unsigned int length)>;

    class MqttClient : public Tickable
    {
    public:
        explicit MqttClient(std::unique_ptr<IMqttTransport> transport);

        void init(const MqttConfig& config);
        /// Set before connect(): an availabilityTopic is also the will the broker
        /// turns to "offline" when the connection dies. The strings must outlive
        /// the client.
        void setTopics(const TopicConfig& topics);
        void setCallback(MqttCallback callback);

        bool connect();
        void disconnect();
        bool publish(const char* topic, const char* payload, bool retained = false);
        bool subscribe(const char* topic, uint8_t qos = 0);

        bool isConnected();

        /// Connections made since boot. A new number is a new session, which the
        /// broker starts with no subscriptions: compare it to know when to
        /// subscribe again. Watching isConnected() is not enough, because tick()
        /// can lose a connection and make the next one in a single call.
        uint32_t getSessionCount() const { return sessionCount; }

        /// Proves the connection by sending ourselves a message through the
        /// broker every interval, and reconnects when none has come back for
        /// the timeout. The topic must be this device's alone.
        void setProbe(const std::string& topic, uint32_t intervalMs = 60000, uint32_t timeoutMs = 150000);

        /// Connected, and with a probe set, one has come back this session.
        bool isVerified();
        ConnectionStatus getStatus() const;

        virtual void tick(float deltaTime) override;

        /// The first wait after a failed connect; each further failure doubles it.
        void setReconnectInterval(float seconds) { retry.setBase(static_cast<uint32_t>(seconds * 1000.0f)); }
        void setAutoReconnect(bool enabled) { bAutoReconnect = enabled; }

    private:
        void attemptReconnect();
        void subscribeToTopics();
        void sendProbe(uint32_t now);
        void tickProbe();

        std::unique_ptr<IMqttTransport> transport;
        MqttConfig config;
        TopicConfig topics;

        MqttCallback userCallback;

        ConnectionStatus status;
        bool bAutoReconnect;
        Backoff retry;
        uint32_t sessionCount{0};

        std::string probeTopic;
        uint32_t probeIntervalMs{0};
        uint32_t probeTimeoutMs{0};
        uint32_t probeSequence{0};
        uint32_t probeSentAt{0};
        uint32_t probeHeardAt{0};
        bool bProbeHeard{false};
    };
}
