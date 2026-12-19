// capi_wifiap.h — the board's OTA SoftAP as the CAPI WIFIAP v2 capability:
// reports live state, SSID and IP, and enables or disables the AP at runtime.
// Hardware-free (no Arduino); the firmware supplies the Wi-Fi calls through
// BodyWifiApIO.
#pragma once

#include <stddef.h>

#include <capabilities/board.h>

class BodyWifiApIO {
 public:
  virtual ~BodyWifiApIO() {}
  virtual bool isEnabled() const = 0;
  // Writes the active AP IP (e.g. "192.168.4.1") into out (NUL-terminated) and
  // returns true, or false if unavailable. Only called while enabled.
  virtual bool readIp(char* out, size_t size) const = 0;
  // Enables or disables the SoftAP at runtime without persisting to flash.
  virtual bool setEnabled(bool enabled) = 0;
};

class BodyWifiAp : public capabilities::WifiApHandler {
 public:
  BodyWifiAp(const char* ssid, BodyWifiApIO& io) : ssid_(ssid), io_(io) {}

  void wifiApStatus(capabilities::WifiApStatus& status) override;
  capabilities::Result setWifiApEnabled(bool enabled) override;

 private:
  const char* ssid_;
  BodyWifiApIO& io_;
  char ip_[capabilities::kMaxWifiApIpLength + 1] = {};
};
