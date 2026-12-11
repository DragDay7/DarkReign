#include "core/engine_math_state.h"
#include "world/grassfire.h"
#include "core/line.h"
#include "world/map.h"
#include "world/stratmap.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
using namespace dk;
using namespace dk::portmaster;

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

auto& memory() { return EnginePlatform::current().memory(); }

template<class T> T& image(LegacyWord address) { return *memory().get(LegacyRef<T>{address}); }

using MatrixRow = StoredData<std::int32_t>;
using Grid = std::vector<std::int32_t>;

class Matrix {
public:
    Matrix(int rows, int columns) : rows_(rows), columns_(columns) {
        refs_.reserve(rows + 1);
        refs_.push_back(memory().allocate(rows * sizeof(MatrixRow)));
        for (int y = 0; y < rows; ++y) {
            refs_.push_back(memory().allocate(columns * sizeof(std::int32_t)));
            table()[y] = memory().get(GrassfireRow{refs_.back().value});
        }
    }
    ~Matrix() {
        for (auto it = refs_.rbegin(); it != refs_.rend(); ++it) memory().release(*it);
    }
    Matrix(const Matrix&) = delete;
    Matrix& operator=(const Matrix&) = delete;

    MatrixRow* table() const { return memory().get(LegacyRef<MatrixRow>{refs_[0].value}); }
    void fill(const Grid& cells) {
        for (int y = 0; y < rows_; ++y)
            std::copy_n(cells.data() + y * columns_, columns_, table()[y].get());
    }
    Grid cells() const {
        Grid result;
        for (int y = 0; y < rows_; ++y) {
            const auto* row = table()[y].get();
            result.insert(result.end(), row, row + columns_);
        }
        return result;
    }
private:
    int rows_, columns_;
    std::vector<LegacyRef<void>> refs_;
};

struct TransformOptions { int value, invert; unsigned border; int connectivity; };
struct TransformResult { Grid forward, final; };

// Independent coordinate-based transcription of the x86 neighborhoods.
// 4625A9..4625E4: west, north, north-west, north-east.
// 462699..4626DB: east, south, south-east, south-west.
TransformResult x86_reference(const Grid& input, int rows, int columns, TransformOptions options) {
    const int cap = columns - 1;
    const int boundary = (options.border != 0) == (options.invert != 0) ? cap : 0;
    const int neighbors = options.connectivity == 8 ? 4 : 2;
    const auto at = [=](const Grid& grid, int y, int x) {
        return y < 0 || y >= rows || x < 0 || x >= columns ? boundary : grid[y * columns + x];
    };
    constexpr int forward_offsets[4][2]{{0, -1}, {-1, 0}, {-1, -1}, {-1, 1}};
    constexpr int reverse_offsets[4][2]{{0, 1}, {1, 0}, {1, 1}, {1, -1}};
    Grid forward(rows * columns);
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x) {
            const auto index = y * columns + x;
            if ((input[index] != options.value) == options.invert) continue;
            int distance = cap;
            for (int n = 0; n < neighbors; ++n)
                distance = std::min(distance, 1 + at(forward, y + forward_offsets[n][0], x + forward_offsets[n][1]));
            forward[index] = distance;
        }
    auto final = forward;
    for (int y = rows - 1; y >= 0; --y)
        for (int x = cap; x >= 0; --x) {
            auto& distance = final[y * columns + x];
            if (!distance) continue;
            for (int n = 0; n < neighbors; ++n)
                distance = std::min(distance, 1 + at(final, y + reverse_offsets[n][0], x + reverse_offsets[n][1]));
        }
    return {forward, final};
}

Grid scratch_cells(int rows, int columns) {
    const auto* matrix = memory().get(Grassfire_GetScratch().matrix);
    Grid result;
    for (int y = 0; y < rows; ++y) {
        const auto* row = memory().get(matrix[y]);
        result.insert(result.end(), row, row + columns);
    }
    return result;
}

