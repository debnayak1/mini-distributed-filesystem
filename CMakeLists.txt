cmake_minimum_required(VERSION 3.16)
project(mini_distributed_filesystem VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

find_package(Threads REQUIRED)

set(MDFS_COMMON_SOURCES
  src/common/logger.cpp
  src/common/util.cpp
  src/common/crc32.cpp
  src/common/buffer.cpp
  src/common/protocol.cpp
  src/common/thread_pool.cpp
  src/common/net.cpp
)

add_library(mdfs_common STATIC ${MDFS_COMMON_SOURCES})
target_include_directories(mdfs_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(mdfs_common PUBLIC Threads::Threads)

add_library(mdfs_master STATIC src/master/metadata.cpp src/master/master.cpp)
target_link_libraries(mdfs_master PUBLIC mdfs_common)

add_library(mdfs_datanode STATIC src/datanode/chunk_store.cpp src/datanode/datanode.cpp)
target_link_libraries(mdfs_datanode PUBLIC mdfs_common)

add_library(mdfs_client STATIC src/client/client.cpp)
target_link_libraries(mdfs_client PUBLIC mdfs_common)

add_executable(mdfs-master src/master/main.cpp)
target_link_libraries(mdfs-master PRIVATE mdfs_master)

add_executable(mdfs-datanode src/datanode/main.cpp)
target_link_libraries(mdfs-datanode PRIVATE mdfs_datanode)

add_executable(mdfs src/client/main.cpp)
target_link_libraries(mdfs PRIVATE mdfs_client)

enable_testing()
add_subdirectory(tests)
add_subdirectory(benchmarks)

install(TARGETS mdfs-master mdfs-datanode mdfs RUNTIME DESTINATION bin)
