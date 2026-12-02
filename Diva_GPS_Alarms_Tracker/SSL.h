// SSL.h - TLS over Wi-Fi with SSLClient (BearSSL), as in All_in_One.
#pragma once

#include "src/SSLClient/SSLClient.h"

#include "IoT_Root_CA.h"  // our CAs (main + backup), see broker.h
#include "WifiClient.h"

std::unique_ptr<SSLClient> sslClient = nullptr;

void initializeSSL() {
  if (sslClient) return;
  // The analog-pin argument is unused: the TLS random generator is seeded
  // from the ESP32 hardware RNG (SSLClient patch, tools/vendor-libraries.sh).
  sslClient.reset(new SSLClient(wifiClient, TAs, TAs_NUM, -1));
  Serial.printf("Free heap after initializeSSL: %u\n", (unsigned)ESP.getFreeHeap());
}
