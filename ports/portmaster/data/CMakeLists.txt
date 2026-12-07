add_library(darkreign_portmaster_data STATIC gog_data.cpp pe32.cpp sha256.cpp)
target_compile_features(darkreign_portmaster_data PUBLIC cxx_std_20)
target_include_directories(darkreign_portmaster_data PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
