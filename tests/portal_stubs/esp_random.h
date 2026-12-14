#pragma once
#include <cstdint>
inline uint32_t esp_random(){static uint32_t n=0xA159065Fu;return n=n*1664525u+1013904223u;}
