cmake_minimum_required(VERSION 3.16)

project(mini-redis CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(mini_redis src/main.cpp src/resp.cpp src/mini_redis.cpp)
target_include_directories(mini_redis PRIVATE include) # 让 #include "thread_pool.h" 找得到
add_executable(bench_client src/bench_client.cpp)       # 测试用客户端