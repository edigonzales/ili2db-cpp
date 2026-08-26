# Ili2dbBaseline.cmake — pinned dependency baselines for ili2db-cpp.
#
# These commits are normative. They correspond to the current Phase 21
# packaging baseline recorded in docs/reference-baseline.md. The older
# analysis snapshot in 11-source-baseline.md remains historical.
#
#   ilic-fork: e901af64247082b5164252b675d87bd7a2aa829d
#   iox-cpp:   c82fd5f5a2cd8c1a06eef7b98f492055fb954460
#
# Do not upgrade silently. An upgrade is its own change with:
#   1. a public API check against 08-class-and-api-specification.md,
#   2. the phase 0 dependency canaries run on all three platforms,
#   3. an update of docs/reference-baseline.md.

include_guard(GLOBAL)

set(ILI2DB_ILIC_BASELINE_COMMIT "e901af64247082b5164252b675d87bd7a2aa829d")
set(ILI2DB_IOX_BASELINE_COMMIT "c82fd5f5a2cd8c1a06eef7b98f492055fb954460")

set(ILI2DB_ILIC_GIT_REPOSITORY "https://github.com/edigonzales/ilic-fork.git")
set(ILI2DB_IOX_GIT_REPOSITORY "https://github.com/edigonzales/iox-cpp.git")

# Overridable pins (e.g. a consumer needs to test a candidate upgrade).
set(ILI2DB_ILIC_GIT_TAG "${ILI2DB_ILIC_BASELINE_COMMIT}" CACHE STRING
    "ilic-fork commit used by the controlled FetchContent fallback")
set(ILI2DB_IOX_GIT_TAG "${ILI2DB_IOX_BASELINE_COMMIT}" CACHE STRING
    "iox-cpp commit used by the controlled FetchContent fallback")

# Local checkout overrides for offline/developer builds. The directories are
# used read-only: ili2db-cpp never modifies its dependencies.
set(ILIC_SOURCE_DIR "" CACHE PATH
    "Local ilic-fork checkout (read-only); takes precedence over fetching")
set(IOX_SOURCE_DIR "" CACHE PATH
    "Local iox-cpp checkout (read-only); takes precedence over fetching")
