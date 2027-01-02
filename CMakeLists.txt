cmake_minimum_required(VERSION 3.22)

# flutter_package/pubspec.yaml is the single source of truth for the version.
# It is what pub.dev publishes, what names the release tag the prebuilt
# Android libraries are attached to, and what math_sdk_version() reports.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/flutter_package/pubspec.yaml"
)
file(
  STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/flutter_package/pubspec.yaml"
  MATHSDK_VERSION_LINE
  REGEX "^version:"
  LIMIT_COUNT 1
)
if(NOT MATHSDK_VERSION_LINE)
  message(FATAL_ERROR "No `version:` found in flutter_package/pubspec.yaml.")
endif()
string(REGEX REPLACE "^version:[ \t]*" "" MATHSDK_VERSION "${MATHSDK_VERSION_LINE}")
string(STRIP "${MATHSDK_VERSION}" MATHSDK_VERSION)

# project(VERSION) only accepts numeric components, so a pre-release or build
# suffix (0.2.0-beta.1) is stripped for CMake's own version. The full string
# is kept for math_sdk_version().
string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" MATHSDK_VERSION_NUMERIC "${MATHSDK_VERSION}")
if(NOT MATHSDK_VERSION_NUMERIC)
  message(FATAL_ERROR "Unparseable version in flutter_package/pubspec.yaml: ${MATHSDK_VERSION}")
endif()

project(MathSDK VERSION "${MATHSDK_VERSION_NUMERIC}" LANGUAGES CXX)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(MATHSDK_BUILD_TESTS "Build the MathSDK native tests" ON)
set(
  MATHSDK_SYMENGINE_SOURCE_DIR
  "${CMAKE_CURRENT_SOURCE_DIR}/.deps/symengine"
  CACHE PATH
  "Path to the pinned SymEngine source"
)
set(
  MATHSDK_BOOST_ROOT
  "${CMAKE_CURRENT_SOURCE_DIR}/.deps/boost_1_80_0"
  CACHE PATH
  "Path to the pinned Boost headers"
)

