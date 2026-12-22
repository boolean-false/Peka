cmake_minimum_required(VERSION 3.20)
set(version_file "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${version_file}")
file(STRINGS "${version_file}" d2_version LIMIT_COUNT 1)
project(d2cc VERSION ${d2_version} LANGUAGES C CXX)

find_package(LLVM REQUIRED CONFIG)
if(LLVM_VERSION_MAJOR LESS 21)
    message(FATAL_ERROR "Для d2cc требуется LLVM 21 или новее")
endif()
message(STATUS "d2cc / LLVM ${LLVM_PACKAGE_VERSION} / ${LLVM_DIR}")
include(cmake/ISA.cmake)

add_library(d2_backend STATIC
    src/backend.cpp
    src/data.cpp
    src/lower.cpp
    src/scalar.cpp
    src/wide.cpp
    src/calls.cpp
    src/memory.cpp
    src/registers.cpp
    src/spills.cpp
    src/encode.cpp)
target_compile_features(d2_backend PUBLIC cxx_std_17)
target_include_directories(d2_backend PUBLIC include PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(d2_backend SYSTEM PUBLIC ${LLVM_INCLUDE_DIRS})
separate_arguments(D2_LLVM_FLAGS NATIVE_COMMAND "${LLVM_DEFINITIONS}")
target_compile_options(d2_backend PUBLIC ${D2_LLVM_FLAGS})
target_link_libraries(d2_backend PUBLIC LLVMCore LLVMIRReader LLVMLinker LLVMSupport LLVMTransformUtils)

add_executable(d2cc src/main.cpp)
target_link_libraries(d2cc PRIVATE d2_backend LLVMBitWriter)
target_compile_definitions(d2cc PRIVATE D2CC_VERSION="${PROJECT_VERSION}")
set_target_properties(d2cc PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<0:>")
foreach(target d2_backend d2cc)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /EHsc /W4)
        target_compile_definitions(${target} PRIVATE NOMINMAX)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(NOT LLVM_ENABLE_RTTI)
            target_compile_options(${target} PRIVATE -fno-rtti)
        endif()
    endif()
endforeach()

# Без расширений собирается переносимый SDK. Хост может задать дополнительные
# каталоги с заголовками и свою реализацию ввода-вывода для гостевой libc
set(D2_SDK_EXTENSIONS "" CACHE STRING "Каталоги расширений гостевого SDK")
get_filename_component(base "${CMAKE_CURRENT_SOURCE_DIR}/../sdk" ABSOLUTE)
find_program(D2_CLANG NAMES clang clang-21 PATHS "${LLVM_TOOLS_BINARY_DIR}" REQUIRED)

function(build_sdk folder)
    set(sdk "${CMAKE_CURRENT_BINARY_DIR}/${folder}")
    set(dirs "${base}" ${ARGN})
    set(libsrc "${base}/standalone/libc.c")
    set(inputs "")
    set(headers "")
    foreach(dir IN LISTS dirs)
        file(GLOB_RECURSE files CONFIGURE_DEPENDS
             "${dir}/include/*.h" "${dir}/libc/*.inc")
        file(GLOB public CONFIGURE_DEPENDS "${dir}/*.h")
        list(APPEND files ${public})
        if(EXISTS "${dir}/libc/libc.c")
            set(libsrc "${dir}/libc/libc.c")
        endif()
        if(NOT ARGN)
            list(APPEND files "${base}/standalone/stdio.h")
        endif()
        foreach(file IN LISTS files)
            list(APPEND inputs "${file}")
            if(file MATCHES "\\.h$")
                file(RELATIVE_PATH rel "${dir}" "${file}")
                string(REGEX REPLACE "^standalone/" "include/" rel "${rel}")
                if(rel IN_LIST headers)
                    message(FATAL_ERROR "Повторное объявление файла SDK ${rel}")
                endif()
                list(APPEND headers "${rel}")
                configure_file("${file}" "${sdk}/${rel}" COPYONLY)
            endif()
        endforeach()
    endforeach()
    # Относительный путь нужен и для source_filename в LLVM bitcode
    file(RELATIVE_PATH unit "${CMAKE_CURRENT_SOURCE_DIR}" "${libsrc}")
    foreach(target IN ITEMS libc libc-int)
        set(extra "")
        if(target STREQUAL "libc-int")
            set(extra -DD2_NO_PRINTF_FLOAT)
        endif()
        add_custom_command(OUTPUT "${sdk}/${target}.bc"
            COMMAND "${D2_CLANG}" -target i386-unknown-none -std=c11 -ffreestanding -fno-builtin
                -ffp-contract=off -fno-math-errno -fno-unroll-loops -fno-vectorize -fno-slp-vectorize
                -Wall -Wextra -Werror -O1 -gline-tables-only -fdebug-compilation-dir=.
                "-ffile-prefix-map=${sdk}=sdk" -I "${sdk}" -I "${sdk}/include" -I ../sdk/libc
                ${extra} -emit-llvm -c "${unit}" -o "${sdk}/${target}.bc"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            DEPENDS "${libsrc}" ${inputs}
            VERBATIM)
    endforeach()
    add_custom_target(d2_${folder} DEPENDS "${sdk}/libc.bc" "${sdk}/libc-int.bc")
    add_dependencies(d2cc d2_${folder})
    if(NOT ARGN)
        install(FILES "${sdk}/libc.bc" "${sdk}/libc-int.bc" DESTINATION sdk)
        foreach(header IN LISTS headers)
            get_filename_component(subdir "${header}" DIRECTORY)
            install(FILES "${sdk}/${header}" DESTINATION "sdk/${subdir}")
        endforeach()
    endif()
endfunction()

if(D2_SDK_EXTENSIONS)
    build_sdk(sdk ${D2_SDK_EXTENSIONS})
    build_sdk(d2-sdk)
else()
    build_sdk(sdk)
endif()
install(TARGETS d2cc RUNTIME DESTINATION bin)
