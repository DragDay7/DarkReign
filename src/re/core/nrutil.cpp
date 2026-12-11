#include "core/nrutil.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/error.h"

#include "platform/dk_platform.h"

#include <bit>

namespace dk {
namespace {

using Index = std::int32_t;
using Word = std::uint32_t;

constexpr Word bits(Index index) {
    return static_cast<Word>(index);
}

constexpr Word count(Index lo, Index hi) {
    return bits(hi) - bits(lo) + 1U;
}

// Biased pointers may lie outside their allocations. Sign-extend the legacy
// element displacement before doing arithmetic at native address width.
template<class T>
T* offset(T* base, Word elements) {
    const auto displacement = static_cast<std::uintptr_t>(std::bit_cast<Index>(elements));
    return reinterpret_cast<T*>(reinterpret_cast<std::uintptr_t>(base) + displacement * sizeof(T));
}


inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline Word& error_line() noexcept { return reinterpret_cast<Word&>(::dk::g_error_line); }

void report_error(const char* message) {
    error_file() = original_data::str_005F2020;
    error_line() = 31;
    ::dk::_error(4, original_data::str_005F2044, message);
}

template<class T>
T* allocate(Word elements, const char* message) {
    auto* data = static_cast<T*>(dk_malloc(elements * sizeof(T)));
    if (!data) {
        report_error(message);
    }
    return data;
}

template<class T>
T* make_vector(Index lo, Index hi, const char* message) {
    return offset(allocate<T>(count(lo, hi), message), 0U - bits(lo));
}

template<class T>
T** make_matrix(Index rlo, Index rhi, Index clo, Index chi,
                const char* table_message, const char* row_message) {
    const Word rows = count(rlo, rhi);
    auto** table = allocate<T*>(rows, table_message);
    auto** result = offset(table, 0U - bits(rlo));
    if (rlo <= rhi) {
        const auto bytes = count(clo, chi) * sizeof(T);
        Word left = rows;
        do {
            auto* row = static_cast<T*>(dk_malloc(bytes));
            *table = row;
            if (!row) {
                report_error(row_message);
            }
            // The executable stores the raw pointer before reporting failure,
            // then reloads it before applying the column bias.
            *table = offset(*table, 0U - bits(clo));
            table = offset(table, 1U);
        } while (--left != 0);
    }
    return result;
}

template<class T>
void release_vector(T* data, Index lo) {
    void* base = offset(data, bits(lo));
    dk_free(&base);
}

template<class T>
void release_matrix(T** data, Index rlo, Index rhi, Index clo) {
    if (rlo <= rhi) {
        auto** row = offset(data, bits(rhi));
        Word left = count(rlo, rhi);
        do {
            release_vector(*row, clo);
            row = offset(row, 0U - 1U);
        } while (--left != 0);
    }
    release_vector(data, rlo);
}

} // namespace

void NRFREE(void* data) {
    dk_free(&data);
}

void NR_Error(const char* message) {
    report_error(message);
}

float* NR_Vector(Index lo, Index hi) {
    return make_vector<float>(lo, hi, original_data::str_005F205C);
}

std::uint8_t* NR_Cvector(Index lo, Index hi) {
    return make_vector<std::uint8_t>(lo, hi, original_data::str_005F2080);
}

std::int16_t* NR_Svector(Index lo, Index hi) {
    return make_vector<std::int16_t>(lo, hi, original_data::str_005F20A4);
}

std::int32_t* NR_Ivector(Index lo, Index hi) {
    return make_vector<std::int32_t>(lo, hi, original_data::str_005F20C8);
}

double* NR_Dvector(Index lo, Index hi) {
    return make_vector<double>(lo, hi, original_data::str_005F20EC);
}

void** NR_Ptr_Vector(Index lo, Index hi) {
    return make_vector<void*>(lo, hi, original_data::str_005F2110);
}

float** NR_Matrix(Index rlo, Index rhi, Index clo, Index chi) {
    return make_matrix<float>(rlo, rhi, clo, chi, original_data::str_005F2138, original_data::str_005F215C);
}

void*** NR_Ptr_Matrix(Index rlo, Index rhi, Index clo, Index chi) {
    return make_matrix<void*>(rlo, rhi, clo, chi, original_data::str_005F2180, original_data::str_005F21A4);
}

double** NR_Dmatrix(Index rlo, Index rhi, Index clo, Index chi) {
    return make_matrix<double>(rlo, rhi, clo, chi, original_data::str_005F21CC, original_data::str_005F21F4);
}

std::int32_t** NR_Imatrix(Index rlo, Index rhi, Index clo, Index chi) {
    return make_matrix<std::int32_t>(rlo, rhi, clo, chi, original_data::str_005F221C, original_data::str_005F2244);
}

std::uint8_t** NR_Cmatrix(Index rlo, Index rhi, Index clo, Index chi) {
    return make_matrix<std::uint8_t>(rlo, rhi, clo, chi, original_data::str_005F226C, original_data::str_005F2294);
}

std::int16_t** NR_Smatrix(Index rlo, Index rhi, Index clo, Index chi) {
    return make_matrix<std::int16_t>(rlo, rhi, clo, chi, original_data::str_005F22BC, original_data::str_005F22E4);
}

float** NR_Submatrix(float** data, Index rlo, Index rhi, Index clo,
                               Index, Index new_rlo, Index new_clo) {
    Word left = count(rlo, rhi);
    auto** table = allocate<float*>(left, original_data::str_005F230C);
    auto** result = offset(table, 0U - bits(new_rlo));
    if (rlo <= rhi) {
        auto** source = offset(data, bits(rlo));
        const Word col_shift = bits(clo) - bits(new_clo);
        do {
            *table = offset(*source, col_shift);
            table = offset(table, 1U);
            source = offset(source, 1U);
        } while (--left != 0);
    }
    return result;
}

void NR_Free_Vector(float* data, Index lo, Index) {
    release_vector(data, lo);
}

void NR_Free_Cvector(std::uint8_t* data, Index lo, Index) {
    release_vector(data, lo);
}

void NR_Free_Svector(std::int16_t* data, Index lo, Index) {
    release_vector(data, lo);
}

void NR_Free_Ivector(std::int32_t* data, Index lo, Index) {
    release_vector(data, lo);
}

void NR_Free_Dvector(double* data, Index lo, Index) {
    release_vector(data, lo);
}

void NR_Free_Ptr_Vector(void** data, Index lo, Index) {
    release_vector(data, lo);
}

void NR_Free_Matrix(float** data, Index rlo, Index rhi, Index clo, Index) {
    release_matrix(data, rlo, rhi, clo);
}

void NR_Free_Ptr_Matrix(void*** data, Index rlo, Index rhi, Index clo, Index) {
    release_matrix(data, rlo, rhi, clo);
}

void NR_Free_Dmatrix(double** data, Index rlo, Index rhi, Index clo, Index) {
    release_matrix(data, rlo, rhi, clo);
}

void NR_Free_Imatrix(std::int32_t** data, Index rlo, Index rhi, Index clo, Index) {
    release_matrix(data, rlo, rhi, clo);
}

void NR_Free_Cmatrix(std::uint8_t** data, Index rlo, Index rhi, Index clo, Index) {
    release_matrix(data, rlo, rhi, clo);
}

void NR_Free_Smatrix(std::int16_t** data, Index rlo, Index rhi, Index clo, Index) {
    release_matrix(data, rlo, rhi, clo);
}

void NR_Free_Submatrix(float** data, Index rlo, Index, Index, Index) {
    release_vector(data, rlo);
}

float** NR_Convert_Matrix(float* data, Index rlo, Index rhi, Index clo, Index chi) {
    Word left = count(rlo, rhi);
    auto** table = allocate<float*>(left, original_data::str_005F2330);
    auto** result = offset(table, 0U - bits(rlo));
    // Unlike NR_Matrix, the native loop tests the wrapped row difference.
    if (std::bit_cast<Index>(left - 1U) >= 0) {
        auto* row = offset(data, 0U - bits(clo));
        const Word stride = count(clo, chi);
        do {
            *table = row;
            table = offset(table, 1U);
            row = offset(row, stride);
        } while (--left != 0);
    }
    return result;
}

void NR_Free_Convert_Matrix(float** data, Index rlo, Index, Index, Index) {
    release_vector(data, rlo);
}

} // namespace dk
