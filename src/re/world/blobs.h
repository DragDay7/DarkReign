#pragma once

#include "core/dk_structs.h"

namespace dk {

void Blobs_Init();
void Blobs_Shutdown();
std::uint16_t** Blobs_New_Single_Band(int rows, int columns);
void Blobs_Single_Band_Delete(std::uint16_t** band, int rows, int columns);
void Blobs_Do_Threshholding(const std::uint16_t* const* input, std::uint16_t** output,
                                       int low, int high, int rows, int columns);
void Blobs_Update_Region(int row, int col, int region);
void Blobs_Compute_Blob_Data(int region);
int Blobs_Keep_Blob(int region);
void Blobs_Color(std::uint16_t** band, int row, int col, std::uint16_t label, int rows, int columns);
void Blobs_Uncolor(std::uint16_t** band, int row, int col, std::uint16_t label, int rows, int columns);
void Blobs_Blank_Region(int index);
void Blobs_Find_Connected_Regions(std::uint16_t** band, int filter, int rows, int columns);
std::uint16_t** Blobs_Find_Blobs(const std::uint16_t* const* input, int low, int high,
                                           int filter, int rows, int columns);

} // namespace dk
