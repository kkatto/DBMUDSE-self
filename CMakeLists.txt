cmake_minimum_required(VERSION 3.10)
project(DBMUDSE_Density_HighPerf)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O3 -march=native")

# 【新增】查找并链接 OpenMP
find_package(OpenMP REQUIRED)
if(OpenMP_CXX_FOUND)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${OpenMP_CXX_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${OpenMP_CXX_FLAGS}")
endif()

find_package(OpenSSL REQUIRED)

include_directories(src)
include_directories(${OPENSSL_INCLUDE_DIR})

set(SOURCES
    src/main.cpp
)

add_executable(dbmudse_benchmark ${SOURCES})
# 【新增】链接 OpenMP 库
target_link_libraries(dbmudse_benchmark OpenSSL::SSL OpenSSL::Crypto OpenMP::OpenMP_CXX)