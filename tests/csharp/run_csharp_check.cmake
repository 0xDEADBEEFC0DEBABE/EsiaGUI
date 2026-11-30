# ctest esia_csharp_check (tests/CMakeLists.txt, ESIA_DOTNET_TESTS): the C API test scene's hashes from the C program
# (esia_c_api_hashes) and from the C# bindings (tests/csharp/EsiaCheck) must be the same lines - with --queue, the
# draw queue's pixels too (the platform's best device; "queue no device" on both where none runs).
#   -DDOTNET -DHASHES -DLIB_DIR (the native library's directory) -DPROJECT -DFONTS -DWORK
execute_process(COMMAND ${HASHES} ${FONTS} --queue RESULT_VARIABLE rc OUTPUT_VARIABLE expected ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "esia_c_api_hashes failed (${rc}): ${err}")
endif()

execute_process(COMMAND ${DOTNET} build ${PROJECT} -c Release -o ${WORK} --nologo -v quiet
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "dotnet build failed (${rc}):\n${out}\n${err}")
endif()

# the native library from the build tree, on the platform's library search path
if(CMAKE_HOST_WIN32)
    set(ENV{PATH} "${LIB_DIR};$ENV{PATH}")
elseif(CMAKE_HOST_APPLE)
    set(ENV{DYLD_LIBRARY_PATH} "${LIB_DIR}:$ENV{DYLD_LIBRARY_PATH}")
else()
    set(ENV{LD_LIBRARY_PATH} "${LIB_DIR}:$ENV{LD_LIBRARY_PATH}")
endif()
execute_process(COMMAND ${DOTNET} ${WORK}/EsiaCheck.dll ${FONTS} --queue RESULT_VARIABLE rc OUTPUT_VARIABLE actual ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "EsiaCheck failed (${rc}):\n${actual}\n${err}")
endif()
string(REPLACE "\r\n" "\n" actual "${actual}")
string(REPLACE "\r\n" "\n" expected "${expected}")
if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "the C# bindings drew another scene than the C API:\nC:\n${expected}\nC#:\n${actual}")
endif()
message(STATUS "C# = C:\n${actual}")
