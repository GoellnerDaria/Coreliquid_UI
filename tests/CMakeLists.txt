# One executable per test file.
function(coreliquid_add_test name)
    add_executable(tst_${name} tst_${name}.cpp)
    target_link_libraries(tst_${name} PRIVATE ${ARGN} Qt6::Test coreliquid_warnings)
    add_test(NAME ${name} COMMAND tst_${name})
endfunction()

coreliquid_add_test(protocol coreliquid_core)
coreliquid_add_test(curve coreliquid_core)
coreliquid_add_test(builtincurves coreliquid_core)
coreliquid_add_test(diagnostics coreliquid_core)
coreliquid_add_test(profilestore coreliquid_core)
coreliquid_add_test(drafts coreliquid_core)
coreliquid_add_test(driver coreliquid_core)
coreliquid_add_test(problems coreliquid_core)
coreliquid_add_test(readings coreliquid_core)
coreliquid_add_test(autostart coreliquid_core)
coreliquid_add_test(session coreliquid_core)

# These need widgets; the offscreen platform means no display.
coreliquid_add_test(theme coreliquid_widgets)
coreliquid_add_test(curveeditor coreliquid_widgets)
coreliquid_add_test(ui coreliquid_widgets)
target_compile_definitions(tst_ui PRIVATE
        CORELIQUID_ICON="${CMAKE_SOURCE_DIR}/resources/icons/coreliquid.svg")
set_tests_properties(theme curveeditor ui PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
