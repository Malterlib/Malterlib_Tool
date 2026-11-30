cmake_minimum_required(VERSION 4.5)
project(t C)

# A compile-only dependency on a static library that links another privately
add_library(c STATIC c.c)
add_library(b STATIC b.c)
target_link_libraries(b PRIVATE c)
add_executable(app1 app1.c)
target_link_libraries(app1 PRIVATE $<COMPILE_ONLY:b>)

# A static library that links an object library privately
add_library(o OBJECT o.c)
add_library(s STATIC s.c)
target_link_libraries(s PRIVATE o)
add_executable(app2 app2.c)
target_link_libraries(app2 PRIVATE s)

# A static library that links an object library only through its interface, whose objects CMake doesn't link
add_library(o3 OBJECT o3.c)
add_library(s3 STATIC s3.c)
set_target_properties(s3 PROPERTIES OPTIMIZE_DEPENDENCIES ON)
target_link_libraries(s3 INTERFACE o3)
add_executable(app3 app3.c)
target_link_libraries(app3 PRIVATE s3)

# A static library with the objects of an object library that it uses compile only, which OPTIMIZE_DEPENDENCIES prunes
add_library(o4 OBJECT o4.c)
add_library(s4 STATIC s4.c $<TARGET_OBJECTS:o4>)
set_target_properties(s4 PROPERTIES OPTIMIZE_DEPENDENCIES ON)
target_link_libraries(s4 PRIVATE $<COMPILE_ONLY:o4>)
add_executable(app4 app4.c)
target_link_libraries(app4 PRIVATE s4)

# A static library with the objects of an object library in its sources, which the executable also depends on
add_library(o5 OBJECT o5.c)
add_library(s5 STATIC s5.c $<TARGET_OBJECTS:o5>)
add_executable(app5 app5.c)
target_link_libraries(app5 PRIVATE s5)
add_dependencies(app5 o5)

