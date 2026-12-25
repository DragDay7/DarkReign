#pragma once

// The standalone Linux link does not contain the Detours instrumentation.
#define DK_HIT(name) ((void)0)
