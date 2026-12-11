#include "platform/dderrno.h"
#include "core/dk_data.h"

#include "platform/dk_platform.h"

namespace dk {
namespace {


} // namespace

const char* ddstrerror(std::uint32_t result) {
    switch (result) {
    case 0x00000000U: return original_data::str_005DBE4C;
    case 0x80004001U: return original_data::str_005DE490;
    case 0x80004005U: return original_data::str_005DC578;
    case 0x800401F0U: return original_data::str_005DD9CC;
    case 0x8007000EU: return original_data::str_005DDDA8;
    case 0x80070057U: return original_data::str_005DCA18;
    case 0x88760005U: return original_data::str_005DBE78;
    case 0x8876000AU: return original_data::str_005DBF58;
    case 0x88760014U: return original_data::str_005DBFB0;
    case 0x88760028U: return original_data::str_005DC35C;
    case 0x88760037U: return original_data::str_005DC4A4;
    case 0x8876005AU: return original_data::str_005DC5B0;
    case 0x8876005FU: return original_data::str_005DC7B4;
    case 0x88760064U: return original_data::str_005DC828;
    case 0x8876006EU: return original_data::str_005DC890;
    case 0x88760078U: return original_data::str_005DC978;
    case 0x88760082U: return original_data::str_005DC9BC;
    case 0x88760091U: return original_data::str_005DCA70;
    case 0x88760096U: return original_data::str_005DCB14;
    case 0x887600A0U: return original_data::str_005DCBC4;
    case 0x887600AAU: return original_data::str_005DCC2C;
    case 0x887600B4U: return original_data::str_005DCC64;
    case 0x887600CDU: return original_data::str_005DCD10;
    case 0x887600D2U: return original_data::str_005DCD9C;
    case 0x887600D4U: return original_data::str_005DCED8;
    case 0x887600D7U: return original_data::str_005DCE14;
    case 0x887600DCU: return original_data::str_005DCE58;
    case 0x887600DEU: return original_data::str_005DD060;
    case 0x887600E1U: return original_data::str_005DD0FC;
    case 0x887600E6U: return original_data::str_005DD188;
    case 0x887600F0U: return original_data::str_005DD1C8;
    case 0x887600FAU: return original_data::str_005DD2FC;
    case 0x887600FFU: return original_data::str_005DD998;
    case 0x88760104U: return original_data::str_005DD434;
    case 0x88760118U: return original_data::str_005DD540;
    case 0x88760122U: return original_data::str_005DD5C4;
    case 0x88760136U: return original_data::str_005DD634;
    case 0x8876013CU: return original_data::str_005DD6A4;
    case 0x8876013DU: return original_data::str_005DD738;
    case 0x88760140U: return original_data::str_005DD7DC;
    case 0x8876014AU: return original_data::str_005DD8C8;
    case 0x8876014FU: return original_data::str_005DDB70;
    case 0x88760154U: return original_data::str_005DDBF8;
    case 0x8876015EU: return original_data::str_005DDCB4;
    case 0x88760168U: return original_data::str_005DDD48;
    case 0x8876017CU: return original_data::str_005DDE00;
    case 0x8876017EU: return original_data::str_005DDE64;
    case 0x88760180U: return original_data::str_005DDEAC;
    case 0x88760183U: return original_data::str_005DDF88;
    case 0x88760190U: return original_data::str_005DC310;
    case 0x8876019AU: return original_data::str_005DE0B0;
    case 0x887601A4U: return original_data::str_005DE12C;
    case 0x887601AEU: return original_data::str_005DE1B4;
    case 0x887601B3U: return original_data::str_005DC0C8;
    case 0x887601B8U: return original_data::str_005DE21C;
    case 0x887601C2U: return original_data::str_005DE278;
    case 0x887601CCU: return original_data::str_005DE34C;
    case 0x887601D6U: return original_data::str_005DE390;
    case 0x887601E0U: return original_data::str_005DE3D8;
    case 0x887601EAU: return original_data::str_005DE44C;
    case 0x887601FEU: return original_data::str_005DE4C4;
    case 0x88760208U: return original_data::str_005DE51C;
    case 0x88760219U: return original_data::str_005DE5CC;
    case 0x8876021CU: return original_data::str_005DE610;
    case 0x88760230U: return original_data::str_005DE6EC;
    case 0x88760231U: return original_data::str_005DC8DC;
    case 0x88760232U: return original_data::str_005DC428;
    case 0x88760233U: return original_data::str_005DCFE4;
    case 0x88760234U: return original_data::str_005DDFF0;
    case 0x88760235U: return original_data::str_005DD0C0;
    case 0x88760236U: return original_data::str_005DE048;
    case 0x88760237U: return original_data::str_005DC280;
    case 0x88760238U: return original_data::str_005DCD40;
    case 0x88760239U: return original_data::str_005DD1EC;
    case 0x8876023AU: return original_data::str_005DC6BC;
    case 0x8876023BU: return original_data::str_005DC618;
    case 0x8876023CU: return original_data::str_005DD4A4;
    case 0x8876023DU: return original_data::str_005DD4F0;
    case 0x8876023EU: return original_data::str_005DBEBC;
    case 0x8876023FU: return original_data::str_005DCCE0;
    case 0x88760240U: return original_data::str_005DCF94;
    case 0x88760241U: return original_data::str_005DDF1C;
    case 0x88760242U: return original_data::str_005DD36C;
    case 0x88760243U: return original_data::str_005DCAB8;
    case 0x88760244U: return original_data::str_005DD870;
    case 0x88760245U: return original_data::str_005DC500;
    case 0x88760246U: return original_data::str_005DD940;
    case 0x88760247U: return original_data::str_005DC058;
    case 0x88760248U: return original_data::str_005DDA6C;
    case 0x88760249U: return original_data::str_005DC00C;
    case 0x8876024AU: return original_data::str_005DCF58;
    case 0x8876024BU: return original_data::str_005DE68C;
    case 0x8876024CU: return original_data::str_005DC74C;
    case 0x8876024DU: return original_data::str_005DDB20;
    case 0x8876024EU: return original_data::str_005DE580;
    case 0x8876024FU: return original_data::str_005DD280;
    case 0x88760250U: return original_data::str_005DCB4C;
    case 0x8876026CU: return original_data::str_005DC39C;
    case 0x88760280U: return original_data::str_005DC150;
    case 0x88760294U: return original_data::str_005DC1E4;
    case 0x887602A8U: return original_data::str_005DDABC;
    default: return original_data::str_005DE748;
    }
}

} // namespace dk