void transform_case(EnginePlatform& engine) {
    constexpr int rows = 4, columns = 7;
    const Grid sample{
        9, 9, 9, 9, 9, 0, 9,
        9, 9, 9, 9, 9, 9, 9,
        9, 0, 9, 9, 9, 9, 9,
        9, 9, 9, 9, 9, 9, 9,
    };
    const auto xform = engine.find_function<decltype(&Grassfire_Xform)>(0x00462420U);
    require(xform, "typed transform binding");
    Grassfire_Init(rows, columns);
    Matrix input(rows, columns), output(rows, columns);
    const auto call = [&](const MatrixRow* source, const MatrixRow* dest, TransformOptions options) {
        return xform(source, dest, options.value, options.invert, options.border, options.connectivity, rows, columns);
    };
    constexpr TransformOptions diag{0, 0, 0, 8};
    const auto diagonal_result = x86_reference(sample, rows, columns, diag);
    require(diagonal_result.forward[columns + 2] > 1 && diagonal_result.final[columns + 2] == 1,
            "fixture must distinguish retail reverse south-west diagonal");
    for (const auto options : std::array{diag, TransformOptions{0, 0, 0, 4}, TransformOptions{0, 0, 1, 8},
             TransformOptions{0, 1, 0, 8}, TransformOptions{0, 1, 1, 4}, TransformOptions{9, 2, 3, 6}}) {
        input.fill(sample);
        const auto expected = x86_reference(sample, rows, columns, options);
        require(!call(input.table(), output.table(), options) && output.cells() == expected.final &&
                scratch_cells(rows, columns) == expected.forward && input.cells() == sample,
                "rectangular transform differs from stock two-pass reference");
    }
    const Grid no_seed(rows * columns, 9);
    input.fill(no_seed);
    require(!call(input.table(), output.table(), diag) && output.cells() == Grid(rows * columns, columns - 1),
            "no-seed distances must clamp to columns minus one");
    input.fill(sample);
    require(!call(input.table(), input.table(), diag) && input.cells() == diagonal_result.final,
            "exact in-place transform");
    input.fill(sample);
    std::vector<MatrixRow> saved(output.table(), output.table() + rows);
    std::copy_n(input.table(), rows, output.table());
    require(!call(input.table(), output.table(), diag) && output.cells() == diagonal_result.final,
            "two tables naming the same ordered rows are exact in-place");
    std::copy(saved.begin(), saved.end(), output.table());
    input.fill(sample);
    const auto forward = scratch_cells(rows, columns);
    const auto output_before = output.cells();
    const auto reject = [&](auto action) {
        bool refused = false;
        try { action(); } catch (const std::logic_error&) { refused = true; }
        require(refused && scratch_cells(rows, columns) == forward, "invalid transform modified scratch");
    };
    output.table()[0] = input.table()[1];
    reject([&] { (void)call(input.table(), output.table(), diag); });
    output.table()[0] = output.table()[1];
    reject([&] { (void)call(input.table(), output.table(), diag); });
    output.table()[0] = memory().get(Grassfire_GetScratch().copy);
    reject([&] { (void)call(input.table(), output.table(), diag); });
    output.table()[0] = saved[0].get() + 1;
    reject([&] { (void)call(input.table(), output.table(), diag); });
    output.table()[0] = saved[0];
    reject([&] { (void)call(input.table() + 1, output.table(), diag); });
    reject([&] { (void)xform(input.table(), output.table(), 0, 0, 0, 8, columns, rows); });
    require(output.cells() == output_before && input.cells() == sample, "refused transform wrote an external matrix");
    Grassfire_Trash();

    Grassfire_Init(3, 1);
    Matrix narrow(3, 1);
    narrow.fill({5, 0, 5});
    require(!xform(narrow.table(), narrow.table(), 0, 0, 0, 8, 3, 1) && narrow.cells() == Grid(3),
            "single-column cap is zero");
    Grassfire_Trash();
    std::puts("PASS grassfire rectangular two-pass x86 comparison, clamp, and row alias checks");
}

