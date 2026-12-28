# The Freaks Beat engine. Plain C++17, no JUCE, no plugin code: the counter and the rings (Circuit.h), the scales (Scales.h), the
# presets (Presets.h) and the whole engine: song position, inputs, keys, notes (Engine).

add_library(fbt_engine STATIC src/Engine.cpp)
target_include_directories(fbt_engine PUBLIC include)
target_compile_features(fbt_engine PUBLIC cxx_std_17)
# Everything is counted in whole numbers. This keeps the note times (floating point) from differing between processors too.
target_compile_options(fbt_engine PRIVATE -ffp-contract=off)

if(FBT_BUILD_TESTS)
    add_executable(fbt_engine_test tests/engine_test.cpp)
    target_link_libraries(fbt_engine_test PRIVATE fbt_engine)
    target_compile_options(fbt_engine_test PRIVATE -ffp-contract=off)
    add_test(NAME engine COMMAND fbt_engine_test)
endif()
