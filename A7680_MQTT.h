#ifndef A7680_MQTT_H_
#define A7680_MQTT_H_

#include "A7680_Sim.h"
#include <Arduino.h>

class A7680MqttClient {
public:
  typedef void (*MessageCallback)(const String &topic, const String &payload);

  explicit A7680MqttClient(A7680Modem &modem, int clientIndex = 0);

  void setCallback(MessageCallback cb);
  void setKeepAlive(uint16_t keepAliveSec);
  void setCleanSession(bool cleanSession);

  bool start();
  bool stop();
  bool acquire(const char *clientId, bool useSSL = false);
  bool release();
  bool connect(const char *host, uint16_t port, const char *username = nullptr,
               const char *password = nullptr);
  bool disconnect(uint16_t timeoutSec = 60);
  bool isConnected();

  bool publish(const char *topic, const char *payload, uint8_t qos = 1,
               uint8_t pubTimeoutSec = 60);
  bool publish(const String &topic, const String &payload, uint8_t qos = 1,
               uint8_t pubTimeoutSec = 60);
  bool subscribe(const char *topic, uint8_t qos = 1);
  bool unsubscribe(const char *topic);

  void loop(uint32_t timeoutMs = 20);
  int lastError() const;
  String lastErrorText() const;

private:
  A7680Modem &_modem;
  MessageCallback _callback;
  String _clientId;
  int _clientIndex;
  bool _serviceStarted;
  bool _acquired;
  bool _connected;
  bool _useSSL;
  uint16_t _keepAliveSec;
  bool _cleanSession;

  bool waitForMqttUrc(const String &prefix, String &line,
                      uint32_t timeoutMs = 15000);
  bool sendDataAfterPrompt(const uint8_t *data, size_t len,
                           uint32_t timeoutMs = 5000);
  bool readIncomingMessage(uint32_t timeoutMs = 2000);
};

class A7680ThingsBoard {
public:
  typedef void (*RpcCallback)(uint32_t requestId, const String &payload);
  typedef void (*AttributesCallback)(const String &payload);
  typedef void (*AttrResponseCallback)(uint32_t requestId,
                                       const String &payload);

  explicit A7680ThingsBoard(A7680MqttClient &mqtt);

  void setRpcCallback(RpcCallback cb);
  void setAttributesCallback(AttributesCallback cb);
  void setAttributesResponseCallback(AttrResponseCallback cb);

  bool connect(const char *host, uint16_t port, const char *deviceToken,
               const char *clientId = "esp32-a7680");
  bool disconnect();

  bool sendTelemetryJson(const String &json, uint8_t qos = 1);
  bool sendAttributesJson(const String &json, uint8_t qos = 1);
  bool subscribeAttributes();
  bool subscribeRpc();
  bool requestAttributes(uint32_t requestId, const String &clientKeys,
                         const String &sharedKeys);
  bool sendRpcResponse(uint32_t requestId, const String &json, uint8_t qos = 1);

  void loop(uint32_t timeoutMs = 20);
  int lastError() const;
  String lastErrorText() const;

private:
  static A7680ThingsBoard *_activeInstance;
  A7680MqttClient &_mqtt;
  RpcCallback _rpcCb;
  AttributesCallback _attrCb;
  AttrResponseCallback _attrRespCb;

  static void onMqttMessageStatic(const String &topic, const String &payload);
  void onMqttMessage(const String &topic, const String &payload);
  uint32_t parseTrailingId(const String &topic, const String &prefix) const;
};

#endif
