#pragma once

#include <cstdint>

namespace dk {

void NRFREE(void* data);
void NR_Error(const char* message);

float* NR_Vector(std::int32_t lo, std::int32_t hi);
std::uint8_t* NR_Cvector(std::int32_t lo, std::int32_t hi);
std::int16_t* NR_Svector(std::int32_t lo, std::int32_t hi);
std::int32_t* NR_Ivector(std::int32_t lo, std::int32_t hi);
double* NR_Dvector(std::int32_t lo, std::int32_t hi);
void** NR_Ptr_Vector(std::int32_t lo, std::int32_t hi);

float** NR_Matrix(std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
void*** NR_Ptr_Matrix(std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
double** NR_Dmatrix(std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
std::int32_t** NR_Imatrix(std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
std::uint8_t** NR_Cmatrix(std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
std::int16_t** NR_Smatrix(std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
float** NR_Submatrix(float** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo,
                               std::int32_t chi, std::int32_t new_rlo, std::int32_t new_clo);

void NR_Free_Vector(float* data, std::int32_t lo, std::int32_t hi);
void NR_Free_Cvector(std::uint8_t* data, std::int32_t lo, std::int32_t hi);
void NR_Free_Svector(std::int16_t* data, std::int32_t lo, std::int32_t hi);
void NR_Free_Ivector(std::int32_t* data, std::int32_t lo, std::int32_t hi);
void NR_Free_Dvector(double* data, std::int32_t lo, std::int32_t hi);
void NR_Free_Ptr_Vector(void** data, std::int32_t lo, std::int32_t hi);

void NR_Free_Matrix(float** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
void NR_Free_Ptr_Matrix(void*** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
void NR_Free_Dmatrix(double** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
void NR_Free_Imatrix(std::int32_t** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
void NR_Free_Cmatrix(std::uint8_t** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
void NR_Free_Smatrix(std::int16_t** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
void NR_Free_Submatrix(float** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);

float** NR_Convert_Matrix(float* data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);
void NR_Free_Convert_Matrix(float** data, std::int32_t rlo, std::int32_t rhi, std::int32_t clo, std::int32_t chi);

} // namespace dk

// The integer-matrix callers in Grassfire and AI target 0x004950B0, not 0x00494F90.
