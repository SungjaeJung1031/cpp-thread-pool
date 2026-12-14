add_executable(tp_bench thread_pool_bench.cpp queue_bench.cpp)
target_link_libraries(tp_bench PRIVATE tp::tp tp_project_options benchmark::benchmark_main)
