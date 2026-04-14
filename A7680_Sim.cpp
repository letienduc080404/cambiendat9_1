#include "A7680_Sim.h"

A7680Modem::A7680Modem(Stream &serial) 
    : _serial(serial), _debug(nullptr), _lastError(0) {}

void A7680Modem::setDebug(Stream &debug) { _debug = &debug; }

void A7680Modem::debugPrint(const String &s) {
    if (_debug) _debug->println(s);
}

void A7680Modem::setError(int code, const String &text) {
    _lastError = code;
    _lastErrorText = text;
    if (_debug) {
        _debug->print(F("[A7680 Error "));
        _debug->print(code);
        _debug->print(F("] "));
        _debug->println(text);
    }
}

void A7680Modem::restart(uint8_t resetPin) {
    if (resetPin == 0) return;
    debugPrint(F("Executing Hard Reset..."));
    pinMode(resetPin, OUTPUT);
    digitalWrite(resetPin, LOW);
    delay(500); 
    digitalWrite(resetPin, HIGH);
    delay(5000); // Chờ modem boot
}

void A7680Modem::purgeInput(uint32_t quietMs) {
    uint32_t lastSeen = millis();
    while (millis() - lastSeen < quietMs) {
        if (_serial.available()) {
            _serial.read();
            lastSeen = millis();
        }
    }
}

void A7680Modem::sendAT(const String &cmd) {
    debugPrint(">> " + cmd);
    _serial.print(cmd + "\r\n");
}

bool A7680Modem::readLine(String &line, uint32_t timeoutMs) {
    line = "";
    line.reserve(64); // Tối ưu RAM
    uint32_t start = millis();
    while (millis() - start < timeoutMs) {
        while (_serial.available()) {
            char c = _serial.read();
            if (c == '\r') continue;
            if (c == '\n') {
                if (line.length() > 0) {
                    debugPrint("<< " + line);
                    return true;
                }
                continue;
            }
            line += c;
            if (line == ">") return true; 
        }
    }
    return false;
}

bool A7680Modem::waitForOK(uint32_t timeoutMs) {
    String line;
    uint32_t start = millis();
    while (millis() - start < timeoutMs) {
        if (readLine(line, 500)) {
            if (line == "OK") return true;
            if (line.indexOf("ERROR") >= 0) {
                setError(-1, line);
                return false;
            }
        }
    }
    setError(-2, F("Timeout waiting for OK"));
    return false;
}

bool A7680Modem::waitForResult(const String &prefix, String &matched, uint32_t timeoutMs) {
    uint32_t start = millis();
    while (millis() - start < timeoutMs) {
        if (readLine(matched, 500)) {
            if (matched.startsWith(prefix)) return true;
            if (matched == "ERROR") return false;
        }
    }
    return false;
}

bool A7680Modem::begin(const char* apn, const char* pin, uint8_t resetPin) {
    if (resetPin > 0) restart(resetPin);

    // 1. Check Communication
    bool ok = false;
    for(int i=0; i<5; i++) {
        if (testAT()) { ok = true; break; }
        delay(500);
    }
    if (!ok) return false;

    sendCommandExpectOK(F("ATE0")); // Echo off
    sendCommandExpectOK(F("AT+CMEE=2")); // Verbose errors

    // 2. SIM & Network
    debugPrint(F("Checking SIM..."));
    String res;
    sendAT(F("AT+CPIN?"));
    if (!waitForResult(F("+CPIN: READY"), res, 10000)) {
        setError(-3, F("SIM not ready or locked"));
        return false;
    }

    debugPrint(F("Waiting for Network..."));
    uint32_t netStart = millis();
    int stat = 0;
    while (millis() - netStart < 30000) {
        if (checkRegStatus("AT+CEREG?", stat) && (stat == 1 || stat == 5)) break;
        delay(2000);
    }
    if (stat != 1 && stat != 5) {
        setError(-4, F("Network registration failed"));
        return false;
    }

    // 3. APN & PDP
    if (strlen(apn) > 0) {
        sendCommandExpectOK(String(F("AT+CGDCONT=1,\"IP\",\"")) + apn + "\"");
    }
    
    sendCommandExpectOK(F("AT+CGACT=1,1"), 10000);
    return true;
}

bool A7680Modem::checkRegStatus(const char* cmd, int &statOut) {
    sendAT(cmd);
    String line;
    if (waitForResult(String(cmd).substring(3), line, 2000)) {
        int comma = line.lastIndexOf(',');
        if (comma != -1) {
            statOut = line.substring(comma + 1).toInt();
            return true;
        }
    }
    return false;
}

bool A7680Modem::testAT(uint32_t timeoutMs) {
    purgeInput();
    sendAT(F("AT"));
    return waitForOK(timeoutMs);
}

bool A7680Modem::sendCommandExpectOK(const String &cmd, uint32_t timeoutMs) {
    purgeInput();
    sendAT(cmd);
    return waitForOK(timeoutMs);
}

int A7680Modem::getRSSI() {
    sendAT(F("AT+CSQ"));
    String res;
    if (waitForResult(F("+CSQ:"), res, 2000)) {
        return res.substring(6, res.indexOf(',')).toInt();
    }
    return -1;
}

bool A7680Modem::httpPost(const String& url, const String& data, String& response) {
    sendCommandExpectOK(F("AT+HTTPINIT"));
    sendCommandExpectOK(F("AT+HTTPPARA=\"URL\",\"") + url + "\"");
    sendCommandExpectOK(F("AT+HTTPPARA=\"CONTENT\",\"application/json\""));
    
    sendAT(String(F("AT+HTTPDATA=")) + data.length() + ",10000");
    delay(100); 
    _serial.print(data);
    waitForOK(5000);

    sendAT(F("AT+HTTPACTION=1"));
    if (waitForResult(F("+HTTPACTION:"), response, 30000)) {
        if (response.indexOf(",200,") > 0) {
            sendAT(F("AT+HTTPREAD"));
            waitForResult(F("+HTTPREAD:"), response, 5000);
            return true;
        }
    }
    sendCommandExpectOK(F("AT+HTTPTERM"));
    return false;
}