if(NOT EXISTS "${MATHSDK_SYMENGINE_SOURCE_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "SymEngine source not found: ${MATHSDK_SYMENGINE_SOURCE_DIR}")
endif()
if(NOT EXISTS "${MATHSDK_BOOST_ROOT}/boost/multiprecision/cpp_int.hpp")
  message(FATAL_ERROR "Boost headers not found: ${MATHSDK_BOOST_ROOT}")
endif()

set(INTEGER_CLASS boostmp CACHE STRING "SymEngine integer backend" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build SymEngine statically" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "Disable upstream tests in MathSDK builds" FORCE)
set(BUILD_BENCHMARKS OFF CACHE BOOL "Disable SymEngine benchmarks" FORCE)
set(WITH_COTIRE OFF CACHE BOOL "Disable deprecated cotire support" FORCE)
set(WITH_SYMENGINE_THREAD_SAFE ON CACHE BOOL "Enable thread-safe SymEngine RCP" FORCE)
set(WITH_SYMENGINE_RCP ON CACHE BOOL "Use SymEngine's own RCP, never Teuchos" FORCE)
set(Boost_NO_SYSTEM_PATHS ON CACHE BOOL "Use the pinned Boost headers" FORCE)
set(Boost_INCLUDE_DIR "${MATHSDK_BOOST_ROOT}" CACHE PATH "Boost include path" FORCE)
set(BOOST_ROOT "${MATHSDK_BOOST_ROOT}" CACHE PATH "Boost root" FORCE)

add_subdirectory(
  "${MATHSDK_SYMENGINE_SOURCE_DIR}"
  "${CMAKE_CURRENT_BINARY_DIR}/_deps/symengine-build"
  EXCLUDE_FROM_ALL
)
# native/src/bounded_parser.cpp and native/src/bounded_expand.cpp compile these
# files with limits and with exact decimals.
get_target_property(MATHSDK_SYMENGINE_SOURCES symengine SOURCES)
list(REMOVE_ITEM MATHSDK_SYMENGINE_SOURCES parser/parser.cpp parser/parser.tab.cc expand.cpp)
# Compiles a copy of the file with each `before`, a regular expression, as the
# `after` that follows it.
function(mathsdk_change_symengine source)
  set(original "${MATHSDK_SYMENGINE_SOURCE_DIR}/symengine/${source}")
  set(copy "${CMAKE_CURRENT_BINARY_DIR}/symengine_changed/${source}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
  file(READ "${original}" text)
  string(REPLACE "\r\n" "\n" text "${text}")
  set(changed "${text}")
  set(at 1)
  while(at LESS ARGC)
    math(EXPR next "${at} + 1")
    set(previous "${changed}")
    string(REGEX REPLACE "${ARGV${at}}" "${ARGV${next}}" changed "${changed}")
    if(changed STREQUAL previous)
      message(FATAL_ERROR "SymEngine's ${source} no longer has what MathSDK changes in it")
    endif()
    math(EXPR at "${at} + 2")
  endwhile()
  unset(previous)
  string(PREPEND changed "#include \"${CMAKE_CURRENT_SOURCE_DIR}/native/src/inverse_cotangent.h\"\n#include <symengine/eval_double.h>\n")
  if(EXISTS "${copy}")
    file(READ "${copy}" previous)
  endif()
  if(NOT changed STREQUAL "${previous}")
    file(WRITE "${copy}" "${changed}")
  endif()
  list(TRANSFORM MATHSDK_SYMENGINE_SOURCES REPLACE "^${source}$" "${copy}")
  set(MATHSDK_SYMENGINE_SOURCES "${MATHSDK_SYMENGINE_SOURCES}" PARENT_SCOPE)
endfunction()
# SymEngine has acot(-1) as 3*pi/4 and acot(-1.0) as atan(1/x), which is -pi/4.
# These copies have the first one everywhere.
mathsdk_change_symengine(eval_double.cpp "(std)?::atan\\(1(\\.0)? / " "mathsdk::acot(")
mathsdk_change_symengine(real_double.cpp "std::atan\\(1\\.0 / " "mathsdk::acot(")
mathsdk_change_symengine(
  infinity.cpp
  "return zero;(\n        } else {\n            throw DomainError\\(\"acot )"
  "return s.is_negative() ? RCP<const Basic>(pi) : RCP<const Basic>(zero);\\1"
)
# These work out every factor or term one by one, and gamma(10**8) does not end.
mathsdk_change_symengine(
  mp_boost.cpp
  "\"mp_class.h\"" "<symengine/mp_class.h>"
  "(void mp_fac_ui[^{]*{\n)"
  "\\1    mathsdk::check_size(static_cast<double>(n), 1000, \"a factorial\");\n"
  "(integer_class mp_primorial[^{]*{\n)"
  "\\1    mathsdk::check_size(static_cast<double>(n), 100000, \"a primorial\");\n"
)
mathsdk_change_symengine(
  ntheory.cpp
  "(RCP<const Number> bernoulli[^{]*{\n)"
  "\\1    mathsdk::check_size(static_cast<double>(n), 200, \"a Bernoulli number\");\n"
  "(RCP<const Number> harmonic[^{]*{\n)"
  "\\1    mathsdk::check_size(static_cast<double>(n), 1000, \"a harmonic number\");\n"
)
mathsdk_change_symengine(
  ntheory_funcs.cpp
  "(        unsigned int num\n)"
  "        mathsdk::check_size(eval_double(*arg), 1e9, \"primepi\");\n\\1"
)
mathsdk_change_symengine(integer.cpp "SymEngineException[(]\"as_" "NotImplementedError(\"as_")
# gamma(25/2) needs 3*5*...*23, which does not fit in the int it has there.
mathsdk_change_symengine(
  functions.cpp
  "    int j = 1;(\n    for [(]int i = 3; i < 2 [*] k->as_int)"
  "    mathsdk::check_size(k->as_int(), 1000, \"gamma\");\n    integer_class j(1);\\1"
  "(    // Only special values are being evaluated\n)(    if [(]is_a<Integer>[(][*]s[)][)] {)"
  "\\1    if (is_a<Integer>(*mul(i2, s))) {\n        mathsdk::check_size(eval_double(*s), 100, \"an incomplete gamma\");\n    }\n\\2"
  "(            // TODO: implement unpolarfy to handle this case\n            return make_rcp<const )LowerGamma"
  "\\1UpperGamma"
  "(            rational_class a[(]0[)], f[(]r, den[)];\n)"
  "            mathsdk::check_size(mp_get_d(num) / mp_get_d(den), 1000, \"polygamma\");\n\\1"
)
# The cube root in Cardano's formula is that of 0 when delta0 is 0, and then the
# formula divides by it: x**3 = a had 0 as its solution. The coefficients come
# unexpanded, which hides that 0 and never ends for (x - b - 1)**4 = a.
mathsdk_change_symengine(
  solve.cpp
  "(#include <symengine/solve.h>)" "\\1\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/native/src/triple_center_cubic.h\""
  "(    auto b = )(div[(]coeffs.2., a[)])(, c = )(div[(]coeffs.1., a[)])(, d = )(div[(]coeffs.0., a[)])"
  "\\1expand(\\2)\\3expand(\\4)\\5expand(\\6)"
  "(auto delta0 = )(sub[^;]*);" "\\1mathsdk::without_hidden_zeros(expand(\\2));"
  "(auto delta1\n            = )(add[^;]*);" "\\1expand(\\2);"
  "(        )(} else {\n            auto temp = sqrt[(])"
  "\\1} else if (eq(*delta0, *zero)) {
            auto roots = mathsdk::triple_center_roots(b, expand(div(neg(delta1), i27)));
            root1 = roots[0];
            root2 = roots[1];
            root3 = roots[2];
        \\2"
  "(auto a = )(div[(]coeffs.3., lc[)])(, b = )(div[(]coeffs.2., lc[)])(, c = )(div[(]coeffs.1., lc[)])(,\n *d = )(div[(]coeffs.0., lc[)])"
  "\\1expand(\\2)\\3expand(\\4)\\5expand(\\6)\\7expand(\\8)"
  "(auto e = )(sub[^;]*);" "\\1expand(\\2);"
  "(auto ff = )(sub[^;]*);" "\\1mathsdk::without_hidden_zeros(expand(\\2));"
  "(auto g = )(sub[^;]*);" "\\1expand(\\2);"
  "sub[(]([^,]*), aby4[)]" "add(\\1, neg(aby4))"
  "neg[(]aby4[)]" "expand(neg(aby4))"
)
set_target_properties(symengine PROPERTIES SOURCES "${MATHSDK_SYMENGINE_SOURCES}")
set(MATHSDK_BOOST_USER_CONFIG BOOST_USER_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/native/src/boost_user_config.h")
target_compile_definitions(symengine PRIVATE ${MATHSDK_BOOST_USER_CONFIG})
if(MSVC)
  set(MATHSDK_POWER_LIMIT "/FI${CMAKE_CURRENT_SOURCE_DIR}/native/src/power_limit.h")
else()
  set(MATHSDK_POWER_LIMIT "SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/native/src/power_limit.h\"")
endif()
target_compile_options(symengine PRIVATE "${MATHSDK_POWER_LIMIT}")

if(APPLE)
  add_library(mathsdk STATIC)
else()
  add_library(mathsdk SHARED)
endif()

target_sources(mathsdk PRIVATE
  native/src/math_sdk.cpp
  native/src/step_trace.cpp
  native/src/bounded_parser.cpp
  native/src/bounded_expand.cpp
  native/src/expression_steps.cpp
  native/src/calculus_steps.cpp
  native/src/algebra_steps.cpp
  native/src/asymptotics.cpp
  native/src/differential_equations.cpp
  native/src/function_study.cpp
  native/src/linear_algebra.cpp
  native/src/series_convergence.cpp
  native/src/growth.cpp
  native/src/implicit_derivative.cpp
  native/src/integral_rules.cpp
  native/src/interval.cpp
  native/src/letter_polynomials.cpp
  native/src/limit_steps.cpp
  native/src/mixed_equations.cpp
  native/src/nonlinear_systems.cpp
  native/src/numeric_integral.cpp
  native/src/parametric_equations.cpp
  native/src/partial_fractions.cpp
  native/src/symbolic_integral.cpp
  native/src/precise_value.cpp
  native/src/radical_equations.cpp
  native/src/real_zeros.cpp
  native/src/sampling.cpp
  native/src/exponential_equations.cpp
  native/src/factorials.cpp
  native/src/inequalities.cpp
  native/src/trigonometric_equations.cpp
  native/src/wrapped_equations.cpp
)
target_compile_features(mathsdk PRIVATE cxx_std_17)
target_compile_options(mathsdk PRIVATE "${MATHSDK_POWER_LIMIT}")
target_compile_definitions(mathsdk PRIVATE
  MATHSDK_BUILD
  MATHSDK_VERSION="${MATHSDK_VERSION}"
  # Boost 1.80 redefines std::numeric_limits<__float128>, which libstdc++ 14+
  # already provides; MathSDK never uses __float128.
  BOOST_CSTDFLOAT_NO_LIBQUADMATH_SUPPORT
  ${MATHSDK_BOOST_USER_CONFIG}
)
target_include_directories(mathsdk
  PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/native/include>"
    "$<INSTALL_INTERFACE:include>"
  PRIVATE
    "${MATHSDK_SYMENGINE_SOURCE_DIR}"
    "${MATHSDK_SYMENGINE_SOURCE_DIR}/symengine/utilities/fast_float/include"
    "${CMAKE_CURRENT_BINARY_DIR}/_deps/symengine-build"
    "${MATHSDK_BOOST_ROOT}"
)
target_link_libraries(mathsdk PRIVATE symengine)
add_dependencies(mathsdk symengine)
if(TARGET teuchos)
  add_dependencies(mathsdk teuchos)
endif()
if(ANDROID)
  set(
    MATHSDK_MIMALLOC_SOURCE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/.deps/mimalloc"
    CACHE PATH
    "Path to the pinned mimalloc source"
  )
  if(NOT EXISTS "${MATHSDK_MIMALLOC_SOURCE_DIR}/src/static.c")
    message(FATAL_ERROR "mimalloc source not found: ${MATHSDK_MIMALLOC_SOURCE_DIR}")
  endif()
  enable_language(C)
  # An archive, so that --exclude-libs also hides operator new and delete.
  add_library(mathsdk_allocator STATIC
    "${MATHSDK_MIMALLOC_SOURCE_DIR}/src/static.c"
    native/src/allocator.cpp
  )
  target_compile_features(mathsdk_allocator PRIVATE c_std_11 cxx_std_17)
  target_compile_definitions(mathsdk_allocator PRIVATE MI_STATIC_LIB)
  target_include_directories(mathsdk_allocator PRIVATE
    "${MATHSDK_MIMALLOC_SOURCE_DIR}/include"
  )
  target_link_libraries(mathsdk PRIVATE mathsdk_allocator)
endif()
if(UNIX AND NOT APPLE)
  target_link_options(mathsdk PRIVATE "LINKER:--exclude-libs,ALL")
endif()
if(ANDROID)
  # Google Play requires 16 KB pages; NDKs before r28 link with 4 KB ones.
  target_link_options(mathsdk PRIVATE "LINKER:-z,max-page-size=16384")
endif()
set_target_properties(mathsdk PROPERTIES
  # With gnu++17, GCC has __float128 and Boost's lambert_w does not compile.
  CXX_EXTENSIONS OFF
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN YES
)

include(GNUInstallDirs)
install(
  TARGETS mathsdk
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
install(
  FILES native/include/mathsdk/math_sdk.h
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/mathsdk"
)

if(MATHSDK_BUILD_TESTS)
  enable_testing()
  add_executable(mathsdk_test native/tests/math_sdk_test.cpp)
  target_compile_features(mathsdk_test PRIVATE cxx_std_17)
  target_link_libraries(mathsdk_test PRIVATE mathsdk)
  if(MSVC)
    # Its main() is so long that optimizing it takes five minutes, and without that
    # its variables do not fit in the stack.
    target_compile_options(mathsdk_test PRIVATE /Od)
    target_link_options(mathsdk_test PRIVATE /STACK:8388608)
  endif()
  target_compile_definitions(mathsdk_test PRIVATE
    MATHSDK_EXPECTED_VERSION="${MATHSDK_VERSION}"
  )
  add_test(NAME mathsdk_test COMMAND mathsdk_test)

  add_executable(leithold_test native/tests/leithold_test.cpp)
  target_compile_features(leithold_test PRIVATE cxx_std_17)
  target_link_libraries(leithold_test PRIVATE mathsdk)
  add_test(NAME leithold_test COMMAND leithold_test)

  add_executable(limits_and_integrals_test native/tests/limits_and_integrals_test.cpp)
  target_compile_features(limits_and_integrals_test PRIVATE cxx_std_17)
  target_link_libraries(limits_and_integrals_test PRIVATE mathsdk)
  add_test(NAME limits_and_integrals_test COMMAND limits_and_integrals_test)

  add_executable(inequalities_test native/tests/inequalities_test.cpp)
  target_compile_features(inequalities_test PRIVATE cxx_std_17)
  target_link_libraries(inequalities_test PRIVATE mathsdk)
  add_test(NAME inequalities_test COMMAND inequalities_test)

  add_executable(function_study_test native/tests/function_study_test.cpp)
  target_compile_features(function_study_test PRIVATE cxx_std_17)
  target_link_libraries(function_study_test PRIVATE mathsdk)
  add_test(NAME function_study_test COMMAND function_study_test)

  add_executable(linear_algebra_test native/tests/linear_algebra_test.cpp)
  target_compile_features(linear_algebra_test PRIVATE cxx_std_17)
  target_link_libraries(linear_algebra_test PRIVATE mathsdk)
  add_test(NAME linear_algebra_test COMMAND linear_algebra_test)

  add_executable(series_convergence_test native/tests/series_convergence_test.cpp)
  target_compile_features(series_convergence_test PRIVATE cxx_std_17)
  target_link_libraries(series_convergence_test PRIVATE mathsdk)
  add_test(NAME series_convergence_test COMMAND series_convergence_test)

  add_executable(differential_equations_test native/tests/differential_equations_test.cpp)
  target_compile_features(differential_equations_test PRIVATE cxx_std_17)
  target_link_libraries(differential_equations_test PRIVATE mathsdk)
  add_test(NAME differential_equations_test COMMAND differential_equations_test)

  add_executable(chosen_methods_test native/tests/chosen_methods_test.cpp)
  target_compile_features(chosen_methods_test PRIVATE cxx_std_17)
  target_link_libraries(chosen_methods_test PRIVATE mathsdk)
  add_test(NAME chosen_methods_test COMMAND chosen_methods_test)
endif()
