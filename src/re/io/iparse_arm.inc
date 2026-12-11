#include "io/iparse_records.h"
#include "core/engine_trace.h"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

namespace dk {
namespace {

using std::string_view;
using Int = std::int32_t;
enum Kind : Int { integer = 1, single = 2, real = 3, character = 4, array = 8, string = 10 };

void release(void* ptr) noexcept { dk_free(&ptr); }
using Allocation = std::unique_ptr<void, decltype(&release)>;

Allocation allocate(std::uint32_t size) {
    auto* ptr = dk_calloc(1, size);
    if (!ptr) throw std::bad_alloc();
    return {ptr, release};
}

Allocation copy(string_view value) {
    auto result = allocate(static_cast<std::uint32_t>(value.size() + 1));
    if (!value.empty()) std::memcpy(result.get(), value.data(), value.size());
    return result;
}

template<class T>
T* lookup(T* node, string_view name) {
    for (; node; node = node->next.get()) if (name == node->name.get()) return node;
    return nullptr;
}

void free_variable(IParseVariable* node) noexcept {
    release(node->name.get());
    release(node->data.get());
    release(node);
}

void free_structure(IParseStructure* node) noexcept {
    for (auto* field = node->fields.get(); field;) {
        auto* next = field->next.get();
        release(field->name.get());
        release(field);
        field = next;
    }
    release(node->name.get());
    release(node);
}

bool digit(char ch) { return ch >= '0' && ch <= '9'; }
bool alpha(char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_'; }
bool space(char ch) { return ch == ' ' || ch == '\t' || ch == '\v' || ch == '\f' || ch == '\r' || ch == '\n'; }

std::string join(string_view path, string_view name) {
    if (path.empty()) return std::string(name);
    return std::string(path) + (path.back() == '\\' || path.back() == '/' ? "" : "\\") + std::string(name);
}

constexpr std::size_t max_file_size = 1024 * 1024;

bool read_file(const std::string& path, std::string& content) {
    auto& engine = portmaster::EnginePlatform::current();
    const auto close = [&engine](std::FILE* file) { engine.close_asset_stream(file); };
    std::unique_ptr<std::FILE, decltype(close)> stream(nullptr, close);
    try {
        stream.reset(engine.open_asset_stream(path.c_str()));
    } catch (const std::system_error& error) {
        if (error.code() == std::errc::no_such_file_or_directory) return false;
        throw;
    }
    content.clear();
    char buffer[4096];
    while (const auto size = std::fread(buffer, 1, sizeof(buffer), stream.get())) {
        if (content.size() + size > max_file_size) throw std::runtime_error(path + ": IParse input exceeds 1 MiB");
        content.append(buffer, size);
    }
    if (std::ferror(stream.get())) throw std::runtime_error(path + ": IParse read failed");
    return true;
}

struct Token {
    enum Type { end, word, number, quoted, punctuation } type{};
    string_view text;
    unsigned line{};
};

class Parser {
public:
    Parser(IParseDomain& domain, string_view path, string_view source, unsigned depth)
        : domain_(domain), path_(path), source_(source), depth_(depth) { advance(); }

    void parse() {
        while (token_.type != Token::end) {
            const auto line = token_.line;
            const auto command = name();
            if (command == "#include") {
                if (token_.line != line) fail("missing #include filename");
                const auto filename = take(Token::quoted, "quoted include");
                end_directive(line, "additional include tokens");
                include(filename);
            } else if (command == "#define") {
                if (token_.line != line) fail("missing #define name");
                const auto symbol = identifier();
                if (token_.line != line) fail("missing #define value");
                if (token_.type == Token::quoted) {
                    const auto value = take(Token::quoted, "string");
                    end_directive(line, "additional #define tokens");
                    auto data = copy(value);
                    auto* var = variable(string, symbol);
                    var->integer = static_cast<Int>(value.size() + 1);
                    var->data = static_cast<char*>(data.release());
                } else {
                    const auto value = numeric();
                    end_directive(line, "unsupported #define expression");
                    scalar(value.integral ? integer : real, symbol, value);
                }
            } else if (command == "struct") {
                structure();
            } else if (const auto kind = primitive(command); kind == integer || kind == single || kind == real) {
                const auto symbol = identifier();
                expect("=");
                const auto value = numeric();
                expect(";");
                scalar(kind, symbol, value);
            } else if (auto* definition = lookup(domain_.structures.get(), command)) {
                data_array(*definition);
            } else {
                fail("unsupported declaration '" + std::string(command) + "'");
            }
        }
    }

private:
    struct Numeric { double value; bool integral; };

    [[noreturn]] void fail(const std::string& message) const {
        throw std::runtime_error(std::string(path_) + ":" + std::to_string(token_.line) + ": IParse: " + message);
    }

    void advance() {
        while (pos_ < source_.size()) {
            const char ch = source_[pos_];
            if (space(ch)) {
                if (ch == '\n' || (ch == '\r' && source_.substr(pos_, 2) != "\r\n")) ++line_;
                ++pos_;
            } else if (source_.substr(pos_, 2) == "//") {
                const auto end = source_.find_first_of("\r\n", pos_);
                pos_ = end == source_.npos ? source_.size() : end;
            } else if (source_.substr(pos_, 2) == "/*") {
                const auto end = source_.find("*/", pos_ + 2);
                if (end == source_.npos) fail("unterminated block comment");
                for (; pos_ < end; ++pos_) {
                    if (source_[pos_] == '\n' || (source_[pos_] == '\r' && source_.substr(pos_, 2) != "\r\n"))
                        ++line_;
                }
                pos_ += 2;
            } else {
                break;
            }
        }
        token_ = {Token::end, {}, line_};
        if (pos_ == source_.size()) return;
        // DOS text EOF is a terminator, not a declaration.
        if (source_[pos_] == '\x1a') {
            if (source_.substr(pos_ + 1).find_first_not_of(" \r\n\t\x1a") != source_.npos)
                fail("unexpected text after DOS EOF");
            pos_ = source_.size();
            return;
        }
        const auto start = pos_;
        const char ch = source_[pos_++];
        if (alpha(ch) || ch == '#') {
            while (pos_ < source_.size() && (alpha(source_[pos_]) || digit(source_[pos_]))) ++pos_;
            token_.type = Token::word;
        } else if (digit(ch) || ch == '.') {
            while (pos_ < source_.size() && (digit(source_[pos_]) || source_[pos_] == '.')) ++pos_;
            token_.type = Token::number;
        } else if (ch == '"') {
            const auto end = source_.find_first_of("\"\r\n", pos_);
            if (end == source_.npos || source_[end] != '"') fail("unterminated string");
            token_.type = Token::quoted;
            token_.text = source_.substr(pos_, end - pos_);
            if (token_.text.find('\0') != token_.text.npos) fail("embedded NUL in string");
            pos_ = end + 1;
            return;
        } else {
            token_.type = Token::punctuation;
        }
        token_.text = source_.substr(start, pos_ - start);
    }

    string_view take(Token::Type type, const char* expected) {
        if (token_.type != type) fail(std::string("expected ") + expected);
        const auto result = token_.text;
        advance();
        return result;
    }

    string_view name() { return take(Token::word, "declaration or identifier"); }

    string_view identifier() {
        if (token_.type != Token::word || !alpha(token_.text.front())) fail("expected identifier");
        return name();
    }

    bool is(string_view text) const { return token_.type != Token::quoted && token_.text == text; }

    void expect(string_view text) {
        if (!is(text)) fail("expected '" + std::string(text) + "'");
        advance();
    }

    void end_directive(unsigned line, const char* message) const {
        if (token_.type != Token::end && token_.line == line) fail(message);
    }

    Kind primitive(string_view name) const {
        if (name == "int") return integer;
        if (name == "float") return single;
        if (name == "double") return real;
        if (name == "char") return character;
        return static_cast<Kind>(0);
    }

    Numeric numeric() {
        double sign = 1;
        if (is("-") || is("+")) {
            if (is("-")) sign = -1;
            advance();
        }
        if (token_.type == Token::word) {
            const auto symbol = identifier();
            const auto* var = lookup(domain_.variables.get(), symbol);
            if (!var || var->kind < integer || var->kind > real)
                fail("unknown numeric symbol '" + std::string(symbol) + "'");
            return {sign * (var->kind == integer ? var->integer : var->real), var->kind == integer};
        }
        const auto text = take(Token::number, "decimal number or numeric symbol");
        double value{};
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, value, std::chars_format::fixed);
        if (result.ec != std::errc{} || result.ptr != end) fail("invalid decimal number");
        const bool integral = text.find('.') == text.npos;
        if (integral) to_integer(sign * value);
        return {sign * value, integral};
    }

    Int to_integer(double value) const {
        value = std::trunc(value);
        if (value < std::numeric_limits<Int>::min() || value > std::numeric_limits<Int>::max())
            fail("integer out of range");
        return static_cast<Int>(value);
    }

    Int positive_size(Numeric value) const {
        if (!value.integral || value.value <= 0) fail("expected positive integral capacity");
        return to_integer(value.value);
    }

    IParseVariable* variable(Kind kind, string_view symbol) {
        auto label = copy(symbol);
        auto owner = allocate(sizeof(IParseVariable));
        auto* var = static_cast<IParseVariable*>(owner.get());
        var->kind = kind;
        var->name = static_cast<char*>(label.release());
        var->next = domain_.variables;
        domain_.variables = var;
        ++domain_.word00;
        owner.release();
        return var;
    }

    void scalar(Kind kind, string_view symbol, Numeric value) {
        const auto integral = to_integer(value.value);
        if (kind == single && std::abs(value.value) > std::numeric_limits<float>::max())
            fail("float scalar out of range");
        auto* var = variable(kind, symbol);
        var->integer = integral;
        var->real = value.value;
    }

    void structure() {
        auto label = copy(identifier());
        expect("{");
        auto owner = allocate(sizeof(IParseStructure));
        auto* result = static_cast<IParseStructure*>(owner.get());
        result->name = static_cast<char*>(label.release());
        result->next = domain_.structures;
        domain_.structures = result;
        ++domain_.word08;
        owner.release();
        auto* link = &result->fields;
        while (!is("}")) {
            auto kind = primitive(identifier());
            if (!kind) fail("unsupported structure field type");
            auto field_name = copy(identifier());
            std::uint32_t size = kind == real ? 8 : kind == character ? 1 : 4;
            if (kind == character && is("[")) {
                advance();
                if (token_.type != Token::number) fail("string field size must be a decimal integer literal");
                size = positive_size(numeric());
                expect("]");
                kind = string;
            } else if (kind == character) {
                fail("unsupported char field; expected char array");
            }
            expect(";");
            if (size > max_file_size - result->size) fail("structure exceeds size limit");
            auto owned_field = allocate(sizeof(IParseField));
            auto* field = static_cast<IParseField*>(owned_field.get());
            field->kind = kind;
            field->size = size;
            field->name = static_cast<char*>(field_name.release());
            result->size += size;
            *link = field;
            link = &field->next;
            owned_field.release();
        }
        if (!result->fields) fail("empty structure");
        expect("}");
        expect(";");
    }

    void data_array(IParseStructure& definition) {
        const auto symbol = identifier();
        expect("[");
        const auto capacity = positive_size(numeric());
        expect("]");
        expect(";");
        expect("#DATA");
        const auto bytes = std::uint64_t(definition.size) * capacity;
        if (bytes > 16 * max_file_size) fail("array exceeds allocation limit");
        auto data = allocate(static_cast<std::uint32_t>(bytes));
        auto* dest = static_cast<char*>(data.get());
        Int count = 0;
        while (!is("#END_DATA")) {
            if (count == capacity) fail("too many rows for array '" + std::string(symbol) + "'");
            for (auto* field = definition.fields.get(); field; field = field->next.get()) {
                if (field->kind == string) {
                    const auto value = take(Token::quoted, "quoted data field");
                    if (value.size() >= field->size) fail("data string does not fit its field");
                    if (!value.empty()) std::memcpy(dest, value.data(), value.size());
                } else {
                    // The legacy double-field writer uses the first raw literal,
                    // not the expression result. Only a decimal literal is ported.
                    if (field->kind == real &&
                        (token_.type != Token::number || token_.text.find('.') == token_.text.npos))
                        fail("unsupported double field; expected unsigned decimal literal");
                    const auto value = numeric().value;
                    if (field->kind == integer) {
                        const auto narrowed = to_integer(value);
                        std::memcpy(dest, &narrowed, sizeof(narrowed));
                    } else if (field->kind == single) {
                        if (std::abs(value) > std::numeric_limits<float>::max()) fail("float field out of range");
                        const auto narrowed = static_cast<float>(value);
                        std::memcpy(dest, &narrowed, sizeof(narrowed));
                    } else {
                        std::memcpy(dest, &value, sizeof(value));
                    }
                }
                expect(field->next ? "," : ";");
                dest += field->size;
            }
            ++count;
        }
        expect("#END_DATA");
        auto* var = variable(array, symbol);
        var->structure = &definition;
        var->elements = count;
        var->data = static_cast<char*>(data.release());
    }

    void include(string_view name) {
        if (name.empty() || name.find_first_of("\\/:") != name.npos) fail("expected bare include filename");
        if (depth_ == 16) fail("include nesting limit exceeded");
        // AI_MakeFilename checks the active scenario directory, then the
        // game's AIP directory. The caller owns these retail path slots.
        auto& memory = portmaster::EnginePlatform::current().memory();
        for (const auto va : {0x0074E81CU, 0x0074DFF4U}) {
            constexpr std::size_t path_capacity = 260;
            const string_view slot(reinterpret_cast<const char*>(memory.resolve(va, path_capacity)), path_capacity);
            const auto length = slot.find('\0');
            if (length == slot.npos) fail("unterminated include search path");
            if (!length) continue;
            const auto path = join(slot.substr(0, length), name);
            std::string contents;
            if (read_file(path, contents)) {
                Parser(domain_, path, contents, depth_ + 1).parse();
                return;
            }
        }
        fail("missing include '" + std::string(name) + "'");
    }

    IParseDomain& domain_;
    string_view path_, source_;
    unsigned depth_;
    std::size_t pos_{};
    unsigned line_{1};
    Token token_{};
};

struct FieldAddress { char* data{}; Int kind{}; };

FieldAddress find_field(IParseDomain* domain, string_view name) {
    const auto open = name.find('[');
    if (open == name.npos) return {};
    const auto close = name.find("].", open + 1);
    if (close == name.npos) return {};
    Int index{};
    const auto limit = name.data() + close;
    const auto result = std::from_chars(name.data() + open + 1, limit, index);
    if (result.ec != std::errc{} || result.ptr != limit || index < 0) return {};
    const auto* var = lookup(domain->variables.get(), name.substr(0, open));
    if (!var || var->kind != array || index >= var->elements) return {};
    const auto* definition = var->structure.get();
    auto* data = var->data.get() + static_cast<std::size_t>(index) * definition->size;
    for (auto* field = definition->fields.get(); field; field = field->next.get()) {
        if (name.substr(close + 2) == field->name.get()) return {data, field->kind};
        data += field->size;
    }
    return {};
}

template<class T>
T get_field(IParseDomain* domain, const char* name, Int* error, Kind kind) {
    const auto field = find_field(domain, name);
    if (!field.data || field.kind != kind) {
        *error = -1;
        return static_cast<T>(-1);
    }
    T value;
    std::memcpy(&value, field.data, sizeof(value));
    *error = 0;
    return value;
}

} // namespace

IParseDomain* __fastcall IParse_New_Domain() {
    DK_HIT(IParse_New_Domain);
    auto* domain = static_cast<IParseDomain*>(allocate(sizeof(IParseDomain)).release());
    domain->paths.modified = -999;
    return domain;
}

C_LIST_CELL* __fastcall IParse_Append_Path(IParseDomain* domain, const char* path) {
    DK_HIT(IParse_Append_Path);
    if (!path || !*path) throw std::invalid_argument("IParse path must not be empty");
    auto directory = copy(join(path, ""));
    auto* cell = static_cast<C_LIST_CELL*>(allocate(sizeof(C_LIST_CELL)).release());
    auto& paths = domain->paths;
    cell->data = directory.release();
    cell->previous = paths.tail;
    if (paths.tail) paths.tail->next = cell;
    else paths.head = cell;
    paths.tail = cell;
    ++paths.count;
    paths.modified = -999;
    return cell;
}

Int __fastcall IParse_Parse_File(const char* filename, IParseDomain* domain) {
    DK_HIT(IParse_Parse_File);
    if (!domain || !filename || !*filename) throw std::invalid_argument("IParse requires a domain and filename");
    std::string path, contents;
    bool found = false;
    for (auto* cell = domain->paths.head.get(); cell && !found; cell = cell->next.get()) {
        path = join(static_cast<const char*>(cell->data.get()), filename);
        found = read_file(path, contents);
    }
    if (!found) {
        path = filename;
        if (!read_file(path, contents)) return 10;
    }
    auto* old_var = domain->variables.get();
    auto* old_struct = domain->structures.get();
    try {
        Parser(*domain, path, contents, 0).parse();
    } catch (...) {
        while (domain->variables.get() != old_var) {
            auto* var = domain->variables.get();
            domain->variables = var->next;
            --domain->word00;
            free_variable(var);
        }
        while (domain->structures.get() != old_struct) {
            auto* structure = domain->structures.get();
            domain->structures = structure->next;
            --domain->word08;
            free_structure(structure);
        }
        throw;
    }
    return 0;
}

void __fastcall IParse_Trash_Domain(IParseDomain* domain) {
    DK_HIT(IParse_Trash_Domain);
    if (!domain) return;
    auto* var = domain->variables.get();
    while (var) {
        auto* next = var->next.get();
        free_variable(var);
        var = next;
    }
    auto* structure = domain->structures.get();
    while (structure) {
        auto* next = structure->next.get();
        free_structure(structure);
        structure = next;
    }
    auto* cell = domain->paths.head.get();
    while (cell) {
        auto* next = cell->next.get();
        release(cell->data.get());
        release(cell);
        cell = next;
    }
    release(domain);
}

void* __fastcall IParse_Get_Runtime_Struct_Field(IParseDomain* domain, const char* name) {
    DK_HIT(IParse_Get_Runtime_Struct_Field);
    return find_field(domain, name).data;
}

Int __fastcall IParse_Get_Runtime_Int(IParseDomain* domain, const char* name, Int* error) {
    DK_HIT(IParse_Get_Runtime_Int);
    const auto* var = lookup(domain->variables.get(), name);
    const bool valid = var && var->kind == integer;
    *error = valid ? 0 : -1;
    return valid ? var->integer : -1;
}

double __fastcall IParse_Get_Runtime_Float(IParseDomain* domain, const char* name, Int* error) {
    DK_HIT(IParse_Get_Runtime_Float);
    const auto* var = lookup(domain->variables.get(), name);
    const bool valid = var && (var->kind == single || var->kind == real);
    *error = valid ? 0 : -1;
    return valid ? var->real : -1.0;
}

double __fastcall IParse_Get_Runtime_Double(IParseDomain* domain, const char* name, Int* error) {
    DK_HIT(IParse_Get_Runtime_Double);
    const auto* var = lookup(domain->variables.get(), name);
    const bool valid = var && var->kind == real;
    *error = valid ? 0 : -1;
    return valid ? var->real : -1.0;
}

char* __fastcall IParse_Get_Runtime_String(IParseDomain* domain, const char* name, Int* error, char* output) {
    DK_HIT(IParse_Get_Runtime_String);
    const auto* var = lookup(domain->variables.get(), name);
    const bool valid = var && var->kind == string;
    *error = valid ? 0 : -1;
    return valid ? std::strcpy(output, var->data.get()) : nullptr;
}

char* __fastcall IParse_Allocate_And_Get_Runtime_String(IParseDomain* domain, const char* name, Int* error) {
    DK_HIT(IParse_Allocate_And_Get_Runtime_String);
    const auto* var = lookup(domain->variables.get(), name);
    const bool valid = var && var->kind == string;
    *error = valid ? 0 : -1;
    return valid ? static_cast<char*>(copy(var->data.get()).release()) : nullptr;
}

Int __fastcall IParse_Get_Runtime_Int_Field(IParseDomain* domain, const char* name, Int* error) {
    DK_HIT(IParse_Get_Runtime_Int_Field);
    return get_field<Int>(domain, name, error, integer);
}

double __fastcall IParse_Get_Runtime_Float_Field(IParseDomain* domain, const char* name, Int* error) {
    DK_HIT(IParse_Get_Runtime_Float_Field);
    return get_field<float>(domain, name, error, single);
}

double __fastcall IParse_Get_Runtime_Double_Field(IParseDomain* domain, const char* name, Int* error) {
    DK_HIT(IParse_Get_Runtime_Double_Field);
    return get_field<double>(domain, name, error, real);
}

char* __fastcall IParse_Get_Runtime_String_Field(IParseDomain* domain, const char* name, Int* error, char* output) {
    DK_HIT(IParse_Get_Runtime_String_Field);
    const auto field = find_field(domain, name);
    const bool valid = field.data && field.kind == string;
    *error = valid ? 0 : -1;
    return valid ? std::strcpy(output, field.data) : nullptr;
}

Int __fastcall IParse_Get_Struct_Array_Element_Count(IParseDomain* domain, const char* name, Int* error) {
    DK_HIT(IParse_Get_Struct_Array_Element_Count);
    const auto* var = lookup(domain->variables.get(), name);
    const bool valid = var && var->kind == array;
    *error = valid ? 0 : -1;
    return valid ? var->elements : -1;
}

} // namespace dk
