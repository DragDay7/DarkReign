#pragma once

namespace dk {

struct AIP;
struct ExpressionContext;

void* AIP_Load_Account(ExpressionContext* domain, AIP* aip, const char* name);
void AIP_Load_UCP(ExpressionContext* domain, AIP* aip);
void AIP_Load_Force_Matching(ExpressionContext* domain, AIP* aip);
void AIP_Load_Building_Matching(ExpressionContext* domain, AIP* aip);
void AIP_Load_Unit_Match_Ups(ExpressionContext* domain, AIP* aip);
AIP* AIP_load_AIP(const char* filename);
void AIP_Delete(AIP* aip);

} // namespace dk
