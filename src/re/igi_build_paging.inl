void __fastcall IGI_ZHandlerBUPGUP(int event) {
    DK_HIT(IGI_ZHandlerBUPGUP);
    page_build_list(event, 0x28, -250);
}

void __fastcall IGI_ZHandlerBUPGDN(int event) {
    DK_HIT(IGI_ZHandlerBUPGDN);
    page_build_list(event, 0x29, 250);
}