# System include directories are searched after the others, for the target and for a source
add_executable(app6 app6.c app6b.c)
target_include_directories(app6 SYSTEM PRIVATE sysinc)
target_include_directories(app6 PRIVATE inc)
target_include_directories(app6 SYSTEM PRIVATE sysinc2)
set_source_files_properties(app6b.c PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/sysinc2;${CMAKE_CURRENT_SOURCE_DIR}/inc2")

# Definitions forwarded to the compiler, which it applies after those of the driver
add_executable(app7 app7.c)
target_compile_options(app7 PRIVATE "SHELL:-Xclang -D -DDRIVER=2 -Xclang FORWARDED=1" "SHELL:-Xclang -UORDER" -DORDER=1)

# Clang applies the definitions of the driver of the whole command line first, then those of -Xpreprocessor and -Wp, and
# last those of -Xclang
if(NOT WIN32)
  add_executable(app10 app10.c)
  target_compile_options(app10 PRIVATE "SHELL:-Xclang -DSEL1=1" "SHELL:-Xclang -DSEL2=1 -Xpreprocessor -DSEL2=2" "-Wp,-DSEL3=3")
  set_source_files_properties(app10.c PROPERTIES COMPILE_OPTIONS "-DSEL1=2;-DSEL3=4" COMPILE_FLAGS "-Xclang -D -Xclang SEL4=4 -DSEL4=5")
endif()


# An option takes its operand across the target, the source and its file set, and a forwarded C standard applies last
add_executable(app15 app15.c)
target_compile_options(app15 PRIVATE "SHELL:-Xclang -std=gnu89" "SHELL:-Xclang -D")
set_source_files_properties(app15.c PROPERTIES COMPILE_OPTIONS "-Xclang;VALUE15=123;-std=gnu11")
target_sources(app15 PRIVATE FILE_SET fs15 TYPE SOURCES FILES app15b.c)
set_source_files_properties(app15b.c PROPERTIES COMPILE_OPTIONS "-Xclang;VALUE15=0;-Xclang;-D")
set_property(FILE_SET fs15 TARGET app15 PROPERTY COMPILE_OPTIONS "SHELL:-Xclang SPLIT=1")

# Frameworks among the include directories of a target and of a file set are searched with -F
if(NOT WIN32)
  add_executable(app17 app17.c)
  target_include_directories(app17 PRIVATE fw/Demo17.framework)
  target_sources(app17 PRIVATE FILE_SET fs17 TYPE SOURCES FILES app17b.c)
  set_property(FILE_SET fs17 TARGET app17 PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/fw2/Other17.framework")
endif()

# A macro of the target that sources define differently or undefine is defined for each source
add_executable(app18 app18.c app18b.c app18c.c)
target_compile_definitions(app18 PRIVATE FOO18=1)
set_source_files_properties(app18b.c PROPERTIES COMPILE_DEFINITIONS FOO18=2)
set_source_files_properties(app18c.c PROPERTIES COMPILE_OPTIONS -UFOO18)

# A framework in a system directory is searched as a system framework, whose headers don't warn
if(NOT WIN32)
  add_executable(app19 app19.c)
  target_include_directories(app19 SYSTEM PRIVATE sysfw sysfw/Sys19.framework)
  target_compile_options(app19 PRIVATE -Wall -Werror)
endif()

# C17 is a C language of targets
if(NOT WIN32)
  add_executable(app20 app20.c)
  target_compile_options(app20 PRIVATE -std=c17)
endif()

# Generated headers in system include directories: one that CMake writes when it configures and one that the build generates
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gen22c/conf22.h" "#define CONF22 22\n")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen22b/built22.h"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/built22.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen22b/built22.h"
  DEPENDS built22.h.in)
add_executable(app22 app22.c "${CMAKE_CURRENT_BINARY_DIR}/gen22b/built22.h")
target_include_directories(app22 SYSTEM PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen22c" "${CMAKE_CURRENT_BINARY_DIR}/gen22b")

# The same in include directories that aren't system ones
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gen23c/conf23.h" "#define CONF23 23\n")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen23b/built23.h"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/built23.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen23b/built23.h"
  DEPENDS built23.h.in)
add_executable(app23 app23.c "${CMAKE_CURRENT_BINARY_DIR}/gen23b/built23.h")
target_include_directories(app23 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen23c" "${CMAKE_CURRENT_BINARY_DIR}/gen23b")

# A static library that passes on the objects of an object library through its interface, also to native targets
add_library(o24 OBJECT o24.c)
add_library(s24 STATIC s24.c)
target_link_libraries(s24 INTERFACE $<TARGET_OBJECTS:o24>)
add_executable(app24 app24.c)
target_link_libraries(app24 PRIVATE s24)

# The C standard of the driver applies after one forwarded to the preprocessor, and one forwarded to the compiler last
if(NOT WIN32)
  add_executable(app25 app25.c)
  target_compile_options(app25 PRIVATE "-Wp,-std=c11" -std=c89)
endif()

# An interface library with sources is a target, also when its name starts as the dashboard targets of CTest do
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen26/exp26.h"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/exp26.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen26/exp26.h"
  DEPENDS exp26.h.in)
add_library(ExperimentalHeaders26 INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/gen26/exp26.h")
target_include_directories(ExperimentalHeaders26 INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/gen26")
add_executable(app26 app26.c)
target_link_libraries(app26 PRIVATE ExperimentalHeaders26)

# -Xarch_ gives the driver an option only when it compiles for that architecture, for a target and for a file set
if(NOT WIN32)
  add_executable(app27 app27.c)
  target_compile_options(app27 PRIVATE -DARCH27=0 "SHELL:-Xarch_x86_64 -DARCH27=1" "SHELL:-Xarch_arm64 -DARCH27=2"
    "SHELL:-Xarch_i386 -DARCH27=3" "SHELL:-Xarch_arm64e -DARCH27=4" "SHELL:-Xarch_device -DARCH27=5" "SHELL:-Xarch_host -DHOST27=1"
    "SHELL:-Xarch_aarch64 -Wp,-DWP27=1" "SHELL:-Xarch_amd64 -UHOST27"
    # A selector is a triple of Clang, so the names that CMake has for the architectures of MSVC select nothing
    "SHELL:-Xarch_x64 -DNEVER27=1" "SHELL:-Xarch_ARM64 -DNEVER27=2" "SHELL:-Xarch_X86 -DNEVER27=3" "SHELL:-Xarch_x86 -DNEVER27=4"
    "SHELL:-Xarch_x86_64-pc-linux -DTRIPLE27=1" "SHELL:-Xarch_arm64-apple-darwin -DTRIPLE27=2" "SHELL:-Xarch_i686-linux-gnu -DTRIPLE27=3"
    "SHELL:-Xarch_arm64e-apple-darwin -DTRIPLE27=4")
  target_sources(app27 PRIVATE FILE_SET fs27 TYPE SOURCES FILES app27b.c)
  set_property(FILE_SET fs27 TARGET app27 PROPERTY COMPILE_OPTIONS "SHELL:-Xarch_x86_64 -DONLY_X86_27=1" "SHELL:-Xarch_arm64 -UARCH27")
endif()

# An imported object library in the directory of a target doesn't hide the built one whose objects an interface passes on
add_subdirectory(sub29)
add_library(o29 OBJECT o29.c)
add_library(i29 INTERFACE)
target_link_libraries(i29 INTERFACE $<TARGET_OBJECTS:o29>)

# -ansi and --std are standards of the driver, where the last one applies, for a target and for sources
if(NOT WIN32)
  add_executable(app28 app28.c app28c.c app28d.c)
  target_compile_options(app28 PRIVATE -std=gnu11 --ansi)
  target_sources(app28 PRIVATE FILE_SET fs28 TYPE SOURCES FILES app28b.c)
  set_property(FILE_SET fs28 TARGET app28 PROPERTY COMPILE_OPTIONS --std=c99)
  set_source_files_properties(app28c.c PROPERTIES COMPILE_OPTIONS "--std;c11")
  set_source_files_properties(app28d.c PROPERTIES COMPILE_OPTIONS "-std=gnu17;-ansi")
endif()

# A static library whose interface passes on some of the objects of an object library, and only to static libraries, so that
# no target links them
add_library(o30 OBJECT o30a.c o30b.c)
add_library(s30 STATIC s30.c)
target_link_libraries(s30 INTERFACE "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,STATIC_LIBRARY>:$<TARGET_OBJECTS:o30,SOURCE_FILES:${CMAKE_CURRENT_SOURCE_DIR}/o30a.c>>")
add_executable(app30 app30.c)
target_link_libraries(app30 PRIVATE s30)

# The objects that an interface names only for static libraries aren't linked by an executable, which can define their
# symbols itself
add_library(o31 OBJECT o31.c)
add_library(s31 STATIC s31.c)
target_link_libraries(s31 INTERFACE "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,STATIC_LIBRARY>:$<TARGET_OBJECTS:o31>>")
add_executable(app31 app31.c)
target_link_libraries(app31 PRIVATE s31)

# Nor does a static library that links such a library take some of the objects for linked
add_library(w32 STATIC w32.c)
target_link_libraries(w32 PRIVATE s30)
add_executable(app32 app32.c)
target_link_libraries(app32 PRIVATE w32)

# Some of the objects of an object library that is in the archive of the static library as a whole
add_library(o33 OBJECT o33a.c o33b.c)
add_library(s33 STATIC s33.c)
target_link_libraries(s33 PRIVATE o33)
target_link_libraries(s33 INTERFACE "$<TARGET_OBJECTS:o33,SOURCE_FILES:${CMAKE_CURRENT_SOURCE_DIR}/o33a.c>")
add_executable(app33 app33.c)
target_link_libraries(app33 PRIVATE s33)

# C23 is a C language of targets, with the declarations of POSIX on Linux as for the others
if(NOT WIN32)
  add_executable(app34 app34.c)
  target_compile_options(app34 PRIVATE -std=c23)
endif()

# Nor are the objects that a static library links privately only as a static library in its archive or linked by an executable
add_library(o35 OBJECT o35.c)
add_library(s35 STATIC s35.c)
target_link_libraries(s35 PRIVATE "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,STATIC_LIBRARY>:$<TARGET_OBJECTS:o35>>")
add_executable(app35 app35.c)
target_link_libraries(app35 PRIVATE s35)

# Nor those of an interface library that only a static library links
add_library(o36 OBJECT o36.c)
add_library(i36 INTERFACE)
target_link_libraries(i36 INTERFACE $<TARGET_OBJECTS:o36>)
add_library(s36 STATIC s36.c)
target_link_libraries(s36 PRIVATE "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,STATIC_LIBRARY>:i36>")
add_executable(app36 app36.c)
target_link_libraries(app36 PRIVATE s36)

# A static library passes on the objects that an interface library in its link interface names, also to native targets
add_library(o37 OBJECT o37.c)
add_library(i37 INTERFACE)
target_link_libraries(i37 INTERFACE $<TARGET_OBJECTS:o37>)
add_library(s37 STATIC s37.c)
target_link_libraries(s37 INTERFACE i37)
add_executable(app37 app37.c)
target_link_libraries(app37 PRIVATE s37)

# And those that it links privately itself, which aren't in its archive
add_library(o38 OBJECT o38.c)
add_library(s38 STATIC s38.c)
target_link_libraries(s38 PRIVATE $<TARGET_OBJECTS:o38>)
add_executable(app38 app38.c)
target_link_libraries(app38 PRIVATE s38)

# Nothing links the objects of an object library that an object library links, where it is linked itself or its objects
# are named. The targets define a function of d39 themselves.
add_library(d39 OBJECT d39.c)
add_library(o39 OBJECT o39.c)
target_link_libraries(o39 PRIVATE d39)
add_library(s39 STATIC s39.c)
target_link_libraries(s39 INTERFACE $<TARGET_OBJECTS:o39>)
add_executable(app39 app39.c)
target_link_libraries(app39 PRIVATE s39)
add_executable(app40 app39.c)
target_link_libraries(app40 PRIVATE o39 s39)

# The objects that an object library has among its sources are only built before it: neither it nor the targets that
# link it link them, so a subset of an object library is fine there. app41 defines the function of o41a itself.
add_library(o41 OBJECT o41a.c o41b.c)
add_library(w41 OBJECT w41.c "$<TARGET_OBJECTS:o41,SOURCE_FILES:${CMAKE_CURRENT_SOURCE_DIR}/o41a.c>")
add_executable(app41 app41.c)
target_link_libraries(app41 PRIVATE w41)

# The objects that an object library links are linked by the targets that link it, also a subset that the target
# completes to the whole object library
add_library(b42 OBJECT b42a.c b42b.c)
add_library(a42 OBJECT a42.c)
target_link_libraries(a42 PRIVATE "$<TARGET_OBJECTS:b42,SOURCE_FILES:${CMAKE_CURRENT_SOURCE_DIR}/b42a.c>")
add_executable(app42 app42.c)
target_link_libraries(app42 PRIVATE a42 "$<TARGET_OBJECTS:b42,SOURCE_FILES:${CMAKE_CURRENT_SOURCE_DIR}/b42b.c>")

# A static library passes on the objects that an entry of its link interface names for every target, also when another
# entry depends on the target that links
add_library(o43 OBJECT o43.c)
add_library(i43 INTERFACE)
add_library(s43 STATIC s43.c)
target_link_libraries(s43 PRIVATE $<TARGET_OBJECTS:o43> "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:i43>")
add_executable(app43 app43.c)
target_link_libraries(app43 PRIVATE s43)

# The long forms of -D and -U of the drivers of GCC and Clang
if(NOT WIN32)
  add_executable(app44 app44.c)
  target_compile_definitions(app44 PRIVATE KEY44=1)
  set_property(SOURCE app44.c PROPERTY COMPILE_OPTIONS "--undefine-macro=KEY44;--define-macro=DEF44=44;--define-macro;DEF44B=2")
endif()

# The objects that INTERFACE_LINK_LIBRARIES_DIRECT of a library adds to the targets that link it
add_library(o45 OBJECT o45.c)
add_library(i45 INTERFACE)
set_property(TARGET i45 PROPERTY INTERFACE_LINK_LIBRARIES_DIRECT $<TARGET_OBJECTS:o45>)
add_executable(app45 app45.c)
target_link_libraries(app45 PRIVATE i45)
add_dependencies(app45 o45)

# A link interface of a static library that only works for the targets that link it
add_library(o46 OBJECT o46.c)
add_library(s46 STATIC s46.c)
target_link_libraries(s46 INTERFACE "$<TARGET_OBJECTS:$<TARGET_PROPERTY:OBJECT_PROVIDER>>")
add_executable(app46 app46.c)
set_property(TARGET app46 PROPERTY OBJECT_PROVIDER o46)
target_link_libraries(app46 PRIVATE s46)

# The root of the build tree as a system include directory, with a header that the build generates there
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen48.h"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen48.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen48.h"
  DEPENDS gen48.h.in)
add_executable(app48 app48.c "${CMAKE_CURRENT_BINARY_DIR}/gen48.h")
target_include_directories(app48 SYSTEM PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

# White space around the name of a macro
add_executable(app49 app49.c)
target_compile_options(app49 PRIVATE "-DFEATURE49 = 1")
set_property(SOURCE app49.c PROPERTY COMPILE_OPTIONS "-UFEATURE49")

# A static library keeps the links that an interface it links gives it by a condition on the target that links: those that
# it gives the static library itself, as CMake orders them
add_library(c50 STATIC c50.c)
add_library(b50 INTERFACE)
target_link_libraries(b50 INTERFACE "$<$<BOOL:$<TARGET_PROPERTY:WITH_C50>>:c50>")
add_library(a50 STATIC a50.c)
set_property(TARGET a50 PROPERTY WITH_C50 ON)
target_link_libraries(a50 PRIVATE b50)
add_executable(app50 app50.c)
set_property(TARGET app50 PROPERTY WITH_C50 ON)
target_link_libraries(app50 PRIVATE a50)

# The items of one entry of a link interface each on their own: the objects of an item without a condition are passed on
add_library(o51 OBJECT o51.c)
add_library(x51 INTERFACE)
add_library(i51 INTERFACE)
set_property(TARGET i51 PROPERTY INTERFACE_LINK_LIBRARIES "$<TARGET_OBJECTS:o51>;$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:x51>")
add_library(s51 STATIC s51.c)
target_link_libraries(s51 PRIVATE i51)
add_executable(app51 app51.c)
target_link_libraries(app51 PRIVATE s51)

# A target that only links the objects of an object library doesn't get its link interface. app52 defines the function of
# extra52 itself.
add_library(extra52 OBJECT extra52.c)
add_library(core52 OBJECT core52.c)
target_link_libraries(core52 INTERFACE $<TARGET_OBJECTS:extra52>)
add_executable(app52 app52.c $<TARGET_OBJECTS:core52>)

# An object library links nothing, also what CMake leaves out of the build order: a target that only links its objects
# doesn't get b53
add_library(b53 STATIC b53.c)
add_library(o53 OBJECT o53.c)
set_property(TARGET o53 PROPERTY OPTIMIZE_DEPENDENCIES ON)
target_link_libraries(o53 PRIVATE b53)
add_executable(app53 app53.c $<TARGET_OBJECTS:o53>)

# An item of an entry of a link interface that fails for the static library itself doesn't take the others with it
add_library(base54 OBJECT base54.c)
add_library(extra54 OBJECT extra54.c)
add_library(s54 STATIC s54.c)
set_property(TARGET s54 PROPERTY INTERFACE_LINK_LIBRARIES "$<TARGET_OBJECTS:base54>;$<TARGET_OBJECTS:$<TARGET_PROPERTY:EXTRA_OBJECTS>>")
add_executable(app54 app54.c)
set_property(TARGET app54 PROPERTY EXTRA_OBJECTS extra54)
target_link_libraries(app54 PRIVATE s54)

# A static library gets the links that CMake leaves out of the build order behind an object library, which passes on nothing
add_library(b55 STATIC b55.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen55.c"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen55.c.in" "${CMAKE_CURRENT_BINARY_DIR}/gen55.c"
  DEPENDS gen55.c.in)
add_library(o55 OBJECT o55.c "${CMAKE_CURRENT_BINARY_DIR}/gen55.c")
target_link_libraries(o55 PRIVATE b55)
add_library(a55 STATIC a55.c)
set_property(TARGET a55 PROPERTY OPTIMIZE_DEPENDENCIES ON)
target_link_libraries(a55 PRIVATE o55)
add_executable(app55 app55.c)
target_link_libraries(app55 PRIVATE a55)

# The items of an entry are split outside of all generator expressions, also of adjacent ones
add_library(o56a OBJECT o56a.c)
add_library(o56b OBJECT o56b.c)
add_library(s56 STATIC s56.c)
set_property(TARGET s56 PROPERTY INTERFACE_LINK_LIBRARIES "$<1:>$<1:$<TARGET_OBJECTS:o56a>;$<TARGET_OBJECTS:o56b>>")
add_executable(app56 app56.c)
target_link_libraries(app56 PRIVATE s56)

# The prebuilt objects that the targets below link, in a directory named for the platform and architecture as Malterlib names them
if(WIN32)
  set(prebuilt_platform Windows)
elseif(APPLE)
  set(prebuilt_platform macOS)
else()
  set(prebuilt_platform Linux)
endif()
if(APPLE)
  set(prebuilt_processor "${CMAKE_OSX_ARCHITECTURES}")
else()
  set(prebuilt_processor "${CMAKE_SYSTEM_PROCESSOR}")
endif()
if(prebuilt_processor MATCHES "^(arm64|ARM64|aarch64)$")
  set(prebuilt_architecture arm64)
elseif(prebuilt_processor MATCHES "^(x86_64|AMD64|amd64|x64)$")
  set(prebuilt_architecture x64)
else()
  set(prebuilt_architecture x86)
endif()
set(prebuilt_objects "${CMAKE_CURRENT_SOURCE_DIR}/prebuilt/${prebuilt_platform}-${prebuilt_architecture}")

# A generated object among the sources of an executable
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen73.o"
  COMMAND ${CMAKE_COMMAND} -E copy "${prebuilt_objects}/pre73.o" "${CMAKE_CURRENT_BINARY_DIR}/gen73.o"
  DEPENDS "${prebuilt_objects}/pre73.o")
add_executable(app73 app73.c "${CMAKE_CURRENT_BINARY_DIR}/gen73.o")

# A generated object among the sources of a static library
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen74.o"
  COMMAND ${CMAKE_COMMAND} -E copy "${prebuilt_objects}/pre74.o" "${CMAKE_CURRENT_BINARY_DIR}/gen74.o"
  DEPENDS "${prebuilt_objects}/pre74.o")
add_library(s74 STATIC s74.c "${CMAKE_CURRENT_BINARY_DIR}/gen74.o")
add_executable(app74 app74.c)
target_link_libraries(app74 PRIVATE s74)

# A command of the target that writes an object, which the target links by path
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen75.h"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/gen75.o"
  COMMAND ${CMAKE_COMMAND} -E copy "${prebuilt_objects}/pre75.o" "${CMAKE_CURRENT_BINARY_DIR}/gen75.o"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen75.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen75.h"
  DEPENDS "${prebuilt_objects}/pre75.o" "${CMAKE_CURRENT_SOURCE_DIR}/gen75.h.in")
