#ifndef A7680_SIM_H
#define A7680_SIM_H

#include <Arduino.h>

class A7680Modem {
public:
    A7680Modem(Stream &serial);

    // Điều khiển cơ bản
    void setDebug(Stream &debug);
    bool begin(const char* apn = "", const char* pin = "", uint8_t resetPin = 0);
    void restart(uint8_t resetPin);
    
    // Lệnh AT tổng quát
    bool testAT(uint32_t timeoutMs = 2000);
    bool sendCommandExpectOK(const String &cmd, uint32_t timeoutMs = 5000);
    
    // Thông tin thiết bị
    int getRSSI();
    String getOperator();
    String getModel();
    
    // Truyền nhận dữ liệu (HTTP)
    bool httpPost(const String& url, const String& data, String& response);
    bool httpGet(const String& url, String& response);

    // Quản lý lỗi
    int lastError() const;
    String lastErrorText() const;

private:
    Stream &_serial;
    Stream *_debug;
    int _lastError;
    String _lastErrorText;

    void debugPrint(const String &s);
    void setError(int code, const String &text);
    void purgeInput(uint32_t quietMs = 50);
    bool readLine(String &line, uint32_t timeoutMs);
    bool waitForOK(uint32_t timeoutMs);
    bool waitForResult(const String &prefix, String &matched, uint32_t timeoutMs);
    bool waitForPrompt(uint32_t timeoutMs);
    void sendAT(const String &cmd);
    
    bool checkRegStatus(const char* cmd, int &statOut);
    bool isPDPActive(int cid);
};

#endif