#pragma once

namespace dk {

using BriefingWidth = int (*)(int character);
using BriefingLine = void (*)(const char* line);
using BriefingRule = int (*)(const char* text, int priority);

int brf_loadbriefing_japan(const char* filename, int section, int width, BriefingWidth measure, BriefingLine emit);
int brf_loadbriefing_world(const char* filename, int section, int width, BriefingWidth measure, BriefingLine emit);
int brf_loadbriefing(const char* filename, int section, int width, BriefingWidth measure, BriefingLine emit);
void brf_shutdown();
void brf_addcustomrule(const char* text, int priority);
void brf_clearcustomrules();
int brf_rulecount();
void brf_enumrules(BriefingRule callback);

} // namespace dk
