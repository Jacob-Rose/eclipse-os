// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#include "mqtt_client.h"

#include <cstdio>
#include <cstring>

#include <ecore/core.h>

using namespace emqtt;

MqttClient::MqttClient(std::unique_ptr<IMqttTransport> inTransport)
    : transport(std::move(inTransport))
    , config("", "")
    , status(ConnectionStatus::DISCONNECTED)
    , bAutoReconnect(true)
{
    transport->setCallback([this](const char* topic, uint8_t* payload, unsigned int length) {
        if (!probeTopic.empty() && probeTopic == topic)
        {
            if (std::string(reinterpret_cast<const char*>(payload), length) == std::to_string(probeSequence))
            {
                bProbeHeard = true;
                probeHeardAt = millis();
            }
            return;
        }
        if (userCallback)
        {
            userCallback(topic, payload, length);
        }
    });
}

void MqttClient::init(const MqttConfig& inConfig)
{
    config = inConfig;
    transport->init(config.server, config.port, config.clientId, config.username, config.password);
    transport->setKeepAlive(config.keepAlive);

    log::dbgLog("MQTT client initialized", log::Verbosity::Display, log::Category::IO);
}

void MqttClient::setTopics(const TopicConfig& inTopics)
{
    topics = inTopics;
    transport->setWill(topics.availabilityTopic, "offline");
}

void MqttClient::setCallback(MqttCallback callback)
{
    userCallback = callback;
}

bool MqttClient::connect()
{
    if (isConnected())
    {
        return true;
    }

    status = ConnectionStatus::CONNECTING;
    log::dbgLog("Connecting to MQTT broker", log::Verbosity::Display, log::Category::IO);

    bool connected = transport->connect();

    if (connected)
    {
        status = ConnectionStatus::CONNECTED;
        ++sessionCount;
        log::logNote("Connected to MQTT broker");

        subscribeToTopics();

        if (!probeTopic.empty())
        {
            const uint32_t now = millis();
            bProbeHeard = false;
            probeHeardAt = now;
            subscribe(probeTopic.c_str());
            sendProbe(now);
        }

        if (topics.availabilityTopic)
        {
            publish(topics.availabilityTopic, "online", true);
        }

        return true;
    }
    else
    {
        status = ConnectionStatus::FAILED;
        log::dbgLog("Failed to connect to MQTT broker", log::Verbosity::Error, log::Category::IO);
        return false;
    }
}

void MqttClient::disconnect()
{
    if (topics.availabilityTopic)
    {
        publish(topics.availabilityTopic, "offline", true);
    }

    transport->disconnect();
    status = ConnectionStatus::DISCONNECTED;
    log::dbgLog("Disconnected from MQTT broker", log::Verbosity::Display, log::Category::IO);
}

bool MqttClient::publish(const char* topic, const char* payload, bool retained)
{
    if (!isConnected())
    {
        log::dbgLog("Cannot publish - not connected", log::Verbosity::Warning, log::Category::IO);
        return false;
    }

    // Log topic and payload size for debugging
    char debugMsg[128];
    int payloadLen = strlen(payload);
    snprintf(debugMsg, sizeof(debugMsg), "Publishing to %s (%d bytes)", topic, payloadLen);
    log::dbgLog(debugMsg, log::Verbosity::Verbose, log::Category::IO);

    bool success = transport->publish(topic, payload, retained);

    if (success)
    {
        log::dbgLog("MQTT message published", log::Verbosity::Verbose, log::Category::IO);
    }
    else
    {
        snprintf(debugMsg, sizeof(debugMsg), "Failed to publish to %s (%d bytes)", topic, payloadLen);
        log::dbgLog(debugMsg, log::Verbosity::Error, log::Category::IO);
    }

    return success;
}

bool MqttClient::subscribe(const char* topic, uint8_t qos)
{
    if (!isConnected())
    {
        log::dbgLog("Cannot subscribe - not connected", log::Verbosity::Warning, log::Category::IO);
        return false;
    }

    bool success = transport->subscribe(topic, qos);

    if (success)
    {
        log::dbgLog("Subscribed to MQTT topic", log::Verbosity::Display, log::Category::IO);
    }
    else
    {
        log::dbgLog("Failed to subscribe to MQTT topic", log::Verbosity::Error, log::Category::IO);
    }

    return success;
}

bool MqttClient::isConnected()
{
    return transport->isConnected();
}

ConnectionStatus MqttClient::getStatus() const
{
    return status;
}

void MqttClient::tick(float deltaTime)
{
    (void)deltaTime;

    if (isConnected())
    {
        transport->loop();
        status = ConnectionStatus::CONNECTED;
        tickProbe();
        return;
    }

    if (status == ConnectionStatus::CONNECTED)
    {
        // -4 is a keepalive the broker never answered, -3 the socket closing.
        char msg[64];
        snprintf(msg, sizeof(msg), "MQTT connection lost (state %d)", transport->lastError());
        log::dbgLog(msg, log::Verbosity::Warning, log::Category::IO);
    }
    status = ConnectionStatus::DISCONNECTED;

    const uint32_t now = millis();
    if (bAutoReconnect && retry.due(now))
    {
        attemptReconnect();
        if (isConnected())
        {
            retry.succeeded();
        }
        else
        {
            retry.failed(now);
        }
    }
}

void MqttClient::setProbe(const std::string& topic, uint32_t intervalMs, uint32_t timeoutMs)
{
    probeTopic = topic;
    probeIntervalMs = intervalMs;
    probeTimeoutMs = timeoutMs;
}

bool MqttClient::isVerified()
{
    return isConnected() && (probeTopic.empty() || bProbeHeard);
}

void MqttClient::sendProbe(uint32_t now)
{
    probeSentAt = now;
    ++probeSequence;
    publish(probeTopic.c_str(), std::to_string(probeSequence).c_str());
}

void MqttClient::tickProbe()
{
    if (probeTopic.empty() || !isConnected())
    {
        return;
    }

    const uint32_t now = millis();
    if (now - probeHeardAt >= probeTimeoutMs)
    {
        log::dbgLog("MQTT is up but nothing comes back, reconnecting", log::Verbosity::Warning, log::Category::IO);
        disconnect();
    }
    else if (now - probeSentAt >= probeIntervalMs)
    {
        sendProbe(now);
    }
}

void MqttClient::attemptReconnect()
{
    log::dbgLog("Attempting to reconnect to MQTT broker", log::Verbosity::Display, log::Category::IO);
    connect();
}

void MqttClient::subscribeToTopics()
{
    if (topics.commandTopic)
    {
        subscribe(topics.commandTopic, topics.qos);
    }
    
    if (topics.brightnessTopic)
    {
        subscribe(topics.brightnessTopic, topics.qos);
    }
    
    if (topics.effectTopic)
    {
        subscribe(topics.effectTopic, topics.qos);
    }
}
