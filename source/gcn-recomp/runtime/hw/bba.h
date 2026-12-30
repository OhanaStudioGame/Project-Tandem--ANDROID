#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

bool bba_enabled();
void bba_init();
void bba_select();
void bba_deselect();
uint8_t bba_transfer(uint8_t in, bool reading);

struct AdapterExchange {
    void (*poll)() = nullptr;
    bool (*swallow)(const uint8_t* frame, size_t length) = nullptr;
    bool (*refuse)(const uint8_t* frame, size_t length) = nullptr;
};
void bba_set_exchange(const AdapterExchange& exchange);
void bba_deliver(std::vector<uint8_t> frame);
void bba_own_address(uint8_t* mac);

using MacAddress = std::array<uint8_t, 6>;
bool lan_link_start(const MacAddress& mac);
void lan_link_send(const uint8_t* frame, uint32_t length);
uint32_t lan_link_receive(uint8_t* frame, uint32_t capacity);
void lan_link_cast(const uint8_t* data, uint32_t length);
uint32_t lan_link_take(uint8_t* data, uint32_t capacity, std::string& sender);
void lan_link_note(const std::string& text);
unsigned lan_link_peers();
std::string lan_link_state();
