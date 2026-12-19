#include "logic/capi_wifiap.h"

using capabilities::ErrorReason;
using capabilities::Result;
using capabilities::Span;
using capabilities::WifiApState;
using capabilities::WifiApStatus;

void BodyWifiAp::wifiApStatus(WifiApStatus& status) {
  const bool on = io_.isEnabled();
  status.state = on ? WifiApState::kOn : WifiApState::kOff;
  status.ssid = Span::of(ssid_ != nullptr ? ssid_ : "");
  ip_[0] = '\0';
  if (on && io_.readIp(ip_, sizeof(ip_))) {
    status.ip = Span::of(ip_);
  } else {
    status.ip = Span();
  }
}

Result BodyWifiAp::setWifiApEnabled(bool enabled) {
  // ErrorReason::kOther fails formatReply() when reasonName is empty.
  return io_.setEnabled(enabled) ? Result::success() : Result::failure(ErrorReason::kUnknown);
}