void scratch_case(int rows, int columns) {
    auto& engine = EnginePlatform::current();
    const auto init = engine.find_function<decltype(&Grassfire_Init)>(0x00462390U);
    const auto close = engine.find_function<decltype(&Grassfire_Trash)>(0x00462780U);
    require(init && close, "resolve genuine lifecycle hooks");
    require(!Grassfire_IsInitialized(), "scratch state begins cold");
    init(rows, columns);
    const auto& record = Grassfire_GetScratch();
    require(Grassfire_IsInitialized() && record.rows == rows && record.columns == columns &&
            load_word(memory().resolve(0x007275FCU, 4)) == record.matrix.value,
            "committed stock scratch shape and four-byte matrix reference");
    const auto* matrix = memory().get(record.matrix);
    std::vector<LegacyWord> owned{record.matrix.value};
    const auto check = [&](GrassfireRow ref, int count) {
        require(memory().allocation_size({ref.value}) == static_cast<std::size_t>(count) * 4,
                "wrong scratch allocation extent");
        auto* words = memory().get(ref);
        require(std::all_of(words, words + count, [](int value) { return value == 0; }), "new scratch is not zeroed");
        words[count - 1] = 27;
        owned.push_back(ref.value);
    };
    require(memory().allocation_size({record.matrix.value}) == static_cast<std::size_t>(rows) * 4,
            "one four-byte reference per scratch row");
    for (int row = 0; row < rows; ++row) check(matrix[row], columns);
    check(record.copy, columns);
    check(record.front, columns + 2);
    check(record.back, columns + 2);
    bool refused = false;
    try { init(1, 1); } catch (const std::logic_error&) { refused = true; }
    require(refused && Grassfire_GetScratch().matrix.value == owned.front(), "duplicate init changed live ownership");

    const auto foreign = memory().allocate(static_cast<std::size_t>(columns) * 4);
    auto& row = memory().get(record.matrix)[rows - 1];
    const auto own_row = row;
    row = {foreign.value};
    refused = false;
    try { close(); } catch (const std::logic_error&) { refused = true; }
    require(refused && Grassfire_IsInitialized() && memory().resolve(owned.front(), 1) &&
            memory().resolve(foreign.value, 1), "close must reject foreign same-sized row before freeing anything");
    row = own_row;
    memory().release(foreign);
    close();
    const auto& retired = image<GrassfireScratchRecord>(0x007275ECU);
    require(!Grassfire_IsInitialized() && !retired.matrix && !retired.copy && !retired.front && !retired.back &&
            retired.rows == rows && retired.columns == columns, "close clears references and retains retail dimensions");
    for (auto word : owned) {
        bool released = false;
        try { (void)memory().resolve(word, 1); } catch (const std::out_of_range&) { released = true; }
        require(released, "scratch allocation survived close");
    }
}

void stock_case(const char* path, int width, int height, int rows, int columns) {
    (void)Map_LoadTerrainLayer(path);
    require(map_width() == width && map_height() == height, "read stock terrain dimensions");
    auto* strategy = Strategy_Map_New((map_width() + 7) / 8, (map_height() + 7) / 8, 8);
    require(strategy->field_0x24 == static_cast<unsigned>(rows) && strategy->field_0x28 == static_cast<unsigned>(columns),
            "retail strategy dimension order");
    scratch_case(strategy->field_0x24, strategy->field_0x28);
    Strategy_Map_Delete(strategy);
    Line_Closedown();
    std::printf("PASS grassfire %s: %d rows x %d columns\n", path, rows, columns);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    engine.bind(0x00462390U, &Grassfire_Init);
    engine.bind(0x00462420U, &Grassfire_Xform);
    engine.bind(0x00462780U, &Grassfire_Trash);
    Grassfire_Trash(); // Stock cold-close diagnostic.
    require(image<int>(0x0072772CU) == 0x102, "cold close did not take stock logging path");
    bool refused = false;
    try { (void)Grassfire_GetScratch(); } catch (const std::logic_error&) { refused = true; }
    require(refused, "cold scratch must not expose workspace");
    for (const auto dimension : {0, -1, std::numeric_limits<int>::max()}) {
        refused = false;
        try { Grassfire_Init(dimension, dimension); } catch (const std::out_of_range&) { refused = true; }
        require(refused && !Grassfire_IsInitialized(), "invalid partition dimensions published scratch");
    }
    stock_case("$GAME\\scenario\\FIXED\\M01F\\M01F.map", 60, 60, 8, 8);
    stock_case("$GAME\\scenario\\FIXED\\FGX1\\FGX1.map", 120, 120, 15, 15);
    stock_case("$GAME\\scenario\\FIXED\\M05F\\M05F.map", 100, 128, 16, 13);
    scratch_case(1, 1);
    transform_case(engine);
    std::puts("PASS grassfire zeroing, checked ownership, close and reinitialization");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native grassfire: %s\n", error.what());
    return 1;
}
