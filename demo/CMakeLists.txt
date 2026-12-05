add_executable(scribe_demo main.cpp)
target_link_libraries(scribe_demo PRIVATE scribe::scribe scribe::vulkan)