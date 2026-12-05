#pragma once

#include <cstdlib>
#include <iostream>

// Always-active test assertion macro: remains enabled in BOTH Debug and Release (-DNDEBUG) builds.
#define LIGHTCAM_CHECK(expr)                                                               \
    do {                                                                                   \
        if (!(expr)) {                                                                     \
            std::cerr << "[FAIL] LIGHTCAM_CHECK failed: " #expr                            \
                      << " at " << __FILE__ << ":" << __LINE__ << "\n";                    \
            std::exit(1);                                                                  \
        }                                                                                  \
    } while (false)
