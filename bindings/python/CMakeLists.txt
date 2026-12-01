find_package(Python3 COMPONENTS Interpreter Development.Module REQUIRED)

FetchContent_Declare(
  pybind11
  GIT_REPOSITORY https://github.com/pybind/pybind11.git
  GIT_TAG v2.13.6
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(pybind11)

pybind11_add_module(_auctionlab_core MODULE module.cpp)
target_link_libraries(_auctionlab_core PRIVATE auctionlab_core)
set_target_properties(_auctionlab_core PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/python/auctionlab/engine"
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/python/auctionlab/engine"
)
