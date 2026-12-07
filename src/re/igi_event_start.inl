IGI_InitEventInfo();
IGI_SetupZones();
IGI_InitScrollLists();
IGI_ChangeMfdMode(1);
if (at<std::uint8_t>(0x00747914U) & 1) IGI_TurnDebugModeOn();
IGI_CalcGroupsFromUnitData();
