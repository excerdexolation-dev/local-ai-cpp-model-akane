cmake_minimum_required(VERSION 3.16)
project(yandere_llama CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "This targets Windows (WinHTTP).")
endif()

add_executable(yandere
    src/main.cpp
    src/brain.cpp
    src/http.cpp
    src/memory.cpp
    src/persona.cpp
)

target_include_directories(yandere PRIVATE src)
target_compile_options(yandere PRIVATE -Wall -Wextra)
target_link_libraries(yandere PRIVATE winhttp)
