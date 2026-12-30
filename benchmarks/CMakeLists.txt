add_executable(mdfs-bench bench_io.cpp)
target_link_libraries(mdfs-bench PRIVATE mdfs_client)
