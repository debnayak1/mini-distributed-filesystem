add_executable(mdfs_unit_tests
  test_main.cpp
  test_crc32.cpp
  test_buffer.cpp
  test_util.cpp
  test_chunk_store.cpp
)
target_link_libraries(mdfs_unit_tests PRIVATE mdfs_datanode)
target_include_directories(mdfs_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME unit COMMAND mdfs_unit_tests)

add_executable(mdfs_cluster_tests
  test_main.cpp
  test_cluster.cpp
  test_concurrent.cpp
  test_file_ops.cpp
  test_failure.cpp
)
target_link_libraries(mdfs_cluster_tests PRIVATE mdfs_client mdfs_common)
target_include_directories(mdfs_cluster_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(mdfs_cluster_tests PRIVATE
  MDFS_MASTER_BIN="$<TARGET_FILE:mdfs-master>"
  MDFS_DATANODE_BIN="$<TARGET_FILE:mdfs-datanode>"
)
add_dependencies(mdfs_cluster_tests mdfs-master mdfs-datanode)
add_test(NAME cluster COMMAND mdfs_cluster_tests)
set_tests_properties(cluster PROPERTIES TIMEOUT 180)
