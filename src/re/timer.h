#pragma once

#include <cstdint>

namespace dk {

int Timer_TimeAgain(int* start, int delay);
int Timer_TimePassed(int start, int delay);
int Timer_Left(int start, int delay);
int Timer_Set(int* start);
int Timer_Get();
std::uint32_t Timer_get_ms();
std::uint8_t Timer_time_lapsed_ms(std::uint32_t start, std::uint32_t delay, std::uint32_t* now);
std::uint32_t Timer_GetCycles();
int Timer_CyclesDone(std::uint32_t* start, std::uint32_t delay);
int Timer_CyclesDoneNoReset(std::uint32_t start, std::uint32_t delay);
void Timer_Wait(std::uint32_t delay);

} // namespace dk
