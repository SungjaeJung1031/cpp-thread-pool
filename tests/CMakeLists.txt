add_executable(tp_tests thread_pool_test.cpp mpmc_queue_test.cpp)
target_link_libraries(tp_tests PRIVATE tp::tp tp_project_options GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(tp_tests DISCOVERY_TIMEOUT 30)
