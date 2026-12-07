#pragma once

#include <cstdint>

namespace dk {

struct ExpressionContext;
using IParseDomain = ExpressionContext;
struct IParseVariable;
struct IParseField;
struct IParseStructure;
struct C_LIST_CELL;

using IParseCharacterClass = std::int32_t (*)(std::int8_t);

void IParse_Report(const char* message, std::int32_t severity);
void* IParse_Get_Runtime_Struct_Field(IParseDomain* domain, const char* name);
std::int32_t IParse_Is_OK_Char_Not_Float(std::int8_t ch);
void IParse_Save_Only_Alpha_Numeric(char** source, IParseCharacterClass classify);
void IParse_Parse_New_Command(const char* source, std::int32_t* count, std::int32_t* integers,
                                        double* reals, char (*tokens)[0x50], std::int32_t* kinds);
IParseDomain* IParse_New_Domain();
std::int32_t IParse_Parse_File(const char* filename, IParseDomain* domain);
std::int32_t IParse_Find_Char_Type(std::int8_t ch);
std::int32_t IParse_Read_Next_String(const char* source, std::int32_t* position,
                                              std::int32_t end, char* output);
std::int32_t IParse_Variable_Match(IParseDomain* domain, const char* word);
std::int32_t IParse_Read_Until_String(const char* source, std::int32_t* position,
                                               std::int32_t end, const char* delimiter, char** output);
std::int32_t parse_declaration(const char* source, std::int32_t* position,
                                         std::int32_t end, IParseDomain* domain, std::int32_t kind,
                                         const char* word, char** declaration);
IParseStructure* IParse_Get_New_Struct(const char* name);
IParseVariable* IParse_Get_New_Variable(std::int32_t kind, const char* name);
std::int32_t IParse_Parse_Char(IParseDomain* domain, std::int32_t count,
                                        const std::int32_t* integers, const double* reals,
                                        const char (*tokens)[0x50], const std::int32_t* kinds);
std::int32_t IParse_Assign_To_Variable(IParseDomain* domain, const char* name, std::int32_t count,
                                                 const std::int32_t* integers, const double* reals,
                                                 const char (*tokens)[0x50], const std::int32_t* kinds);
std::int32_t IParse_Parse_Pound_Define(IParseDomain* domain, std::int32_t count,
                                                 const std::int32_t* integers, const double* reals,
                                                 const char (*tokens)[0x50], const std::int32_t* kinds);
std::int32_t IParse_Add_Next_Field(IParseStructure* structure, std::int32_t* position,
                                              std::uint32_t unused, const std::int32_t* integers,
                                              const char (*tokens)[0x50]);
IParseField* IParse_Get_New_Field(std::int32_t kind, const char* name);
void IParse_Append_Field_To_Structure(IParseStructure* structure, std::int32_t* position,
                                                std::uint32_t unused, const char (*tokens)[0x50],
                                                std::int32_t kind, std::uint32_t size);
std::int32_t IParse_Parse_Struct_Array(IParseDomain* domain, const char* type, std::int32_t count,
                                                 const std::int32_t* integers, const double* reals,
                                                 const char (*tokens)[0x50], const std::int32_t* kinds);
std::int32_t IParse_Parse_Conditional_Code(const char* source, std::int32_t* position,
                                                     std::int32_t end, IParseDomain* domain, std::int32_t count,
                                                     const std::int32_t* integers, const double* reals,
                                                     const char (*tokens)[0x50], const std::int32_t* kinds);
std::int32_t IParse_Search_For_Next_Declaration(const char* source, std::int32_t* position,
                                                           std::int32_t end, IParseDomain* domain, char* output);
std::int32_t IParse_Find_Matched_Bracket(const char* source, std::int32_t position, std::int32_t end);
char* IParse_Get_Termination_String(std::int32_t kind, char* output);
void IParse_Trash_Domain(IParseDomain* domain);
void IParse_Trash_Variables(IParseVariable* first);
void IParse_Trash_Field_Definitions(IParseField* first);
void IParse_Trash_Structs(IParseStructure* first);
std::int8_t IParse_Get_Runtime_Char(IParseDomain* domain, const char* name, std::int32_t* error);
std::int32_t IParse_Get_Runtime_Int(IParseDomain* domain, const char* name, std::int32_t* error);
double IParse_Get_Runtime_Float(IParseDomain* domain, const char* name, std::int32_t* error);
double IParse_Get_Runtime_Double(IParseDomain* domain, const char* name, std::int32_t* error);
char* IParse_Get_Runtime_String(IParseDomain* domain, const char* name, std::int32_t* error, char* output);
char* IParse_Allocate_And_Get_Runtime_String(IParseDomain* domain, const char* name, std::int32_t* error);
std::int8_t IParse_Get_Runtime_Char_Field(IParseDomain* domain, const char* name, std::int32_t* error);
std::int32_t IParse_Get_Runtime_Int_Field(IParseDomain* domain, const char* name, std::int32_t* error);
double IParse_Get_Runtime_Float_Field(IParseDomain* domain, const char* name, std::int32_t* error);
double IParse_Get_Runtime_Double_Field(IParseDomain* domain, const char* name, std::int32_t* error);
char* IParse_Get_Runtime_String_Field(IParseDomain* domain, const char* name, std::int32_t* error, char* output);
std::int32_t IParse_Get_Struct_Array_Element_Count(IParseDomain* domain, const char* name, std::int32_t* error);
C_LIST_CELL* IParse_Append_Path(IParseDomain* domain, const char* path);

} // namespace dk

// 00421A00 remains native: the false/no-else branch can read an unwritten offset.
// 00422420 is the actual char-getter prologue; the matcher labels its interior.
