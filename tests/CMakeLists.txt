# One executable per test file; keep them GUI-less so CI needs no display.
add_executable(tst_protocol tst_protocol.cpp)
target_link_libraries(tst_protocol PRIVATE coreliquid_core Qt6::Test coreliquid_warnings)
add_test(NAME protocol COMMAND tst_protocol)