add_executable(app75 app75.c "${CMAKE_CURRENT_BINARY_DIR}/gen75.h")
target_include_directories(app75 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(app75 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen75.o")

# A command in the default working directory that writes its relative output by its relative name
add_custom_command(OUTPUT gen76.c
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen76.c.in" gen76.c
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen76.c.in")
add_executable(app76 "${CMAKE_CURRENT_BINARY_DIR}/gen76.c")

# A custom rule that generates a source of the file set's target by its relative name
add_custom_rule(GEN77 OUTPUT <BASE_NAME>.c
  COMMAND ${CMAKE_COMMAND} -E copy <SOURCE> <BASE_NAME>.c)
add_executable(app77)
target_sources(app77 PRIVATE FILE_SET gen77 TYPE GEN77 FILES app77.in)

# A command whose subcommand has the name of an unrelated output of another command
add_custom_command(OUTPUT copy COMMAND ${CMAKE_COMMAND} -E touch copy)
add_custom_target(copy78 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy")
add_custom_command(OUTPUT gen78.c
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen78.c.in" gen78.c
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen78.c.in")
add_executable(app78 "${CMAKE_CURRENT_BINARY_DIR}/gen78.c")

# A command that runs a tool of PATH that has the name of one of its outputs
add_custom_command(OUTPUT gen79.c touch
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen79.c.in" gen79.c
  COMMAND touch touch
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen79.c.in")
add_executable(app79 "${CMAKE_CURRENT_BINARY_DIR}/gen79.c")

# A command that reads a generated file that it depends on by its relative name
add_custom_command(OUTPUT gen80.in
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen80.c.in" gen80.in
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen80.c.in")
add_custom_command(OUTPUT gen80.c
  COMMAND ${CMAKE_COMMAND} -E copy gen80.in gen80.c
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/gen80.in")
add_executable(app80 "${CMAKE_CURRENT_BINARY_DIR}/gen80.c")

# A command that gives a script of CMake its relative output in an assignment
add_custom_command(OUTPUT gen81.c
  COMMAND ${CMAKE_COMMAND} "-DIN=${CMAKE_CURRENT_SOURCE_DIR}/gen81.c.in" -DOUT=gen81.c -P "${CMAKE_CURRENT_SOURCE_DIR}/copy81.cmake"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen81.c.in" "${CMAKE_CURRENT_SOURCE_DIR}/copy81.cmake")
add_executable(app81 "${CMAKE_CURRENT_BINARY_DIR}/gen81.c")

# A static library that generates a public header, which a target that links it includes
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/inc82/gen82.h"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen82.h.in" "${CMAKE_CURRENT_BINARY_DIR}/inc82/gen82.h"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen82.h.in")
add_library(l82 STATIC l82.c "${CMAKE_CURRENT_BINARY_DIR}/inc82/gen82.h")
target_include_directories(l82 PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/inc82")
add_executable(app82 app82.c)
target_link_libraries(app82 PRIVATE l82)

# A command that always runs, through a symbolic output before the header that it writes
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/always83" "${CMAKE_CURRENT_BINARY_DIR}/gen83/gen83.h"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/gen83.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen83/gen83.h")
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/always83" PROPERTIES SYMBOLIC TRUE)
add_executable(app83 app83.c "${CMAKE_CURRENT_BINARY_DIR}/gen83/gen83.h")
target_include_directories(app83 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen83")

# A command of which a generator expression gives no command
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen84.c"
  COMMAND "$<$<CONFIG:NoSuchConfig>:${CMAKE_COMMAND};-E;echo;unused>"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/gen84.c.in" "${CMAKE_CURRENT_BINARY_DIR}/gen84.c"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen84.c.in"
  COMMAND_EXPAND_LISTS)
add_executable(app84 "${CMAKE_CURRENT_BINARY_DIR}/gen84.c")

# Build events, which touch markers a second apart: with Ninja PRE_BUILD and PRE_LINK run between the compiles and the link,
# in Visual Studio and Xcode PRE_BUILD runs before the compiles, and POST_BUILD after the link, where it copies the file that
# the target links
add_executable(app86 app86.c)
add_custom_command(TARGET app86 PRE_BUILD
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/prebuild86.marker"
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/prebuild86.marker")
add_custom_command(TARGET app86 PRE_LINK
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/prelink86.marker"
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/prelink86.marker")
add_custom_command(TARGET app86 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/postbuild86.marker"
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:app86> "${CMAKE_CURRENT_BINARY_DIR}/app86copy${CMAKE_EXECUTABLE_SUFFIX}"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/postbuild86.marker" "${CMAKE_CURRENT_BINARY_DIR}/app86copy${CMAKE_EXECUTABLE_SUFFIX}")

# A command that runs an executable that the import builds
add_executable(tool87 tool87.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen87/gen87.h"
  COMMAND tool87 "${CMAKE_CURRENT_BINARY_DIR}/gen87/gen87.h"
  DEPENDS tool87)
add_executable(app87 app87.c "${CMAKE_CURRENT_BINARY_DIR}/gen87/gen87.h")
target_include_directories(app87 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen87")

# The build event of a static library that runs before its archive is created
add_library(s88 STATIC s88.c)
add_custom_command(TARGET s88 PRE_LINK
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/prelink88.marker"
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/prelink88.marker")
add_executable(app88 app88.c)
target_link_libraries(app88 PRIVATE s88)

# The build events of a custom target run where CMake's generators run them
add_custom_target(tool89 ALL
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/cmd89.marker"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/cmd89.marker")
add_custom_command(TARGET tool89 PRE_BUILD
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/pre89.marker"
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/pre89.marker")
add_custom_command(TARGET tool89 PRE_LINK
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/prelink89.marker"
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/prelink89.marker")
add_custom_command(TARGET tool89 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/post89.marker"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/post89.marker")

# A command that depends on the file of a target, which orders it without a dependency of the target
add_library(s90 STATIC s90.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/after90.stamp"
  COMMAND ${CMAKE_COMMAND} -E sleep 1
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/after90.stamp"
  DEPENDS $<TARGET_FILE:s90>)
add_custom_target(tool90 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/after90.stamp")

# A file of the configure step whose name starts with that of a directory that a build event creates
configure_file(plugins91.json.in "${CMAKE_CURRENT_BINARY_DIR}/plugins91.json" COPYONLY)
add_executable(app91 app91.c)
target_compile_definitions(app91 PRIVATE "PLUGINS91=\"${CMAKE_CURRENT_BINARY_DIR}/plugins91.json\"")
add_custom_command(TARGET app91 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/plugins91")

# A build event that runs a program outside the checkout and the build tree, and names a file with a character of the shell
if(WIN32)
  set(tool92 "C:/Windows/System32/hostname.exe")
else()
  set(tool92 "/usr/bin/true")
endif()
add_executable(app92 app92.c)
add_custom_command(TARGET app92 POST_BUILD
  COMMAND "${tool92}"
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/post92$x.marker"
  VERBATIM)

# A batch file that a build event and a command run, after which their next commands run too
if(WIN32)
  add_executable(app93 app93.c)
  add_custom_command(TARGET app93 POST_BUILD
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/step93.bat" "${CMAKE_CURRENT_BINARY_DIR}/bat93.marker"
    COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/after93.marker"
    VERBATIM)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen93.c"
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/step93.bat" "${CMAKE_CURRENT_BINARY_DIR}/cmdbat93.marker"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app93.c" "${CMAKE_CURRENT_BINARY_DIR}/gen93.c"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/app93.c"
    VERBATIM)
  add_executable(app93g "${CMAKE_CURRENT_BINARY_DIR}/gen93.c")
endif()

# A standard that a target asks for with a feature, its own or that of a library it links
add_executable(app94 app94.c)
target_compile_features(app94 PRIVATE c_std_17)
add_library(s94 STATIC s94.c)
target_compile_features(s94 PUBLIC c_std_17)
add_executable(app94b app94.c)
target_link_libraries(app94b PRIVATE s94)

# A build event that copies the soname of a versioned shared library, which differs from its other names
if(NOT WIN32)
  add_library(lib95 SHARED lib95.c)
  set_target_properties(lib95 PROPERTIES VERSION 1.2.3 SOVERSION 1)
  add_custom_command(TARGET lib95 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_SONAME_FILE:lib95> "${CMAKE_CURRENT_BINARY_DIR}/soname95.copy"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/soname95.copy")
endif()

# A byproduct of a build event outside the build tree
get_filename_component(stage95 "${CMAKE_BINARY_DIR}/../Stage95" ABSOLUTE)
add_executable(app95 app95.c)
add_custom_command(TARGET app95 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${stage95}"
  COMMAND ${CMAKE_COMMAND} -E touch "${stage95}/stage95.txt"
  BYPRODUCTS "${stage95}/stage95.txt")

# A command that uses the file of a library that its target links, which waits for the library
add_library(s96 STATIC s96.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen96.c" "${CMAKE_CURRENT_BINARY_DIR}/copy96.a"
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:s96> "${CMAKE_CURRENT_BINARY_DIR}/copy96.a"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app96.c" "${CMAKE_CURRENT_BINARY_DIR}/gen96.c"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/app96.c")
add_executable(app96 "${CMAKE_CURRENT_BINARY_DIR}/gen96.c")
target_link_libraries(app96 PRIVATE s96)

# A command in another directory that depends on the byproduct of a build event
add_executable(app97 app97.c)
add_custom_command(TARGET app97 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_BINARY_DIR}/post97.txt"
  BYPRODUCTS "${CMAKE_BINARY_DIR}/post97.txt")
add_subdirectory(sub97)

# A build event that reads the environment of its target, as the paths that the import cache replaces
add_executable(app99 app99.c)
add_custom_command(TARGET app99 PRE_LINK
  COMMAND ${CMAKE_COMMAND} "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/env99.marker" -P "${CMAKE_CURRENT_SOURCE_DIR}/env99.cmake"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/env99.marker")

# Commands of a target of several C types, of which one uses what another generates
if(APPLE)
  enable_language(CXX)
  enable_language(OBJCXX)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen98b.mm"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app98b.mm.in" "${CMAKE_CURRENT_BINARY_DIR}/gen98b.mm"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/app98b.mm.in")
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen98c.cpp"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app98c.cpp.in" "${CMAKE_CURRENT_BINARY_DIR}/gen98c.cpp"
    DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/gen98b.mm" "${CMAKE_CURRENT_SOURCE_DIR}/app98c.cpp.in")
  add_executable(app98 app98.c "${CMAKE_CURRENT_BINARY_DIR}/gen98b.mm" "${CMAKE_CURRENT_BINARY_DIR}/gen98c.cpp")
endif()

# A static library whose command uses a byproduct of a build event of a library that it links
add_library(s100 STATIC s100.c)
add_custom_command(TARGET s100 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/post100.txt"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/post100.txt")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen100b.c"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/s100b.c" "${CMAKE_CURRENT_BINARY_DIR}/gen100b.c"
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/post100.txt" "${CMAKE_CURRENT_SOURCE_DIR}/s100b.c")
add_library(s100b STATIC "${CMAKE_CURRENT_BINARY_DIR}/gen100b.c")
target_link_libraries(s100b PUBLIC s100)

# Targets whose names only differ by case, of which a command uses the file of the one that is renamed
add_executable(Tool101 app95.c)
set_target_properties(Tool101 PROPERTIES OUTPUT_NAME Tool101Upper)
add_executable(tool101 app95.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy101" "${CMAKE_CURRENT_BINARY_DIR}/copy101b"
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:tool101> "${CMAKE_CURRENT_BINARY_DIR}/copy101"
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:Tool101> "${CMAKE_CURRENT_BINARY_DIR}/copy101b"
  DEPENDS $<TARGET_FILE:tool101> $<TARGET_FILE:Tool101>)
add_custom_target(t101 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy101")

# A definition with the path of a file that a command generates, whose name has a space
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen 102.h"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app102.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen 102.h"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/app102.h.in"
  VERBATIM)
add_executable(app102 app102.c "${CMAKE_CURRENT_BINARY_DIR}/gen 102.h")
target_compile_definitions(app102 PRIVATE "HEADER102=\"${CMAKE_CURRENT_BINARY_DIR}/gen 102.h\"")

# A pre-link command that leaves its byproduct as it is when it is up to date
add_executable(app104 app104.c)
add_custom_command(TARGET app104 PRE_LINK
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/app104.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy104.txt"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/copy104.txt")

# A static library that optimizes its dependencies, whose command depends on the file of a library that it links
add_library(s106 STATIC s106.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen106b.c"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/s106b.c.in" "${CMAKE_CURRENT_BINARY_DIR}/gen106b.c"
  DEPENDS $<TARGET_FILE:s106> "${CMAKE_CURRENT_SOURCE_DIR}/s106b.c.in")
add_library(s106b STATIC "${CMAKE_CURRENT_BINARY_DIR}/gen106b.c")
set_target_properties(s106b PROPERTIES OPTIMIZE_DEPENDENCIES ON)
target_link_libraries(s106b PUBLIC s106)

# A command that two targets use, of which one depends on the other through a third
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/shared107.c"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/s107.c.in" "${CMAKE_CURRENT_BINARY_DIR}/shared107.c"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/s107.c.in")
add_library(first107 STATIC "${CMAKE_CURRENT_BINARY_DIR}/shared107.c")
add_library(middle107 STATIC s107m.c)
add_dependencies(middle107 first107)
add_library(second107 STATIC s107s.c "${CMAKE_CURRENT_BINARY_DIR}/shared107.c")
add_dependencies(second107 middle107)

# A build event after the link whose byproduct, once missing, links the target again before the event runs again
add_executable(app108 app108.c)
add_custom_command(TARGET app108 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:app108> "${CMAKE_CURRENT_BINARY_DIR}/orig108"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/orig108")

# A build event that runs the executable of its target
add_executable(app109 app109.c)
add_custom_command(TARGET app109 POST_BUILD
  COMMAND app109
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/ran109.marker"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/ran109.marker")

# A build event that copies the executable of an application bundle
if(APPLE)
  add_executable(app110 MACOSX_BUNDLE app110.c)
  add_custom_command(TARGET app110 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:app110> "${CMAKE_CURRENT_BINARY_DIR}/copy110"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/copy110")
endif()

# A command in another directory that uses a byproduct of a build event of a target that is renamed, as its name only differs
# by case from another one
add_executable(Prod111 app109.c)
set_target_properties(Prod111 PROPERTIES OUTPUT_NAME Prod111Upper)
add_executable(prod111 app109.c)
add_custom_command(TARGET prod111 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_BINARY_DIR}/post111.txt"
  BYPRODUCTS "${CMAKE_BINARY_DIR}/post111.txt")
add_subdirectory(sub111)

# Build events of which one writes a byproduct by its relative path and a later one reads it by that path
add_executable(app112 app112.c)
add_custom_command(TARGET app112 PRE_LINK
  COMMAND ${CMAKE_COMMAND} -E touch version112.txt
  BYPRODUCTS version112.txt)
add_custom_command(TARGET app112 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy version112.txt version112.copy
  BYPRODUCTS version112.copy)

# A definition with a literal @( in its value
add_executable(app113 app113.c)
target_compile_definitions(app113 PRIVATE "TITLE113=\"@(title)\"")

# A header that the POST_BUILD of a custom target generates, which an executable includes, that links a library that depends on
# the custom target
add_custom_target(gen116
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/stamp116"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/stamp116")
add_custom_command(TARGET gen116 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E sleep 2
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/header116.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen116/header116.h"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/gen116/header116.h")
add_library(lib116 STATIC lib116.c)
add_dependencies(lib116 gen116)
add_executable(app116 app116.c)
target_link_libraries(app116 PRIVATE lib116)
target_include_directories(app116 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen116")

# A command that runs an executable whose target name has a dot
add_executable(tool117.x app109.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen117.c"
  COMMAND tool117.x
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app109.c" "${CMAKE_CURRENT_BINARY_DIR}/gen117.c")
add_executable(app117 "${CMAKE_CURRENT_BINARY_DIR}/gen117.c")

# A definition that names a generated header whose path has an @
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/config@118.h"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/config118.h.in" "${CMAKE_CURRENT_BINARY_DIR}/config@118.h"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/config118.h.in")
add_executable(app118 app118.c "${CMAKE_CURRENT_BINARY_DIR}/config@118.h")
target_compile_definitions(app118 PRIVATE "GENERATED_HEADER118=\"${CMAKE_CURRENT_BINARY_DIR}/config@118.h\"")

# A custom target without commands that depends on a byproduct of a build event of a target in another directory
add_subdirectory(sub119)
add_custom_target(ct119 DEPENDS "${CMAKE_BINARY_DIR}/post119.txt")

# A POST_BUILD that writes a stamp beside its executable, by the name of the file of the target, and a command that looks for it
# there
add_executable(app123 app109.c)
add_custom_command(TARGET app123 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:app123>.stamp
  COMMAND ${CMAKE_COMMAND} -DFILE=$<TARGET_FILE:app123> -P "${CMAKE_CURRENT_SOURCE_DIR}/check123.cmake")

# A command that runs nothing in Debug, whose output another command depends on
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/phony124.txt"
  COMMAND "$<$<CONFIG:Release>:${CMAKE_COMMAND};-E;touch;${CMAKE_CURRENT_BINARY_DIR}/phony124.txt>"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/input124.txt"
  COMMAND_EXPAND_LISTS)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen124.c"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app109.c" "${CMAKE_CURRENT_BINARY_DIR}/gen124.c"
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/phony124.txt")
add_executable(app124 "${CMAKE_CURRENT_BINARY_DIR}/gen124.c")

# A command that uses the file that links to a shared library that exports, which on Apple is a text stub
add_library(lib126 SHARED lib116.c)
set_target_properties(lib126 PROPERTIES ENABLE_EXPORTS ON)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen126.c" "${CMAKE_CURRENT_BINARY_DIR}/linker126"
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_LINKER_FILE:lib126> "${CMAKE_CURRENT_BINARY_DIR}/linker126"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app109.c" "${CMAKE_CURRENT_BINARY_DIR}/gen126.c"
  DEPENDS $<TARGET_LINKER_FILE:lib126>)
add_executable(app126 "${CMAKE_CURRENT_BINARY_DIR}/gen126.c")

# A POST_BUILD in a directory of its own, which the post-build steps of Malterlib after it don't run in
add_executable(app125 app109.c)
add_custom_command(TARGET app125 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch event125.marker
  WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/wd125")

# A launcher with an argument that the shell expands, in the directory of an executable whose POST_BUILD writes a stamp beside
# it, and of a library that it links
if(NOT WIN32)
  add_subdirectory(sub127)
endif()

# A command that runs nothing in Debug, which an executable has by its output, and whose byproduct another command depends on
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/phony128.txt"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/byproduct128.txt"
  COMMAND "$<$<CONFIG:Release>:${CMAKE_COMMAND};-E;touch;${CMAKE_CURRENT_BINARY_DIR}/phony128.txt;${CMAKE_CURRENT_BINARY_DIR}/byproduct128.txt>"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/input124.txt"
  COMMAND_EXPAND_LISTS)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen128.c"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app109.c" "${CMAKE_CURRENT_BINARY_DIR}/gen128.c"
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/byproduct128.txt")
add_executable(app128 "${CMAKE_CURRENT_BINARY_DIR}/gen128.c" "${CMAKE_CURRENT_BINARY_DIR}/phony128.txt")

# A POST_BUILD that runs in the directory of the file of its target
add_executable(app130 app109.c)
add_custom_command(TARGET app130 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_SOURCE_DIR}/check130.cmake"
  WORKING_DIRECTORY $<TARGET_FILE_DIR:app130>)

# An application bundle whose POST_BUILD copies a resource into the bundle
if(APPLE)
  add_executable(app131 MACOSX_BUNDLE app109.c)
  set_target_properties(app131 PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER org.malterlib.test.app131)
  add_custom_command(TARGET app131 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/resource131.txt" "$<TARGET_BUNDLE_CONTENT_DIR:app131>/Resources/resource131.txt")
endif()

# An executable with its own output name, whose POST_BUILD copies its file by its name in its directory
add_executable(app132 app109.c)
set_target_properties(app132 PROPERTIES OUTPUT_NAME renamed132)
add_custom_command(TARGET app132 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE_NAME:app132> copy132
  WORKING_DIRECTORY $<TARGET_FILE_DIR:app132>)

# A library whose POST_BUILD runs in the directory of an executable that links it
add_library(lib134 STATIC lib116.c)
add_custom_command(TARGET lib134 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch post134.marker
  WORKING_DIRECTORY $<TARGET_FILE_DIR:app134>)
add_executable(app134 app109.c)
target_link_libraries(app134 PRIVATE lib134)

# A POST_BUILD that copies the program database of its target
if(WIN32)
  add_executable(app135 app109.c)
  add_custom_command(TARGET app135 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_PDB_FILE:app135> "${CMAKE_CURRENT_BINARY_DIR}/copy135.pdb")
endif()

# A file named as the file of an executable, which a custom target that the executable depends on generates and the POST_BUILD
# of the executable reads
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/app136.data"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/input124.txt" "${CMAKE_CURRENT_BINARY_DIR}/app136.data")
add_custom_target(gen136 DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/app136.data")
add_executable(app136 app109.c)
add_dependencies(app136 gen136)
add_custom_command(TARGET app136 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/app136.data" "${CMAKE_CURRENT_BINARY_DIR}/copy136.data")

# A command that reads a generated file by its relative path, which it depends on through a command that runs nothing in Debug
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen137.c"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app109.c" "${CMAKE_CURRENT_BINARY_DIR}/gen137.c")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/phony137.txt"
  COMMAND "$<$<CONFIG:Release>:${CMAKE_COMMAND};-E;touch;${CMAKE_CURRENT_BINARY_DIR}/phony137.txt>"
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/gen137.c"
  COMMAND_EXPAND_LISTS)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/out137.c"
  COMMAND ${CMAKE_COMMAND} -E copy gen137.c out137.c
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/phony137.txt"
  WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
add_executable(app137 "${CMAKE_CURRENT_BINARY_DIR}/out137.c" "${CMAKE_CURRENT_BINARY_DIR}/phony137.txt")

# An executable whose POST_BUILD runs in the directory of another executable, which it doesn't depend on
add_executable(app140 app109.c)
add_custom_command(TARGET app140 POST_BUILD
  COMMAND ${CMAKE_COMMAND} "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/cwd140.txt" -P "${CMAKE_CURRENT_SOURCE_DIR}/cwd140.cmake"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/cwd140.txt"
  WORKING_DIRECTORY $<TARGET_FILE_DIR:app109>)

# An executable whose POST_BUILD copies the file of another executable
add_executable(app141 app109.c)
add_custom_command(TARGET app141 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:app109> "${CMAKE_CURRENT_BINARY_DIR}/copy141")

# An executable whose POST_BUILD writes a stamp beside its file and copies it, which Target.CMakePostBuildOnLinkedFile in the
# Malterlib import makes run on the file that it links
add_executable(app142 app109.c)
add_custom_command(TARGET app142 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:app142>.stamp
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:app142> "${CMAKE_CURRENT_BINARY_DIR}/copy142"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/copy142")

# An executable whose POST_BUILD copies a file into the directory of its file, which it declares as a byproduct by its path in
# the build tree, and runs a script there, which finds the executable and the file beside it
add_executable(app143 app109.c)
add_custom_command(TARGET app143 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/asset143.txt" "$<TARGET_FILE_DIR:app143>"
  COMMAND ${CMAKE_COMMAND} -E chdir "$<TARGET_FILE_DIR:app143>" ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_SOURCE_DIR}/check143.cmake"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/asset143.txt")

# An executable whose PRE_LINK writes a stamp beside its file, which a later PRE_LINK command finds beside the file
add_executable(app144 app109.c)
add_custom_command(TARGET app144 PRE_LINK
  COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:app144>.stamp144
  COMMAND ${CMAKE_COMMAND} -DFILE=$<TARGET_FILE:app144> -P "${CMAKE_CURRENT_SOURCE_DIR}/check144.cmake")

if(APPLE)
  # A library whose POST_BUILD runs in the contents of the bundle of an application that links it, which CMake doesn't order
  # after the application (CMP0112)
  add_library(lib145 STATIC lib116.c)
  add_executable(app145 MACOSX_BUNDLE app109.c)
  target_link_libraries(app145 PRIVATE lib145)
  add_custom_command(TARGET lib145 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E touch post145.marker
    WORKING_DIRECTORY $<TARGET_BUNDLE_CONTENT_DIR:app145>)

  # An application bundle whose POST_BUILD runs in its bundle
  add_executable(app146 MACOSX_BUNDLE app109.c)
  add_custom_command(TARGET app146 POST_BUILD
    COMMAND ${CMAKE_COMMAND} "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/cwd146.txt" -P "${CMAKE_CURRENT_SOURCE_DIR}/cwd140.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/cwd146.txt"
    WORKING_DIRECTORY $<TARGET_BUNDLE_DIR:app146>)

  # An application bundle with resources, which CMake copies into the bundle
  add_executable(app148 MACOSX_BUNDLE app109.c resource148.txt deep148.txt)
  set_source_files_properties(resource148.txt PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_source_files_properties(deep148.txt PROPERTIES MACOSX_PACKAGE_LOCATION Resources/deep)

  # An application bundle with a prefix and a suffix, which name its executable in the bundle
  add_executable(app149 MACOSX_BUNDLE app109.c)
  set_target_properties(app149 PROPERTIES PREFIX "pre-" SUFFIX ".bin")
endif()

# An executable whose POST_BUILD writes a file that a command in another directory reads, which runs in the directory of the
# executable
add_executable(app150 app109.c)
add_custom_command(TARGET app150 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/byproduct150.txt"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/byproduct150.txt")
add_subdirectory(sub150)

# An executable whose POST_BUILD runs in the directory of a library that links another library, which the executable doesn't link
add_library(lib151inner STATIC lib116.c)
add_library(lib151outer STATIC lib116.c)
target_link_libraries(lib151outer PRIVATE lib151inner)
add_executable(app151 app109.c)
add_custom_command(TARGET app151 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E echo app151
  WORKING_DIRECTORY $<TARGET_FILE_DIR:lib151outer>)

# A POST_BUILD that names the directory of the file of its target inside an argument
if(NOT WIN32)
  add_executable(app152 app109.c)
  add_custom_command(TARGET app152 POST_BUILD
    COMMAND sh -c "test -f $<TARGET_FILE_DIR:app152>/$<TARGET_FILE_NAME:app152> && touch $<TARGET_FILE_DIR:app152>/ok152"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/ok152"
    VERBATIM)
endif()

# A command that runs a tool in a script and passes the files of targets in a list
add_executable(tool153 app109.c)
add_executable(app153 app109.c)
add_custom_command(TARGET app153 POST_BUILD
  COMMAND ${CMAKE_COMMAND} "-DFILES=$<TARGET_FILE:tool153>;$<TARGET_FILE:app153>" -P "${CMAKE_CURRENT_SOURCE_DIR}/exist153.cmake"
  VERBATIM)
if(NOT WIN32)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen153.c"
    COMMAND sh -c "$<TARGET_FILE:tool153> && cp '${CMAKE_CURRENT_SOURCE_DIR}/app109.c' '${CMAKE_CURRENT_BINARY_DIR}/gen153.c'"
    VERBATIM)
  add_executable(app153b "${CMAKE_CURRENT_BINARY_DIR}/gen153.c")
endif()

# A POST_BUILD that computes something from the directory of the file of its target, and names a directory in it with a
# parenthesis
add_executable(app155 app109.c)
add_custom_command(TARGET app155 POST_BUILD
  COMMAND ${CMAKE_COMMAND} "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/prefix155.txt" "-DVALUE=$<PATH:IS_PREFIX,$<TARGET_FILE_DIR:app155>,$<TARGET_FILE:app155>>" -P "${CMAKE_CURRENT_SOURCE_DIR}/value155.cmake"
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:app155>/assets)"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/prefix155.txt"
  VERBATIM)

# A stamp that a PRE_LINK writes beside the file of its target and declares, which its POST_BUILD reads by its path in the build tree
add_executable(app156 app109.c)
add_custom_command(TARGET app156 PRE_LINK
  COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:app156>.ready
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/app156${CMAKE_EXECUTABLE_SUFFIX}.ready")
add_custom_command(TARGET app156 POST_BUILD
  COMMAND ${CMAKE_COMMAND} "-DFILES=${CMAKE_CURRENT_BINARY_DIR}/app156${CMAKE_EXECUTABLE_SUFFIX}.ready" -P "${CMAKE_CURRENT_SOURCE_DIR}/exist153.cmake")

# An executable that links a static library that passes on another, which the executable also names the directory of
add_library(lib162b STATIC lib162b.c)
add_library(lib162a STATIC lib162a.c)
target_link_libraries(lib162a PRIVATE lib162b)
add_executable(app162 app162.c)
target_link_libraries(app162 PRIVATE lib162a)
add_custom_command(TARGET app162 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E echo app162
  WORKING_DIRECTORY $<TARGET_FILE_DIR:lib162b>)

# A versioned shared library whose POST_BUILD writes a file beside its file, which starts with the name of its name link too
if(NOT WIN32)
  add_library(lib167 SHARED lib116.c)
  set_target_properties(lib167 PROPERTIES VERSION 1.2 SOVERSION 1)
  add_custom_command(TARGET lib167 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:lib167>.sha256)
endif()

# Round 94: a list in one argument of a script of CMake, whose items are the directory and the file of other targets
add_library(lib168a STATIC lib116.c)
add_library(lib168b STATIC lib116.c)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen168.c"
  COMMAND ${CMAKE_COMMAND} "-DFILES=$<TARGET_FILE_DIR:lib168a>;$<TARGET_FILE:lib168b>" "-DNAME=$<TARGET_FILE_NAME:lib168a>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/check168.cmake"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app109.c" "${CMAKE_CURRENT_BINARY_DIR}/gen168.c"
  DEPENDS lib168a lib168b
  VERBATIM)
add_executable(app168 "${CMAKE_CURRENT_BINARY_DIR}/gen168.c")

# A condition on the directory of a target whose other branch names a target that doesn't exist, as an optional tool would
add_executable(app169 app109.c)
add_custom_command(TARGET app169 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch
    "$<IF:$<PATH:IS_PREFIX,${CMAKE_CURRENT_BINARY_DIR},$<TARGET_FILE_DIR:app169>>,${CMAKE_CURRENT_BINARY_DIR}/post169.marker,$<TARGET_FILE:no_such_target169>>"
  VERBATIM)

if(WIN32)
  # The file of a target and a file in its directory with the separators of Windows, as $<SHELL_PATH> writes them, in
  # copies that aren't libraries, as Visual Studio links the libraries that commands write
  add_library(lib170 STATIC lib116.c)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen170.c"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/copy170.bin" "${CMAKE_CURRENT_BINARY_DIR}/copydir170.bin"
    COMMAND ${CMAKE_COMMAND} -E copy $<SHELL_PATH:$<TARGET_FILE:lib170>> "${CMAKE_CURRENT_BINARY_DIR}/copy170.bin"
    COMMAND ${CMAKE_COMMAND} -E copy $<SHELL_PATH:$<TARGET_FILE_DIR:lib170>/$<TARGET_FILE_NAME:lib170>>
      "${CMAKE_CURRENT_BINARY_DIR}/copydir170.bin"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app109.c" "${CMAKE_CURRENT_BINARY_DIR}/gen170.c"
    DEPENDS lib170
    VERBATIM)
  add_executable(app170 "${CMAKE_CURRENT_BINARY_DIR}/gen170.c")
endif()

# Round 95: targets whose names only differ by case, of which the one that is renamed writes a file beside its file in its
# POST_BUILD, which a command reads
add_executable(Prod173 app109.c)
set_target_properties(Prod173 PROPERTIES OUTPUT_NAME Prod173Upper)
add_executable(prod173 app109.c)
add_custom_command(TARGET prod173 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:prod173>.stamp
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/prod173${CMAKE_EXECUTABLE_SUFFIX}.stamp")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen173.c"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/stamp173.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/prod173${CMAKE_EXECUTABLE_SUFFIX}.stamp"
    "${CMAKE_CURRENT_BINARY_DIR}/stamp173.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/app109.c" "${CMAKE_CURRENT_BINARY_DIR}/gen173.c"
  DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/prod173${CMAKE_EXECUTABLE_SUFFIX}.stamp"
  VERBATIM)
add_executable(app173 "${CMAKE_CURRENT_BINARY_DIR}/gen173.c")

# A POST_BUILD that passes its byproducts to a script as one argument that is a list of them
add_executable(app174 app109.c)
add_custom_command(TARGET app174 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_SOURCE_DIR}/touch174.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/first174.txt;${CMAKE_CURRENT_BINARY_DIR}/second174.txt"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/first174.txt" "${CMAKE_CURRENT_BINARY_DIR}/second174.txt"
  VERBATIM)

# A library whose definition has the path of a tool that links the library, which the compile of the library doesn't need
add_library(lib175 STATIC lib116.c)
target_compile_definitions(lib175 PRIVATE "TOOL175=\"$<TARGET_FILE:tool175>\"")
add_executable(tool175 app109.c)
target_link_libraries(tool175 PRIVATE lib175)

# A definition with the path of a file that the POST_BUILD of a tool writes beside the file of the tool
add_executable(tool176 app109.c)
add_custom_command(TARGET tool176 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:tool176>.json
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/tool176${CMAKE_EXECUTABLE_SUFFIX}.json")
add_executable(app176 app109.c)
target_compile_definitions(app176 PRIVATE "TOOL176_JSON=\"$<TARGET_FILE:tool176>.json\"")
add_dependencies(app176 tool176)

if(NOT WIN32)
  # A build event that runs a program whose path has a $, outside the directories that the import maps, as a program
  # of the system is
  file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/dollar$179/touch179.sh" DESTINATION "/tmp/MalterlibImportTest/dollar$179")
  add_executable(app179 app109.c)
  add_custom_command(TARGET app179 POST_BUILD
    COMMAND "/tmp/MalterlibImportTest/dollar$179/touch179.sh" "${CMAKE_CURRENT_BINARY_DIR}/post179.marker"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/post179.marker"
    VERBATIM)
endif()

# Definitions, compile options and include directories with the directory of a tool, of the target and of a source, as of a
# program that finds a tool beside it. The POST_BUILD of the tool writes the headers in its directory.
add_executable(worker182 app109.c)
add_custom_command(TARGET worker182 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/inc182.h.in" "$<TARGET_FILE_DIR:worker182>/inc182/inc182.h"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/src182.h.in" "$<TARGET_FILE_DIR:worker182>/src182/src182.h"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/inc182/inc182.h" "${CMAKE_CURRENT_BINARY_DIR}/src182/src182.h")
add_executable(app182 app182.c app182b.c)
add_dependencies(app182 worker182)
target_compile_definitions(app182 PRIVATE "WORKER182_DIR=\"$<TARGET_FILE_DIR:worker182>\""
  "WORKER182_NAME=\"$<TARGET_FILE_NAME:worker182>\"")
target_compile_options(app182 PRIVATE "-DOPTION182_DIR=\"$<TARGET_FILE_DIR:worker182>\"")
target_include_directories(app182 PRIVATE "$<TARGET_FILE_DIR:worker182>/inc182")
set_source_files_properties(app182b.c PROPERTIES
  COMPILE_DEFINITIONS "SOURCE182_DIR=\"$<TARGET_FILE_DIR:worker182>\""
  INCLUDE_DIRECTORIES "$<TARGET_FILE_DIR:worker182>/src182")

# A command whose cross compiling emulator works in the directory of the tool that it runs
if(CMAKE_CROSSCOMPILING AND NOT WIN32)
  add_executable(tool182e app109.c)
  set_property(TARGET tool182e PROPERTY CROSSCOMPILING_EMULATOR
    "sh;-c;cd \"$0\" && touch emul182.marker && cp \"$2\" \"$3\";$<TARGET_FILE_DIR:tool182e>")
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/emul182.c"
    COMMAND tool182e "${CMAKE_CURRENT_SOURCE_DIR}/lib116.c" "${CMAKE_CURRENT_BINARY_DIR}/emul182.c"
    VERBATIM)
  add_library(lib182e STATIC "${CMAKE_CURRENT_BINARY_DIR}/emul182.c")
endif()

if(NOT WIN32)
  add_subdirectory(sub182)
endif()

# A configured file whose name starts with the name of an executable beside it and continues with a @, as an image for two pixels
# per point, which a build event copies
add_executable(worker187 app109.c)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/input124.txt" "${CMAKE_CURRENT_BINARY_DIR}/worker187@2x.png" COPYONLY)
add_executable(app187 app109.c)
add_dependencies(app187 worker187)
add_custom_command(TARGET app187 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/worker187@2x.png" "${CMAKE_CURRENT_BINARY_DIR}/copy187.png"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/copy187.png"
  VERBATIM)

if(NOT WIN32)
  # An executable outside the build tree, whose POST_BUILD writes a file beside its file and one in a directory in its directory
  add_executable(worker186 app109.c)
  set_target_properties(worker186 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "/tmp/MalterlibImportTest/out186")
  add_custom_command(TARGET worker186 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E touch "$<TARGET_FILE:worker186>.stamp"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/input124.txt" "$<TARGET_FILE_DIR:worker186>/data186/data186.txt"
    BYPRODUCTS "/tmp/MalterlibImportTest/out186/worker186.stamp" "/tmp/MalterlibImportTest/out186/data186/data186.txt"
    VERBATIM)
endif()

# Commands that name files with . and .. segments and doubled separators, which name the files of their lexical form, as CMake
# names them: a file beside the file of a target outside the build tree, one beside a file of a target in the build tree, a file
# that a build event writes without declaring it and an output of a command
add_executable(worker191 app109.c)
set_target_properties(worker191 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/out191")
add_custom_command(TARGET worker191 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E touch "$<TARGET_FILE:worker191>.stamp"
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/nodir191/../written191.txt"
  BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/out191/worker191${CMAKE_EXECUTABLE_SUFFIX}.stamp"
  VERBATIM)
set(Copies191 "${CMAKE_CURRENT_BINARY_DIR}/copy191.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy191b.txt")
set(Commands191
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/nodir191/../out191/worker191${CMAKE_EXECUTABLE_SUFFIX}.stamp"
    "${CMAKE_CURRENT_BINARY_DIR}/./copy191.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/written191.txt" "${CMAKE_CURRENT_BINARY_DIR}//copy191b.txt")
set(Depends191 "${CMAKE_CURRENT_BINARY_DIR}/nodir191/../out191/worker191${CMAKE_EXECUTABLE_SUFFIX}.stamp" worker191)
if(NOT WIN32)
  add_executable(worker191b app109.c)
  set_target_properties(worker191b PROPERTIES RUNTIME_OUTPUT_DIRECTORY "/tmp/MalterlibImportTest/out191")
  add_custom_command(TARGET worker191b POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E touch "$<TARGET_FILE:worker191b>.stamp"
    BYPRODUCTS "/tmp/MalterlibImportTest/out191/worker191b.stamp"
    VERBATIM)
  list(APPEND Copies191 "${CMAKE_CURRENT_BINARY_DIR}/copy191c.txt")
  list(APPEND Commands191
    COMMAND ${CMAKE_COMMAND} -E copy "/tmp/MalterlibImportTest/nodir191/../out191/worker191b.stamp"
      "${CMAKE_CURRENT_BINARY_DIR}/copy191c.txt")
  list(APPEND Depends191 "/tmp/MalterlibImportTest/nodir191/../out191/worker191b.stamp" worker191b)
endif()
add_custom_command(OUTPUT ${Copies191} ${Commands191} DEPENDS ${Depends191} VERBATIM)
add_custom_target(t191 ALL DEPENDS ${Copies191})

# A command that reads what a build event writes through the parent of a build directory whose name has a space
add_subdirectory(sub194 "with space194")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy194.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_BINARY_DIR}/written194.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy194.txt"
  DEPENDS worker194
  VERBATIM)
add_custom_target(t194 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy194.txt")

# A command whose input is on a UNC share, which only the import generates: its path keeps its two separators
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/unc195.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "//server195/share/./input195.txt" "${CMAKE_CURRENT_BINARY_DIR}/unc195.txt"
  DEPENDS "//server195/share/input195.txt"
  VERBATIM)
add_custom_target(t195 DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/unc195.txt")

# A command that works in a directory beside the directory of the file of a target, which is beside the directory of the file of the
# Malterlib target, as a .. after $<TARGET_FILE_DIR> is in an argument
add_executable(worker197 app109.c)
add_custom_command(TARGET worker197 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:worker197>/../assets197"
  COMMAND ${CMAKE_COMMAND} -E touch "$<TARGET_FILE_DIR:worker197>/../assets197/in197.txt"
  VERBATIM)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/out197.txt"
  COMMAND ${CMAKE_COMMAND} -E copy in197.txt "${CMAKE_CURRENT_BINARY_DIR}/out197.txt"
  WORKING_DIRECTORY "$<TARGET_FILE_DIR:worker197>/../assets197"
  DEPENDS worker197
  VERBATIM)
add_custom_target(t197 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/out197.txt")

# Paths after $<TARGET_FILE_DIR> that leave its directory and that $<PATH:NORMAL_PATH> normalizes, in an argument that assigns
# them, with a separator at their end, in a compile definition and in an include directory: all beside the directory of the file of
# the Malterlib target
add_executable(worker198 app109.c)
add_custom_command(TARGET worker198 POST_BUILD
  COMMAND ${CMAKE_COMMAND}
    "-DOUT=$<PATH:NORMAL_PATH,$<TARGET_FILE_DIR:worker198>/../assets198>/ready198.txt"
    "-DDIR=$<PATH:NORMAL_PATH,$<TARGET_FILE_DIR:worker198>/../share198/>"
    "-DINCLUDE=$<TARGET_FILE_DIR:worker198>/../include198"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/t198/write198.cmake"
  VERBATIM)
add_executable(app198 t198/app198.c)
add_dependencies(app198 worker198)
target_include_directories(app198 PRIVATE "$<TARGET_FILE_DIR:worker198>/../include198")
target_compile_definitions(app198 PRIVATE "LOC198=\"$<PATH:NORMAL_PATH,$<TARGET_FILE_DIR:worker198>/../assets198>\"")

# A command that works in a directory beside the directory of the file of a target whose name has parentheses and a space
add_executable(worker199 app109.c)
set_target_properties(worker199 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin (tools199)")
add_custom_command(TARGET worker199 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:worker199>/../assets199"
  COMMAND ${CMAKE_COMMAND} -E touch "$<TARGET_FILE_DIR:worker199>/../assets199/in199.txt"
  VERBATIM)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/out199.txt"
  COMMAND ${CMAKE_COMMAND} -E copy in199.txt "${CMAKE_CURRENT_BINARY_DIR}/out199.txt"
  WORKING_DIRECTORY "$<TARGET_FILE_DIR:worker199>/../assets199"
  DEPENDS worker199
  VERBATIM)
add_custom_target(t199 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/out199.txt")

# A command that runs an executable whose name has a space, by the directory and the name of its file
add_executable(worker200 app109.c)
set_target_properties(worker200 PROPERTIES OUTPUT_NAME "my worker200")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ran200.txt"
  COMMAND "$<TARGET_FILE_DIR:worker200>/$<TARGET_FILE_NAME:worker200>"
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/ran200.txt"
  DEPENDS worker200
  VERBATIM)
add_custom_target(t200 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/ran200.txt")

# A file set of C++ modules whose source is in a configuration that isn't imported, so the library has no module sources
enable_language(CXX)
add_library(lib201 STATIC t201/lib201.cpp)
target_compile_features(lib201 PUBLIC cxx_std_20)
# No source imports modules, so the synthesized target of std, which the Malterlib generator can't build, isn't needed
set_target_properties(lib201 PROPERTIES CXX_SCAN_FOR_MODULES OFF)
target_sources(lib201 PUBLIC FILE_SET mods201 TYPE CXX_MODULES FILES
  "$<$<CONFIG:NotImported201>:${CMAKE_CURRENT_SOURCE_DIR}/t201/mod201.cppm>")

# A command that reads a file that the configure step writes in the directory of the file of a target, which the import cache holds
add_executable(worker202 app109.c)
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:worker202>/settings202.txt" CONTENT "202")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy202.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE_DIR:worker202>/settings202.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy202.txt"
  DEPENDS "$<TARGET_FILE_DIR:worker202>/settings202.txt" worker202
  VERBATIM)
add_custom_target(t202 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy202.txt")

# An argument with a path after $<TARGET_FILE_DIR> that leaves its directory as written and one that $<PATH:NORMAL_PATH> normalizes
add_executable(worker203 app109.c)
add_custom_command(TARGET worker203 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:worker203>/../share203" "$<TARGET_FILE_DIR:worker203>/../etc203"
  VERBATIM)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/out203.txt"
  COMMAND ${CMAKE_COMMAND}
    "-DDIRS=$<TARGET_FILE_DIR:worker203>/../share203;$<PATH:NORMAL_PATH,$<TARGET_FILE_DIR:worker203>/../etc203>"
    "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/out203.txt" -P "${CMAKE_CURRENT_SOURCE_DIR}/t203/check203.cmake"
  DEPENDS worker203
  VERBATIM)
add_custom_target(t203 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/out203.txt")

# Commands that read files that the configure step wrote in the directory of the file of a target: one of file(GENERATE) by another
# spelling of its path, and one of file(WRITE), which the import cache holds as the other files that the configure step writes
add_executable(worker204 app109.c)
set_target_properties(worker204 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/out204>")
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:worker204>/generated204.txt" CONTENT "204")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/out204/written204.txt" "204")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy204a.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE_DIR:worker204>/./generated204.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy204a.txt"
  DEPENDS "$<TARGET_FILE_DIR:worker204>/./generated204.txt" worker204
  VERBATIM)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy204b.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE_DIR:worker204>/written204.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy204b.txt"
  DEPENDS "$<TARGET_FILE_DIR:worker204>/written204.txt" worker204
  VERBATIM)
add_custom_target(t204 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy204a.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy204b.txt")

# A command that reads a file that the configure step wrote in a directory of a target's directory whose name has a space
add_executable(worker205 app109.c)
set_target_properties(worker205 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/out205>")
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:worker205>/Config Data/settings205.txt" CONTENT "205")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy205.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE_DIR:worker205>/Config Data/settings205.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy205.txt"
  DEPENDS "$<TARGET_FILE_DIR:worker205>/Config Data/settings205.txt" worker205
  VERBATIM)
add_custom_target(t205 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy205.txt")

# A script that reads a file that the configure step wrote beside the directory of a target, named through it, where the build
# tree has no directory of the target, as the import cache doesn't
add_executable(worker206 app109.c)
set_target_properties(worker206 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/root206/bin>")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/root206/settings206.txt" "206")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy206.txt"
  COMMAND ${CMAKE_COMMAND} "-DINPUT=$<TARGET_FILE_DIR:worker206>/../settings206.txt" "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/copy206.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/t206/read206.cmake"
  DEPENDS worker206
  VERBATIM)
add_custom_target(t206 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy206.txt")

# A command that writes its output, which it declares by its path in the build tree, through the directory of a target
add_executable(worker207 app109.c)
set_target_properties(worker207 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/out207>")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/out207/config207.txt"
  COMMAND ${CMAKE_COMMAND} -E touch "$<TARGET_FILE_DIR:worker207>/config207.txt"
  DEPENDS worker207
  VERBATIM)
add_custom_target(t207 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/out207/config207.txt")

# A command that reads a file that the configure step wrote in the content of an application bundle
if(APPLE)
  add_executable(app208 MACOSX_BUNDLE app109.c)
  file(GENERATE OUTPUT "$<TARGET_BUNDLE_CONTENT_DIR:app208>/Resources/res208.txt" CONTENT "208")
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy208.txt"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_BUNDLE_CONTENT_DIR:app208>/Resources/res208.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy208.txt"
    DEPENDS "$<TARGET_BUNDLE_CONTENT_DIR:app208>/Resources/res208.txt" app208
    VERBATIM)
  add_custom_target(t208 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy208.txt")
endif()

# A command that reads, through the directory of a target, a file that another command writes as its output by its path in the build
# tree
add_executable(tool209 app109.c)
set_target_properties(tool209 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/out209>")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/out209/generated209.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/t209/in209.txt" "${CMAKE_CURRENT_BINARY_DIR}/out209/generated209.txt"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/t209/in209.txt"
  VERBATIM)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/copy209.txt"
  COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE_DIR:tool209>/generated209.txt" "${CMAKE_CURRENT_BINARY_DIR}/copy209.txt"
  DEPENDS "$<TARGET_FILE_DIR:tool209>/generated209.txt" tool209
  VERBATIM)
add_custom_target(t209 ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/copy209.txt")
