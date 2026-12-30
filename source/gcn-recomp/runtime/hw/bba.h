#pragma once
#include <array>
#include <cstdint>
#include <string>

bool bba_enabled();
void bba_init();
void bba_select();
void bba_deselect();
uint8_t bba_transfer(uint8_t in, bool reading);

using MacAddress = std::array<uint8_t, 6>;
bool lan_link_start(const MacAddress& mac);
void lan_link_send(const uint8_t* frame, uint32_t length);
uint32_t lan_link_receive(uint8_t* frame, uint32_t capacity);
unsigned lan_link_peers();
std::string lan_link_state();
