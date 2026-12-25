#pragma once
// Copy this file to wifi_creds.h and fill in your 2.4 GHz networks (2.4 GHz only on ESP32-S3).
// On first boot these are seeded into flash. Later you can manage networks over serial:
//   wifi add <SSID> <password>   — add a network (or update its password)
//   wifi del <index>             — delete a saved network
//   wifi                         — list saved networks and connection status
static const struct { const char *ssid, *pass; } WIFI_DEFAULT_NETS[] = {
  {"YOUR_SSID_1", "YOUR_PASSWORD_1"},
  {"YOUR_SSID_2", "YOUR_PASSWORD_2"},
};
