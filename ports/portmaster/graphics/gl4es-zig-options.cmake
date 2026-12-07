# Include through CMAKE_PROJECT_gl4es_INCLUDE for the pinned diagnostic build.
# Clang 20 rejects the upstream GLX stubs' `return NULL` for void/integer
# signatures. Downgrade the two diagnostics only for that translation unit.
cmake_language(DEFER CALL set_property
    SOURCE "${CMAKE_SOURCE_DIR}/src/glx/glx_stubs.c"
    TARGET_DIRECTORY GL APPEND PROPERTY COMPILE_OPTIONS
    -Wno-error=return-mismatch -Wno-error=int-conversion)
