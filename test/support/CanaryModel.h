#pragma once

// Shared minimal INTERLIS model used by the phase 0 dependency canaries.
//
// Deliberately tiny: each test in the project shows exactly one semantics
// (07-test-and-compatibility-strategy.md §2).
//
// Notes on the pinned baseline (recorded behaviour, verified against the
// INTERLIS 2 standard):
//  - ilic-fork's grammar requires MODEL headers to carry AT and VERSION;
//    "MODEL X (en) =" alone is rejected (ILIC-SYN-MISMATCHED-INPUT).
//  - INTERLIS 2 attribute semantics: plain "name : TEXT*40;" is optional
//    (0..1), "MANDATORY" yields 1..1. iox-cpp's IlicModelIndex reports both
//    consistently (verified in the iox canary).

#include <string>

namespace ili2db {
namespace test {

inline const char* canaryModelUri() { return "CanaryModel.ili"; }

inline std::string canaryModelSource() {
    return "INTERLIS 2.3;\n"
           "\n"
           "MODEL CanaryModel (en)\n"
           "  AT \"mailto:ili2db-cpp@example.invalid\" VERSION \"2026-08-23\" =\n"
           "  TOPIC Objects =\n"
           "    CLASS Thing =\n"
           "      id : MANDATORY TEXT*10;\n"
           "      name : TEXT*40;\n"
           "    END Thing;\n"
           "  END Objects;\n"
           "END CanaryModel.\n";
}

} // namespace test
} // namespace ili2db
